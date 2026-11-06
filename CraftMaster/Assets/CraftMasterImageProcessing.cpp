//
//  CraftMasterImageProcessing.cpp
//  Shared card-image geometry and perspective normalization.
//

#include "CraftMaster/Assets/CraftMasterImageProcessing.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
namespace
{
    struct Point
    {
        double x = 0.0;
        double y = 0.0;

        Point operator+(const Point& rhs) const { return {x + rhs.x, y + rhs.y}; }
        Point operator-(const Point& rhs) const { return {x - rhs.x, y - rhs.y}; }
        Point operator*(double scalar) const { return {x * scalar, y * scalar}; }
    };

    struct Line
    {
        Point point;
        Point direction;
    };

    struct Quad
    {
        Point topLeft;
        Point topRight;
        Point bottomRight;
        Point bottomLeft;
    };

    struct EdgeFit
    {
        Line line;
        double confidence = 0.0;
        int supportCount = 0;
    };

    struct ImageView
    {
        const unsigned char* pixels = nullptr;
        int width = 0;
        int height = 0;
        int rowBytes = 0;

        bool valid() const
        {
            return pixels != nullptr && width > 1 && height > 1 && rowBytes >= width * 4;
        }

        double luminance(double x, double y) const
        {
            x = std::clamp(x, 0.0, static_cast<double>(width - 1));
            y = std::clamp(y, 0.0, static_cast<double>(height - 1));

            const int x0 = static_cast<int>(std::floor(x));
            const int y0 = static_cast<int>(std::floor(y));
            const int x1 = std::min(x0 + 1, width - 1);
            const int y1 = std::min(y0 + 1, height - 1);
            const double fx = x - static_cast<double>(x0);
            const double fy = y - static_cast<double>(y0);

            auto pixelLuma = [&](int px, int py) -> double
            {
                const unsigned char* p = pixels + py * rowBytes + px * 4;
                return 0.2126 * static_cast<double>(p[0])
                     + 0.7152 * static_cast<double>(p[1])
                     + 0.0722 * static_cast<double>(p[2]);
            };

            const double top = pixelLuma(x0, y0) * (1.0 - fx) + pixelLuma(x1, y0) * fx;
            const double bottom = pixelLuma(x0, y1) * (1.0 - fx) + pixelLuma(x1, y1) * fx;
            return top * (1.0 - fy) + bottom * fy;
        }

        std::array<double, 4> rgba(double x, double y) const
        {
            x = std::clamp(x, 0.0, static_cast<double>(width - 1));
            y = std::clamp(y, 0.0, static_cast<double>(height - 1));

            const int x0 = static_cast<int>(std::floor(x));
            const int y0 = static_cast<int>(std::floor(y));
            const int x1 = std::min(x0 + 1, width - 1);
            const int y1 = std::min(y0 + 1, height - 1);
            const double fx = x - static_cast<double>(x0);
            const double fy = y - static_cast<double>(y0);

            std::array<double, 4> value{};
            for (int channel = 0; channel < 4; ++channel)
            {
                const double p00 = pixels[y0 * rowBytes + x0 * 4 + channel];
                const double p10 = pixels[y0 * rowBytes + x1 * 4 + channel];
                const double p01 = pixels[y1 * rowBytes + x0 * 4 + channel];
                const double p11 = pixels[y1 * rowBytes + x1 * 4 + channel];
                const double top = p00 * (1.0 - fx) + p10 * fx;
                const double bottom = p01 * (1.0 - fx) + p11 * fx;
                value[channel] = top * (1.0 - fy) + bottom * fy;
            }
            return value;
        }
    };

    double dot(const Point& a, const Point& b)
    {
        return a.x * b.x + a.y * b.y;
    }

    double length(const Point& value)
    {
        return std::sqrt(dot(value, value));
    }

    Point normalized(const Point& value)
    {
        const double magnitude = length(value);
        if (magnitude <= 1.0e-9)
            return {1.0, 0.0};
        return value * (1.0 / magnitude);
    }

    Point perpendicular(const Point& value)
    {
        return {-value.y, value.x};
    }

    double distance(const Point& a, const Point& b)
    {
        return length(a - b);
    }

    double cross(const Point& a, const Point& b)
    {
        return a.x * b.y - a.y * b.x;
    }

    double angleBetween(const Point& a, const Point& b)
    {
        const Point na = normalized(a);
        const Point nb = normalized(b);
        const double cosine = std::clamp(dot(na, nb), -1.0, 1.0);
        return std::acos(std::abs(cosine));
    }

    Point limitDisplacement(const Point& rough, const Point& refined, double maximumDistance)
    {
        const Point delta = refined - rough;
        const double magnitude = length(delta);
        if (magnitude <= maximumDistance || magnitude <= 1.0e-9)
            return refined;
        return rough + delta * (maximumDistance / magnitude);
    }

    double median(std::vector<double> values)
    {
        if (values.empty())
            return 0.0;
        const std::size_t middle = values.size() / 2;
        std::nth_element(values.begin(), values.begin() + middle, values.end());
        double result = values[middle];
        if ((values.size() & 1U) == 0U)
        {
            const auto lower = std::max_element(values.begin(), values.begin() + middle);
            result = (result + *lower) * 0.5;
        }
        return result;
    }

    class EdgeRefiner
    {
    public:
        explicit EdgeRefiner(const ImageView& image) : image_(image) {}

