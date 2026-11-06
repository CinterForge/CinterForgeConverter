//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//

#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/Assets/CraftMasterImageLoader.h"
#include "CraftMaster/FormatSupport/minecraft/MCWorld.h"
#include "CraftMaster/FormatSupport/minecraft/MCChunk.h"
#include "CraftMaster/FormatSupport/minecraft/MCBedrockWorld.h"
#include "CraftMaster/FormatSupport/minecraft/MCMapRenderJob.h"

#include <chrono>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdint.h>
#include <map>
#include <set>
#include <new>
#include <sys/stat.h>

namespace
{
const int kMCZoomifyTileSize = 512;
const uint32_t kMCZoomifyPFFVersion = 106;
const uint32_t kMCZoomifyPFFHeaderPayloadSize = 4;
const size_t kMCZoomifyPFFHeaderSize = 1064;

struct MCZoomifyLevelInfo
{
    int width;
    int height;
    int tilesWide;
    int tilesHigh;
    int firstGlobalTile;
};

static std::string MCPathJoinLocal(const std::string& left, const std::string& right)
{
#ifdef WIN32
    const char separator = '\\';
#else
    const char separator = '/';
#endif
    if (left.empty())
        return right;
    if (left[left.size() - 1] == '/' || left[left.size() - 1] == '\\')
        return left + right;
    return left + separator + right;
}

struct MCRegionSourceStateLocal
{
    int x;
    int z;
    uint64_t size;
    int64_t modified;
    std::string path;
};

static std::string MCRegionKeyLocal(int x, int z)
{
    return std::to_string(x) + "," + std::to_string(z);
}

static bool MCCollectRegionSourceStatesLocal(const std::string& worldName,
                                             MCDimension dimension,
                                             std::vector<MCRegionSourceStateLocal>& states)
{
    states.clear();
    std::string regionFolder;
    GetJavaMapRegionPath(worldName, dimension, regionFolder);
    std::vector<std::string> names;
    GetDirectoryListing(regionFolder, names);
    for (size_t i = 0; i < names.size(); ++i)
    {
        const std::string path = MCPathJoinLocal(regionFolder, names[i]);
        int x = 0;
        int z = 0;
        if (!ScanPathForRegionXZ(path, x, z))
            continue;
        struct stat info;
        if (stat(path.c_str(), &info) != 0)
            continue;
        MCRegionSourceStateLocal state;
        state.x = x;
        state.z = z;
        state.size = (uint64_t)info.st_size;
        state.modified = (int64_t)info.st_mtime;
        state.path = path;
        states.push_back(state);
    }
    std::sort(states.begin(), states.end(), [](const MCRegionSourceStateLocal& a, const MCRegionSourceStateLocal& b)
    {
        return a.z == b.z ? a.x < b.x : a.z < b.z;
    });
    return !states.empty();
}

static int MCCountDirtyRegionsLocal(const std::string& mapStateJSONPath,
                                    const std::vector<MCRegionSourceStateLocal>& current)
{
    std::map<std::string, std::pair<uint64_t, int64_t> > previous;
    std::ifstream input(mapStateJSONPath.c_str(), std::ios::binary);
    if (input)
    {
        std::ostringstream buffer;
        buffer << input.rdbuf();
        rapidjson::Document document;
        document.Parse(buffer.str().c_str());
        if (!document.HasParseError() && document.IsObject() &&
            document.HasMember("regions") && document["regions"].IsArray())
        {
            const rapidjson::Value& regions = document["regions"];
            for (rapidjson::SizeType i = 0; i < regions.Size(); ++i)
            {
                const rapidjson::Value& item = regions[i];
                if (!item.IsObject() || !item.HasMember("x") || !item["x"].IsInt() ||
                    !item.HasMember("z") || !item["z"].IsInt() ||
                    !item.HasMember("size") || !item["size"].IsUint64() ||
                    !item.HasMember("modified") || !item["modified"].IsInt64())
                    continue;
                previous[MCRegionKeyLocal(item["x"].GetInt(), item["z"].GetInt())] =
                    std::make_pair(item["size"].GetUint64(), item["modified"].GetInt64());
            }
        }
    }

    int dirty = 0;
    std::set<std::string> seen;
    for (size_t i = 0; i < current.size(); ++i)
    {
        const std::string key = MCRegionKeyLocal(current[i].x, current[i].z);
        seen.insert(key);
        std::map<std::string, std::pair<uint64_t, int64_t> >::const_iterator found = previous.find(key);
        if (found == previous.end() || found->second.first != current[i].size ||
            found->second.second != current[i].modified)
            ++dirty;
    }
    for (std::map<std::string, std::pair<uint64_t, int64_t> >::const_iterator it = previous.begin();
         it != previous.end(); ++it)
    {
        if (seen.find(it->first) == seen.end())
            ++dirty;
    }
    return dirty;
}

static bool MCReadFileBytesLocal(const std::string& path, std::vector<unsigned char>& bytes)
{
    bytes.clear();
    std::ifstream input(path.c_str(), std::ios::binary);
    if (!input)
        return false;
    input.seekg(0, std::ios::end);
    const std::streamoff size = input.tellg();
    input.seekg(0, std::ios::beg);
    if (size < 0)
        return false;
    bytes.resize((size_t)size);
    if (size > 0)
        input.read((char*)&bytes[0], size);
    return input.good() || input.eof();
}

static bool MCWriteBytesAtomicLocal(const std::string& path, const unsigned char* data, size_t size, bool& changed)
{
    changed = true;
    std::vector<unsigned char> oldBytes;
    if (MCReadFileBytesLocal(path, oldBytes) && oldBytes.size() == size &&
        (size == 0 || memcmp(&oldBytes[0], data, size) == 0))
    {
        changed = false;
        return true;
    }

    const std::string tempPath = path + ".tmp";
    {
        std::ofstream output(tempPath.c_str(), std::ios::binary | std::ios::trunc);
        if (!output)
            return false;
        if (size > 0)
            output.write((const char*)data, (std::streamsize)size);
        output.flush();
        if (!output.good())
        {
            output.close();
            remove(tempPath.c_str());
            return false;
        }
    }
#ifdef WIN32
    remove(path.c_str());
#endif
    if (rename(tempPath.c_str(), path.c_str()) != 0)
    {
        remove(tempPath.c_str());
        return false;
    }
    return true;
}

static bool MCWriteTextAtomicLocal(const std::string& path, const std::string& text, bool& changed)
{
    return MCWriteBytesAtomicLocal(path, (const unsigned char*)text.data(), text.size(), changed);
}

static std::vector<MCZoomifyLevelInfo> MCBuildZoomifyLevelsLocal(int width, int height)
{
    std::vector<MCZoomifyLevelInfo> reversed;
    int currentWidth = std::max(1, width);
    int currentHeight = std::max(1, height);
    for (;;)
    {
        MCZoomifyLevelInfo level;
        level.width = currentWidth;
        level.height = currentHeight;
        level.tilesWide = (currentWidth + kMCZoomifyTileSize - 1) / kMCZoomifyTileSize;
        level.tilesHigh = (currentHeight + kMCZoomifyTileSize - 1) / kMCZoomifyTileSize;
        level.firstGlobalTile = 0;
        reversed.push_back(level);
        if (currentWidth <= kMCZoomifyTileSize && currentHeight <= kMCZoomifyTileSize)
            break;
        currentWidth = std::max(1, (currentWidth + 1) / 2);
        currentHeight = std::max(1, (currentHeight + 1) / 2);
    }

    std::reverse(reversed.begin(), reversed.end());
    int firstTile = 0;
    for (size_t i = 0; i < reversed.size(); ++i)
    {
        reversed[i].firstGlobalTile = firstTile;
        firstTile += reversed[i].tilesWide * reversed[i].tilesHigh;
    }
    return reversed;
}

static std::string MCTilePathLocal(const std::string& root,
                                   const std::vector<MCZoomifyLevelInfo>& levels,
                                   int level, int x, int y)
{
    const MCZoomifyLevelInfo& info = levels[(size_t)level];
    const int globalTile = info.firstGlobalTile + y * info.tilesWide + x;
    const int tileGroup = globalTile / 256;
    std::ostringstream name;
    name << level << "-" << x << "-" << y << ".png";
    return MCPathJoinLocal(MCPathJoinLocal(root, std::string("TileGroup") + std::to_string(tileGroup)), name.str());
}

static void MCWriteBE32Local(std::ostream& output, uint32_t value)
{
    unsigned char bytes[4] = {
        (unsigned char)((value >> 24) & 0xff),
        (unsigned char)((value >> 16) & 0xff),
        (unsigned char)((value >> 8) & 0xff),
        (unsigned char)(value & 0xff)
    };
    output.write((const char*)bytes, 4);
}

static void MCWriteBE64Local(std::ostream& output, uint64_t value)
{
    unsigned char bytes[8] = {
        (unsigned char)((value >> 56) & 0xff),
        (unsigned char)((value >> 48) & 0xff),
        (unsigned char)((value >> 40) & 0xff),
        (unsigned char)((value >> 32) & 0xff),
        (unsigned char)((value >> 24) & 0xff),
        (unsigned char)((value >> 16) & 0xff),
        (unsigned char)((value >> 8) & 0xff),
        (unsigned char)(value & 0xff)
    };
    output.write((const char*)bytes, 8);
}

static uint32_t MCReadBE32Local(const unsigned char* bytes)
{
    return ((uint32_t)bytes[0] << 24) |
           ((uint32_t)bytes[1] << 16) |
           ((uint32_t)bytes[2] << 8) |
           (uint32_t)bytes[3];
}

static uint64_t MCReadBE64Local(const unsigned char* bytes)
{
    uint64_t value = 0;
    for (int i = 0; i < 8; ++i)
        value = (value << 8) | (uint64_t)bytes[i];
    return value;
}

static bool MCValidatePFFLocal(const std::string& pffPath,
                               int width,
                               int height,
                               int totalTiles)
{
    std::ifstream input(pffPath.c_str(), std::ios::binary);
    if (!input)
        return false;
    input.seekg(0, std::ios::end);
    const std::streamoff fileSize = input.tellg();
    if (fileSize < (std::streamoff)(kMCZoomifyPFFHeaderSize + (size_t)totalTiles * 8))
        return false;
    input.seekg(0, std::ios::beg);
    std::vector<unsigned char> header(kMCZoomifyPFFHeaderSize);
    input.read((char*)&header[0], (std::streamsize)header.size());
    if (input.gcount() != (std::streamsize)header.size())
        return false;
    if (MCReadBE32Local(&header[4]) != kMCZoomifyPFFVersion ||
        MCReadBE32Local(&header[108]) != (uint32_t)kMCZoomifyTileSize ||
        MCReadBE32Local(&header[124]) != (uint32_t)totalTiles ||
        MCReadBE32Local(&header[1052]) != (uint32_t)width ||
        MCReadBE32Local(&header[1056]) != (uint32_t)height)
        return false;

    input.seekg((std::streamoff)kMCZoomifyPFFHeaderSize + (std::streamoff)(totalTiles - 1) * 8,
                std::ios::beg);
    unsigned char finalOffsetBytes[8];
    input.read((char*)finalOffsetBytes, 8);
    if (input.gcount() != 8)
        return false;
    return MCReadBE64Local(finalOffsetBytes) == (uint64_t)fileSize;
}

static bool MCBuildZoomifyAndPFFLocal(const MCImageBuffer& worldImage,
                                      const std::string& zoomifyRoot,
                                      const std::string& pffPath,
                                      const std::string& mapStateJSONPath,
                                      const std::vector<MCRegionSourceStateLocal>& regionStates,
                                      int dirtyRegionCount,
                                      const std::string& statePath)
{
    if (!worldImage.pixels || worldImage.imageSize.h <= 0 || worldImage.imageSize.v <= 0 ||
        worldImage.channels < 3)
        return false;

    const int width = (int)worldImage.imageSize.h;
    const int height = (int)worldImage.imageSize.v;
    const std::vector<MCZoomifyLevelInfo> levels = MCBuildZoomifyLevelsLocal(width, height);
    if (levels.empty())
        return false;

    MCCreateDirectory(zoomifyRoot);
    const int totalTiles = levels.back().firstGlobalTile +
                           levels.back().tilesWide * levels.back().tilesHigh;
    for (int tileGroup = 0; tileGroup <= (totalTiles - 1) / 256; ++tileGroup)
        MCCreateDirectory(MCPathJoinLocal(zoomifyRoot, std::string("TileGroup") + std::to_string(tileGroup)));

    int changedTiles = 0;
    for (size_t levelIndex = 0; levelIndex < levels.size(); ++levelIndex)
    {
        const MCZoomifyLevelInfo& level = levels[levelIndex];
        for (int y = 0; y < level.tilesHigh; ++y)
        {
            for (int x = 0; x < level.tilesWide; ++x)
            {
                const int left = x * kMCZoomifyTileSize;
                const int top = y * kMCZoomifyTileSize;
                const int tileWidth = std::min(kMCZoomifyTileSize, level.width - left);
                const int tileHeight = std::min(kMCZoomifyTileSize, level.height - top);

                // The existing scale routines already crop through sourceRect.
                // Map this Zoomify tile directly back to the full-resolution image.
                const long sourceLeft = (long)(((int64_t)left * width) / level.width);
                const long sourceTop = (long)(((int64_t)top * height) / level.height);
                const long sourceRight = std::min((long)width,
                    (long)((((int64_t)(left + tileWidth) * width) + level.width - 1) / level.width));
                const long sourceBottom = std::min((long)height,
                    (long)((((int64_t)(top + tileHeight) * height) + level.height - 1) / level.height));

                MCImageBuffer tile;
                memset(&tile, 0, sizeof(tile));
                tile.imageSize.h = tileWidth;
                tile.imageSize.v = tileHeight;
                tile.channels = worldImage.channels;
                tile.bitsPerPixel = worldImage.bitsPerPixel;
                tile.rowBytes = tileWidth * tile.channels;
                const size_t tileByteCount = (size_t)tile.rowBytes * (size_t)tileHeight;
                tile.pixels = new (std::nothrow) unsigned char[tileByteCount];
                if (!tile.pixels)
                {
                    MCLog("Zoomify tile allocation failed.", statePath);
                    return false;
                }
                memset(tile.pixels, 0, tileByteCount);

                MCImageBuffer mutableWorldImage = worldImage;
                MCRect sourceRect;
                sourceRect.left = sourceLeft;
                sourceRect.top = sourceTop;
                sourceRect.right = sourceRight;
                sourceRect.bottom = sourceBottom;

                MCRect destinationRect;
                destinationRect.left = 0;
                destinationRect.top = 0;
                destinationRect.right = tileWidth;
                destinationRect.bottom = tileHeight;
                const long scaleResult = worldImage.channels == 2
                    ? MCScaleImageBilinear16(&mutableWorldImage, &sourceRect, &tile, &destinationRect, false)
                    : MCScaleImageBilinear(&mutableWorldImage, &sourceRect, &tile, &destinationRect, false);

                const std::string tilePath = MCTilePathLocal(zoomifyRoot, levels, (int)levelIndex, x, y);
                const long writeResult = scaleResult == 0
                    ? WritePNG(const_cast<char*>(tilePath.c_str()), tile)
                    : 1;
                delete [] tile.pixels;

                if (scaleResult != 0)
                {
                    MCLog("Zoomify tile crop/scale failed.", statePath);
                    return false;
                }
                if (writeResult != 0)
                {
                    MCLog(std::string("Zoomify tile write failed: ") + tilePath, statePath);
                    return false;
                }
                ++changedTiles;
            }
        }
    }

    std::ostringstream properties;
    properties << "<IMAGE_PROPERTIES WIDTH=\"" << width
               << "\" HEIGHT=\"" << height
               << "\" NUMTILES=\"" << totalTiles
               << "\" NUMIMAGES=\"1\" VERSION=\"1.8\" TILESIZE=\""
               << kMCZoomifyTileSize << "\" />";
    bool propertiesChanged = false;
    if (!MCWriteTextAtomicLocal(MCPathJoinLocal(zoomifyRoot, "ImageProperties.xml"),
                                properties.str(), propertiesChanged))
        return false;

    std::vector<std::string> pffTilePaths;
    for (int levelIndex = (int)levels.size() - 1; levelIndex >= 0; --levelIndex)
    {
        const MCZoomifyLevelInfo& level = levels[(size_t)levelIndex];
        for (int y = 0; y < level.tilesHigh; ++y)
            for (int x = 0; x < level.tilesWide; ++x)
                pffTilePaths.push_back(MCTilePathLocal(zoomifyRoot, levels, levelIndex, x, y));
    }
    if ((int)pffTilePaths.size() != totalTiles)
        return false;

    const bool existingPFFValid = MCValidatePFFLocal(pffPath, width, height, totalTiles);
    bool rebuildPFF = changedTiles > 0 || propertiesChanged || !existingPFFValid;
    if (!rebuildPFF)
    {
        MCLog("Zoomify cache unchanged; existing validated PFF retained.", statePath);
        std::ostringstream stateJSON;
        stateJSON << "{\n"
                  << "  \"format\": \"cinterforge.minecraft.map-cache\",\n"
                  << "  \"version\": 1,\n"
                  << "  \"renderer_signature\": \"craftmaster-zoomify-v1-png-512\",\n"
                  << "  \"image_width\": " << width << ",\n"
                  << "  \"image_height\": " << height << ",\n"
                  << "  \"tile_size\": " << kMCZoomifyTileSize << ",\n"
                  << "  \"level_count\": " << levels.size() << ",\n"
                  << "  \"tile_count\": " << totalTiles << ",\n"
                  << "  \"dirty_tile_count\": 0,\n"
                  << "  \"dirty_region_count\": " << dirtyRegionCount << ",\n"
                  << "  \"pff_valid\": true,\n"
                  << "  \"regions\": [\n";
        for (size_t regionIndex = 0; regionIndex < regionStates.size(); ++regionIndex)
        {
            const MCRegionSourceStateLocal& region = regionStates[regionIndex];
            stateJSON << "    {\"x\":" << region.x << ",\"z\":" << region.z
                      << ",\"size\":" << region.size << ",\"modified\":" << region.modified << "}";
            if (regionIndex + 1 < regionStates.size()) stateJSON << ",";
            stateJSON << "\n";
        }
        stateJSON << "  ]\n}\n";
        bool stateChanged = false;
        return MCWriteTextAtomicLocal(mapStateJSONPath, stateJSON.str(), stateChanged);
    }

    std::vector<uint64_t> endOffsets;
    endOffsets.reserve(pffTilePaths.size());
    uint64_t currentOffset = (uint64_t)kMCZoomifyPFFHeaderSize + (uint64_t)totalTiles * 8ULL;
    std::vector<uint64_t> tileSizes;
    tileSizes.reserve(pffTilePaths.size());
    for (size_t i = 0; i < pffTilePaths.size(); ++i)
    {
        std::ifstream tile(pffTilePaths[i].c_str(), std::ios::binary);
        if (!tile)
            return false;
        tile.seekg(0, std::ios::end);
        const std::streamoff tileSize = tile.tellg();
        if (tileSize <= 0)
            return false;
        tileSizes.push_back((uint64_t)tileSize);
        currentOffset += (uint64_t)tileSize;
        endOffsets.push_back(currentOffset);
    }

    const std::string tempPFFPath = pffPath + ".tmp";
    {
        std::ofstream output(tempPFFPath.c_str(), std::ios::binary | std::ios::trunc);
        if (!output)
            return false;
        const unsigned char zeros[1064] = {0};
        output.write((const char*)zeros, sizeof(zeros));
        output.seekp(4, std::ios::beg);
        MCWriteBE32Local(output, kMCZoomifyPFFVersion);
        output.seekp(108, std::ios::beg);
        MCWriteBE32Local(output, kMCZoomifyTileSize);
        output.seekp(116, std::ios::beg);
        MCWriteBE32Local(output, kMCZoomifyPFFHeaderPayloadSize);
        output.seekp(124, std::ios::beg);
        MCWriteBE32Local(output, (uint32_t)totalTiles);
        output.seekp(1052, std::ios::beg);
        MCWriteBE32Local(output, (uint32_t)width);
        MCWriteBE32Local(output, (uint32_t)height);
        output.seekp((std::streamoff)kMCZoomifyPFFHeaderSize, std::ios::beg);
        for (size_t i = 0; i < endOffsets.size(); ++i)
            MCWriteBE64Local(output, endOffsets[i]);

        std::vector<char> copyBuffer(1024 * 1024);
        for (size_t i = 0; i < pffTilePaths.size(); ++i)
        {
            std::ifstream tile(pffTilePaths[i].c_str(), std::ios::binary);
            if (!tile)
                return false;
            while (tile)
            {
                tile.read(&copyBuffer[0], (std::streamsize)copyBuffer.size());
                const std::streamsize count = tile.gcount();
                if (count > 0)
                    output.write(&copyBuffer[0], count);
            }
        }
        output.flush();
        if (!output.good())
        {
            output.close();
            remove(tempPFFPath.c_str());
            return false;
        }
    }

    std::ifstream validation(tempPFFPath.c_str(), std::ios::binary);
    validation.seekg(0, std::ios::end);
    const uint64_t finalSize = (uint64_t)validation.tellg();
    if (endOffsets.empty() || finalSize != endOffsets.back())
    {
        validation.close();
        remove(tempPFFPath.c_str());
        MCLog("PFF validation failed: final size does not match final tile offset.", statePath);
        return false;
    }
    validation.close();
#ifdef WIN32
    remove(pffPath.c_str());
#endif
    if (rename(tempPFFPath.c_str(), pffPath.c_str()) != 0)
    {
        remove(tempPFFPath.c_str());
        return false;
    }

    if (!MCValidatePFFLocal(pffPath, width, height, totalTiles))
    {
        MCLog("PFF validation failed after atomic publication.", statePath);
        return false;
    }

    std::ostringstream stateJSON;
    stateJSON << "{\n"
              << "  \"format\": \"cinterforge.minecraft.map-cache\",\n"
              << "  \"version\": 1,\n"
              << "  \"renderer_signature\": \"craftmaster-zoomify-v1-png-512\",\n"
              << "  \"image_width\": " << width << ",\n"
              << "  \"image_height\": " << height << ",\n"
              << "  \"tile_size\": " << kMCZoomifyTileSize << ",\n"
              << "  \"level_count\": " << levels.size() << ",\n"
              << "  \"tile_count\": " << totalTiles << ",\n"
              << "  \"dirty_tile_count\": " << changedTiles << ",\n"
              << "  \"dirty_region_count\": " << dirtyRegionCount << ",\n"
              << "  \"pff_valid\": true,\n"
              << "  \"regions\": [\n";
    for (size_t regionIndex = 0; regionIndex < regionStates.size(); ++regionIndex)
    {
        const MCRegionSourceStateLocal& region = regionStates[regionIndex];
        stateJSON << "    {\"x\":" << region.x << ",\"z\":" << region.z
                  << ",\"size\":" << region.size << ",\"modified\":" << region.modified << "}";
        if (regionIndex + 1 < regionStates.size()) stateJSON << ",";
        stateJSON << "\n";
    }
    stateJSON << "  ]\n}\n";
    bool stateChanged = false;
    if (!MCWriteTextAtomicLocal(mapStateJSONPath, stateJSON.str(), stateChanged))
        return false;

    std::ostringstream complete;
    complete << "Zoomify export complete: levels=" << levels.size()
             << " tiles=" << totalTiles
             << " changedTiles=" << changedTiles
             << " pff=" << pffPath;
    MCLog(complete.str(), statePath);
    return true;
}
}


