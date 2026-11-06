#pragma once

#include <string>
#include <vector>

struct CinterForgeCardImageSignature {
    std::string ahash;
    std::string dhash;
    std::vector<double> avgRGB;

    bool valid() const { return !ahash.empty() || !dhash.empty(); }
};

struct CinterForgeCardRecognitionCandidate {
    std::string uci;
    std::string name;
    std::string setName;
    std::string setCode;
    std::string year;
    std::string collectorNumber;
    double score = 0.0;
    std::string reason;
};

struct CinterForgeCardRecognitionResult {
    bool ok = false;
    std::string error;
    std::string publisher;
    std::vector<CinterForgeCardRecognitionCandidate> candidates;
    std::size_t registryRecords = 0;
    std::size_t candidatePool = 0;
    bool cacheHit = false;
};

class CinterForgeCardRecognitionIndex {
public:
    static CinterForgeCardRecognitionIndex& Shared();

    CinterForgeCardRecognitionResult Recognize(
        const std::string& publisher,
        const std::string& ocrText,
        int limit,
        const CinterForgeCardImageSignature* imageSignature = nullptr);

    // Same recognizer, with explicit registry files. This is the mobile/shared-core
    // entry point: Swift resolves the UCReg template payload files and C++ owns
    // candidate generation/ranking. Desktop continues to use Recognize().
    CinterForgeCardRecognitionResult RecognizeFiles(
        const std::string& publisher,
        const std::string& registryCsvPath,
        const std::string& imageSignatureJsonlPath,
        const std::string& ocrText,
        int limit,
        const CinterForgeCardImageSignature* imageSignature = nullptr);

    bool PrepareFiles(
        const std::string& publisher,
        const std::string& registryCsvPath,
        const std::string& imageSignatureJsonlPath,
        std::string& error);

    void Clear();

private:
    CinterForgeCardRecognitionIndex() = default;
    CinterForgeCardRecognitionIndex(const CinterForgeCardRecognitionIndex&) = delete;
    CinterForgeCardRecognitionIndex& operator=(const CinterForgeCardRecognitionIndex&) = delete;
};