        EdgeFit refine(const Point& start, const Point& end, const Point& cardCenter, double searchRadius) const
        {
            const Point roughDirection = normalized(end - start);
            const Point normal = perpendicular(roughDirection);
            const double edgeLength = distance(start, end);
            const int sampleCount = std::clamp(static_cast<int>(edgeLength / 18.0), 28, 96);
            const int radius = std::clamp(static_cast<int>(std::round(searchRadius)), 3, 160);

            struct Sample
            {
                Point point;
                double weight;
                double offset;
            };

            std::vector<Sample> strongPoints;
            strongPoints.reserve(static_cast<std::size_t>(sampleCount));
            std::vector<double> winningGradients;
            winningGradients.reserve(static_cast<std::size_t>(sampleCount));

            for (int index = 0; index < sampleCount; ++index)
            {
                const double t = 0.08 + 0.84 * (static_cast<double>(index) + 0.5) / static_cast<double>(sampleCount);
                const Point base = start + (end - start) * t;

                std::vector<double> gradients(static_cast<std::size_t>(radius * 2 + 1), 0.0);
                for (int offset = -radius; offset <= radius; ++offset)
                {
                    const Point candidate = base + normal * static_cast<double>(offset);
                    gradients[static_cast<std::size_t>(offset + radius)] = normalGradient(candidate, normal);
                }

                std::vector<double> sortedGradients = gradients;
                const double backgroundGradient = median(sortedGradients);
                const double threshold = std::max(7.0, backgroundGradient + 5.0);

                bool foundPeak = false;
                int selectedOffset = 0;
                double selectedGradient = 0.0;
                double selectedDistanceFromCenter = -1.0;

                // A trading card often has a much stronger printed inner frame than
                // its physical cut edge. Among credible local maxima, prefer the
                // *outermost persistent boundary* rather than the strongest gradient.
                // Persistence is enforced after all samples are collected.
                for (int offset = -radius + 1; offset <= radius - 1; ++offset)
                {
                    const std::size_t k = static_cast<std::size_t>(offset + radius);
                    const double gradient = gradients[k];
                    if (gradient < threshold || gradient < gradients[k - 1] || gradient < gradients[k + 1])
                        continue;

                    const Point candidate = base + normal * static_cast<double>(offset);
                    const double distanceFromCenter = distance(candidate, cardCenter);
                    if (!foundPeak || distanceFromCenter > selectedDistanceFromCenter)
                    {
                        foundPeak = true;
                        selectedOffset = offset;
                        selectedGradient = gradient;
                        selectedDistanceFromCenter = distanceFromCenter;
                    }
                }

                if (foundPeak)
                {
                    strongPoints.push_back({
                        base + normal * static_cast<double>(selectedOffset),
                        selectedGradient,
                        static_cast<double>(selectedOffset)
                    });
                    winningGradients.push_back(selectedGradient);
                }
            }

            const int minimumSupport = std::max(8, sampleCount / 4);
            if (static_cast<int>(strongPoints.size()) < minimumSupport)
            {
                return {{start, roughDirection}, 0.0, static_cast<int>(strongPoints.size())};
            }

            // Keep the persistent offset mode. Random background edges tend to
            // jump around from sample to sample; a physical card edge does not.
            std::vector<double> offsets;
            offsets.reserve(strongPoints.size());
            for (const auto& sample : strongPoints)
                offsets.push_back(sample.offset);
            const double medianOffset = median(offsets);
            const double offsetTolerance = std::max(4.0, searchRadius * 0.10);

            const double medianGradient = median(winningGradients);
            strongPoints.erase(
                std::remove_if(strongPoints.begin(), strongPoints.end(), [&](const Sample& sample) {
                    return std::abs(sample.offset - medianOffset) > offsetTolerance
                        || sample.weight < std::max(6.0, medianGradient * 0.40);
                }),
                strongPoints.end()
            );

            if (static_cast<int>(strongPoints.size()) < minimumSupport)
                return {{start, roughDirection}, 0.0, static_cast<int>(strongPoints.size())};

            const Line fitted = fitLine(strongPoints, roughDirection);
            const double support = static_cast<double>(strongPoints.size()) / static_cast<double>(sampleCount);
            const double gradientStrength = std::clamp((medianGradient - 10.0) / 70.0, 0.0, 1.0);
            const double confidence = std::clamp(0.65 * support + 0.35 * gradientStrength, 0.0, 1.0);
            return {fitted, confidence, static_cast<int>(strongPoints.size())};
        }

    private:
        double normalGradient(const Point& center, const Point& normal) const
        {
            // Four-pixel symmetric derivative. It is wide enough to ignore JPEG
            // noise but narrow enough to stay on the physical card boundary.
            const double outside2 = image_.luminance(center.x - normal.x * 2.0, center.y - normal.y * 2.0);
            const double outside1 = image_.luminance(center.x - normal.x, center.y - normal.y);
            const double inside1 = image_.luminance(center.x + normal.x, center.y + normal.y);
            const double inside2 = image_.luminance(center.x + normal.x * 2.0, center.y + normal.y * 2.0);
            return std::abs((inside1 + inside2) - (outside1 + outside2)) * 0.5;
        }

        template <typename Sample>
        static Line fitLine(const std::vector<Sample>& samples, const Point& roughDirection)
        {
            double weightSum = 0.0;
            Point centroid{};
            for (const auto& sample : samples)
            {
                weightSum += sample.weight;
                centroid = centroid + sample.point * sample.weight;
            }
            centroid = centroid * (1.0 / std::max(weightSum, 1.0e-9));

            double xx = 0.0;
            double xy = 0.0;
            double yy = 0.0;
            for (const auto& sample : samples)
            {
                const Point delta = sample.point - centroid;
                xx += sample.weight * delta.x * delta.x;
                xy += sample.weight * delta.x * delta.y;
                yy += sample.weight * delta.y * delta.y;
            }

            const double angle = 0.5 * std::atan2(2.0 * xy, xx - yy);
            Point direction{std::cos(angle), std::sin(angle)};
            if (dot(direction, roughDirection) < 0.0)
                direction = direction * -1.0;
            return {centroid, normalized(direction)};
        }

        const ImageView& image_;
    };

    bool intersect(const Line& a, const Line& b, Point& result)
    {
        const double denominator = a.direction.x * b.direction.y - a.direction.y * b.direction.x;
        if (std::abs(denominator) < 1.0e-8)
            return false;

        const Point delta = b.point - a.point;
        const double t = (delta.x * b.direction.y - delta.y * b.direction.x) / denominator;
        result = a.point + a.direction * t;
        return std::isfinite(result.x) && std::isfinite(result.y);
    }

    double polygonArea(const Quad& quad)
    {
        const std::array<Point, 4> points{quad.topLeft, quad.topRight, quad.bottomRight, quad.bottomLeft};
        double area = 0.0;
        for (std::size_t index = 0; index < points.size(); ++index)
        {
            const Point& a = points[index];
            const Point& b = points[(index + 1) % points.size()];
            area += a.x * b.y - a.y * b.x;
        }
        return std::abs(area) * 0.5;
    }

    bool isConvexOrderedQuad(const Quad& quad)
    {
        const std::array<Point, 4> p{quad.topLeft, quad.topRight, quad.bottomRight, quad.bottomLeft};
        double sign = 0.0;
        for (std::size_t i = 0; i < p.size(); ++i)
        {
            const Point a = p[(i + 1) % 4] - p[i];
            const Point b = p[(i + 2) % 4] - p[(i + 1) % 4];
            const double z = cross(a, b);
            if (std::abs(z) <= 1.0e-6)
                return false;
            if (sign == 0.0)
                sign = z;
            else if ((sign > 0.0) != (z > 0.0))
                return false;
        }
        return true;
    }