MCMapRenderJob::MCMapRenderJob()
    : fWorld(NULL),
      fDimension(kDimensionOverworld),
      fCancelRequested(false),
      fRunning(false),
      fChunkCount(0),
      fChunksCompleted(0),
      fPhase(kRenderPhaseIdle),
      fFlushRowSpan(128)
{
    memset(&fWorldBounds, 0, sizeof(MCRect));
}

MCMapRenderJob::~MCMapRenderJob()
{
    Cancel();
    Join();
}
void MCMapRenderJob::SetFlushRowSpan(int rowSpan)
{
    if (rowSpan < 1)
        rowSpan = 1;
    fFlushRowSpan = rowSpan;
}
bool MCMapRenderJob::Start(MCWorld* world, MCDimension dim, const std::string& worldFolderName)
{
    if (!world || fRunning)
        return false;

    fWorld = world;
    fDimension = dim;
    fWorldFolderName = worldFolderName;
    fCancelRequested = false;
    fRunning = true;
    fChunkCount = 0;
    fChunksCompleted = 0;
    fPhase = kRenderPhaseIdle;

    GetMapPNGPath(fWorldFolderName, fDimension, fMapPathPartial, fMapNamePart);
    fStatePath = fMapPathPartial + " Map State.txt";

    fWorker = std::thread(&MCMapRenderJob::WorkerMain, this);
    return true;
}

