
// Copyright (c) 2012 The Chromium Embedded Framework Authors. All rights
// reserved. Use of this source code is governed by a BSD-style license that
// can be found in the LICENSE file.


#include "CraftMaster/Core/CraftMasterMessageHandler.h"
#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Core/CinterForgeCardRecognitionIndex.h"
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/Assets/CraftMasterImageLoader.h"
#include "CraftMaster/Assets/CraftMasterImageProcessing.h"
#include "CraftMaster/Assets/CraftMasterZip.h"
#include "CinterForge/CinterForgeBase64.h"
#include "CinterForge/CinterForgeImport.h"


#include <algorithm>
#include <string>
#include <vector>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <mutex>
#include <cctype>
#include <cmath>
#include <chrono>
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/document.h"


int gBrowserID=-1;

namespace MCJavaScriptBindings {



static std::vector<std::string>	gFilesToZip;
static char						line[1024 * 1024 * 100];
static char						filePath[65535];
static char						filePath2[65535];
static char						fileContents[65535];
static char						writeOptions[256];




bool RecognizeCardPayload(const std::string& payloadJson, std::string& outJson)
{
    const auto started = std::chrono::steady_clock::now();
    rapidjson::Document d;
    d.Parse(payloadJson.c_str());
    if (!d.IsObject() || !d.HasMember("id") || !d["id"].IsString() ||
        !d.HasMember("publisher") || !d["publisher"].IsString() ||
        !d.HasMember("ocr_text") || !d["ocr_text"].IsString()) return false;

    const std::string requestId = d["id"].GetString();
    const std::string publisher = d["publisher"].GetString();
    const std::string ocrText = d["ocr_text"].GetString();
    const int limit = (d.HasMember("limit") && d["limit"].IsInt()) ? std::clamp(d["limit"].GetInt(), 1, 50) : 10;

    CinterForgeCardImageSignature imageSignature;
    if (d.HasMember("image_signature") && d["image_signature"].IsObject()) {
        const auto& sig = d["image_signature"];
        if (sig.HasMember("ahash") && sig["ahash"].IsString()) imageSignature.ahash = sig["ahash"].GetString();
        if (sig.HasMember("dhash") && sig["dhash"].IsString()) imageSignature.dhash = sig["dhash"].GetString();
        if (sig.HasMember("avg_rgb") && sig["avg_rgb"].IsArray()) {
            for (auto it = sig["avg_rgb"].Begin(); it != sig["avg_rgb"].End() && imageSignature.avgRGB.size() < 3; ++it) {
                if (it->IsNumber()) imageSignature.avgRGB.push_back(it->GetDouble());
            }
        }
    }

    const auto recognition = CinterForgeCardRecognitionIndex::Shared().Recognize(
        publisher, ocrText, limit, imageSignature.valid() ? &imageSignature : nullptr);
    if (!recognition.ok) {
        outJson = "{\"t\":\"craftmaster.card.recognize\",\"id\":\"" + JSONEscape(requestId) +
                  "\",\"ok\":false,\"error\":\"" + JSONEscape(recognition.error) + "\"}";
        return true;
    }

    std::ostringstream out;
    out << "{\"t\":\"craftmaster.card.recognize\",\"id\":\"" << JSONEscape(requestId)
        << "\",\"ok\":true,\"publisher\":\"" << JSONEscape(recognition.publisher) << "\",\"candidates\":[";
    for (std::size_t i = 0; i < recognition.candidates.size(); ++i) {
        if (i) out << ',';
        const auto& candidate = recognition.candidates[i];
        out << "{\"uci\":\"" << JSONEscape(candidate.uci)
            << "\",\"name\":\"" << JSONEscape(candidate.name)
            << "\",\"set_name\":\"" << JSONEscape(candidate.setName)
            << "\",\"set_code\":\"" << JSONEscape(candidate.setCode)
            << "\",\"year\":\"" << JSONEscape(candidate.year)
            << "\",\"collector_number\":\"" << JSONEscape(candidate.collectorNumber)
            << "\",\"score\":" << candidate.score
            << ",\"reason\":\"" << JSONEscape(candidate.reason) << "\"}";
    }
    out << "]}";
    outJson = out.str();

    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    printf("[CinterForgeCardRecognitionIndex] recognize complete id=%s publisher=%s records=%zu cache=%s pool=%zu candidates=%zu seconds=%.3f\n",
           requestId.c_str(), recognition.publisher.c_str(), recognition.registryRecords,
           recognition.cacheHit ? "hit" : "build", recognition.candidatePool,
           recognition.candidates.size(), elapsed);
    return true;
}

bool NormalizeCardImagePayload(const std::string& payloadJson, std::string& outJson)
{
    rapidjson::Document d;
    d.Parse(payloadJson.c_str());
    if (!d.IsObject() || !d.HasMember("id") || !d["id"].IsString()
        || !d.HasMember("input_ref") || !d["input_ref"].IsString()
        || !d.HasMember("width") || !d["width"].IsInt()
        || !d.HasMember("height") || !d["height"].IsInt())
    {
        return false;
    }

    const std::string requestId = d["id"].GetString();
    const int width = d["width"].GetInt();
    const int height = d["height"].GetInt();
    if (width < 64 || height < 64 || width > 4096 || height > 4096)
    {
        outJson = std::string("{\"t\":\"craftmaster.card.normalize\",\"id\":\"") +
            JSONEscape(requestId) + "\",\"ok\":false,\"error\":\"invalid image dimensions\"}";
        return true;
    }

    const std::string inputRef = d["input_ref"].GetString();
    static const std::string kInputPrefix = "Progress/IdentifireNative/";
    if (inputRef.rfind(kInputPrefix, 0) != 0)
    {
        outJson = std::string("{\"t\":\"craftmaster.card.normalize\",\"id\":\"") +
            JSONEscape(requestId) + "\",\"ok\":false,\"error\":\"invalid native image ref\"}";
        return true;
    }

    const std::string inputName = inputRef.substr(kInputPrefix.size());
    if (inputName.empty() || inputName.find('/') != std::string::npos || inputName.find('\\') != std::string::npos || inputName.find("..") != std::string::npos)
    {
        outJson = std::string("{\"t\":\"craftmaster.card.normalize\",\"id\":\"") +
            JSONEscape(requestId) + "\",\"ok\":false,\"error\":\"invalid native image filename\"}";
        return true;
    }

    std::string progressRootText;
    GetCinterForgeProgressPath(progressRootText);
    const std::filesystem::path cacheDir = std::filesystem::path(progressRootText) / "IdentifireNative";
    const std::filesystem::path inputPath = cacheDir / inputName;
    const size_t expectedBytes = static_cast<size_t>(width) * static_cast<size_t>(height) * 4U;

    fprintf(stderr, "[CinterForgeNativeIdentifire] normalize request id=%s input_ref=%s input_path=%s width=%d height=%d expected_bytes=%zu\n",
            requestId.c_str(), inputRef.c_str(), inputPath.string().c_str(), width, height, expectedBytes);
    fflush(stderr);

    std::ifstream input(inputPath, std::ios::binary | std::ios::ate);
    if (!input)
    {
        outJson = std::string("{\"t\":\"craftmaster.card.normalize\",\"id\":\"") +
            JSONEscape(requestId) + "\",\"ok\":false,\"error\":\"cached native image not found\"}";
        return true;
    }
    const std::streamsize inputSize = input.tellg();
    if (inputSize < 0 || static_cast<size_t>(inputSize) != expectedBytes)
    {
        outJson = std::string("{\"t\":\"craftmaster.card.normalize\",\"id\":\"") +
            JSONEscape(requestId) + "\",\"ok\":false,\"error\":\"cached RGBA byte count mismatch\"}";
        return true;
    }
    input.seekg(0, std::ios::beg);
    std::vector<unsigned char> decoded(expectedBytes);
    if (!input.read(reinterpret_cast<char*>(decoded.data()), inputSize))
    {
        outJson = std::string("{\"t\":\"craftmaster.card.normalize\",\"id\":\"") +
            JSONEscape(requestId) + "\",\"ok\":false,\"error\":\"cached RGBA read failed\"}";
        return true;
    }
    input.close();

    std::vector<MCTextObservation> observations;
    if (d.HasMember("text") && d["text"].IsArray())
    {
        for (auto& item : d["text"].GetArray())
        {
            if (!item.IsArray() || item.Size() < 5) continue;
            MCTextObservation o{};
            o.left = item[0].GetFloat();
            o.top = item[1].GetFloat();
            o.right = item[2].GetFloat();
            o.bottom = item[3].GetFloat();
            o.confidence = item[4].GetFloat();
            observations.push_back(o);
        }
    }

    MCCardNormalizeHints hints{};
    hints.textObservations = observations.empty() ? nullptr : observations.data();
    hints.textObservationCount = static_cast<int>(observations.size());
    hints.hasRoughQuad = 0;
    hints.expectedWidthToHeight = 2.5f / 3.5f;

    if (d.HasMember("rough_quad") && d["rough_quad"].IsArray() && d["rough_quad"].Size() >= 8)
    {
        hints.hasRoughQuad = 1;
        for (int i = 0; i < 8; ++i) hints.roughQuadXY[i] = d["rough_quad"][i].GetFloat();
    }

    MCCardNormalizeOptions options{};
    options.edgeSearchFraction = 0.04f;
    options.refineEdges = 1;
    options.perspectiveCorrect = 1;
    // Desktop Tesseract transport currently supplies OCR boxes but not the
    // per-line baseline endpoints that iOS Vision supplies.  Do not run the
    // image-line fallback as a substitute: on card artwork it can infer false
    // 5-15 degree slopes and rotate already-upright cards.  iOS is untouched
    // and continues to use its baseline-driven fine residual deskew path.
    options.residualDeskew = 0;
    options.cleanEdges = 1;
    options.trim = 1;
    options.enhance = 0;

    fprintf(stderr, "[CinterForgeNativeIdentifire] desktop normalize id=%s residual_deskew=disabled reason=no-ocr-baselines\n", requestId.c_str());
    fflush(stderr);

    unsigned char* normalized = nullptr;
    int outWidth = 0, outHeight = 0, outRowBytes = 0;
    MCCardNormalizeDiagnostics diagnostics{};
    const int status = MCNormalizeCardWithHintsRGBA8(
        decoded.data(),
        width, height, width * 4,
        &hints, &options,
        &normalized, &outWidth, &outHeight, &outRowBytes,
        &diagnostics
    );

    if (status != 0 || !normalized || outWidth <= 0 || outHeight <= 0)
    {
        if (normalized) MCFreeImagePixels(normalized);
        outJson = std::string("{\"t\":\"craftmaster.card.normalize\",\"id\":\"") +
            JSONEscape(requestId) + "\",\"ok\":false,\"status\":" + std::to_string(status) +
            ",\"error\":\"shared native normalization failed\"}";
        return true;
    }

    std::error_code ec;

    // The normalized card is a normal Progress image.  Use the same Progress
    // directory contract as every existing /aistep? image instead of returning
    // raw RGBA bytes through a second file-serving path.
    std::string safeRequestId;
    safeRequestId.reserve(requestId.size());
    for (char c : requestId) {
        const unsigned char uc = static_cast<unsigned char>(c);
        safeRequestId.push_back((std::isalnum(uc) || c == '-' || c == '_') ? c : '_');
    }
    if (safeRequestId.empty()) safeRequestId = "request";

    const std::string stepName = "identifire_native_" + safeRequestId;
    std::string progressPathText;
    GetCinterForgeProgressPath(progressPathText);
    const std::filesystem::path outputDir = std::filesystem::path(progressPathText) / "Images";
    std::filesystem::create_directories(outputDir, ec);
    if (ec)
    {
        MCFreeImagePixels(normalized);
        normalized = nullptr;
        fprintf(stderr, "[CinterForgeNativeIdentifire] normalize output mkdir failed id=%s dir=%s error=%s\n",
                requestId.c_str(), outputDir.string().c_str(), ec.message().c_str());
        fflush(stderr);
        outJson = std::string("{\"t\":\"craftmaster.card.normalize\",\"id\":\"") +
            JSONEscape(requestId) + "\",\"ok\":false,\"error\":\"could not create Progress/Images\"}";
        return true;
    }
    const std::filesystem::path outputPath = outputDir / ("step_" + stepName + ".png");

    MCImageBuffer normalizedImage{};
    normalizedImage.pixels = normalized;
    normalizedImage.rowBytes = outRowBytes;
    normalizedImage.imageSize.h = outWidth;
    normalizedImage.imageSize.v = outHeight;
    normalizedImage.channels = 4;
    normalizedImage.bitsPerPixel = 8;

    std::string outputPathString = outputPath.string();
    fprintf(stderr, "[CinterForgeNativeIdentifire] normalize output write begin id=%s path=%s size=%dx%d row_bytes=%d\n",
            requestId.c_str(), outputPathString.c_str(), outWidth, outHeight, outRowBytes);
    fflush(stderr);
    const long writeStatus = WritePNG(const_cast<char*>(outputPathString.c_str()), normalizedImage);
    MCFreeImagePixels(normalized);
    normalized = nullptr;

    std::error_code fileEc;
    const bool outputExists = std::filesystem::is_regular_file(outputPath, fileEc);
    const uintmax_t outputBytes = outputExists ? std::filesystem::file_size(outputPath, fileEc) : 0;
    fprintf(stderr, "[CinterForgeNativeIdentifire] normalize output write end id=%s status=%ld exists=%s bytes=%llu\n",
            requestId.c_str(), writeStatus, outputExists ? "yes" : "no", static_cast<unsigned long long>(outputBytes));
    fflush(stderr);

    if (writeStatus != 0 || !outputExists || outputBytes == 0)
    {
        outJson = std::string("{\"t\":\"craftmaster.card.normalize\",\"id\":\"") +
            JSONEscape(requestId) + "\",\"ok\":false,\"error\":\"could not write normalized Progress image\"}";
        return true;
    }

    std::filesystem::remove(inputPath, ec);

    auto f = [](float value) {
        char b[48];
        snprintf(b, sizeof(b), "%.7g", static_cast<double>(value));
        return std::string(b);
    };

    const std::string outputRef = "/aistep?" + stepName + ".png";
    printf("[CinterForgeNativeIdentifire] normalize complete id=%s input_ref=%s output_ref=%s file=%s size=%dx%d\n",
           requestId.c_str(), inputRef.c_str(), outputRef.c_str(), outputPathString.c_str(), outWidth, outHeight);

    outJson =
        std::string("{\"t\":\"craftmaster.card.normalize\",\"id\":\"") + JSONEscape(requestId) +
        "\",\"ok\":true,\"status\":0,\"width\":" + std::to_string(outWidth) +
        ",\"height\":" + std::to_string(outHeight) +
        ",\"output_ref\":\"" + JSONEscape(outputRef) + "\"" +
        ",\"confidence\":" + f(diagnostics.confidence) +
        ",\"residual_deskew\":" + f(diagnostics.residualRotationDegrees) +
        ",\"rough_quad\":[" +
        f(diagnostics.roughQuadXY[0])+","+f(diagnostics.roughQuadXY[1])+","+
        f(diagnostics.roughQuadXY[2])+","+f(diagnostics.roughQuadXY[3])+","+
        f(diagnostics.roughQuadXY[4])+","+f(diagnostics.roughQuadXY[5])+","+
        f(diagnostics.roughQuadXY[6])+","+f(diagnostics.roughQuadXY[7])+"]"+
        ",\"refined_quad\":[" +
        f(diagnostics.refinedQuadXY[0])+","+f(diagnostics.refinedQuadXY[1])+","+
        f(diagnostics.refinedQuadXY[2])+","+f(diagnostics.refinedQuadXY[3])+","+
        f(diagnostics.refinedQuadXY[4])+","+f(diagnostics.refinedQuadXY[5])+","+
        f(diagnostics.refinedQuadXY[6])+","+f(diagnostics.refinedQuadXY[7])+"]}";
    return true;
}

bool ProcessCraftMasterCommand( const std::string& cmd, const std::string& reqId, std::string& outJson)
{
    
    if (cmd.find(std::string("/craftmaster")) == std::string::npos) {
        return false;
    }
    if (cmd.find(std::string(kInitializationStatusMessageName)) != std::string::npos) {
        CraftMaster* craftMaster = GetCraftMaster();
        const std::string state = craftMaster->InitializationState();
        const bool ready = craftMaster->Initialized();
        const bool initializing = craftMaster->InitializationRunning();
        const bool refreshing = craftMaster->InventoryRefreshRunning();
        outJson =
            std::string("{\"t\":\"cinter.command\",\"id\":\"") + reqId +
            "\",\"phase\":\"done\",\"ok\":true,\"result\":{" +
            "\"state\":\"" + JSONEscape(state) + "\"," +
            "\"ready\":" + (ready ? "true" : "false") + "," +
            "\"initializing\":" + (initializing ? "true" : "false") + "," +
            "\"refreshing\":" + (refreshing ? "true" : "false") + "}}";
        return true;
    }
    if (cmd.find(std::string(kInitializeCraftmasterMessageName)) != std::string::npos) {
        bool ok = GetCraftMaster()->Initialize();
        if (!ok) {
            outJson =
            std::string("{\"t\":\"cinter.command\",\"id\":\"") + reqId +
            "\",\"phase\":\"done\",\"ok\":false,\"error\":\"python call failed\"}";
        } else {
            outJson =
            std::string("{\"t\":\"cinter.command\",\"id\":\"") + reqId +
            "\",\"phase\":\"done\",\"ok\":true,\"result\":\"CraftMaster Initialization Complete\"}";
        }
        return true;
    }
    if (cmd.find(std::string(kURenderStatusMessageName)) != std::string::npos) {
        std::string mapPathPartial, mapNamePart;
        GetMapPNGPath(GetCraftMasterWorlds()->GetCurrentWorldName(),
                      GetCraftMasterWorlds()->GetCurrentDimension(),
                      mapPathPartial,
                      mapNamePart);

        std::string dimensionName;
        GetDimensionName(GetCraftMasterWorlds()->GetCurrentDimension(), dimensionName);

        std::string worldName = GetCraftMasterWorlds()->GetCurrentWorldName();


        std::string escapedWorldName = JSONEscape(worldName);
        std::string escapedDimensionName = JSONEscape(dimensionName);

        // This is what must be used for URLs
        std::string urlWorldName = UrlEncode(worldName);
        std::string urlDimensionName = UrlEncode(dimensionName);

        bool renderRunning = false;
        bool renderDone = false;
        int renderPhase = kRenderPhaseIdle;
        int chunksCompleted = 0;
        int chunkCount = 0;
        double percentComplete = 0.0;
        GetCraftMasterWorlds()->GetRenderJobStatus(renderRunning,
                                                   renderDone,
                                                   renderPhase,
                                                   chunksCompleted,
                                                   chunkCount,
                                                   percentComplete);

        std::string renderState = "idle";
        std::string renderText = "Waiting for map render";
        switch ((MCMapRenderPhase)renderPhase)
        {
            case kRenderPhaseCalculatingBounds:
                renderState = "starting";
                renderText = "Loading regions";
                break;
            case kRenderPhaseAllocatingImages:
                renderState = "starting";
                renderText = "Allocating map images";
                break;
            case kRenderPhaseWritingInitialImage:
                renderState = "rendering";
                renderText = "Writing initial map";
                break;
            case kRenderPhaseRenderingChunks:
                renderState = "rendering";
                renderText = "Rendering chunks " + std::to_string(chunksCompleted) + " / " + std::to_string(chunkCount);
                break;
            case kRenderPhaseWritingFinalImages:
                renderState = "finalizing";
                renderText = "Writing final map artifacts";
                break;
            case kRenderPhaseDone:
                renderState = "complete";
                renderText = "Progressive render finished";
                break;
            case kRenderPhaseFailed:
                renderState = "failed";
                renderText = "Progressive render failed";
                break;
            case kRenderPhaseCancelled:
                renderState = "cancelled";
                renderText = "Progressive render cancelled";
                break;
            case kRenderPhaseIdle:
            default:
                break;
        }

        char percentBuffer[64];
        snprintf(percentBuffer, sizeof(percentBuffer), "%.3f", percentComplete);

        outJson =
            std::string("{") +
            "\"ok\":true," +
            "\"running\":" + (renderRunning ? "true" : "false") + "," +
            "\"done\":" + (renderDone ? "true" : "false") + "," +
            "\"complete\":" + (renderDone && renderPhase == kRenderPhaseDone ? "true" : "false") + "," +
            "\"state\":\"" + renderState + "\"," +
            "\"phase_id\":" + std::to_string(renderPhase) + "," +
            "\"chunks_completed\":" + std::to_string(chunksCompleted) + "," +
            "\"chunk_count\":" + std::to_string(chunkCount) + "," +
            "\"percent_complete\":" + percentBuffer + "," +
            "\"text\":\"" + renderText + "\"," +
            "\"world\":\"" + escapedWorldName + "\"," +
            "\"dimension\":\"" + escapedDimensionName + "\"," +
            "\"map_state_url\":\"/user?/CraftMaster/Maps/" + urlWorldName + "/" + urlDimensionName + "/" + urlWorldName + "%20Map%20State.txt\"," +
            "\"world_map_url\":\"/user?/CraftMaster/Maps/" + urlWorldName + "/" + urlDimensionName + "/" + urlWorldName + "%20World%20Map.png\"," +
            "\"color_contours_url\":\"/user?/CraftMaster/Maps/" + urlWorldName + "/" + urlDimensionName + "/" + urlWorldName + "%20Color%20Contours.png\"," +
            "\"depth_url\":\"/user?/CraftMaster/Maps/" + urlWorldName + "/" + urlDimensionName + "/" + urlWorldName + "%20Depth.png\"," +
            "\"mcworld_url\":\"/user?/CraftMaster/Maps/" + urlWorldName + "/Overworld/" + urlWorldName + "%20Bedrock%20Export%20Overworld.mcworld\"" +
            "}";
        return true;
    }
    if (cmd.find(std::string(kGenerateMapMessageName)) != std::string::npos) {
        /*
            Expected command contract:

                /craftmaster/...MCGenerateMap=<url-encoded world>&dim=<dimension>

            The previous implementation split the complete command on '=' and
            therefore produced a world value such as "My World&dim".  That
            made SetCurrentWorldAndDimension fail and the render worker was never
            created.  Parse the named fields explicitly and pass the established
            "world,dimension" selection contract to CraftMasterWorlds.
        */
        const std::string decodedCommand = urlDecode(cmd);
        const std::string generateKey = std::string(kGenerateMapMessageName) + "=";
        const size_t worldValueStart = decodedCommand.find(generateKey);

        std::string worldName;
        std::string dimensionName;

        if (worldValueStart != std::string::npos)
        {
            const size_t valueStart = worldValueStart + generateKey.size();
            const size_t valueEnd = decodedCommand.find('&', valueStart);
            worldName = decodedCommand.substr(valueStart, valueEnd - valueStart);
        }

        const std::string dimensionKey = "dim=";
        const size_t dimensionValueStart = decodedCommand.find(dimensionKey);
        if (dimensionValueStart != std::string::npos)
        {
            const size_t valueStart = dimensionValueStart + dimensionKey.size();
            const size_t valueEnd = decodedCommand.find('&', valueStart);
            dimensionName = decodedCommand.substr(valueStart, valueEnd - valueStart);
        }

        if (worldName.empty())
            worldName = GetCraftMasterWorlds()->GetCurrentWorldName();

        if (worldName.empty())
        {
            outJson =
                std::string("{\"t\":\"cinter.command\",\"id\":\"") + reqId +
                "\",\"phase\":\"done\",\"ok\":false,\"error\":\"No current CraftMaster world selected\"}";
            return true;
        }

        std::string worldAndDimension = worldName;
        if (!dimensionName.empty())
            worldAndDimension += "," + dimensionName;

        GetCraftMasterWorlds()->SetCurrentWorldAndDimension(worldAndDimension);

        if (!GetCraftMasterWorlds()->GetCurrentWorld())
        {
            outJson =
                std::string("{\"t\":\"cinter.command\",\"id\":\"") + reqId +
                "\",\"phase\":\"done\",\"ok\":false,\"error\":\"CraftMaster world selection failed\"}";
            return true;
        }

        try
        {
            // Force the requested scrape to publish fresh map output.
            std::string mapPathPartial, mapNamePart;
            GetMapPNGPath(GetCraftMasterWorlds()->GetCurrentWorldName(),
                          GetCraftMasterWorlds()->GetCurrentDimension(),
                          mapPathPartial,
                          mapNamePart);
            const std::string mapPath = mapPathPartial + " World Map.png";
            if (FileExists(mapPath))
                RemoveFileOrDirectory(mapPath);

            if (!GetCraftMasterWorlds()->RenderCurrentMapIfMissing())
            {
                outJson =
                    std::string("{\"t\":\"cinter.command\",\"id\":\"") + reqId +
                    "\",\"phase\":\"done\",\"ok\":false,\"error\":\"CraftMaster map render failed to start\"}";
                return true;
            }

            outJson =
                std::string("{\"t\":\"cinter.command\",\"id\":\"") + reqId +
                "\",\"phase\":\"done\",\"ok\":true,\"result\":\"CraftMaster map render started\"}";
        }
        catch (const std::exception& e)
        {
            outJson =
                std::string("{\"t\":\"cinter.command\",\"id\":\"") + reqId +
                "\",\"phase\":\"done\",\"ok\":false,\"error\":\"CraftMaster map render start exception: " +
                JSONEscape(e.what()) + "\"}";
        }
        catch (...)
        {
            outJson =
                std::string("{\"t\":\"cinter.command\",\"id\":\"") + reqId +
                "\",\"phase\":\"done\",\"ok\":false,\"error\":\"Unknown CraftMaster map render start exception\"}";
        }

        return true;
    }
    

    
    return false;
}
bool HandleJavaScriptMessage(std::string message_name, std::string message_json, std::string &resultMessage,std::string ip)
{
    
    if (message_name.find(kInitializeCraftmasterMessageName) == 0) {
        static bool gInitialized = false;
        if(!gInitialized)
            GetCraftMaster()->Initialize();
        gInitialized = true;
        resultMessage = "Initialization Complete";
        return true;
    } else if (message_name.find(kDeleteStoredStructureMessageName) == 0) {
        // Kill Folder
        std::string structureName = message_name.substr(sizeof(kDeleteStoredStructureMessageName));
        DeleteStoredStructure(structureName);
        resultMessage = structureName;
        return true;
    } else if (message_name.find(kDeleteFolderMessageName) == 0) {
        // Kill Folder
        std::string folderPath = message_name.substr(sizeof(kDeleteFolderMessageName));
        RemoveFileOrDirectory(folderPath);
        resultMessage = folderPath;
        return true;
    }  else if (message_name.find(kQuitMessageName) == 0) {
        // Kill Folder
        //        AppTerminate();
        resultMessage = "Quitting";
        return true;
    }    else if (message_name.find(kDirectoryListMessageName) == 0) {
        // Directory Listing
        std::string folderPath = message_name.substr(sizeof(kDirectoryListMessageName));
        GetDirectoryListingAsJSON(folderPath , resultMessage, false);
        return true;
    }  else if (message_name.find(kDeleteWorldMessageName) == 0) {
        // Kill World
        std::string mapPath = message_name.substr(sizeof(kDeleteWorldMessageName));
        GetCraftMasterWorlds()->DeleteMapAndAssociatedWorld(mapPath);
        resultMessage = mapPath;
        return true;
    } else if (message_name.find(kUpdateWorldListMessageName) == 0) {
        //Update World JSON
        std::string directoryPath = message_name.substr(sizeof(kUpdateWorldListMessageName));
        GetCraftMasterWorlds()->ScanForWorldUpdates();
        resultMessage = directoryPath;
        return true;
    } else if (message_name.find(kCreateDirMessageName) == 0) {
        //Create Directory
        std::string directoryPath = message_name.substr(sizeof(kCreateDirMessageName));
        MCCreateDirectory(directoryPath);
        resultMessage = directoryPath;
        return true;
    } else if (message_name.find(kExportProgressMessageName) == 0) {
        //Progress
        std::string saveMessage = message_name.substr(sizeof(kExportProgressMessageName));
        //int percentDone = atoi(saveMessage.c_str());
        resultMessage = saveMessage;
        return true;
    } else if (message_name.find(kWriteSchematicCommandsMessageName) == 0) {
        std::string writeSchematicString = message_name.substr(sizeof(kWriteSchematicCommandsMessageName));
        
        std::vector<std::string> schematicCommands = MCSplitStringSTD(writeSchematicString,',');
        
        int schematicRotation = atoi(schematicCommands[0].c_str());
        std::string schematicName = schematicCommands[1];
        std::string schematicPath = schematicCommands[2] + ".schematic";
        
        MCSchematic schematic;
        schematic.Load(schematicPath);
        
        
        std::string fileName = schematicName + ".schematic";
        
        std::string modelFolderPath("./Data/3D/");
        std::string modelDestFolderPath = modelFolderPath + schematicName;
        
        MCCreateDirectory(modelDestFolderPath);
        
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
        
        std::string assetName = schematicName.substr(schematicName.find_last_of("\\/")+1);
        
        
        std::string modelDestPath = wwwPath + modelDestFolderPath.substr(2) + "/" + assetName;
        
        std::string cmdExtension(".nbt");
        std::string commandPath = modelDestPath + cmdExtension;
        
        std::string commandString;
        schematic.SaveStructure(commandPath, commandString, schematicRotation);
        
        CopyStructureFiles(schematicName,GetCraftMasterWorlds()->GetCurrentWorldName());
        
        resultMessage = commandString;
        return true;
    } else if (message_name.find(kExtractSchematicMessageName) == 0) {
        std::string rectString = message_name.substr(sizeof(kExtractSchematicMessageName));
        
        int lastCommaIndex = (int)rectString.find_last_of(",");
        std::string  fileName = urlDecode(rectString.substr(lastCommaIndex + 1));
        
        int extensionindex = (int)fileName.find_last_of(".");
        std::string extension = fileName.substr(extensionindex+1);
        std::string dimensionsString;
        
        if(fileName != "")
        {
            MCSchematic schematic;
            
            //Extracting from Minecraft
            MCRect extractBounds;
            int minY;
            int maxY;
            sscanf(rectString.c_str(), "%ld,%ld,%ld,%ld,%d,%d,%s", &extractBounds.left,&extractBounds.top, &extractBounds.right, &extractBounds.bottom, &minY, &maxY,filePath);
            
            //This is retarded
            extractBounds.right = extractBounds.left + extractBounds.right;
            extractBounds.bottom = extractBounds.top + extractBounds.bottom;
            maxY = minY + maxY;
            
            if(GetCraftMasterWorlds()->GetCurrentWorld())
            {
                
                GetCraftMasterPalettes()->Initialize();
                GetCraftMaster3D()->Read3DJSON();
                
                std::string schematicPath;
                GetCraftMasterWorlds()->GetCurrentWorld()->ExtractSchematic(extractBounds, minY, maxY, GetCraftMasterWorlds()->GetCurrentDimension(), fileName, schematic, schematicPath);
                ResolvePath(schematicPath);
                
                std::string assetName = fileName.substr(0,fileName.find_last_of("."));
                std::string outputPath = GetCraftMaster3D()->DoImport3DModel(schematicPath, assetName, false, false);
                resultMessage = outputPath;
            }
            
            dimensionsString = schematic.GetDimensionsString();
            fileName = fileName + dimensionsString;
        }
        
        
        resultMessage = fileName;
        return true;
    }  else if (message_name.find(kImportWorldMessageName) == 0) {
        std::string worldPath = message_name.substr(sizeof(kImportWorldMessageName));
        
        if(!strncmp(worldPath.c_str(),"Current",7))
        {
            GetCraftMasterWorlds()->ImportWorld();
            resultMessage = "";
        }
        else
        {
            std::string outputPath = GetCraftMasterWorlds()->DoWorldImport(worldPath);
            resultMessage = outputPath;
        }
        return true;
    } else if (message_name.find(kImportModelMessageName) == 0) {
        //Load 3D
        std::string assetPath = message_name.substr(sizeof(kImportModelMessageName));
        
        if(!strncmp(assetPath.c_str(),"Current",7))
        {
            GetCraftMaster3D()->Import3DModelDialog();
            resultMessage = "";
        }
        else
        {
            
            std::vector<std::string> importParams = MCSplitStringSTD(assetPath,',');
            assetPath = importParams[0];
            std::string assetName;
            if(importParams.size() == 2)
                assetName = importParams[1];
            
            ResolvePath(assetPath);
            GetCraftMasterPalettes()->Initialize();
            GetCraftMaster3D()->Read3DJSON();
            std::string outputPath = GetCraftMaster3D()->DoImport3DModel(assetPath, assetName, false, false);
            
            if(assetName != "" && outputPath.substr(0,5) != "Error")
            {
                
                std::string inputFileNameWExt = assetPath.substr(assetPath.find_last_of("\\/") + 1);
                
                std::string oldAssetName = inputFileNameWExt.substr(0,inputFileNameWExt.find_last_of("."));
                
                std::string newAssetPath = "./Data/3D/" + assetName;
                //
                outputPath = newAssetPath;
                
                resultMessage = outputPath;
                
                //update 3d json
                GetCraftMaster3D()->Scan3DFiles();
                GetCraftMaster3D()->SetCurrentName(assetName);
                GetCraftMaster3D()->Write3DJSON();
                
            }
            
            resultMessage = outputPath;
        }
        
        return true;
    } else if (message_name.find(kUpdateModelMessageName) == 0) {
        //Load 3D
        std::string palettePath = message_name.substr(sizeof(kUpdateModelMessageName));
        
        resultMessage = GetCraftMaster3D()->Update3DModel(palettePath);
        
        return true;
    } else if (message_name.find(kSaveMapAsPNGMessageName) == 0) {
        //Load Map
        GetCraftMasterWorlds()->SaveCurrentMapAsPNG();
        return true;
    } else if (message_name.find(kSaveFileAsMessageName) == 0) {
        std::string saveMessage = message_name.substr(sizeof(kSaveFileAsMessageName));
        resultMessage = GetCraftMaster()->SaveFileAs(saveMessage);
        return true;
    } else if (message_name.find(kSaveMapsToDropboxMessageName) == 0) {
        //Load Map
        //GetCraftMasterWorlds()->CopyMapsToDropbox();
        return true;
    } else if (message_name.find(kLoadCurrentWorldMessageName) == 0) {
        //Load Map
        GetCraftMasterWorlds()->LoadCurrentMap();
        resultMessage = message_name;
        return true;
    } else if (message_name.find(kUpdateVidualizationsMessageName) == 0) {
        std::string whichImageString = message_name.substr(sizeof(kUpdateVidualizationsMessageName));
        MCImageType whichImage=kImageTypeAll;
        whichImage = GetImageTypeFromImageTypeString(whichImageString);
        if(GetCraftMasterWorlds()->GetCurrentWorld())
            GetCraftMasterWorlds()->GetCurrentWorld()->UpdateVisualizations(GetCraftMasterWorlds()->GetCurrentDimension(),whichImage);
        
        resultMessage = whichImageString;
        return true;
    } else if (message_name.find(kDumpMapsMessageName) == 0) {
        //Progress
        std::string mapPath = message_name.substr(sizeof(kDumpMapsMessageName));
        std::string     filePathStdString(mapPath);
        if(filePathStdString[0] == '.')
        {
            std::string wwwPath;
            GetCurrentWWWPath(wwwPath);
            std::string tempPath(mapPath);
            wwwPath += filePathStdString.substr(2);
            filePathStdString = wwwPath;
        }
        
        if(GetCraftMasterWorlds()->GetCurrentWorld())
            GetCraftMasterWorlds()->GetCurrentWorld()->DumpMaps(filePathStdString,GetCraftMasterWorlds()->GetCurrentDimension());
        resultMessage = mapPath;
        return true;
        
    } else if (message_name.find(kMapSizeMessageName) == 0) {
        MCRect imageBounds;
        if(GetCraftMasterWorlds()->GetCurrentWorld())
            GetCraftMasterWorlds()->GetCurrentWorld()->GetMapBounds(imageBounds, GetCraftMasterWorlds()->GetCurrentDimension(),GetCraftMasterWorlds()->GetCurrentWorldName());
        
        char    widthAndHeightString[4096];
        sprintf(widthAndHeightString, "%ld,%ld,%ld,%ld", imageBounds.left,imageBounds.top, imageBounds.right, imageBounds.bottom);
        
        //GetCraftMaster()->SendDoneSignal();
        resultMessage = widthAndHeightString;
        return true;
    } else if (message_name.find(kGenerateMapMessageName) == 0) {
        //Generates map and saves as PNG and Zoomify
        if(GetCraftMasterWorlds()->GetCurrentWorld()) {
            GetCraftMasterWorlds()->GetCurrentWorld()->GenerateMap(GetCraftMasterWorlds()->GetCurrentDimension());
            GetCraftMasterWorlds()->GetCurrentWorld()->UnloadRegions();
        }
        resultMessage = GetCraftMasterWorlds()->GetCurrentWorldName();
        return true;
    } else if (message_name.find(kGetCurrentMapMessageName) == 0) {
        //Get Current Map
        resultMessage = GetCraftMasterWorlds()->GetCurrentWorldName();
        return true;
    } else if (message_name.find(kSetCurrentMapMessageName) == 0) {
        std::string worldAndDimension = message_name.substr(sizeof(kSetCurrentMapMessageName));
        GetCraftMasterWorlds()->SetCurrentWorldAndDimension(worldAndDimension);
        resultMessage = GetCraftMasterWorlds()->GetCurrentWorldName();
        return true;
    } else if (message_name.find(kGetCurrentDimensionMessageName) == 0) {
        //Get Current Dimension
        std::string dimensionName;
        GetDimensionName(GetCraftMasterWorlds()->GetCurrentDimension(),dimensionName);
        resultMessage = dimensionName;
        return true;
    } else if (message_name.find(kSetCurrentDimensionMessageName) == 0) {
        //Set Current Dimension
        std::string dimensionName = message_name.substr(sizeof(kSetCurrentDimensionMessageName));
        GetCraftMasterWorlds()->SetCurrentDimension(GetDimensionID(dimensionName));
        resultMessage = dimensionName;
        return true;
    } else if (message_name.find(kExportTileMessageName) == 0) {
        //Export A Tile
        std::string saveMessage = message_name.substr(sizeof(kExportTileMessageName));
        char			whichMap[256];
        MCRect			sourceRect;
        MCPoint			destSize;
        MCPoint			imageSize;
        bool			useCache=true;
        bool			dumpCache=true;
        MCDimension		dim = kDimensionOverworld;
        
        strncpy(line, saveMessage.c_str(), 65535);
        
        resultMessage = "Error";
        
        if (!MCSplitString(filePath, line, false, ',', false))
            return false;
        
        
        if (!MCSplitString(fileContents, line, false, ',', false))
            return false;
        dim = (MCDimension)atoi(fileContents);
        
        if (!MCSplitString(fileContents, line, false, ',', false))
            return false;
        sourceRect.left = (int)atoi(fileContents);
        
        if (!MCSplitString(fileContents, line, false, ',', false))
            return false;
        sourceRect.right = (int)atoi(fileContents);
        
        if (!MCSplitString(fileContents, line, false, ',', false))
            return false;
        sourceRect.top = (int)atoi(fileContents);
        
        if (!MCSplitString(fileContents, line, false, ',', false))
            return false;
        sourceRect.bottom = (int)atoi(fileContents);
        
        
        if (!MCSplitString(fileContents, line, false, ',', false))
            return false;
        destSize.h = (int)atoi(fileContents);
        
        
        if (!MCSplitString(fileContents, line, false, ',', false))
            return false;
        destSize.v = (int)atoi(fileContents);
        
        if (!MCSplitString(fileContents, line, false, ',', false))
            return false;
        imageSize.h = (int)atoi(fileContents);
        
        
        if (!MCSplitString(fileContents, line, false, ',', false))
            return false;
        imageSize.v = (int)atoi(fileContents);
        
        
        if (!MCSplitString(fileContents, line, false, ',', false))
            return false;
        if(!strncmp(fileContents,"false",MAX_LINE))
            useCache = false;
        
        if (!MCSplitString(fileContents, line, false, ',', false))
            return false;
        if(!strncmp(fileContents,"false",MAX_LINE))
            dumpCache = false;
        
        if (!MCSplitString(whichMap, line, false, ',', false))
            return false;
        
        if(dim == -1)
        {
            dim = GetCraftMasterWorlds()->GetCurrentDimension();
        }
        
        std::string     filePathStdString(filePath);
        if(filePathStdString[0] == '.')
        {
            std::string wwwPath;
            GetCurrentWWWPath(wwwPath);
            std::string tempPath(filePath);
            wwwPath += filePathStdString.substr(2);
            filePathStdString = wwwPath;
        }
        
        if(GetCraftMasterWorlds()->GetCurrentWorld() && !dumpCache)
        {
            if(sourceRect.right > sourceRect.left &&
               sourceRect.bottom > sourceRect.top &&
               sourceRect.left >= 0 &&
               sourceRect.top >= 0 &&
               sourceRect.bottom > 0 &&
               sourceRect.right > 0)
                GetCraftMasterWorlds()->GetCurrentWorld()->SaveMapRectToPNG(urlDecode(filePathStdString.c_str()), sourceRect, destSize, imageSize, dim, whichMap);
        }
        
        if(dumpCache)
        {
            //Export is done
            if(GetCraftMasterWorlds()->GetCurrentWorld())
                GetCraftMasterWorlds()->GetCurrentWorld()->UnloadMap();
        }
        
        resultMessage = filePath;
        return true;
        
    } else if (message_name.find(kSaveStringMessageName) == 0) {
        //Export A String
        
        std::string saveMessage = message_name.substr(sizeof(kSaveStringMessageName));
        strncpy(line, saveMessage.c_str(), saveMessage.size()+1);
        
        
        resultMessage = saveMessage;
        
        if (!MCSplitString(filePath, line, false, ',', false))
            return false;
        
        resultMessage = filePath;
        
        if (!MCSplitString(writeOptions, line, false, ',', false))
            return false;
        
        
        std::string filePathStdString(filePath);
        std::string filePathStdStringDecoded = urlDecode(filePathStdString);
        
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
        if(filePathStdStringDecoded[0] == '.')
        {
            filePathStdString = wwwPath;
            filePathStdString += filePathStdStringDecoded.substr(2);
        }
        else
            filePathStdString = filePathStdStringDecoded;
        
        MCCreateDirectory(filePathStdString, wwwPath);
        FILE *f = fopen((char*)filePathStdString.c_str(), writeOptions);;
        if(f)
        {
            if(filePathStdString.substr(filePathStdString.size()-3)== "png")
            {
                size_t decodedBufferSize=0;
                std::string line_str(line);
                std::string tmp4 = base64::decode_into<std::string>(line_str);
                decodedBufferSize = strlen(tmp4.c_str());
                if(decodedBufferSize)
                {
                    fwrite(tmp4.data(),1,decodedBufferSize+1,f);
                }
            }
            else
            {
                fprintf(f,"%s\n",line);
            }
            fflush(f);
            fclose(f);
            
        }
        return true;
        
    } else if (message_name.find(kConvertModelMessageName) == 0) {
        //Copy a file
        std::string saveMessage = message_name.substr(sizeof(kConvertModelMessageName));
        strncpy(line, saveMessage.c_str(), saveMessage.size()+1);
        
        if (!MCSplitString(filePath, line, false, ',', false))
            return false;
        
        
        if (!MCSplitString(filePath2, line, false, ',', false))
            return false;
        
        std::string srcPath = std::string(filePath);
        std::string destPath = std::string(filePath2);
        
        GetCraftMaster3D()->Convert3DFile(srcPath,destPath);
        
        resultMessage = destPath;
        return true;
        
    } else if (message_name.find(kDuplicate3DModelMessageName) == 0) {
        //Copy a file
        std::string saveMessage = message_name.substr(sizeof(kDuplicate3DModelMessageName));
        strncpy(line, saveMessage.c_str(), saveMessage.size()+1);
        
        if (!MCSplitString(filePath, line, false, ',', false))
            return false;
        
        
        if (!MCSplitString(filePath2, line, false, ',', false))
            return false;
        
        std::string sourceFolderPath = std::string("./Data/3D/") + std::string(filePath);
        resultMessage = GetCraftMaster3D()->Duplicate3DModel(filePath,filePath2,sourceFolderPath);
        return true;
        
    } else if (message_name.find(kSaveStructureMessageName) == 0) {
        //Copy a file
        std::string saveMessage = message_name.substr(sizeof(kSaveStructureMessageName));
        strncpy(line, saveMessage.c_str(), saveMessage.size()+1);
        
        if (!MCSplitString(filePath, line, false, ',', false))
            return false;
        
        
        if (!MCSplitString(filePath2, line, false, ',', false))
            return false;
        
        //TODO: won't work in folder not in root
        std::string modelFolderPath("./Data/3D/");
        std::string modelDestFolderPath = modelFolderPath + filePath;
        std::string assetName = filePath;
        std::string fileName = assetName.substr(assetName.find_last_of("\\/")+1) + ".schematic";
        
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
        
        std::string schematicPath = wwwPath + modelDestFolderPath.substr(2) + "/" + fileName;
        
        MCSchematic schematic;
        schematic.Load(schematicPath);
        
        std::string separator = "/";
#if WIN32
        separator = "\\";
#endif
        
        std::string commandPath = modelDestFolderPath + separator + assetName.substr(assetName.find_last_of("\\/")+1) + ".nbt";
        std::string commandString;
        
        schematic.SaveStructure(commandPath, commandString, -1);
        
        //filePath is partial path to structure file
        //filePath2 is name of minecraft save folder
        CopyStructureFiles(filePath,filePath2);
        
        resultMessage = filePath;
        return true;
        
    } else if (message_name.find(kCopyFileMessageName) == 0) {
        //Copy a file
        std::string saveMessage = message_name.substr(sizeof(kCopyFileMessageName));
        strncpy(line, saveMessage.c_str(), saveMessage.size()+1);
        
        if (!MCSplitString(filePath, line, false, ',', false))
            return false;
        
        
        if (!MCSplitString(filePath2, line, false, ',', false))
            return false;
        
        
        CopyFileOrDirectory(filePath,filePath2);
        
        std::string fp2(filePath2);
        std::string zipPath = fp2 + ".zip";
        
        std::vector<std::string> zipFilePaths;
        std::string aFilePath(filePath);
        zipFilePaths.push_back(aFilePath);
        
        resultMessage = filePath;
        return true;
        
    } else if (message_name.find(kAddToZipMessageName) == 0) {
        //Copy a file
        std::string filePathLocal = message_name.substr(sizeof(kAddToZipMessageName));
        gFilesToZip.push_back(filePathLocal);
        resultMessage = filePathLocal;
        return true;
    } else if (message_name.find(kFillMessageName) == 0) {
        std::string fillString = message_name.substr(sizeof(kFillMessageName));
        MC3DIntPoint p1;
        MC3DIntPoint p2;
        std::string blockName;
        
        std::vector<std::string> fillCommands = MCSplitStringSTD(fillString,',');
        p1.x=atoi(fillCommands[0].c_str());
        p1.y=atoi(fillCommands[1].c_str());
        p1.z=atoi(fillCommands[2].c_str());
        p2.x=atoi(fillCommands[3].c_str());
        p2.y=atoi(fillCommands[4].c_str());
        p2.z=atoi(fillCommands[5].c_str());
        blockName = fillCommands[6];
        
        resultMessage = GetCraftMasterWorlds()->Fill(p1,p2,blockName);
        return true;
        
    } else if (message_name.find(kSendCommandMessageName) == 0) {
        std::string command = message_name.substr(sizeof(kSendCommandMessageName));
        //		GetCraftMasterServers()->SendCommand((char*)command.c_str());
        resultMessage = command;
        return true;
    } else if (message_name.find(kOpenFinderMessageName) == 0) {
        std::string whichAsset = message_name.substr(sizeof(kOpenFinderMessageName));
        
        if(whichAsset == "Schematics")
            OpenFinderWindow("./Data/Schematics");
        else if(whichAsset == "3D")
            OpenFinderWindow("./Data/3D");
        else if(whichAsset == "Palettes")
        {
            MCCreateDirectory("./Data/Palettes/User Defined");
            OpenFinderWindow("./Data/Palettes/User Defined");
        }
        else if(whichAsset == "Worlds")
        {
            std::string minecraftSavePath;
            GetMinecraftSavesPath(minecraftSavePath);
            OpenFinderWindow(minecraftSavePath);
        }
        else if(whichAsset == "Structures")
        {
            std::string minecraftSavePath;
            GetMinecraftSavesPath(minecraftSavePath);
            minecraftSavePath += GetCraftMasterWorlds()->GetCurrentWorldName();
            minecraftSavePath += "/structure/";
            OpenFinderWindow(minecraftSavePath);
        }
        
        resultMessage = whichAsset;
        return true;
        
    } else if (message_name.find(kUnZipMessageName) == 0) {
        std::string unzipParams = message_name.substr(sizeof(kUnZipMessageName));
        
        std::vector<std::string> unzipPaths = MCSplitStringSTD(unzipParams,',');
        
        MCUnzip(unzipPaths[0], unzipPaths[1], "class");
        
        std::string json;
        GetDirectoryListingAsJSON(unzipPaths[1], json);
        
        resultMessage = json;
        return true;
    } else if (message_name.find(kWriteZipMessageName) == 0) {
        std::string filePathZip = message_name.substr(sizeof(kWriteZipMessageName));
        
        std::string rootPath("");
        MCZip(filePathZip, gFilesToZip,rootPath);
        
        gFilesToZip.clear();
        resultMessage = filePathZip;
        return true;
        
    } else if (message_name.find(kZipFolderMessageName) == 0) {
        
        std::string saveMessage = message_name.substr(sizeof(kZipFolderMessageName));
        strncpy(line, saveMessage.c_str(), saveMessage.size()+1);
        
        if (!MCSplitString(filePath, line, false, ',', false))
            return false;
        
        
        if (!MCSplitString(filePath2, line, false, ',', false))
            return false;
        
        if(!strncmp(filePath,"minecraft://",12))
        {
            std::string minecraftSavePath;
            GetMinecraftSavesPath(minecraftSavePath);
            minecraftSavePath = minecraftSavePath + &filePath[12];
            strcpy(filePath,minecraftSavePath.c_str());
        }
        
        MCZipDirectory(filePath2, filePath);
        
        resultMessage = filePath;
        return true;
        
    } else if (message_name.find(kDownloadFileMessageName) == 0) {
        
        std::string encodedURL = message_name.substr(sizeof(kDownloadFileMessageName));
        
        std::string url = urlDecode(encodedURL);
        
        GetCraftMaster()->DownloadURL(url);
        
        resultMessage = encodedURL;
        return true;
        
    }
    resultMessage = "Error";
    return false;
}


}