    double maximumEdgeAngleChange(const Quad& rough, const Quad& refined)
    {
        const std::array<Point, 4> roughEdges{
            rough.topRight - rough.topLeft,
            rough.bottomRight - rough.topRight,
            rough.bottomRight - rough.bottomLeft,
            rough.bottomLeft - rough.topLeft
        };
        const std::array<Point, 4> refinedEdges{
            refined.topRight - refined.topLeft,
            refined.bottomRight - refined.topRight,
            refined.bottomRight - refined.bottomLeft,
            refined.bottomLeft - refined.topLeft
        };

        double maximum = 0.0;
        for (std::size_t i = 0; i < roughEdges.size(); ++i)
            maximum = std::max(maximum, angleBetween(roughEdges[i], refinedEdges[i]));
        return maximum;
    }

    bool insideReasonableImageBounds(const Quad& quad, int width, int height)
    {
        const double marginX = static_cast<double>(width) * 0.08;
        const double marginY = static_cast<double>(height) * 0.08;
        const std::array<Point, 4> points{quad.topLeft, quad.topRight, quad.bottomRight, quad.bottomLeft};
        return std::all_of(points.begin(), points.end(), [&](const Point& p) {
            return p.x >= -marginX && p.y >= -marginY
                && p.x <= static_cast<double>(width - 1) + marginX
                && p.y <= static_cast<double>(height - 1) + marginY;
        });
    }

    class Homography
    {
    public:
        bool buildDestinationToSource(const Quad& source, double destinationWidth, double destinationHeight)
        {
            const std::array<Point, 4> destination{
                Point{0.0, 0.0},
                Point{destinationWidth - 1.0, 0.0},
                Point{destinationWidth - 1.0, destinationHeight - 1.0},
                Point{0.0, destinationHeight - 1.0}
            };
            const std::array<Point, 4> src{source.topLeft, source.topRight, source.bottomRight, source.bottomLeft};

            double matrix[8][9]{};
            for (int i = 0; i < 4; ++i)
            {
                const double u = destination[static_cast<std::size_t>(i)].x;
                const double v = destination[static_cast<std::size_t>(i)].y;
                const double x = src[static_cast<std::size_t>(i)].x;
                const double y = src[static_cast<std::size_t>(i)].y;

                const int row = i * 2;
                matrix[row][0] = u;
                matrix[row][1] = v;
                matrix[row][2] = 1.0;
                matrix[row][6] = -u * x;
                matrix[row][7] = -v * x;
                matrix[row][8] = x;

                matrix[row + 1][3] = u;
                matrix[row + 1][4] = v;
                matrix[row + 1][5] = 1.0;
                matrix[row + 1][6] = -u * y;
                matrix[row + 1][7] = -v * y;
                matrix[row + 1][8] = y;
            }

            for (int column = 0; column < 8; ++column)
            {
                int pivot = column;
                for (int row = column + 1; row < 8; ++row)
                {
                    if (std::abs(matrix[row][column]) > std::abs(matrix[pivot][column]))
                        pivot = row;
                }
                if (std::abs(matrix[pivot][column]) < 1.0e-10)
                    return false;
                if (pivot != column)
                {
                    for (int c = column; c < 9; ++c)
                        std::swap(matrix[column][c], matrix[pivot][c]);
                }

                const double divisor = matrix[column][column];
                for (int c = column; c < 9; ++c)
                    matrix[column][c] /= divisor;

                for (int row = 0; row < 8; ++row)
                {
                    if (row == column)
                        continue;
                    const double factor = matrix[row][column];
                    for (int c = column; c < 9; ++c)
                        matrix[row][c] -= factor * matrix[column][c];
                }
            }

            for (int i = 0; i < 8; ++i)
                h_[static_cast<std::size_t>(i)] = matrix[i][8];
            h_[8] = 1.0;
            return true;
        }

        Point map(double u, double v) const
        {
            const double denominator = h_[6] * u + h_[7] * v + h_[8];
            if (std::abs(denominator) < 1.0e-12)
                return {-1.0, -1.0};
            return {
                (h_[0] * u + h_[1] * v + h_[2]) / denominator,
                (h_[3] * u + h_[4] * v + h_[5]) / denominator
            };
        }

    private:
        std::array<double, 9> h_{};
    };


    struct RGB
    {
        double r = 0.0, g = 0.0, b = 0.0;
    };

    double colorDistance(const RGB& a, const RGB& b)
    {
        const double dr = a.r - b.r, dg = a.g - b.g, db = a.b - b.b;
        return std::sqrt(dr * dr + dg * dg + db * db);
    }

    RGB pixelRGB(const std::vector<unsigned char>& pixels, int width, int x, int y)
    {
        const std::size_t i = (static_cast<std::size_t>(y) * width + x) * 4U;
        return {static_cast<double>(pixels[i]), static_cast<double>(pixels[i + 1]), static_cast<double>(pixels[i + 2])};
    }

    RGB medianRGB(std::vector<RGB> samples)
    {
        if (samples.empty()) return {};
        std::vector<double> r, g, b;
        r.reserve(samples.size()); g.reserve(samples.size()); b.reserve(samples.size());
        for (const RGB& s : samples) { r.push_back(s.r); g.push_back(s.g); b.push_back(s.b); }
        return {median(r), median(g), median(b)};
    }

    RGB estimateBorderColor(const std::vector<unsigned char>& pixels, int width, int height)
    {
        // Desktop parity rule: estimate the card's own border color from strips
        // just inside the outer edge, not from the scanner-bed corners.
        std::vector<RGB> samples;
        const int inset = std::max(2, std::min(width, height) / 45);
        const int stride = std::max(1, std::min(width, height) / 180);
        for (int x = inset; x < width - inset; x += stride)
        {
            samples.push_back(pixelRGB(pixels, width, x, inset));
            samples.push_back(pixelRGB(pixels, width, x, height - 1 - inset));
        }
        for (int y = inset; y < height - inset; y += stride)
        {
            samples.push_back(pixelRGB(pixels, width, inset, y));
            samples.push_back(pixelRGB(pixels, width, width - 1 - inset, y));
        }
        return medianRGB(std::move(samples));
    }

    RGB estimateCornerBackground(const std::vector<unsigned char>& pixels, int width, int height)
    {
        const int inset = std::max(1, std::min(width, height) / 250);
        return medianRGB({
            pixelRGB(pixels, width, inset, inset),
            pixelRGB(pixels, width, width - 1 - inset, inset),
            pixelRGB(pixels, width, inset, height - 1 - inset),
            pixelRGB(pixels, width, width - 1 - inset, height - 1 - inset)
        });
    }