void MCMapRenderJob::Cancel()
{
    fCancelRequested = true;
}

void MCMapRenderJob::Join()
{
    if (!fWorker.joinable())
        return;

    // Never try to join yourself.
    if (std::this_thread::get_id() == fWorker.get_id())
        return;

    try
    {
        fWorker.join();
    }
    catch (const std::system_error& e)
    {
        MCLog(std::string("MCMapRenderJob::Join exception: ") + e.what(), fStatePath);
    }
}

bool MCMapRenderJob::IsFinished() const
{
    const int phase = fPhase.load();
    return phase == kRenderPhaseDone ||
           phase == kRenderPhaseFailed ||
           phase == kRenderPhaseCancelled;
}

bool MCMapRenderJob::IsRunning() const
{
    return fRunning.load();
}

int MCMapRenderJob::GetChunkCount() const
{
    return fChunkCount.load();
}

int MCMapRenderJob::GetChunksCompleted() const
{
    return fChunksCompleted.load();
}

double MCMapRenderJob::GetPercentComplete() const
{
    const int total = fChunkCount.load();
    if (total <= 0)
        return 0.0;

    return (100.0 * (double)fChunksCompleted.load()) / (double)total;
}

MCMapRenderPhase MCMapRenderJob::GetPhase() const
{
    return (MCMapRenderPhase)fPhase.load();
}
bool MCMapRenderJob::FlushCurrentMapToDisk(bool finalFlush)
{
    std::lock_guard<std::mutex> lock(fImageMutex);

    MCImageBuffer* worldImage = NULL;
    MCImageBuffer* depthImage = NULL;
    MCImageBuffer* blockIDImage = NULL;
    fWorld->GetWorkingBuffers(fDimension, worldImage, depthImage, blockIDImage);

    if (!worldImage || !worldImage->pixels)
        return true;

    std::string worldMapPath = fMapPathPartial + " World Map.png";
    if (!fWorld->DumpCurrentWorldMapOnly(worldMapPath, fDimension))
    {
        MCLog("DumpCurrentWorldMapOnly failed.", fStatePath);
        return false;
    }

    if (finalFlush)
        MCLog("Final world-map flush complete.", fStatePath);

    return true;
}
bool MCMapRenderJob::FlushFinalArtifactsToDisk()
{
    std::lock_guard<std::mutex> lock(fImageMutex);

    MCLog("Generating final contour images.", fStatePath);

    if (!fWorld->GenerateContours(fDimension))
    {
        MCLog("GenerateContours failed.", fStatePath);
        return false;
    }

    if (!fWorld->GenerateColorContoursFromGrayContours(fDimension))
    {
        MCLog("GenerateColorContoursFromGrayContours failed.", fStatePath);
        return false;
    }

    MCLog("Writing final map artifacts.", fStatePath);

    if (!fWorld->DumpMaps(fMapPathPartial, fDimension))
    {
        MCLog("DumpMaps failed.", fStatePath);
        return false;
    }

    MCLog("Final map artifacts written.", fStatePath);
    return true;
}

