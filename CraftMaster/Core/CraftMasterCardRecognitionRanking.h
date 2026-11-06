#pragma once

#include <string>

struct MCCardRecognitionRecordView {
    std::string name;
    std::string setCode;
    std::string collectorNumber;
    std::string typeLine;
    std::string oracleText;
    std::string lang;
};

struct MCCardRecognitionScore {
    double score = 0.0;
    std::string reason;
};

MCCardRecognitionScore MCScoreCardRecognitionRecord(
    const MCCardRecognitionRecordView& record,
    const std::string& ocrText);

extern "C" double MCScoreCardRecognitionRecordC(
    const char* name,
    const char* setCode,
    const char* collectorNumber,
    const char* typeLine,
    const char* oracleText,
    const char* lang,
    const char* ocrText,
    char* reasonBuffer,
    int reasonBufferSize);