    void fillOuterEdgeBand(std::vector<unsigned char>& pixels, int width, int height, int bandPixels)
    {
        if (pixels.empty() || width < 2 || height < 2 || bandPixels <= 0) return;
        const RGB border = estimateBorderColor(pixels, width, height);
        const RGB background = estimateCornerBackground(pixels, width, height);
        const int band = std::clamp(bandPixels, 1, std::max(1, std::min(width, height) / 12));

        // First repair only obvious scanner/background leaks connected to the
        // perimeter. This mirrors Desktop's conservative connected-edge cleanup.
        std::vector<unsigned char> visited(static_cast<std::size_t>(width) * height, 0);
        std::vector<int> queue;
        queue.reserve(static_cast<std::size_t>(width + height) * 4U);
        auto tryPush = [&](int x, int y)
        {
            if (x < 0 || y < 0 || x >= width || y >= height) return;
            const int p = y * width + x;
            if (visited[static_cast<std::size_t>(p)]) return;
            const RGB c = pixelRGB(pixels, width, x, y);
            if (colorDistance(c, background) > 62.0) return;
            visited[static_cast<std::size_t>(p)] = 1;
            queue.push_back(p);
        };
        for (int x = 0; x < width; ++x) { tryPush(x, 0); tryPush(x, height - 1); }
        for (int y = 0; y < height; ++y) { tryPush(0, y); tryPush(width - 1, y); }
        for (std::size_t q = 0; q < queue.size(); ++q)
        {
            const int p = queue[q], x = p % width, y = p / width;
            const std::size_t i = static_cast<std::size_t>(p) * 4U;
            pixels[i] = static_cast<unsigned char>(std::clamp(std::lround(border.r), 0L, 255L));
            pixels[i + 1] = static_cast<unsigned char>(std::clamp(std::lround(border.g), 0L, 255L));
            pixels[i + 2] = static_cast<unsigned char>(std::clamp(std::lround(border.b), 0L, 255L));
            pixels[i + 3] = 255;
            tryPush(x - 1, y); tryPush(x + 1, y); tryPush(x, y - 1); tryPush(x, y + 1);
        }

        // Desktop's final mandatory mat: no scanner slivers or rounded-corner
        // gaps survive in the canonical image.
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                if (x >= band && y >= band && x < width - band && y < height - band) continue;
                const std::size_t i = (static_cast<std::size_t>(y) * width + x) * 4U;
                pixels[i] = static_cast<unsigned char>(std::clamp(std::lround(border.r), 0L, 255L));
                pixels[i + 1] = static_cast<unsigned char>(std::clamp(std::lround(border.g), 0L, 255L));
                pixels[i + 2] = static_cast<unsigned char>(std::clamp(std::lround(border.b), 0L, 255L));
                pixels[i + 3] = 255;
            }
        }
    }

    bool trimConnectedBackground(std::vector<unsigned char>& pixels, int& width, int& height, double expectedAspect)
    {
        if (pixels.empty() || width < 80 || height < 80) return false;
        const RGB background = estimateCornerBackground(pixels, width, height);
        const double tolerance = 58.0;

        std::vector<unsigned char> bg(static_cast<std::size_t>(width) * height, 0);
        std::vector<int> queue;
        auto push = [&](int x, int y)
        {
            if (x < 0 || y < 0 || x >= width || y >= height) return;
            const int p = y * width + x;
            if (bg[static_cast<std::size_t>(p)]) return;
            if (colorDistance(pixelRGB(pixels, width, x, y), background) > tolerance) return;
            bg[static_cast<std::size_t>(p)] = 1; queue.push_back(p);
        };
        for (int x=0;x<width;++x){push(x,0);push(x,height-1);}
        for (int y=0;y<height;++y){push(0,y);push(width-1,y);}
        for (std::size_t q=0;q<queue.size();++q)
        {
            int p=queue[q], x=p%width, y=p/width;
            push(x-1,y);push(x+1,y);push(x,y-1);push(x,y+1);
        }

        int l=width, t=height, r=-1, b=-1;
        for (int y=0;y<height;++y) for (int x=0;x<width;++x)
        {
            if (bg[static_cast<std::size_t>(y)*width+x]) continue;
            l=std::min(l,x); r=std::max(r,x); t=std::min(t,y); b=std::max(b,y);
        }
        if (r<=l || b<=t) return false;
        const int pad=std::max(1,(int)std::lround(std::min(width,height)*0.003));
        l=std::max(0,l-pad); t=std::max(0,t-pad); r=std::min(width-1,r+pad); b=std::min(height-1,b+pad);
        const int cw=r-l+1, ch=b-t+1;
        if ((double)cw*ch < (double)width*height*0.35) return false;
        if (l > width*0.20 || width-1-r > width*0.20 || t > height*0.20 || height-1-b > height*0.20) return false;
        const double aspect=(double)cw/std::max(1,ch);
        if (std::abs(aspect-expectedAspect)/expectedAspect > 0.22) return false;
        if (cw==width && ch==height) return false;

        // Uniformly resample the trimmed foreground back to the existing
        // canonical dimensions. This matches Desktop's final fill-to-canvas step.
        ImageView src{pixels.data(),width,height,width*4};
        std::vector<unsigned char> out(static_cast<std::size_t>(width)*height*4U);
        for(int y=0;y<height;++y) for(int x=0;x<width;++x)
        {
            const double sx=l + (cw-1)*(double)x/std::max(1,width-1);
            const double sy=t + (ch-1)*(double)y/std::max(1,height-1);
            const auto c=src.rgba(sx,sy);
            std::size_t i=(static_cast<std::size_t>(y)*width+x)*4U;
            for(int k=0;k<4;++k) out[i+k]=(unsigned char)std::clamp(std::lround(c[k]),0L,255L);
        }
        pixels.swap(out);
        return true;
    }

    class CardNormalizer
    {
    public:
        CardNormalizer(const ImageView& image, double expectedAspect, double searchFraction)
            : image_(image), expectedAspect_(expectedAspect), searchFraction_(searchFraction)
        {
        }

        bool normalize(const Quad& roughQuad, Quad& refinedQuad, double& confidence,
                       std::vector<unsigned char>& output, int& outputWidth, int& outputHeight) const
        {
            const double roughWidth = 0.5 * (distance(roughQuad.topLeft, roughQuad.topRight)
                                           + distance(roughQuad.bottomLeft, roughQuad.bottomRight));
            const double roughHeight = 0.5 * (distance(roughQuad.topLeft, roughQuad.bottomLeft)
                                            + distance(roughQuad.topRight, roughQuad.bottomRight));
            if (roughWidth < 40.0 || roughHeight < 40.0)
                return false;

            const double searchRadius = std::clamp(
                std::min(roughWidth, roughHeight) * searchFraction_,
                5.0,
                160.0
            );

            // The platform-supplied quad is already a valid crop hypothesis
            // (on iOS: Vision document geometry validated against OCR content).
            // Native edge fitting is therefore an OPTIONAL refinement. A weak fit
            // must never turn a good crop into "no crop".
            refinedQuad = roughQuad;
            double edgeConfidence = 0.0;
            bool refinementAccepted = false;

            const Point cardCenter = (roughQuad.topLeft + roughQuad.topRight + roughQuad.bottomRight + roughQuad.bottomLeft) * 0.25;
            const EdgeRefiner refiner(image_);
            const EdgeFit top = refiner.refine(roughQuad.topLeft, roughQuad.topRight, cardCenter, searchRadius);
            const EdgeFit right = refiner.refine(roughQuad.topRight, roughQuad.bottomRight, cardCenter, searchRadius);
            const EdgeFit bottom = refiner.refine(roughQuad.bottomLeft, roughQuad.bottomRight, cardCenter, searchRadius);
            const EdgeFit left = refiner.refine(roughQuad.topLeft, roughQuad.bottomLeft, cardCenter, searchRadius);

            Quad candidate{};
            if (intersect(top.line, left.line, candidate.topLeft)
                && intersect(top.line, right.line, candidate.topRight)
                && intersect(bottom.line, right.line, candidate.bottomRight)
                && intersect(bottom.line, left.line, candidate.bottomLeft))
            {
                const double maximumCornerShift = std::clamp(
                    std::min(roughWidth, roughHeight) * 0.028,
                    6.0,
                    48.0
                );
                candidate.topLeft = limitDisplacement(roughQuad.topLeft, candidate.topLeft, maximumCornerShift);
                candidate.topRight = limitDisplacement(roughQuad.topRight, candidate.topRight, maximumCornerShift);
                candidate.bottomRight = limitDisplacement(roughQuad.bottomRight, candidate.bottomRight, maximumCornerShift);
                candidate.bottomLeft = limitDisplacement(roughQuad.bottomLeft, candidate.bottomLeft, maximumCornerShift);

                const double roughArea = polygonArea(roughQuad);
                const double candidateArea = polygonArea(candidate);
                constexpr double maximumEdgeAngleChangeRadians =
                    3.5 * 3.14159265358979323846 / 180.0;

                edgeConfidence = 0.25 * (
                    top.confidence + right.confidence + bottom.confidence + left.confidence
                );

                refinementAccepted =
                    insideReasonableImageBounds(candidate, image_.width, image_.height)
                    && isConvexOrderedQuad(candidate)
                    && roughArea > 1.0
                    && candidateArea >= roughArea * 0.86
                    && candidateArea <= roughArea * 1.16
                    && maximumEdgeAngleChange(roughQuad, candidate) <= maximumEdgeAngleChangeRadians
                    && edgeConfidence >= 0.24;

                if (refinementAccepted)
                    refinedQuad = candidate;
            }

            const double width = 0.5 * (distance(refinedQuad.topLeft, refinedQuad.topRight)
                                      + distance(refinedQuad.bottomLeft, refinedQuad.bottomRight));
            const double height = 0.5 * (distance(refinedQuad.topLeft, refinedQuad.bottomLeft)
                                       + distance(refinedQuad.topRight, refinedQuad.bottomRight));

            const double apparentAspect = width / std::max(height, 1.0);
            const double aspectRatio =
                std::min(apparentAspect, expectedAspect_) /
                std::max(apparentAspect, expectedAspect_);
            const double aspectConfidence = std::clamp(aspectRatio, 0.0, 1.0);

            // Report lower confidence when the rough prior is used unchanged,
            // but still produce the deterministic crop.
            confidence = refinementAccepted
                ? (0.82 * edgeConfidence + 0.18 * aspectConfidence)
                : (0.52 * aspectConfidence);

            // Preserve source detail without inventing a giant upsample. The larger
            // of the two independently inferred portrait heights determines output size.
            const double heightFromVerticalEdges = height;
            const double heightFromHorizontalEdges = width / expectedAspect_;
            outputHeight = std::max(64, static_cast<int>(std::round(std::max(heightFromVerticalEdges, heightFromHorizontalEdges))));
            outputHeight = std::min(outputHeight, std::max(image_.width, image_.height));
            outputWidth = std::max(46, static_cast<int>(std::round(static_cast<double>(outputHeight) * expectedAspect_)));

            Homography homography;
            if (!homography.buildDestinationToSource(refinedQuad, outputWidth, outputHeight))
                return false;

            output.resize(static_cast<std::size_t>(outputWidth) * static_cast<std::size_t>(outputHeight) * 4U);
            for (int y = 0; y < outputHeight; ++y)
            {
                unsigned char* row = output.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(outputWidth) * 4U;
                for (int x = 0; x < outputWidth; ++x)
                {
                    const Point source = homography.map(static_cast<double>(x), static_cast<double>(y));
                    const auto rgba = image_.rgba(source.x, source.y);
                    for (int channel = 0; channel < 4; ++channel)
                    {
                        row[x * 4 + channel] = static_cast<unsigned char>(
                            std::clamp(std::lround(rgba[static_cast<std::size_t>(channel)]), 0L, 255L)
                        );
                    }
                }
            }
            return true;
        }

    private:
        const ImageView& image_;
        double expectedAspect_;
        double searchFraction_;
    };

    bool roughQuadFromTextObservations(
        const MCTextObservation* observations, int count,
        int width, int height, Quad& outQuad)
    {
        if (!observations || count <= 0 || width < 2 || height < 2)
            return false;

        double minX = 1.0, minY = 1.0, maxX = 0.0, maxY = 0.0;
        int accepted = 0;
        for (int i = 0; i < count; ++i)
        {
            const MCTextObservation& o = observations[i];
            if (o.confidence < 0.10f) continue;
            const double l = std::clamp((double)o.left, 0.0, 1.0);
            const double t = std::clamp((double)o.top, 0.0, 1.0);
            const double r = std::clamp((double)o.right, 0.0, 1.0);
            const double b = std::clamp((double)o.bottom, 0.0, 1.0);
            if (r <= l || b <= t) continue;
            minX = std::min(minX, l); minY = std::min(minY, t);
            maxX = std::max(maxX, r); maxY = std::max(maxY, b);
            ++accepted;
        }
        if (accepted < 2 || maxX-minX < 0.05 || maxY-minY < 0.05)
            return false;

        const double cw = maxX-minX, ch = maxY-minY;
        const double px = std::clamp(cw*0.16, 0.025, 0.12);
        const double py = std::clamp(ch*0.12, 0.025, 0.12);
        minX=std::clamp(minX-px,0.0,1.0); maxX=std::clamp(maxX+px,0.0,1.0);
        minY=std::clamp(minY-py,0.0,1.0); maxY=std::clamp(maxY+py,0.0,1.0);

        const double x0=minX*(width-1), x1=maxX*(width-1);
        const double y0=minY*(height-1), y1=maxY*(height-1);
        outQuad={{x0,y0},{x1,y0},{x1,y1},{x0,y1}};
        return true;
    }

    Quad normalizedQuadToPixels(const float* values, int width, int height)
    {
        auto point = [&](int index) -> Point
        {
            return {
                std::clamp(static_cast<double>(values[index]), 0.0, 1.0) * static_cast<double>(width - 1),
                std::clamp(static_cast<double>(values[index + 1]), 0.0, 1.0) * static_cast<double>(height - 1)
            };
        };
        return {point(0), point(2), point(4), point(6)};
    }

    void pixelQuadToNormalized(const Quad& quad, int width, int height, float* values)
    {
        const std::array<Point, 4> points{quad.topLeft, quad.topRight, quad.bottomRight, quad.bottomLeft};
        for (std::size_t index = 0; index < points.size(); ++index)
        {
            values[index * 2] = static_cast<float>(std::clamp(points[index].x / static_cast<double>(width - 1), 0.0, 1.0));
            values[index * 2 + 1] = static_cast<float>(std::clamp(points[index].y / static_cast<double>(height - 1), 0.0, 1.0));
        }
    }
}


    struct TextBaselineHint
    {
        double left=0, top=0, right=0, bottom=0, confidence=0;
        Point baselineLeft{}, baselineRight{};
        bool hasBaseline=false;
    };

    bool invertBilinearQuadPoint(const Quad& q, const Point& p, double& u, double& v)
    {
        // Newton solve for p = bilinear(q,u,v). This maps source OCR geometry
        // through the exact same quad model used by the native perspective warp.
        u=0.5; v=0.5;
        for(int iter=0; iter<12; ++iter)
        {
            const Point a{
                q.topLeft.x + (q.topRight.x-q.topLeft.x)*u,
                q.topLeft.y + (q.topRight.y-q.topLeft.y)*u
            };
            const Point b{
                q.bottomLeft.x + (q.bottomRight.x-q.bottomLeft.x)*u,
                q.bottomLeft.y + (q.bottomRight.y-q.bottomLeft.y)*u
            };
            const Point f{
                a.x + (b.x-a.x)*v - p.x,
                a.y + (b.y-a.y)*v - p.y
            };
            if(std::abs(f.x)+std::abs(f.y)<1e-5) break;
            const Point du{
                (q.topRight.x-q.topLeft.x)*(1-v)+(q.bottomRight.x-q.bottomLeft.x)*v,
                (q.topRight.y-q.topLeft.y)*(1-v)+(q.bottomRight.y-q.bottomLeft.y)*v
            };
            const Point dv{b.x-a.x,b.y-a.y};
            const double det=du.x*dv.y-du.y*dv.x;
            if(std::abs(det)<1e-8) return false;
            const double stepU=( f.x*dv.y-f.y*dv.x)/det;
            const double stepV=(-f.x*du.y+f.y*du.x)/det;
            u-=stepU; v-=stepV;
        }
        return std::isfinite(u)&&std::isfinite(v)&&u>-0.25&&u<1.25&&v>-0.25&&v<1.25;
    }

    double normalizeResidualDegrees(double a)
    {
        while(a<=-90.0) a+=180.0;
        while(a>90.0) a-=180.0;
        if(a>45.0) a-=90.0;
        if(a<-45.0) a+=90.0;
        return a;
    }

    bool estimateProjectedOCRResidual(const std::vector<TextBaselineHint>& hints,
                                      const Quad& refined, int outW, int outH,
                                      double& degrees)
    {
        struct Candidate { double angle=0, weight=0, confidence=0, span=0; };
        std::vector<Candidate> c;
        for(const auto& h:hints)
        {
            if(!h.hasBaseline) continue;
            double u1=0,v1=0,u2=0,v2=0;
            if(!invertBilinearQuadPoint(refined,h.baselineLeft,u1,v1) ||
               !invertBilinearQuadPoint(refined,h.baselineRight,u2,v2)) continue;
            const double x1=u1*(outW-1), y1=v1*(outH-1);
            const double x2=u2*(outW-1), y2=v2*(outH-1);
            const double dx=x2-x1, dy=y2-y1;
            const double span=std::hypot(dx,dy);
            if(span<outW*0.08) continue;
            const double a=normalizeResidualDegrees(std::atan2(dy,dx)*180.0/M_PI);
            if(std::abs(a)>5.0) continue;
            c.push_back({a,std::max(1.0,span)*std::max(0.10,h.confidence),h.confidence,span});
        }
        if(c.empty()) return false;
        // Match Desktop policy: prefer the five strongest/confident text rows.
        std::sort(c.begin(),c.end(),[](const Candidate&a,const Candidate&b){
            if(a.confidence!=b.confidence) return a.confidence>b.confidence;
            return a.span>b.span;
        });
        if(c.size()>5) c.resize(5);
        double sw=0,sa=0;
        for(const auto& x:c){sw+=x.weight;sa+=x.angle*x.weight;}
        if(sw<=0) return false;
        degrees=sa/sw;
        double spread=0;
        for(const auto& x:c) spread+=std::abs(x.angle-degrees)*x.weight;
        spread/=sw;
        if(std::abs(degrees)<0.10 || std::abs(degrees)>5.0 || (c.size()>1&&spread>3.25)) return false;
        return true;
    }

    double horizontalCoherenceScore(const std::vector<unsigned char>& px,int w,int h,double degrees)
    {
        if(w<80||h<80) return 0;
        const double rad=degrees*M_PI/180.0, slope=std::tan(rad);
        const int margin=std::max(8,std::min(w,h)/18);
        double score=0; int count=0;
        // Sample horizontal intensity-gradient tracks. This is the native
        // equivalent of Desktop's bounded interior-line fallback.
        for(int y=margin+2;y<h-margin-2;y+=std::max(2,h/180))
        {
            double row=0; int n=0;
            for(int x=margin+2;x<w-margin-2;x+=std::max(2,w/220))
            {
                const double yy=y+slope*(x-w*0.5);
                const int yi=(int)std::lround(yy);
                if(yi<2||yi>=h-2) continue;
                auto lum=[&](int xx,int yy2){
                    const std::size_t i=(static_cast<std::size_t>(yy2)*w+xx)*4U;
                    return 0.299*px[i]+0.587*px[i+1]+0.114*px[i+2];
                };
                row+=std::abs(lum(x,yi+1)-lum(x,yi-1)); n++;
            }
            if(n){score+=row/n;count++;}
        }
        return count?score/count:0;
    }

    bool estimateImageResidual(const std::vector<unsigned char>& px,int w,int h,double& degrees)
    {
        double bestA=0,best=-1,zero=horizontalCoherenceScore(px,w,h,0);
        for(double a=-4.0;a<=4.0001;a+=0.25)
        {
            if(std::abs(a)<0.01) continue;
            const double s=horizontalCoherenceScore(px,w,h,a);
            if(s>best){best=s;bestA=a;}
        }
        if(best<=0 || best<zero*1.012 || std::abs(bestA)<0.25) return false;
        degrees=bestA;
        return true;
    }

    void rotateRGBAInPlace(std::vector<unsigned char>& px,int w,int h,double degrees)
    {
        if(px.empty()||std::abs(degrees)<0.01) return;
        const std::vector<unsigned char> src=px;
        ImageView view{src.data(),w,h,w*4};
        const double rad=degrees*M_PI/180.0, cs=std::cos(rad), sn=std::sin(rad);
        const double cx=(w-1)*0.5, cy=(h-1)*0.5;
        for(int y=0;y<h;++y) for(int x=0;x<w;++x)
        {
            // Positive degrees correct visually-clockwise content, matching
            // Desktop/OpenCV behavior in image coordinates (Y down).
            const double dx=x-cx,dy=y-cy;
            const double sx=cx+cs*dx-sn*dy;
            const double sy=cy+sn*dx+cs*dy;
            const auto c=view.rgba(std::clamp(sx,0.0,(double)w-1),
                                   std::clamp(sy,0.0,(double)h-1));
            const std::size_t i=(static_cast<std::size_t>(y)*w+x)*4U;
            for(int k=0;k<4;++k) px[i+k]=(unsigned char)std::clamp(std::lround(c[k]),0L,255L);
        }
    }