bool MCMapRenderJob::ShouldFlushAfterChunkRect(const MCRect& chunkRect, int& lastFlushedBandBottom) const
{
    int rowSpan = fFlushRowSpan;
    if (rowSpan < 1)
        rowSpan = 1;

    const int chunkBottom = (int)chunkRect.bottom;
    const int completedBandBottom = (chunkBottom / rowSpan) * rowSpan;

    if (completedBandBottom <= lastFlushedBandBottom)
        return false;

    lastFlushedBandBottom = completedBandBottom;
    return true;
}

void MCMapRenderJob::WorkerMain()
{
    auto fail = [this](const char* msg)
    {
        MCLog(msg, fStatePath);
        fPhase = kRenderPhaseFailed;
        fRunning = false;
    };

    auto getChunkRect = [this](MCChunk* chunk) -> MCRect
    {
        MCRect r;
        r.left   = chunk->xPos * 16 - fWorldBounds.left;
        r.top    = chunk->zPos * 16 - fWorldBounds.top;
        r.right  = r.left + 16;
        r.bottom = r.top + 16;
        return r;
    };

    const std::string mapStateJSONPath = fMapPathPartial + " Map State.json";
    std::vector<MCRegionSourceStateLocal> regionStates;
    MCCollectRegionSourceStatesLocal(fWorldFolderName, fDimension, regionStates);
    const int dirtyRegionCount = MCCountDirtyRegionsLocal(mapStateJSONPath, regionStates);
    {
        std::ostringstream dirtyMessage;
        dirtyMessage << "Region source state: total=" << regionStates.size()
                     << " dirty=" << dirtyRegionCount;
        MCLog(dirtyMessage.str(), fStatePath);
    }

    MCLog("Progressive render started.", fStatePath);

    fPhase = kRenderPhaseCalculatingBounds;

    MCRect bounds(0,0,0,0);
    fWorld->GetMapBounds(bounds, fDimension, fWorldFolderName);

    if (bounds.right <= bounds.left || bounds.bottom <= bounds.top)
        fWorld->CalculateWorldBounds(bounds, fDimension, fWorldFolderName);

    fWorldBounds = bounds;

    {
        std::lock_guard<std::mutex> lock(fImageMutex);
        if (!fWorld->PrepareEmptyMapBuffers(fDimension, fWorldBounds))
        {
            fail("PrepareEmptyMapBuffers failed.");
            return;
        }
    }

    /*
        Clear the startup placeholder as soon as real rendering begins.

        Dirty/missing maps now get a visible placeholder image written by the
        backend so Forge never shows a broken/transparent map. Once the render
        worker owns the map buffers, immediately flush the empty working map to
        disk so progress views switch from placeholder -> live progressive map.
    */
    if (!FlushCurrentMapToDisk(false))
    {
        fail("Initial world-map clear flush failed.");
        return;
    }

    if (fCancelRequested)
    {
        MCLog("WorkerMain: cancelled after PrepareEmptyMapBuffers.", fStatePath);
        fPhase = kRenderPhaseCancelled;
        fRunning = false;
        return;
    }

    MCLog("WorkerMain: before initial FlushCurrentMapToDisk(false).", fStatePath);
    fPhase = kRenderPhaseWritingInitialImage;

    if (!FlushCurrentMapToDisk(false))
    {
        fail("Initial transparent map write failed.");
        return;
    }
    MCLog("WorkerMain: after initial FlushCurrentMapToDisk(false).", fStatePath);

    MCLog("WorkerMain: before CollectRenderableChunks.", fStatePath);
    std::vector<MCChunkRenderTask> tasks;
    fWorld->CollectRenderableChunks(fDimension, tasks);
    fChunkCount = (int)tasks.size();

    if (tasks.empty())
    {
        // A selected Java world reaching the worker with no tasks means the
        // world was not loaded correctly.  Do not publish a successful
        // completion state: that would release Forge to save a card containing
        // missing map artifacts.
        fail("No renderable chunks found after world load.");
        return;
    }

    MCBedrockWorld bedrockWriter;
    bool bedrockExportEnabled = false;
    std::string bedrockWorldPath;
    std::string bedrockMCWorldPath;

    {
        const std::string templatePath =
            MCJoinPath(MCGetCraftMasterAssetVersionRoot("26.1"), "MCTemplate.mcworld");

        MCLog(std::string("CraftMaster version assets: ") + MCGetCraftMasterAssetVersionRoot("26.1"), fStatePath);
        MCLog(std::string("Bedrock template path: ") + templatePath, fStatePath);

        if (!FileExists(templatePath))
        {
            fail("Bedrock export template does not exist under Builds/CraftMaster/Versions/26.1.");
            return;
        }

        std::string overworldMapPathPartial, overworldMapNamePart;
        GetMapPNGPath(fWorldFolderName, kDimensionOverworld, overworldMapPathPartial, overworldMapNamePart);
        bedrockWorldPath = MCMakeBedrockExportWorldPath(overworldMapPathPartial, fWorldFolderName, kDimensionOverworld);
        bedrockMCWorldPath = MCMakeBedrockExportMCWorldPath(bedrockWorldPath);

        const std::string exportWorldName = fWorldFolderName;
        if (fDimension == kDimensionOverworld || !FileExists(MCJoinPath(bedrockWorldPath, "level.dat")))
        {
            if (!bedrockWriter.InitFromTemplate(templatePath, bedrockWorldPath, exportWorldName, fStatePath))
            {
                fail("InitFromTemplate for Bedrock export failed.");
                return;
            }
            MCLog("Bedrock export initialized from template.", fStatePath);
        }
        else
        {
            if (!bedrockWriter.OpenExistingExportWorld(bedrockWorldPath, exportWorldName, fDimension, fStatePath))
            {
                fail("Opening existing staged Bedrock world for additional dimension failed.");
                return;
            }
            MCLog("Bedrock export opened existing staging world for additional dimension.", fStatePath);
        }

        bedrockExportEnabled = true;
        MCLog(std::string("Bedrock export staging path: ") + bedrockWorldPath, fStatePath);
        MCLog(std::string("Bedrock export archive path: ") + bedrockMCWorldPath, fStatePath);
    }

    fPhase = kRenderPhaseRenderingChunks;

    MCImageBuffer* worldImage = NULL;
    MCImageBuffer* depthImage = NULL;
    MCImageBuffer* blockIDImage = NULL;

    MCLog("WorkerMain: before GetWorkingBuffers.", fStatePath);
    fWorld->GetWorkingBuffers(fDimension, worldImage, depthImage, blockIDImage);
    MCLog("WorkerMain: after GetWorkingBuffers.", fStatePath);

    if (!blockIDImage || !depthImage || !worldImage ||
        !blockIDImage->pixels || !depthImage->pixels || !worldImage->pixels)
    {
        fail("Working images not allocated.");
        return;
    }

    int lastFlushedBandBottom = -1;

    for (size_t i = 0; i < tasks.size(); ++i)
    {
        if (fCancelRequested)
        {
            MCLog("Progressive render cancelled.", fStatePath);
            if (bedrockExportEnabled)
                MCLog("Bedrock export cancelled with partial staged world left on disk for debugging.", fStatePath);
            fPhase = kRenderPhaseCancelled;
            fRunning = false;
            return;
        }

        MCChunk* chunk = tasks[i].chunk;
        if (!chunk)
        {
            ++fChunksCompleted;
            continue;
        }

        const MCRect chunkRect = getChunkRect(chunk);

        {
            std::lock_guard<std::mutex> lock(fImageMutex);

            chunk->FillBlockIDs(*blockIDImage, *depthImage, fWorldBounds, fDimension);

            if (!fWorld->GenerateMapFromBlockIDBufferRect(fDimension, chunkRect))
            {
                fail("GenerateMapFromBlockIDBufferRect failed.");
                return;
            }
        }

        if (bedrockExportEnabled)
        {
            if (!bedrockWriter.ExportRenderableChunk(chunk, fDimension))
            {
                char msg[256];
                sprintf(msg,
                        "Bedrock chunk export failed for chunk (%d,%d).",
                        chunk->xPos,
                        chunk->zPos);
                fail(msg);
                return;
            }
        }

        ++fChunksCompleted;

        if (ShouldFlushAfterChunkRect(chunkRect, lastFlushedBandBottom))
        {
            MCLog("WorkerMain: before progressive FlushCurrentMapToDisk(false).", fStatePath);
            if (!FlushCurrentMapToDisk(false))
            {
                fail("Progressive map flush failed.");
                return;
            }
            MCLog("WorkerMain: after progressive FlushCurrentMapToDisk(false).", fStatePath);
        }
    }

    fPhase = kRenderPhaseWritingFinalImages;

    MCLog("WorkerMain: before final FlushCurrentMapToDisk(true).", fStatePath);
    if (!FlushCurrentMapToDisk(true))
    {
        fail("Final progressive map write failed.");
        return;
    }
    MCLog("WorkerMain: after final FlushCurrentMapToDisk(true).", fStatePath);

    MCLog("WorkerMain: before FlushFinalArtifactsToDisk.", fStatePath);
    if (!FlushFinalArtifactsToDisk())
    {
        fail("Final artifact generation failed.");
        return;
    }
    MCLog("WorkerMain: after FlushFinalArtifactsToDisk.", fStatePath);

    {
        std::lock_guard<std::mutex> lock(fImageMutex);
        MCImageBuffer* worldImage = NULL;
        MCImageBuffer* depthImage = NULL;
        MCImageBuffer* blockIDImage = NULL;
        fWorld->GetWorkingBuffers(fDimension, worldImage, depthImage, blockIDImage);
        if (!worldImage || !worldImage->pixels)
        {
            fail("Zoomify export failed: final world image is unavailable.");
            return;
        }

        std::string zoomifyRoot;
        GetMapZoomifyPath(fWorldFolderName, fDimension, zoomifyRoot);
        const std::string pffPath = zoomifyRoot + ".pff";
        MCLog(std::string("Building persistent Zoomify cache at: ") + zoomifyRoot, fStatePath);
        if (!MCBuildZoomifyAndPFFLocal(*worldImage, zoomifyRoot, pffPath, mapStateJSONPath,
                                           regionStates, dirtyRegionCount, fStatePath))
        {
            fail("Zoomify/PFF artifact generation failed.");
            return;
        }
    }

    {
        char msg[256];
        sprintf(msg, "Chunks completed = %d / %d",
                fChunksCompleted.load(),
                fChunkCount.load());
        MCLog(msg, fStatePath);
    }

    if (bedrockExportEnabled)
    {
        if (!bedrockWriter.PackageToMCWorld(bedrockMCWorldPath, fStatePath))
        {
            fail("Bedrock mcworld packaging failed.");
            return;
        }

        MCLog("Bedrock export finished.", fStatePath);
        MCLog(std::string("Bedrock export world ready at: ") + bedrockWorldPath, fStatePath);
        MCLog(std::string("Bedrock export archive ready at: ") + bedrockMCWorldPath, fStatePath);
    }

    MCLog("Progressive render finished.", fStatePath);
    fPhase = kRenderPhaseDone;
    fRunning = false;
}