int MCNormalizeCardWithHintsRGBA8(
    const unsigned char* sourcePixels, int sourceWidth, int sourceHeight,
    int sourceRowBytes, const MCCardNormalizeHints* hints,
    const MCCardNormalizeOptions* options, unsigned char** outPixels,
    int* outWidth, int* outHeight, int* outRowBytes,
    MCCardNormalizeDiagnostics* outDiagnostics)
{
    if (outPixels) *outPixels=nullptr;
    if (outWidth) *outWidth=0; if (outHeight) *outHeight=0;
    if (outRowBytes) *outRowBytes=0;
    if (outDiagnostics) std::memset(outDiagnostics,0,sizeof(*outDiagnostics));
    if (!sourcePixels || !hints || !outPixels || !outWidth || !outHeight || !outRowBytes
        || sourceWidth<64 || sourceHeight<64 || sourceRowBytes<sourceWidth*4
        || hints->expectedWidthToHeight<=0.1f || hints->expectedWidthToHeight>=1.5f) return 1;
    if (options && options->perspectiveCorrect==0) return 4;

    const ImageView image{sourcePixels,sourceWidth,sourceHeight,sourceRowBytes};
    if (!image.valid()) return 1;
    Quad rough{};
    if (hints->hasRoughQuad) rough=normalizedQuadToPixels(hints->roughQuadXY,sourceWidth,sourceHeight);
    else if (!roughQuadFromTextObservations(hints->textObservations,hints->textObservationCount,
             sourceWidth,sourceHeight,rough)) return 5;

    const double search=std::clamp((double)(options?options->edgeSearchFraction:0.04f),0.005,0.12);
    const CardNormalizer normalizer(image,hints->expectedWidthToHeight,
        (options && options->refineEdges==0)?0.005:search);
    Quad refined{}; double confidence=0.0; std::vector<unsigned char> pixels; int w=0,h=0;
    if (!normalizer.normalize(rough,refined,confidence,pixels,w,h)) return 2;

    if (options && options->trim) trimConnectedBackground(pixels,w,h,hints->expectedWidthToHeight);
    if (options && options->residualDeskew)
    {
        double residual=0;
        if (estimateImageResidual(pixels,w,h,residual))
        {
            rotateRGBAInPlace(pixels,w,h,residual);
            if(outDiagnostics) outDiagnostics->residualRotationDegrees=(float)residual;
            // Rotation can expose tiny replicated corners; re-run final foreground fill.
            if(options->trim) trimConnectedBackground(pixels,w,h,hints->expectedWidthToHeight);
        }
    }
    if (options && options->cleanEdges)
    {
        const int edgeBand=std::max(2,(int)std::lround(std::min(w,h)*(20.0/1171.0)));
        fillOuterEdgeBand(pixels,w,h,edgeBand);
    }

    unsigned char* allocated=(unsigned char*)std::malloc(pixels.size());
    if(!allocated) return 3;
    std::memcpy(allocated,pixels.data(),pixels.size());
    *outPixels=allocated;*outWidth=w;*outHeight=h;*outRowBytes=w*4;
    if(outDiagnostics)
    {
        pixelQuadToNormalized(rough,sourceWidth,sourceHeight,outDiagnostics->roughQuadXY);
        pixelQuadToNormalized(refined,sourceWidth,sourceHeight,outDiagnostics->refinedQuadXY);
        outDiagnostics->confidence=(float)confidence;
        const double ra=polygonArea(rough),fa=polygonArea(refined);
        outDiagnostics->geometryScore=ra>1?(float)std::clamp(fa/ra,0.0,2.0):0;
        outDiagnostics->edgeScore=(float)confidence;
    }
    return 0;
}

int MCNormalizeCardWithTextHintsRGBA8(
    const unsigned char* sourcePixels,int sourceWidth,int sourceHeight,int sourceRowBytes,
    const float* roughQuadXY,int hasRoughQuad,const float* textObservationData,int textObservationCount,
    float expectedWidthToHeight,float edgeSearchFraction,int residualDeskew,int cleanEdges,int trim,
    unsigned char** outPixels,int* outWidth,int* outHeight,int* outRowBytes,float* outRefinedQuadXY,
    float* outConfidence,float* outResidualRotationDegrees)
{
    if(outPixels)*outPixels=nullptr;if(outWidth)*outWidth=0;if(outHeight)*outHeight=0;
    if(outRowBytes)*outRowBytes=0;if(outConfidence)*outConfidence=0;
    if(outResidualRotationDegrees)*outResidualRotationDegrees=0;
    if(!sourcePixels||!roughQuadXY||!outPixels||!outWidth||!outHeight||!outRowBytes) return 1;

    const ImageView image{sourcePixels,sourceWidth,sourceHeight,sourceRowBytes};
    if(!image.valid()) return 1;
    Quad rough=normalizedQuadToPixels(roughQuadXY,sourceWidth,sourceHeight);
    const CardNormalizer normalizer(image,expectedWidthToHeight,
        std::clamp((double)edgeSearchFraction,0.005,0.12));
    Quad refined{};double confidence=0;std::vector<unsigned char> pixels;int w=0,h=0;
    if(!normalizer.normalize(rough,refined,confidence,pixels,w,h)) return 2;

    std::vector<TextBaselineHint> baselines;
    if(textObservationData&&textObservationCount>0)
    {
        baselines.reserve(textObservationCount);
        for(int i=0;i<textObservationCount;++i)
        {
            const float* p=textObservationData+i*9;
            TextBaselineHint t;
            t.left=p[0];t.top=p[1];t.right=p[2];t.bottom=p[3];t.confidence=std::clamp((double)p[4],0.0,1.0);
            if(std::isfinite(p[5])&&std::isfinite(p[6])&&std::isfinite(p[7])&&std::isfinite(p[8]))
            {
                t.baselineLeft={p[5]*(sourceWidth-1),p[6]*(sourceHeight-1)};
                t.baselineRight={p[7]*(sourceWidth-1),p[8]*(sourceHeight-1)};
                t.hasBaseline=true;
            }
            baselines.push_back(t);
        }
    }

    double residual=0; bool residualApplied=false;
    if(residualDeskew)
    {
        // Desktop ordering: estimate OCR slope only AFTER projecting OCR geometry
        // through the selected physical-card quad.
        if(estimateProjectedOCRResidual(baselines,refined,w,h,residual))
        {
            rotateRGBAInPlace(pixels,w,h,residual); residualApplied=true;
        }
    }
    if(trim) trimConnectedBackground(pixels,w,h,expectedWidthToHeight);
    if(residualDeskew && !residualApplied)
    {
        // Desktop fallback when OCR baselines cannot establish consensus.
        if(estimateImageResidual(pixels,w,h,residual))
        {
            rotateRGBAInPlace(pixels,w,h,residual); residualApplied=true;
            if(trim) trimConnectedBackground(pixels,w,h,expectedWidthToHeight);
        }
    }
    if(cleanEdges)
    {
        const int edgeBand=std::max(2,(int)std::lround(std::min(w,h)*(20.0/1171.0)));
        fillOuterEdgeBand(pixels,w,h,edgeBand);
    }

    unsigned char* allocated=(unsigned char*)std::malloc(pixels.size());
    if(!allocated)return 3;
    std::memcpy(allocated,pixels.data(),pixels.size());
    *outPixels=allocated;*outWidth=w;*outHeight=h;*outRowBytes=w*4;
    if(outRefinedQuadXY) pixelQuadToNormalized(refined,sourceWidth,sourceHeight,outRefinedQuadXY);
    if(outConfidence)*outConfidence=(float)confidence;
    if(outResidualRotationDegrees)*outResidualRotationDegrees=residualApplied?(float)residual:0.0f;
    return 0;
}

int MCNormalizeCardRGBA8(
    const unsigned char* sourcePixels,
    int sourceWidth,
    int sourceHeight,
    int sourceRowBytes,
    const float* roughQuadXY,
    float expectedWidthToHeight,
    float edgeSearchFraction,
    unsigned char** outPixels,
    int* outWidth,
    int* outHeight,
    int* outRowBytes,
    float* outRefinedQuadXY,
    float* outConfidence)
{
    if (outPixels) *outPixels = nullptr;
    if (outWidth) *outWidth = 0;
    if (outHeight) *outHeight = 0;
    if (outRowBytes) *outRowBytes = 0;
    if (outConfidence) *outConfidence = 0.0f;

    if (!sourcePixels || !roughQuadXY || !outPixels || !outWidth || !outHeight || !outRowBytes
        || sourceWidth < 64 || sourceHeight < 64 || sourceRowBytes < sourceWidth * 4
        || expectedWidthToHeight <= 0.1f || expectedWidthToHeight >= 1.5f)
    {
        return 1;
    }

    const ImageView image{sourcePixels, sourceWidth, sourceHeight, sourceRowBytes};
    if (!image.valid())
        return 1;

    const Quad roughQuad = normalizedQuadToPixels(roughQuadXY, sourceWidth, sourceHeight);
    const CardNormalizer normalizer(image, expectedWidthToHeight, std::clamp(static_cast<double>(edgeSearchFraction), 0.005, 0.12));

    Quad refinedQuad{};
    double confidence = 0.0;
    std::vector<unsigned char> normalizedPixels;
    int normalizedWidth = 0;
    int normalizedHeight = 0;

    if (!normalizer.normalize(roughQuad, refinedQuad, confidence, normalizedPixels, normalizedWidth, normalizedHeight))
        return 2;

    const std::size_t byteCount = normalizedPixels.size();
    unsigned char* allocated = static_cast<unsigned char*>(std::malloc(byteCount));
    if (!allocated)
        return 3;

    std::memcpy(allocated, normalizedPixels.data(), byteCount);
    *outPixels = allocated;
    *outWidth = normalizedWidth;
    *outHeight = normalizedHeight;
    *outRowBytes = normalizedWidth * 4;
    if (outRefinedQuadXY)
        pixelQuadToNormalized(refinedQuad, sourceWidth, sourceHeight, outRefinedQuadXY);
    if (outConfidence)
        *outConfidence = static_cast<float>(confidence);
    return 0;
}

void MCFreeImagePixels(unsigned char* pixels)
{
    std::free(pixels);
}
