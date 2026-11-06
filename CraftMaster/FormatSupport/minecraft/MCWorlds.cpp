/*

This class manages the user's Worlds
- Import
- Export
- Metadata
- Maps
- Loading
- Current

 */


#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Core/CraftMasterMessageHandler.h"

#include <filesystem>
#include <ctime>
#include <cctype>

#ifndef WIN32
#include <unistd.h>
#include <string>
#include <algorithm>
#endif

#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/FormatSupport/minecraft/MCWorld.h"
#include "CraftMaster/FormatSupport/minecraft/MCBedrockWorld.h"
#include "CraftMaster/Assets/CraftMasterImageLoader.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBTReader.h"
#include "CraftMaster/FormatSupport/minecraft/MCSchematic.h"
#include "CraftMaster/Assets/CraftMasterZip.h"

//JSON
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/rapidjson.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/document.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/filereadstream.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/filewritestream.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/reader.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/writer.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/prettywriter.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/stringbuffer.h"




static std::string MCWorldsGetJSONString(const rapidjson::Value& object,
                                         const char* key,
                                         const std::string& fallback = std::string())
{
    if (!object.IsObject() || !object.HasMember(key) || !object[key].IsString())
        return fallback;

    return object[key].GetString();
}

static int MCWorldsGetJSONInt(const rapidjson::Value& object,
                              const char* key,
                              int fallback = 0)
{
    if (!object.IsObject() || !object.HasMember(key))
        return fallback;

    const rapidjson::Value& value = object[key];
    if (value.IsInt())
        return value.GetInt();

    if (value.IsString())
        return atoi(value.GetString());

    return fallback;
}

static std::string MCWorldsDimensionKey(MCDimension dim)
{
    if (dim == kDimensionNether)
        return "nether";
    if (dim == kDimensionEnd)
        return "end";
    return "overworld";
}

static MCDimension MCWorldsDimensionIDFromKeyOrLabel(const std::string& value)
{
    std::string dimString = value;
    std::transform(dimString.begin(), dimString.end(), dimString.begin(), ::tolower);

    if (dimString == "nether")
        return kDimensionNether;
    if (dimString == "end")
        return kDimensionEnd;
    return kDimensionOverworld;
}

static std::string MCWorldsCurrentTimestampString()
{
    time_t now = time(NULL);
    struct tm timeInfo;
#if WIN32
    localtime_s(&timeInfo, &now);
#else
    localtime_r(&now, &timeInfo);
#endif

    char timestamp[64];
    strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &timeInfo);
    return timestamp;
}

static std::string MCWorldsMapStatusString(bool hasRegionData, bool mapMissing, bool mapDirty)
{
    // Status is about whether a real dimension map is available.
    // Placeholder images still exist on disk, but they must not count as up-to-date maps.
    if (!hasRegionData)
        return "missing";

    if (mapMissing)
        return "missing";

    if (mapDirty)
        return "dirty";

    return "up_to_date";
}

struct MCWorldsJSONDimensionRecord
{
    std::string label;
    std::string path;
    std::string timestamp_map;
    std::string map_status;
    bool has_region_data = false;
    bool map_missing = true;
    bool map_dirty = false;
    bool color_contours_exists = false;
    bool world_map_exists = false;
    bool thumbnail_exists = false;
    bool depth_exists = false;
    bool mapExists = false;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    // map_status is the canonical status string; mapExists is the canonical boolean.
};

struct MCWorldsJSONWorldRecord
{
    std::string name;
    std::string folder_name;
    std::string display_name;
    std::string format;
    std::string world_thumb;
    std::string timestamp;
    std::map<std::string, MCWorldsJSONDimensionRecord> dimensions;
};

/**************************************************

Constructor/Destructor

**************************************************/

CraftMasterWorlds::CraftMasterWorlds()
{
    fWorldsInitialized=false;
    fActiveRenderJob = NULL;
    
}

CraftMasterWorlds::~CraftMasterWorlds()
{
    Terminate();
}

/**************************************************

Initialize/Terminate

**************************************************/
void CraftMasterWorlds::Initialize()
{
    if(fWorldsInitialized)
        Terminate();

    fCurrentWorldName = "";
    fCurrentDimension = kDimensionOverworld;

    fLoadedSnapshot = ReadWorldsJSON();
    if (!fLoadedSnapshot)
    {
        // First run has no persisted inventory to serve. Build it synchronously once
        // so callers still receive a valid world list. Normal launches use the
        // snapshot immediately and refresh it in CraftMaster's background thread.
        ScanForWorldUpdates();
    }

    // Initialization must remain lightweight when a snapshot exists. Map bounds,
    // thumbnails, empty bases, POIs, and rendered map assets are
    // generated lazily for the selected world/dimension.  Walking every world
    // here can take minutes on a clean CraftMaster folder and causes the bridge
    // initialization request to time out even though native rendering continues.

    fWorldsInitialized = true;
    fActiveRenderJob = NULL;
}

void CraftMasterWorlds::Terminate()
{
    fRenderBatchCancelRequested = true;

    MCMapRenderJob* localJob = NULL;
    {
        std::lock_guard<std::mutex> lock(fRenderJobMutex);
        localJob = fActiveRenderJob;
    }

    if (localJob)
        localJob->Cancel();

    if (fRenderBatchThread.joinable())
        fRenderBatchThread.join();


    {
        std::lock_guard<std::mutex> lock(fRenderJobMutex);
        localJob = fActiveRenderJob;
        fActiveRenderJob = NULL;
    }

    if (localJob)
    {
        localJob->Join();
        delete localJob;
    }

    fRenderBatchRunning = false;
    fRenderLaunchPending = false;
    fWorldList.clear();
}

/**************************************************

JSON I/O

**************************************************/
bool CraftMasterWorlds::ReadWorldsJSON()
{
    std::string www;
    GetCraftMasterDataPath(www);
    std::string worldJSONWWW = "Worlds.json";
    std::string worldSavePath = www + worldJSONWWW;

    FILE* pFile = fopen(worldSavePath.c_str(), "rb");
    if(!pFile)
        return false;

    rapidjson::Document jsonDocument;
    char buffer[65536];
    rapidjson::FileReadStream is(pFile, buffer, 65536);
    jsonDocument.ParseStream<0>(is);
    fclose(pFile);

    if (jsonDocument.HasParseError())
    {
        printf("Worlds.json parse error: %u\n", (unsigned)jsonDocument.GetParseError());
        return false;
    }

    if (!jsonDocument.IsObject())
    {
        printf("Worlds.json root is not an object.\n");
        return false;
    }

    if (!jsonDocument.HasMember("worlds") || !jsonDocument["worlds"].IsArray())
    {
        printf("Worlds.json missing 'worlds' array.\n");
        return false;
    }

    const rapidjson::Value& worlds = jsonDocument["worlds"];

    int currentIndex = -1;

    if(jsonDocument.HasMember("current") && jsonDocument["current"].IsInt()) {
        currentIndex = jsonDocument["current"].GetInt();
    } else if(jsonDocument.HasMember("current_world_name") && jsonDocument["current_world_name"].IsString()) {
        fCurrentWorldName = jsonDocument["current_world_name"].GetString();
        if (jsonDocument.HasMember("current_dimension") && jsonDocument["current_dimension"].IsInt())
            fCurrentDimension = (MCDimension)jsonDocument["current_dimension"].GetInt();
    }

    if (jsonDocument.HasMember("current_world_name") && jsonDocument["current_world_name"].IsString())
        fCurrentWorldName = jsonDocument["current_world_name"].GetString();

    if (jsonDocument.HasMember("current_dimension") && jsonDocument["current_dimension"].IsInt())
        fCurrentDimension = (MCDimension)jsonDocument["current_dimension"].GetInt();

    for (rapidjson::SizeType i = 0; i < worlds.Size(); i++)
    {
        const rapidjson::Value& worldObject = worlds[i];
        if (!worldObject.IsObject())
            continue;

        // New canonical shape:
        // one world object with dimensions.overworld/nether/end children.
        if (worldObject.HasMember("dimensions") && worldObject["dimensions"].IsObject())
        {
            std::string worldName = MCWorldsGetJSONString(worldObject, "name");
            if (worldName.empty())
                worldName = MCWorldsGetJSONString(worldObject, "folder_name");
            if (worldName.empty())
                continue;

            std::string format = MCWorldsGetJSONString(worldObject, "format", "java");

            MCWorld *newWorld = fWorldList[worldName];
            if(!newWorld)
            {
                if (format == "bedrock")
                    newWorld = new MCBedrockWorld();
                else
                    newWorld = new MCWorld();

                newWorld->fFormat = (format == "bedrock") ? kMCFormatBedrock : kMCFormatJava;
                fWorldList[worldName] = newWorld;
            }
            newWorld->fName = MCWorldsGetJSONString(worldObject, "display_name", worldName);

            if(currentIndex != -1 && i == (rapidjson::SizeType)currentIndex)
            {
                fCurrentWorldName = worldName;
            }

            const rapidjson::Value& dimensions = worldObject["dimensions"];
            for (rapidjson::Value::ConstMemberIterator dimIt = dimensions.MemberBegin();
                 dimIt != dimensions.MemberEnd();
                 ++dimIt)
            {
                if (!dimIt->value.IsObject())
                    continue;

                std::string dimensionString = dimIt->name.GetString();
                if (dimIt->value.HasMember("dimension") && dimIt->value["dimension"].IsString())
                    dimensionString = dimIt->value["dimension"].GetString();

                MCDimension dim = MCWorldsDimensionIDFromKeyOrLabel(dimensionString);

                MCRect worldBounds;
                worldBounds.left = MCWorldsGetJSONInt(dimIt->value, "left", 0);
                worldBounds.top = MCWorldsGetJSONInt(dimIt->value, "top", 0);
                worldBounds.right = MCWorldsGetJSONInt(dimIt->value, "right", 0);
                worldBounds.bottom = MCWorldsGetJSONInt(dimIt->value, "bottom", 0);

                if(worldBounds.left == 0 &&
                   worldBounds.top == 0 &&
                   worldBounds.right == 0 &&
                   worldBounds.bottom == 0)
                {
                    std::string worldPath;
                    if (ResolveWorldFolderPath(worldName, format, worldPath))
                    {
                        newWorld->LoadLevel((char*)worldPath.c_str(), worldName, dim);
                        newWorld->CalculateWorldBounds(worldBounds, dim, worldName);
                    }
                }

                newWorld->SetMapBounds(worldBounds, dim);
            }

            continue;
        }

        // Backward-compatible legacy shape:
        // one flat entry per world + dimension.
        if (!worldObject.HasMember("name") || !worldObject["name"].IsString() ||
            !worldObject.HasMember("dimension") || !worldObject["dimension"].IsString())
        {
            continue;
        }

        std::string worldName = worldObject["name"].GetString();
        std::string dimensionString = worldObject["dimension"].GetString();
        MCDimension dim = GetDimensionID(dimensionString);

        std::string format = "java";
        if (worldObject.HasMember("format") && worldObject["format"].IsString())
            format = worldObject["format"].GetString();

        MCWorld *newWorld = fWorldList[worldName];
        if(!newWorld)
        {
            if (format == "bedrock")
                newWorld = new MCBedrockWorld();
            else
                newWorld = new MCWorld();

            newWorld->fFormat = (format == "bedrock") ? kMCFormatBedrock : kMCFormatJava;
            fWorldList[worldName] = newWorld;
        }

        if(currentIndex != -1) {
            if(i == (rapidjson::SizeType)currentIndex)
            {
                fCurrentWorldName = worldName;
                fCurrentDimension = dim;
            }
        }

        MCRect worldBounds;
        worldBounds.left = MCWorldsGetJSONInt(worldObject, "left", 0);
        worldBounds.top = MCWorldsGetJSONInt(worldObject, "top", 0);
        worldBounds.right = MCWorldsGetJSONInt(worldObject, "right", 0);
        worldBounds.bottom = MCWorldsGetJSONInt(worldObject, "bottom", 0);

        if(worldBounds.left == 0 &&
           worldBounds.top == 0 &&
           worldBounds.right == 0 &&
           worldBounds.bottom == 0)
        {
            std::string worldPath;
            if (ResolveWorldFolderPath(worldName, format, worldPath))
            {
                newWorld->LoadLevel((char*)worldPath.c_str(), worldName, dim);
                newWorld->CalculateWorldBounds(worldBounds, dim, worldName);
            }
        }

        newWorld->SetMapBounds(worldBounds, dim);
    }

    return true;
}

bool CraftMasterWorlds::EnsureCurrentMapBaseImageIsUpToDate()
{
    MCWorld* world = GetCurrentWorld();
    if (!world)
        return false;
    
    
    std::string dimensionName;
    GetDimensionName(GetCurrentDimension(), dimensionName);

    std::string mapPathPartial, mapNamePart;
    GetMapPNGPath(fCurrentWorldName, GetCurrentDimension(), mapPathPartial, mapNamePart);

    std::string worldMapPath = mapPathPartial + " World Map.png";
    std::string statePath = mapPathPartial + " Map State.txt";

    std::string separator("/");
#if WIN32
    separator = "\\";
#endif
    std::string folderPath = worldMapPath.substr(0, worldMapPath.find_last_of(separator));
    MCCreateDirectory(folderPath);

    std::string format = (world->fFormat == kMCFormatBedrock) ? "bedrock" : "java";
    std::string worldPath = world->fWorldFolderPath;
    if (worldPath == "")
    {
        if (!ResolveWorldFolderPath(fCurrentWorldName, format, worldPath))
        {
            MCLog("ResolveWorldFolderPath failed while checking map staleness.", statePath);
            return false;
        }
    }

    if (world->LoadLevel((char*)worldPath.c_str(), fCurrentWorldName, GetCurrentDimension()))
    {
        MCLog("LoadLevel failed while checking map staleness.", statePath);
        return false;
    }

    MCRect actualBounds(0,0,0,0);
    world->CalculateWorldBounds(actualBounds, GetCurrentDimension(), fCurrentWorldName);

    MCRect storedBounds(0,0,0,0);
    world->GetMapBounds(storedBounds, GetCurrentDimension(), fCurrentWorldName);

    const bool storedMismatch = !MCBoundsEqual(storedBounds, actualBounds);
    const bool mapMissing = !FileExists(worldMapPath);

    bool imageBoundsMismatch = false;
    if (!mapMissing)
    {
        long pngW = 0;
        long pngH = 0;
        if (!MCReadPNGSizeQuick(worldMapPath, pngW, pngH))
        {
            imageBoundsMismatch = true;
        }
        else
        {
            const long expectedW = actualBounds.right - actualBounds.left;
            const long expectedH = actualBounds.bottom - actualBounds.top;
            imageBoundsMismatch = (pngW != expectedW || pngH != expectedH);
        }
    }

    const bool isDirty = storedMismatch || mapMissing || imageBoundsMismatch;

    if (!isDirty)
    {
        world->SetMapBounds(actualBounds, GetCurrentDimension());
        return false;
    }

    MCLog("Map marked dirty. Clearing output folder.", statePath);
    RemoveFileOrDirectory(folderPath);
    MCCreateDirectory(folderPath);

    world->SetMapBounds(actualBounds, GetCurrentDimension());

    if (!world->WriteEmptyWorldMapPNG(worldMapPath, GetCurrentDimension()))
    {
        MCLog("Failed to write empty world map base image.", statePath);
        return false;
    }

    MCLog("Empty world map base image written.", statePath);
    WriteWorldsJSON();
    return true;
}
bool CraftMasterWorlds::ScanForWorldUpdates()
{
    size_t oldCount = fWorldList.size();

    bool success = WriteWorldsJSON();
    if (!success)
        return false;

    // Do not clear and reread immediately.
    // The in-memory world list is already the live source of truth for this run.
    // Worlds.json is just a persisted snapshot.

    return oldCount != fWorldList.size();
}
void CraftMasterWorlds::GetMinecraftBedrockWorldRoots(std::vector<std::string> &worldRoots)
{
    worldRoots.clear();

#if WIN32
    std::string userPath;
    GetUserFolderPath(userPath);

    std::string bedrockUsersRoot = userPath + "AppData\\Roaming\\Minecraft Bedrock\\Users\\";
    if (IsDirectory(bedrockUsersRoot))
    {
        std::vector<std::string> userIDs;
        GetDirectoryListing(bedrockUsersRoot, userIDs, true);

        for (size_t i = 0; i < userIDs.size(); ++i)
        {
            std::string worldsPath =
                bedrockUsersRoot + userIDs[i] + "\\games\\com.mojang\\minecraftWorlds\\";
            if (IsDirectory(worldsPath))
                worldRoots.push_back(worldsPath);
        }
    }

    std::string sharedWorlds =
        userPath + "AppData\\Roaming\\Minecraft Bedrock\\Shared\\games\\com.mojang\\minecraftWorlds\\";
    if (IsDirectory(sharedWorlds))
        worldRoots.push_back(sharedWorlds);

    std::string eduPath =
        userPath + "AppData\\Roaming\\Minecraft Education Edition\\games\\com.mojang\\minecraftWorlds\\";
    if (IsDirectory(eduPath))
        worldRoots.push_back(eduPath);

    std::string packagesPath = userPath + "AppData\\Local\\Packages\\";
    if (IsDirectory(packagesPath))
    {
        std::vector<std::string> packageFolders;
        GetDirectoryListing(packagesPath, packageFolders, true);

        for (size_t i = 0; i < packageFolders.size(); ++i)
        {
            const std::string &packageName = packageFolders[i];

            if (packageName.find("Microsoft.MinecraftUWP_") == 0 ||
                packageName.find("Microsoft.MinecraftEducationEdition") == 0)
            {
                std::string worldsPath =
                    packagesPath + packageName +
                    "\\LocalState\\games\\com.mojang\\minecraftWorlds\\";
                if (IsDirectory(worldsPath))
                    worldRoots.push_back(worldsPath);
            }
        }
    }
#else
    std::string userPath;
    GetUserFolderPath(userPath);

    std::string macUsersRoot =
        userPath + "Library/Application Support/minecraftpe/Users/";
    if (IsDirectory(macUsersRoot))
    {
        std::vector<std::string> userIDs;
        GetDirectoryListing(macUsersRoot, userIDs, true);

        for (size_t i = 0; i < userIDs.size(); ++i)
        {
            std::string worldsPath =
                macUsersRoot + userIDs[i] + "/games/com.mojang/minecraftWorlds/";
            if (IsDirectory(worldsPath))
                worldRoots.push_back(worldsPath);
        }
    }

    std::string macSharedWorlds =
        userPath + "Library/Application Support/minecraftpe/Shared/games/com.mojang/minecraftWorlds/";
    if (IsDirectory(macSharedWorlds))
        worldRoots.push_back(macSharedWorlds);

    std::string macDirectWorlds =
        userPath + "Library/Application Support/minecraftpe/games/com.mojang/minecraftWorlds/";
    if (IsDirectory(macDirectWorlds))
        worldRoots.push_back(macDirectWorlds);

    std::string altMacWorlds =
        userPath + "Library/Application Support/com.mojang/minecraftWorlds/";
    if (IsDirectory(altMacWorlds))
        worldRoots.push_back(altMacWorlds);
#endif

    std::sort(worldRoots.begin(), worldRoots.end());
    worldRoots.erase(std::unique(worldRoots.begin(), worldRoots.end()), worldRoots.end());
}
bool CraftMasterWorlds::IsMinecraftBedrockWorldFolder(const std::string &worldFolderPath)
{
#if WIN32
    std::string dbPath = worldFolderPath + "\\db";
    std::string levelDatPath = worldFolderPath + "\\level.dat";
#else
    std::string dbPath = worldFolderPath + "/db";
    std::string levelDatPath = worldFolderPath + "/level.dat";
#endif

    return IsDirectory(dbPath) && FileExists(levelDatPath);
}
bool CraftMasterWorlds::GetBedrockWorldDisplayName(const std::string& worldFolderPath, std::string& outName)
{
    outName = "";

#if WIN32
    std::string levelNamePath = worldFolderPath + "\\levelname.txt";
#else
    std::string levelNamePath = worldFolderPath + "/levelname.txt";
#endif

    FILE* f = fopen(levelNamePath.c_str(), "rb");
    if (!f)
        return false;

    char buffer[2048];
    size_t bytesRead = fread(buffer, 1, sizeof(buffer) - 1, f);
    fclose(f);

    buffer[bytesRead] = 0;
    outName = buffer;

    while (!outName.empty() &&
           (outName.back() == '\r' || outName.back() == '\n'))
    {
        outName.pop_back();
    }

    return !outName.empty();
}

static bool GetJavaWorldDisplayName(const std::string& worldFolderPath,
                                    const std::string& folderName,
                                    std::string& outName)
{
    outName = folderName;

    MCWorld tempWorld;
    if (tempWorld.LoadLevel((char*)worldFolderPath.c_str(), folderName, kDimensionOverworld) != 0)
        return false;

    if (!tempWorld.fName.empty())
    {
        outName = tempWorld.fName;
        return true;
    }

    return !outName.empty();
}

static bool CopyCraftMasterWorldThumbnail(const std::string& worldFolderPath,
                                          const std::string& outputWorldFolderName,
                                          bool isBedrock,
                                          std::string& outRelativePath)
{
    outRelativePath.clear();
    if (worldFolderPath.empty() || outputWorldFolderName.empty())
        return false;

    std::string separator = "/";
#if WIN32
    separator = "\\";
#endif

    std::string sourcePath = worldFolderPath + separator + (isBedrock ? "world_icon.jpeg" : "icon.png");
    if (!FileExists(sourcePath))
        return false;

    std::string craftMasterDataPath;
    GetCraftMasterDataPath(craftMasterDataPath);

    std::string mapsRoot = craftMasterDataPath + "Maps" + separator;
    MCCreateDirectory(mapsRoot);

    std::string worldThumbFolder = mapsRoot + outputWorldFolderName + separator;
    MCCreateDirectory(worldThumbFolder);

    std::string fileName = isBedrock ? "World Icon.jpeg" : "World Icon.png";
    std::string destPath = worldThumbFolder + fileName;

    CopyFileOrDirectory(sourcePath, destPath);

    outRelativePath = outputWorldFolderName + "/" + fileName;
    return FileExists(destPath);
}

static bool FindCraftMasterMapThumbnailForWorld(const std::string& outputWorldFolderName,
                                                std::string& outRelativePath)
{
    outRelativePath.clear();
    if (outputWorldFolderName.empty())
        return false;

    for (MCDimension dim = kDimensionOverworld; dim <= kDimensionEnd; dim = (MCDimension)(dim + 1))
    {
        std::string dimensionString;
        GetDimensionName(dim, dimensionString);

        std::string thumbPath;
        std::string thumbPart = "Thumbnail";
        GetMapPNGPath(outputWorldFolderName, dim, thumbPath, thumbPart);
        if (!FileExists(thumbPath))
            continue;

        outRelativePath = outputWorldFolderName + "/" + dimensionString + "/" + outputWorldFolderName + " Thumbnail.png";
        return true;
    }

    return false;
}

bool CraftMasterWorlds::ResolveWorldFolderPath(const std::string& worldName,
                                               const std::string& format,
                                               std::string& outWorldPath)
{
    outWorldPath.clear();

    if (format == "bedrock")
    {
        std::vector<std::string> bedrockRoots;
        GetMinecraftBedrockWorldRoots(bedrockRoots);

        for (size_t r = 0; r < bedrockRoots.size(); ++r)
        {
            std::vector<std::string> worldFolders;
            GetDirectoryListing(bedrockRoots[r], worldFolders, true);

            for (size_t i = 0; i < worldFolders.size(); ++i)
            {
                std::string fullWorldPath = bedrockRoots[r] + worldFolders[i];
                if (!IsMinecraftBedrockWorldFolder(fullWorldPath))
                    continue;

                std::string displayName;
                if (GetBedrockWorldDisplayName(fullWorldPath, displayName) && displayName == worldName)
                {
                    outWorldPath = fullWorldPath;
                    return true;
                }
            }
        }
        return false;
    }

    std::string minecraftSavesPath;
    GetMinecraftSavesPath(minecraftSavesPath);

    std::vector<std::string> savedWorlds;
    GetDirectoryListing(minecraftSavesPath, savedWorlds, true);

    for (size_t i = 0; i < savedWorlds.size(); ++i)
    {
        if (savedWorlds[i] == worldName)
        {
            outWorldPath = minecraftSavesPath + savedWorlds[i];
            return true;
        }
    }

    return false;
}

bool CraftMasterWorlds::WriteWorldsJSON()
{
    std::string worldJSONWWWFolder;
    GetCraftMasterDataPath(worldJSONWWWFolder);
    std::string separator = "/";
#if WIN32
    separator = "\\";
#endif
    std::string worldSavePath = worldJSONWWWFolder;
    std::string minecraftWorldsJSONFile("Worlds.json");
    std::string finalPath = worldSavePath + minecraftWorldsJSONFile;
    std::string minecraftWorldsJSONPath = finalPath + ".tmp";
    printf("WriteWorldsJSON %s\n", worldSavePath.c_str());
    try {
        MCCreateDirectory(worldSavePath);

        std::vector<std::string> worldOrder;
        std::map<std::string, MCWorldsJSONWorldRecord> worldRecords;
        int currentWorldIndex = 0;
        int counter = 0;
        std::string currentMod;

        // -------------------------------------------------------------------------
        // Java worlds
        // -------------------------------------------------------------------------
        std::string minecraftSavePath;
        GetMinecraftSavesPath(minecraftSavePath);

        std::vector<std::string> dirNames;
        if (GetDirectoryListing(minecraftSavePath, dirNames, true))
        {
            return 0;
        }

        std::sort(dirNames.begin(), dirNames.end(), [minecraftSavePath](const std::string& a, const std::string& b) {
            std::string path_a = minecraftSavePath + a;
            std::string path_b = minecraftSavePath + b;
            auto ftime_a = std::filesystem::last_write_time(path_a);
            auto ftime_b = std::filesystem::last_write_time(path_b);
            return ftime_a > ftime_b;
        });

        for (int i = 0; i < (int)dirNames.size(); i++)
        {
            std::string worldFolderPath = minecraftSavePath + dirNames[i];
            std::string levelPath = worldFolderPath + separator + "level.dat";

            // The Java saves directory can contain export targets, temporary
            // folders, and other non-world directories.  Those must never be
            // published to Forge as selectable CraftMaster worlds.  A Java
            // world is authoritative only when its level.dat exists.
            if (!FileExists(levelPath))
            {
                printf("[CraftMasterWorlds] skipping non-world Java saves folder: '%s' path='%s' (level.dat missing)\n",
                       dirNames[i].c_str(), worldFolderPath.c_str());
                continue;
            }

            std::string displayName = dirNames[i];
            GetJavaWorldDisplayName(worldFolderPath, dirNames[i], displayName);

            std::string worldThumbPath;
            CopyCraftMasterWorldThumbnail(worldFolderPath, dirNames[i], false, worldThumbPath);
            if (worldThumbPath.empty())
                FindCraftMasterMapThumbnailForWorld(dirNames[i], worldThumbPath);

            std::string modDate = GetModDateString(levelPath);

            if (worldRecords.find(dirNames[i]) == worldRecords.end())
                worldOrder.push_back(dirNames[i]);

            MCWorldsJSONWorldRecord& worldRecord = worldRecords[dirNames[i]];
            worldRecord.name = dirNames[i];
            worldRecord.folder_name = dirNames[i];
            worldRecord.display_name = displayName;
            worldRecord.format = "java";
            worldRecord.world_thumb = worldThumbPath;
            worldRecord.timestamp = modDate;

            if (fCurrentWorldName == "")
            {
                if (currentMod == "" || modDate > currentMod)
                {
                    currentMod = modDate;
                    currentWorldIndex = counter;
                }
            }
            else if (dirNames[i] == fCurrentWorldName)
            {
                currentWorldIndex = counter;
            }

            if (!fWorldList[dirNames[i]])
            {
                MCWorld *newWorld = new MCWorld();
                newWorld->fFormat = kMCFormatJava;
                fWorldList[dirNames[i]] = newWorld;
            }
            fWorldList[dirNames[i]]->fName = displayName;
            fWorldList[dirNames[i]]->fWorldFolderPath = worldFolderPath;

            for (MCDimension dim = kDimensionOverworld; dim <= kDimensionEnd; dim = (MCDimension)(dim + 1))
            {
                std::string regionPartialPath;
                GetJavaRegionPath(dim, regionPartialPath);

                std::string regionFolderPath = worldFolderPath + separator + regionPartialPath + separator;
                std::vector<std::string> regions;
                GetDirectoryListing(regionFolderPath, regions);

                std::string dimensionString;
                GetDimensionName(dim, dimensionString);

                std::string colorContoursPath;
                std::string modDateMap = "NA";
                std::string blockIDAddition = "Color Contours";
                GetMapPNGPath(dirNames[i], dim, colorContoursPath, blockIDAddition);
                if (FileExists(colorContoursPath))
                    modDateMap = GetModDateString(colorContoursPath);

                std::string worldMapPath;
                std::string worldMapAddition = "World Map";
                GetMapPNGPath(dirNames[i], dim, worldMapPath, worldMapAddition);

                std::string thumbnailPath;
                std::string thumbnailAddition = "Thumbnail";
                GetMapPNGPath(dirNames[i], dim, thumbnailPath, thumbnailAddition);

                std::string depthPath;
                std::string depthAddition = "Depth";
                GetMapPNGPath(dirNames[i], dim, depthPath, depthAddition);

                bool colorContoursExists = FileExists(colorContoursPath);
                bool worldMapExists = FileExists(worldMapPath);
                bool thumbnailExists = FileExists(thumbnailPath);
                bool depthExists = FileExists(depthPath);

                std::string outputFolderPath = dirNames[i] + separator + dimensionString + separator;

                MCRect worldBounds(0,0,0,0);
                fWorldList[dirNames[i]]->GetMapBounds(worldBounds, dim, dirNames[i]);
                fWorldList[dirNames[i]]->fPath = outputFolderPath;

                bool hasRegionData = regions.size() > 0;
                bool mapMissing = !colorContoursExists || !worldMapExists || !thumbnailExists;
                bool mapDirty = false;
                if (hasRegionData && !mapMissing)
                {
                    if (modDateMap != "NA" && modDate > modDateMap)
                        mapDirty = true;

                    long pngWidth = 0;
                    long pngHeight = 0;
                    if (!MCReadPNGSizeQuick(worldMapPath, pngWidth, pngHeight))
                    {
                        mapDirty = true;
                    }
                    else if (worldBounds.right > worldBounds.left && worldBounds.bottom > worldBounds.top)
                    {
                        const long expectedWidth = worldBounds.right - worldBounds.left;
                        const long expectedHeight = worldBounds.bottom - worldBounds.top;
                        if (pngWidth != expectedWidth || pngHeight != expectedHeight)
                            mapDirty = true;
                    }
                }

                MCWorldsJSONDimensionRecord dimensionRecord;
                dimensionRecord.label = dimensionString;
                dimensionRecord.path = outputFolderPath;
                dimensionRecord.timestamp_map = modDateMap;
                dimensionRecord.has_region_data = hasRegionData;
                dimensionRecord.map_missing = mapMissing || !hasRegionData;
                dimensionRecord.map_dirty = mapDirty;
                dimensionRecord.map_status = MCWorldsMapStatusString(hasRegionData, mapMissing, mapDirty);
                dimensionRecord.color_contours_exists = colorContoursExists;
                dimensionRecord.world_map_exists = worldMapExists;
                dimensionRecord.thumbnail_exists = thumbnailExists;
                dimensionRecord.depth_exists = depthExists;
                dimensionRecord.mapExists = !dimensionRecord.map_missing;
                dimensionRecord.left = (int)worldBounds.left;
                dimensionRecord.top = (int)worldBounds.top;
                dimensionRecord.right = (int)worldBounds.right;
                dimensionRecord.bottom = (int)worldBounds.bottom;

                
                worldRecord.dimensions[MCWorldsDimensionKey(dim)] = dimensionRecord;
            }

            counter++;
        }

        // -------------------------------------------------------------------------
        // Bedrock worlds
        // -------------------------------------------------------------------------
        std::vector<std::string> bedrockRoots;
        GetMinecraftBedrockWorldRoots(bedrockRoots);

        for (size_t r = 0; r < bedrockRoots.size(); ++r)
        {
            std::vector<std::string> worldFolders;
            GetDirectoryListing(bedrockRoots[r], worldFolders, true);

            for (size_t i = 0; i < worldFolders.size(); ++i)
            {
                std::string fullWorldPath = bedrockRoots[r] + worldFolders[i];
                if (!IsMinecraftBedrockWorldFolder(fullWorldPath))
                    continue;

                const std::string storageName = worldFolders[i];
                std::string displayName = storageName;
                GetBedrockWorldDisplayName(fullWorldPath, displayName);

                std::string worldThumbPath;
                CopyCraftMasterWorldThumbnail(fullWorldPath, storageName, true, worldThumbPath);
                if (worldThumbPath.empty())
                    FindCraftMasterMapThumbnailForWorld(storageName, worldThumbPath);

                // The physical Bedrock folder name is the canonical identity used by
                // Worlds.json, Forge commands, generated-map folders, and native lookup.
                // The level name is presentation metadata only.
                MCWorld *world = fWorldList[storageName];
                if (!world)
                {
                    world = new MCBedrockWorld();
                    world->fName = displayName;
                    world->fFormat = kMCFormatBedrock;
                    fWorldList[storageName] = world;
                }
                else
                {
                    world->fName = displayName;
                }
                world->fWorldFolderPath = fullWorldPath;

                world->LoadLevel((char*)fullWorldPath.c_str(), storageName, kDimensionOverworld);

                std::string levelPath = fullWorldPath + separator + "level.dat";
                std::string modDate = FileExists(levelPath) ? GetModDateString(levelPath) : MCWorldsCurrentTimestampString();

                if (worldRecords.find(storageName) == worldRecords.end())
                    worldOrder.push_back(storageName);

                MCWorldsJSONWorldRecord& worldRecord = worldRecords[storageName];
                worldRecord.name = storageName;
                worldRecord.folder_name = storageName;
                worldRecord.display_name = displayName;
                worldRecord.format = "bedrock";
                worldRecord.world_thumb = worldThumbPath;
                worldRecord.timestamp = modDate;

                if (fCurrentWorldName == storageName)
                    currentWorldIndex = counter;

                for (MCDimension dim = kDimensionOverworld; dim <= kDimensionEnd; dim = (MCDimension)(dim + 1))
                {
                    std::string dimensionString;
                    GetDimensionName(dim, dimensionString);

                    MCRect worldBounds(0,0,0,0);
                    if (dim == kDimensionOverworld)
                    {
                        world->CalculateWorldBounds(worldBounds, dim, storageName);
                        world->SetMapBounds(worldBounds, dim);
                    }
                    else
                    {
                        world->GetMapBounds(worldBounds, dim, storageName);
                    }

                    std::string outputFolderPath = storageName + separator + dimensionString + separator;
                    world->fPath = outputFolderPath;

                    std::string colorContoursPath;
                    std::string modDateMap = "NA";
                    std::string blockIDAddition = "Color Contours";
                    GetMapPNGPath(storageName, dim, colorContoursPath, blockIDAddition);
                    if (FileExists(colorContoursPath))
                        modDateMap = GetModDateString(colorContoursPath);

                    std::string worldMapPath;
                    std::string worldMapAddition = "World Map";
                    GetMapPNGPath(storageName, dim, worldMapPath, worldMapAddition);

                    std::string thumbnailPath;
                    std::string thumbnailAddition = "Thumbnail";
                    GetMapPNGPath(storageName, dim, thumbnailPath, thumbnailAddition);

                    std::string depthPath;
                    std::string depthAddition = "Depth";
                    GetMapPNGPath(storageName, dim, depthPath, depthAddition);

                    bool colorContoursExists = FileExists(colorContoursPath);
                    bool worldMapExists = FileExists(worldMapPath);
                    bool thumbnailExists = FileExists(thumbnailPath);
                    bool depthExists = FileExists(depthPath);

                    bool hasRegionData = (dim == kDimensionOverworld && worldBounds.right > worldBounds.left && worldBounds.bottom > worldBounds.top);
                    bool mapMissing = !colorContoursExists || !worldMapExists || !thumbnailExists;
                    bool mapDirty = false;
                    if (hasRegionData && !mapMissing)
                    {
                        if (modDateMap != "NA" && modDate > modDateMap)
                            mapDirty = true;

                        long pngWidth = 0;
                        long pngHeight = 0;
                        if (!MCReadPNGSizeQuick(worldMapPath, pngWidth, pngHeight))
                        {
                            mapDirty = true;
                        }
                        else if (worldBounds.right > worldBounds.left && worldBounds.bottom > worldBounds.top)
                        {
                            const long expectedWidth = worldBounds.right - worldBounds.left;
                            const long expectedHeight = worldBounds.bottom - worldBounds.top;
                            if (pngWidth != expectedWidth || pngHeight != expectedHeight)
                                mapDirty = true;
                        }
                    }

                    MCWorldsJSONDimensionRecord dimensionRecord;
                    dimensionRecord.label = dimensionString;
                    dimensionRecord.path = outputFolderPath;
                    dimensionRecord.timestamp_map = modDateMap;
                    dimensionRecord.has_region_data = hasRegionData;
                    dimensionRecord.map_missing = mapMissing || !hasRegionData;
                    dimensionRecord.map_dirty = mapDirty;
                    dimensionRecord.map_status = MCWorldsMapStatusString(hasRegionData, mapMissing, mapDirty);
                    dimensionRecord.color_contours_exists = colorContoursExists;
                    dimensionRecord.world_map_exists = worldMapExists;
                    dimensionRecord.thumbnail_exists = thumbnailExists;
                    dimensionRecord.depth_exists = depthExists;
                    dimensionRecord.mapExists = !dimensionRecord.map_missing;
                    dimensionRecord.left = (int)worldBounds.left;
                    dimensionRecord.top = (int)worldBounds.top;
                    dimensionRecord.right = (int)worldBounds.right;
                    dimensionRecord.bottom = (int)worldBounds.bottom;
                    worldRecord.dimensions[MCWorldsDimensionKey(dim)] = dimensionRecord;
                }

                counter++;
            }
        }

        FILE *f = fopen(minecraftWorldsJSONPath.c_str(), "wb");
        if(!f)
        {
            f = fopen(minecraftWorldsJSONPath.c_str(), "wb");
            if(!f)
                return 0;
        }

        fprintf(f, "{\n");
        fprintf(f, "  \"schema_version\": 2,\n");
        fprintf(f, "  \"generated\": \"%s\",\n", JSONEscape(MCWorldsCurrentTimestampString()).c_str());
        fprintf(f, "  \"worlds\": [\n");

        bool foundOne = false;
        for (size_t i = 0; i < worldOrder.size(); ++i)
        {
            const std::string& worldKey = worldOrder[i];
            std::map<std::string, MCWorldsJSONWorldRecord>::iterator worldIt = worldRecords.find(worldKey);
            if (worldIt == worldRecords.end())
                continue;

            MCWorldsJSONWorldRecord& worldRecord = worldIt->second;

            if (foundOne)
                fprintf(f, ",\n");
            foundOne = true;

            fprintf(f, "    {\n");
            fprintf(f, "      \"name\": \"%s\",\n", JSONEscape(worldRecord.name).c_str());
            fprintf(f, "      \"folder_name\": \"%s\",\n", JSONEscape(worldRecord.folder_name).c_str());
            fprintf(f, "      \"display_name\": \"%s\",\n", JSONEscape(worldRecord.display_name).c_str());
            fprintf(f, "      \"format\": \"%s\",\n", JSONEscape(worldRecord.format).c_str());
            fprintf(f, "      \"world_thumb\": \"%s\",\n", JSONEscape(worldRecord.world_thumb).c_str());
            fprintf(f, "      \"timestamp\": \"%s\",\n", JSONEscape(worldRecord.timestamp).c_str());
            fprintf(f, "      \"dimensions\": {\n");

            for (MCDimension dim = kDimensionOverworld; dim <= kDimensionEnd; dim = (MCDimension)(dim + 1))
            {
                std::string key = MCWorldsDimensionKey(dim);
                std::map<std::string, MCWorldsJSONDimensionRecord>::iterator dimIt = worldRecord.dimensions.find(key);

                MCWorldsJSONDimensionRecord dimensionRecord;
                GetDimensionName(dim, dimensionRecord.label);
                if (dimIt != worldRecord.dimensions.end())
                    dimensionRecord = dimIt->second;

                fprintf(f, "        \"%s\": {\n", key.c_str());
                fprintf(f, "          \"dimension\": \"%s\",\n", JSONEscape(dimensionRecord.label).c_str());
                fprintf(f, "          \"path\": \"%s\",\n", JSONEscape(dimensionRecord.path).c_str());
                fprintf(f, "          \"timestamp_map\": \"%s\",\n", JSONEscape(dimensionRecord.timestamp_map).c_str());
                fprintf(f, "          \"map_status\": \"%s\",\n", JSONEscape(dimensionRecord.map_status).c_str());
                fprintf(f, "          \"has_region_data\": %s,\n", dimensionRecord.has_region_data ? "true" : "false");
                fprintf(f, "          \"map_missing\": %s,\n", dimensionRecord.map_missing ? "true" : "false");
                fprintf(f, "          \"map_dirty\": %s,\n", dimensionRecord.map_dirty ? "true" : "false");
                fprintf(f, "          \"color_contours_exists\": %s,\n", dimensionRecord.color_contours_exists ? "true" : "false");
                fprintf(f, "          \"world_map_exists\": %s,\n", dimensionRecord.world_map_exists ? "true" : "false");
                fprintf(f, "          \"thumbnail_exists\": %s,\n", dimensionRecord.thumbnail_exists ? "true" : "false");
                fprintf(f, "          \"depth_exists\": %s,\n", dimensionRecord.depth_exists ? "true" : "false");
                fprintf(f, "          \"mapExists\": %s,\n", dimensionRecord.mapExists ? "true" : "false");
                fprintf(f, "          \"left\": %d,\n", dimensionRecord.left);
                fprintf(f, "          \"top\": %d,\n", dimensionRecord.top);
                fprintf(f, "          \"right\": %d,\n", dimensionRecord.right);
                fprintf(f, "          \"bottom\": %d\n", dimensionRecord.bottom);
                fprintf(f, "        }");
                if (dim != kDimensionEnd)
                    fprintf(f, ",");
                fprintf(f, "\n");
            }

            fprintf(f, "      }\n");
            fprintf(f, "    }");
        }

        if (fCurrentWorldName.empty() && !worldOrder.empty())
        {
            if (currentWorldIndex < 0 || currentWorldIndex >= (int)worldOrder.size())
                currentWorldIndex = 0;
            fCurrentWorldName = worldOrder[(size_t)currentWorldIndex];
            fCurrentDimension = kDimensionOverworld;
            printf("[CraftMasterWorlds] selected default world '%s' dimension=%d\n", fCurrentWorldName.c_str(), (int)fCurrentDimension);
        }
        else if (!fCurrentWorldName.empty() && worldRecords.find(fCurrentWorldName) == worldRecords.end() && !worldOrder.empty())
        {
            printf("[CraftMasterWorlds] current world '%s' no longer exists; selecting '%s'\n", fCurrentWorldName.c_str(), worldOrder[0].c_str());
            fCurrentWorldName = worldOrder[0];
            fCurrentDimension = kDimensionOverworld;
            currentWorldIndex = 0;
        }

        fprintf(f, "\n  ],\n");
        fprintf(f, "  \"current\": %d,\n", currentWorldIndex);
        fprintf(f, "  \"current_world_name\": \"%s\",\n", JSONEscape(fCurrentWorldName).c_str());
        fprintf(f, "  \"current_dimension\": %d\n", (int)fCurrentDimension);
        fprintf(f, "}\n");

        fflush(f);
        fclose(f);
        RemoveFileOrDirectory(finalPath);
        if (rename(minecraftWorldsJSONPath.c_str(), finalPath.c_str()) != 0)
            return 0;

        // Force a content and file-system timestamp change so UI caches see every refresh.
        FILE* touchFile = fopen(finalPath.c_str(), "ab");
        if (touchFile)
        {
            fprintf(touchFile, "\n");
            fflush(touchFile);
            fclose(touchFile);
        }
    } catch (...) {
        return 0;
    }

    return 1;
}

bool CraftMasterWorlds::GetPOIsJSON(std::string jsonPath, rapidjson::Document &poisJSON)
{
    ResolvePath(jsonPath);

    FILE* pFile = fopen(jsonPath.c_str(), "rb");
    if(!pFile)
        return false;

    char buffer[65536];
    rapidjson::FileReadStream is(pFile, buffer, 65536);
    poisJSON.ParseStream<0>(is);
    fclose(pFile);

    if(!poisJSON.IsObject())
        return false;

    return true;
}

/**************************************************

World Loading

**************************************************/

int CraftMasterWorlds::FindWorldID(std::string &worldName, std::vector<std::string> &savedWorlds)
{
	
	for(size_t i=0;i<savedWorlds.size();i++)
	{
		if(savedWorlds[i] == worldName)
			return (int)i;
	}	
	return 0;
}

int CraftMasterWorlds::LoadCurrentMap()
{
    if (IsRenderJobRunning())
    {
        MCLog("LoadCurrentMap blocked: render job is running.");
        return 1;
    }

    return LoadCurrentMapUnlocked();
}

int CraftMasterWorlds::LoadCurrentMapUnlocked()
{
    // This is the internal loader used while a render launch is pending.
    // The public LoadCurrentMap() entry point owns the active-job guard.
    // Checking IsRenderJobRunning() here is incorrect because
    // fRenderLaunchPending is deliberately true before this function is
    // called; doing so silently skips LoadWorld() and launches a worker with
    // an empty region list.
    MCWorld* world = GetCurrentWorld();
    if (!world)
    {
        printf("[CraftMasterWorlds] LoadCurrentMap failed before path resolution: no current world for '%s'\n",
               fCurrentWorldName.c_str());
        return 1;
    }

    std::string dimensionLabel;
    GetDimensionName(fCurrentDimension, dimensionLabel);
    std::string worldPath = world->fWorldFolderPath;
    printf("[CraftMasterWorlds] LoadCurrentMap: world='%s' display='%s' format='%s' dimension='%s' cached_path='%s'\n",
           fCurrentWorldName.c_str(),
           world->fName.c_str(),
           world->fFormat == kMCFormatBedrock ? "bedrock" : "java",
           dimensionLabel.c_str(),
           worldPath.c_str());

    if (worldPath.empty())
    {
        std::string format = (world->fFormat == kMCFormatBedrock) ? "bedrock" : "java";

        if (!ResolveWorldFolderPath(fCurrentWorldName, format, worldPath))
        {
            printf("[CraftMasterWorlds] LoadCurrentMap path resolution failed: world='%s' format='%s'\n",
                   fCurrentWorldName.c_str(), format.c_str());
            return 1;
        }

        world->fWorldFolderPath = worldPath;
    }

    printf("[CraftMasterWorlds] LoadCurrentMap resolved region source: world='%s' dimension='%s' path='%s'\n",
           fCurrentWorldName.c_str(), dimensionLabel.c_str(), worldPath.c_str());
    const int loadResult = world->LoadWorld((char*)worldPath.c_str(), fCurrentWorldName, fCurrentDimension);
    printf("[CraftMasterWorlds] LoadCurrentMap result: world='%s' dimension='%s' result=%d\n",
           fCurrentWorldName.c_str(), dimensionLabel.c_str(), loadResult);
    return loadResult;
}

int CraftMasterWorlds::LoadCurrentLevel()
{
    MCWorld* world = GetCurrentWorld();
    if (!world)
        return 0;

    std::string worldPath = world->fWorldFolderPath;

    if (worldPath.empty())
    {
        std::string format = (world->fFormat == kMCFormatBedrock) ? "bedrock" : "java";

        if (!ResolveWorldFolderPath(fCurrentWorldName, format, worldPath))
            return 1;

        world->fWorldFolderPath = worldPath;
    }

    return world->LoadLevel((char*)worldPath.c_str(), fCurrentWorldName, fCurrentDimension);
}

/**************************************************

Get/Set Current

**************************************************/

void	CraftMasterWorlds::SetCurrentDimension(MCDimension dim)
{
	fCurrentDimension = dim;
}

void    CraftMasterWorlds::SetCurrentWorldAndDimension(std::string worldAndDimension)
{
    const size_t commaLocation = worldAndDimension.find(',');
    std::string requestedWorld = (commaLocation == std::string::npos)
        ? worldAndDimension
        : worldAndDimension.substr(0, commaLocation);

    while (!requestedWorld.empty() && std::isspace((unsigned char)requestedWorld.front()))
        requestedWorld.erase(requestedWorld.begin());
    while (!requestedWorld.empty() && std::isspace((unsigned char)requestedWorld.back()))
        requestedWorld.pop_back();

    std::string canonicalWorld;
    std::map<std::string, MCWorld*>::iterator exact = fWorldList.find(requestedWorld);
    if (exact != fWorldList.end() && exact->second)
    {
        canonicalWorld = exact->first;
    }
    else
    {
        std::string requestedLower = requestedWorld;
        std::transform(requestedLower.begin(), requestedLower.end(), requestedLower.begin(), ::tolower);

        for (std::map<std::string, MCWorld*>::iterator it = fWorldList.begin(); it != fWorldList.end(); ++it)
        {
            if (!it->second)
                continue;

            std::string keyLower = it->first;
            std::transform(keyLower.begin(), keyLower.end(), keyLower.begin(), ::tolower);

            std::string displayLower = it->second->fName;
            std::transform(displayLower.begin(), displayLower.end(), displayLower.begin(), ::tolower);

            if (keyLower == requestedLower || (!displayLower.empty() && displayLower == requestedLower))
            {
                canonicalWorld = it->first;
                break;
            }
        }
    }

    if (canonicalWorld.empty())
    {
        printf("[CraftMasterWorlds] SetCurrentWorld failed: requested='%s' available=[",
               requestedWorld.c_str());
        bool first = true;
        for (std::map<std::string, MCWorld*>::const_iterator it = fWorldList.begin(); it != fWorldList.end(); ++it)
        {
            if (!it->second)
                continue;
            printf("%s'%s'", first ? "" : ", ", it->first.c_str());
            first = false;
        }
        printf("]\n");
        return;
    }

    MCDimension requestedDimension = fCurrentDimension;
    if (commaLocation != std::string::npos)
    {
        std::string dimensionName = worldAndDimension.substr(commaLocation + 1);
        const size_t colonLocation = dimensionName.find(':');
        if (colonLocation != std::string::npos)
            dimensionName = dimensionName.substr(0, colonLocation);
        if (!dimensionName.empty())
            requestedDimension = GetDimensionID(dimensionName);
    }

    fCurrentWorldName = canonicalWorld;
    fCurrentDimension = requestedDimension;

    std::string dimensionLabel;
    GetDimensionName(fCurrentDimension, dimensionLabel);
    MCWorld* selectedWorld = GetCurrentWorld();
    printf("[CraftMasterWorlds] current world selected: requested='%s' canonical='%s' display='%s' dimension='%s' folder='%s'\n",
           requestedWorld.c_str(),
           fCurrentWorldName.c_str(),
           selectedWorld ? selectedWorld->fName.c_str() : "",
           dimensionLabel.c_str(),
           selectedWorld ? selectedWorld->fWorldFolderPath.c_str() : "");

//  GetCraftMasterServers()->UpdateServerForNewCurrentWorld(isConverting);
}

MCWorld *CraftMasterWorlds::GetCurrentWorld()
{
    std::map<std::string, MCWorld*>::iterator it = fWorldList.find(fCurrentWorldName);
    if (it != fWorldList.end() && it->second)
        return it->second;

    printf("[CraftMasterWorlds] GetCurrentWorld failed: requested='%s' available=[",
           fCurrentWorldName.c_str());
    bool first = true;
    for (std::map<std::string, MCWorld*>::const_iterator available = fWorldList.begin();
         available != fWorldList.end(); ++available)
    {
        if (!available->second)
            continue;
        printf("%s'%s'", first ? "" : ", ", available->first.c_str());
        first = false;
    }
    printf("]\n");
    return NULL;
}


/**************************************************

Export

**************************************************/
/*
void CraftMasterWorlds::CopyMapsToDropbox()
{
	std::vector<std::string> dropBoxFolderPaths;
	GetDropboxFolderPaths(dropBoxFolderPaths);
	if(!dropBoxFolderPaths.size())
		return;
		
	std::string minecraftSavesPath;
	GetMinecraftSavesPath(minecraftSavesPath);
	
	std::vector<std::string> savedWorlds;
	GetDirectoryListing(minecraftSavesPath, savedWorlds);
	
	char mapExtensionC[4096];
	sprintf(mapExtensionC, ".png");
	std::string separator("/");
	std::string mapExtension(mapExtensionC);
	
			
			
	for(size_t p=0;p<dropBoxFolderPaths.size(); p++)
	{
		std::string minecraftPath("/Minecraft Maps");
		std::string minecraftDropBoxFolderPath = dropBoxFolderPaths[p] + minecraftPath;
		CreateDirectory(minecraftDropBoxFolderPath);
			
		for(size_t i=0;i<savedWorlds.size();i++)
		{
			for(MCDimension dim=kDimensionOverworld;dim<=kDimensionEnd;dim++)
			{
				std::string dimensionName;
				GetDimensionName(dim,dimensionName);
				
				std::string destMapPath = dropBoxFolderPaths[p] + minecraftPath + separator + savedWorlds[i] + dimensionName + mapExtension;
				std::string sourceMapPath;
				std::string mapExtension("Color Contours");
				GetMapPNGPath(savedWorlds[i], dim, sourceMapPath, mapExtension);
				
				CopyFileOrDirectory(sourceMapPath,destMapPath);
			}
		}
	}	
}

static std::string gSourceFileToCopy;
// Callback executed when the file dialog is dismissed.
class PNGDialogCallback : public CefRunFileDialogCallback {
 public:
  explicit PNGDialogCallback(
      CefRefPtr<CefMessageRouterBrowserSide::Callback> router_callback)
      : router_callback_(router_callback) {
  }

  virtual void OnFileDialogDismissed(
#if WIN32
	  int,
#else
	  CefRefPtr<CefBrowserHost> browser_host,
#endif
      const std::vector<CefString>& file_paths) OVERRIDE {
	if(file_paths.size())  {
		// Send a message back to the render process with the list of file paths.
		std::string outputPath = file_paths[0];
		CopyFileOrDirectory(gSourceFileToCopy,outputPath);
	}
  }

 private:
  CefRefPtr<CefMessageRouterBrowserSide::Callback> router_callback_;
  
  IMPLEMENT_REFCOUNTING(PNGDialogCallback);
};
 
 // Callback executed when the file dialog is dismissed.
 class ImportWorldDialogCallback : public CefRunFileDialogCallback {
  public:
   explicit ImportWorldDialogCallback(
       CefRefPtr<CefMessageRouterBrowserSide::Callback> router_callback)
       : router_callback_(router_callback) {
   }
     virtual void OnFileDialogDismissed(
 #if WIN32
         int,
 #else
         CefRefPtr<CefBrowserHost> browser_host,
 #endif
       const std::vector<CefString>& file_paths) OVERRIDE {
     if(file_paths.size())  {
         // Send a message back to the render process with the list of file paths.
         std::string inputPath = file_paths[0];
         
         if(GetCraftMasterWorlds()->DoWorldImport(inputPath) != "")
         {
             //Tell JS to reload 3D props
             //Send back error
             //Dismiss dialog
             std::string message = "UpdateProperties('Worlds');";
             GetCraftMasterServers()->PushServerMessageToJavaScript(message);
         }
         else
         {
             std::string message2 = "alert('Import failed.  You already have this world.'); UpdateProperties('Worlds');";
             GetCraftMasterServers()->PushServerMessageToJavaScript(message2);
             
         }

     }
   }

  private:
   CefRefPtr<CefMessageRouterBrowserSide::Callback> router_callback_;

   IMPLEMENT_REFCOUNTING(ImportWorldDialogCallback);
 };

 */
std::string CraftMasterWorlds::DoWorldImport(std::string inputPath)
{
    std::string extension = inputPath.substr(inputPath.find_last_of(".")+1);
    std::string separator = "/";
#if WIN32
    separator = "\\";
#endif

    if(!strncmp(extension.c_str(),"zip",3))
    {
        
        //Get the file name
        std::string inputFileNameWExt = inputPath.substr(inputPath.find_last_of("\\/") + 1);
        std::string inputFileName = inputFileNameWExt.substr(0,inputFileNameWExt.find_last_of("."));
    
        //TODO: If it's a zip file uzip and pount inputPath at the level.dat file
        std::string unzipPath;
        std::string wwwPath;
        GetCraftMasterTempPath(wwwPath);
        unzipPath = wwwPath + "Imports" + separator;
		RemoveFileOrDirectory(unzipPath);
        MCCreateDirectory(unzipPath);
		
        std::string skipExtension(".class");
        MCUnzip(inputPath,unzipPath,skipExtension);
        
        inputPath = unzipPath + inputFileName + "/level.dat";
		ResolvePath(inputPath);
    }
    std::string inputFolder = inputPath.substr(0, inputPath.find_last_of("\\/"));
    
    //Get the file name
    std::string inputFolderName = inputFolder.substr(inputFolder.find_last_of("\\/") + 1);
    
    //Get minecraft saves dir
    std::string minecraftSavePath;
    GetMinecraftSavesPath(minecraftSavePath);

    //Construct dest path
    std::string minecraftWorldPath = minecraftSavePath + inputFolderName;
	
    std::string craftMasterImportsPath;
    GetCraftMasterDataPath(craftMasterImportsPath);
#if WIN32
    craftMasterImportsPath += "Imports\\";
#else
    craftMasterImportsPath += "Imports/";
#endif
    MCCreateDirectory(craftMasterImportsPath);
    std::string importTrashPath = craftMasterImportsPath + inputFolderName + separator;
	if(fWorldList.find(inputFolderName) == fWorldList.end() )
	{
		RemoveFileOrDirectory(importTrashPath);
		CopyFileOrDirectory(inputFolder,minecraftWorldPath);
	}
	else
	{
		RemoveFileOrDirectory(importTrashPath);
		minecraftWorldPath = "";
	}
	
    ScanForWorldUpdates();
    
    return minecraftWorldPath;
}
void CraftMasterWorlds::DeleteMapAndAssociatedWorld(std::string mapPath)
{
    // Delete Maps
    RemoveFileOrDirectory(mapPath);
    
    //Get the file name
    std::string inputFolderName = mapPath.substr(mapPath.find_last_of("\\/") + 1);
    
    //Get minecraft saves dir
    std::string minecraftSavePath;
    GetMinecraftSavesPath(minecraftSavePath);

    //Construct dest path
    std::string minecraftWorldPath = minecraftSavePath + inputFolderName;
    
    RemoveFileOrDirectory(minecraftWorldPath);
    
    ScanForWorldUpdates();

}


std::string		CraftMasterWorlds::Fill(MC3DIntPoint &p1,MC3DIntPoint &p2,std::string blockName)
{
	int sx = p2.x-p1.x;
	int sy = p2.y-p1.y;
	int sz = p2.z-p1.z;
	
	std::string structureName = std::to_string(sx) + "x";
	structureName += std::to_string(sy) + "y";
	structureName += std::to_string(sz) + "z";
	
	std::string structureSavePath = "minecraft://" + fCurrentWorldName + "/structures/" + structureName + ".nbt";
	ResolvePath(structureSavePath);
	
	std::string commandString;
	int rotation = 0;
	MCSchematic fillSchematic(sx,sy,sz,blockName);
	fillSchematic.SaveStructure(structureSavePath,commandString,rotation);
	return commandString;
}

bool CraftMasterWorlds::ImportWorld()
{
    
//#ifndef IS_CEF_HELPER
    std::vector<std::string> file_types;
    std::string mapExtension(".dat");
    file_types.push_back(mapExtension);
    std::string zipExtension(".zip");
    file_types.push_back(zipExtension);
    
    std::string sourceMapName = "level.dat";

//    CefRefPtr<ImportWorldDialogCallback> import_world_dialog_callback(new ImportWorldDialogCallback(NULL));
//    CefRefPtr<CefBrowser> browser = AppGetBrowser();
//    browser->GetHost()->RunFileDialog(FILE_DIALOG_OPEN, "Select the level.dat file from Minecraft world you wish to import",
//                                        sourceMapName, file_types,
//										#ifdef WIN32
//										0,
//										#endif
//										import_world_dialog_callback.get());
    return true;
//#endif
}

bool CraftMasterWorlds::EnsureEmptyMapBasesForDirtyWorlds()
{
    bool changedAnything = false;

    if (IsRenderJobRunning())
        return false;

    for (std::map<std::string, MCWorld*>::iterator it = fWorldList.begin(); it != fWorldList.end(); ++it)
    {
        const std::string& worldName = it->first;

        for (MCDimension dim = kDimensionOverworld; dim <= kDimensionEnd; dim = (MCDimension)(dim + 1))
        {
            if (EnsureEmptyMapBaseForWorld(worldName, dim))
                changedAnything = true;
        }
    }

    if (changedAnything)
        WriteWorldsJSON();

    return changedAnything;
}

bool CraftMasterWorlds::EnsureEmptyMapBaseForWorld(std::string worldName, MCDimension dim)
{

    if (IsRenderJobRunning())
        return false;

    MCWorld* world = fWorldList[worldName];
    if (!world)
        return false;

    std::string format = (world->fFormat == kMCFormatBedrock) ? "bedrock" : "java";
    std::string worldPath;
    if (!ResolveWorldFolderPath(worldName, format, worldPath))
        return false;

    if (world->LoadLevel((char*)worldPath.c_str(), worldName, dim))
        return false;

    MCRect actualBounds(0,0,0,0);
    world->CalculateWorldBounds(actualBounds, dim, worldName);
    bool dimensionHasRegionData = (actualBounds.right > actualBounds.left && actualBounds.bottom > actualBounds.top);

    MCRect storedBounds(0,0,0,0);
    world->GetMapBounds(storedBounds, dim, worldName);

    if (!dimensionHasRegionData)
    {
        if (storedBounds.right > storedBounds.left && storedBounds.bottom > storedBounds.top)
        {
            actualBounds = storedBounds;
        }
        else
        {
            MCRect overworldBounds(0,0,0,0);
            world->GetMapBounds(overworldBounds, kDimensionOverworld, worldName);

            if (overworldBounds.right <= overworldBounds.left || overworldBounds.bottom <= overworldBounds.top)
                world->CalculateWorldBounds(overworldBounds, kDimensionOverworld, worldName);

            if (overworldBounds.right > overworldBounds.left && overworldBounds.bottom > overworldBounds.top)
            {
                actualBounds = overworldBounds;
            }
            else
            {
                actualBounds.left = -512;
                actualBounds.top = -512;
                actualBounds.right = 512;
                actualBounds.bottom = 512;
            }
        }
    }

    std::string mapPathPartial, mapNamePart;
    GetMapPNGPath(worldName, dim, mapPathPartial, mapNamePart);
    std::string worldMapPath = mapPathPartial + " World Map.png";
    std::string colorContoursPath = mapPathPartial + " Color Contours.png";
    std::string statePath = mapPathPartial + " Map State.txt";
    std::string poiPath = mapPathPartial + " POIs.json";

    bool mapMissing = !FileExists(worldMapPath) || !FileExists(colorContoursPath);
    bool poiMissing = !FileExists(poiPath);
    bool storedBoundsMismatch = !MCBoundsEqual(storedBounds, actualBounds);

    bool imageBoundsMismatch = false;
    if (!mapMissing)
    {
        long pngWidth = 0;
        long pngHeight = 0;
        if (!MCReadPNGSizeQuick(worldMapPath, pngWidth, pngHeight))
        {
            imageBoundsMismatch = true;
        }
        else
        {
            const long expectedWidth = actualBounds.right - actualBounds.left;
            const long expectedHeight = actualBounds.bottom - actualBounds.top;
            imageBoundsMismatch = (pngWidth != expectedWidth || pngHeight != expectedHeight);
        }
    }

    const bool mapDirty = mapMissing || storedBoundsMismatch || imageBoundsMismatch;
    const bool poiDirty = poiMissing || mapDirty;

    if (!mapDirty && !poiDirty)
    {
        world->SetMapBounds(actualBounds, dim);
        return false;
    }

    std::string separator("/");
#if WIN32
    separator = "\\";
#endif

    std::string folderPath(worldMapPath);
    folderPath = folderPath.substr(0, folderPath.find_last_of(separator));

    if (mapDirty)
    {
        MCLog("Map marked dirty. Clearing output folder.", statePath);
        RemoveFileOrDirectory(folderPath);
        MCCreateDirectory(folderPath);

        world->SetMapBounds(actualBounds, dim);

        if (!world->WriteEmptyWorldMapPNG(worldMapPath, dim))
        {
            MCLog("Failed to write empty world map base image.", statePath);
            return false;
        }

        MCLog("Empty world map base image written.", statePath);
    }
    else
    {
        MCCreateDirectory(folderPath);
        world->SetMapBounds(actualBounds, dim);
    }

    if (poiDirty && dimensionHasRegionData && world->fFormat == kMCFormatJava)
    {
        MCLog("Writing POIs from full region scrape.", statePath);
        world->WritePOIsOnly(mapPathPartial, dim);
        MCLog("POIs written.", statePath);
    }

    return true;
}
bool CraftMasterWorlds::IsRenderJobRunning()
{
    if (fRenderLaunchPending.load())
        return true;

    std::lock_guard<std::mutex> lock(fRenderJobMutex);
    return fActiveRenderJob && fActiveRenderJob->IsRunning();
}

void CraftMasterWorlds::GetRenderJobStatus(bool& running,
                                           bool& done,
                                           int& phase,
                                           int& chunksCompleted,
                                           int& chunkCount,
                                           double& percentComplete)
{
    running = false;
    done = false;
    phase = kRenderPhaseIdle;
    chunksCompleted = 0;
    chunkCount = 0;
    percentComplete = 0.0;

    if (fRenderLaunchPending.load())
    {
        running = true;
        phase = kRenderPhaseCalculatingBounds;
        return;
    }

    std::lock_guard<std::mutex> lock(fRenderJobMutex);
    if (fRenderBatchRunning.load() && (!fActiveRenderJob || fActiveRenderJob->IsFinished()))
    {
        running = true;
        done = false;
        phase = kRenderPhaseCalculatingBounds;
        return;
    }
    if (!fActiveRenderJob)
        return;

    running = fActiveRenderJob->IsRunning();
    done = fActiveRenderJob->IsFinished();
    phase = (int)fActiveRenderJob->GetPhase();
    chunksCompleted = fActiveRenderJob->GetChunksCompleted();
    chunkCount = fActiveRenderJob->GetChunkCount();
    percentComplete = fActiveRenderJob->GetPercentComplete();
}
void CraftMasterWorlds::GetRenderBatchStatus(int& completedWorlds, int& totalWorlds, int& failedWorlds)
{
    completedWorlds = fRenderBatchCompletedWorlds.load();
    totalWorlds = fRenderBatchTotalWorlds.load();
    failedWorlds = fRenderBatchFailedWorlds.load();
}

bool CraftMasterWorlds::RenderWorldAllDimensions(const std::string& worldName,
                                                  MCDimension selectedDimension,
                                                  const std::string& logPrefix)
{
    // Reuse the established single-world path for every built-in Java
    // dimension.  LoadCurrentMapUnlocked()/MCWorld::LoadWorld() is the
    // authoritative test for whether that dimension has region data; do not
    // add a second filesystem scanner in front of the working loader.
    const MCDimension dimensions[] =
    {
        kDimensionOverworld,
        kDimensionNether,
        kDimensionEnd
    };

    bool renderedAnyDimension = false;

    for (size_t dimensionIndex = 0;
         dimensionIndex < sizeof(dimensions) / sizeof(dimensions[0]);
         ++dimensionIndex)
    {
        if (fRenderBatchCancelRequested.load())
            return false;

        const MCDimension dimension = dimensions[dimensionIndex];
        fCurrentWorldName = worldName;
        fCurrentDimension = dimension;
        fRenderLaunchPending = true;

        std::string dimensionName;
        GetDimensionName(dimension, dimensionName);
        std::string mapPathPartial, mapNamePart;
        GetMapPNGPath(worldName, dimension, mapPathPartial, mapNamePart);
        const std::string statePath = mapPathPartial + " Map State.txt";

        MCLog(logPrefix + ": loading dimension " + dimensionName + ".", statePath);
        const int loadResult = LoadCurrentMapUnlocked();
        if (loadResult != 0)
        {
            // A Java world is not required to contain all three dimensions.
            // Missing Nether/End data is a normal skip; continue through the
            // same dimension loop that already works for one selected world.
            MCLog(logPrefix + ": skipping unavailable dimension " + dimensionName +
                  " result=" + std::to_string(loadResult) + ".", statePath);
            fRenderLaunchPending = false;
            continue;
        }

        MCMapRenderJob* previousJob = NULL;
        {
            std::lock_guard<std::mutex> lock(fRenderJobMutex);
            previousJob = fActiveRenderJob;
            fActiveRenderJob = NULL;
        }
        if (previousJob)
        {
            previousJob->Join();
            delete previousJob;
        }

        MCMapRenderJob* job = new MCMapRenderJob();
        if (!job->Start(GetCurrentWorld(), dimension, worldName))
        {
            delete job;
            MCLog(logPrefix + ": failed to start dimension " + dimensionName + ".", statePath);
            fRenderLaunchPending = false;
            return false;
        }

        {
            std::lock_guard<std::mutex> lock(fRenderJobMutex);
            fActiveRenderJob = job;
        }

        fRenderLaunchPending = false;
        renderedAnyDimension = true;
        MCLog(logPrefix + ": worker launched for " + dimensionName + ".", statePath);
        job->Join();

        if (job->GetPhase() != kRenderPhaseDone)
        {
            MCLog(logPrefix + ": dimension failed or cancelled: " + dimensionName + ".", statePath);
            return false;
        }

        MCLog(logPrefix + ": completed dimension " + dimensionName + ".", statePath);
    }

    fCurrentWorldName = worldName;
    fCurrentDimension = selectedDimension;

    if (!renderedAnyDimension)
    {
        std::string mapPathPartial, mapNamePart;
        GetMapPNGPath(worldName, selectedDimension, mapPathPartial, mapNamePart);
        MCLog(logPrefix + ": the existing world loader could not load any built-in dimension.",
              mapPathPartial + " Map State.txt");
    }

    return renderedAnyDimension;
}

bool CraftMasterWorlds::RenderCurrentMapIfMissing()
{
    if (fRenderBatchRunning.load())
        return true;

    if (fRenderBatchThread.joinable())
        fRenderBatchThread.join();

    const std::string worldName = fCurrentWorldName;
    const MCDimension selectedDimension = fCurrentDimension;
    if (worldName.empty() || !GetCurrentWorld())
        return false;

    fRenderBatchCancelRequested = false;
    fRenderBatchRunning = true;
    fRenderLaunchPending = true;

    fRenderBatchThread = std::thread([this, worldName, selectedDimension]()
    {
        const bool succeeded = RenderWorldAllDimensions(worldName, selectedDimension, "Whole-world render");
        fCurrentWorldName = worldName;
        fCurrentDimension = selectedDimension;
        fRenderLaunchPending = false;

        if (succeeded && !fRenderBatchCancelRequested.load())
            printf("[CraftMasterWorlds] Whole-world render completed for '%s'.\n", worldName.c_str());

        fRenderBatchRunning = false;
    });

    return true;
}

bool CraftMasterWorlds::RenderAllMaps()
{
    if (fRenderBatchRunning.load())
        return true;

    printf("[CraftMasterWorlds] Update All request entered.\n");
    fflush(stdout);

    if (fRenderBatchThread.joinable())
        fRenderBatchThread.join();

    std::vector<std::string> worldNames;
    for (std::map<std::string, MCWorld*>::const_iterator it = fWorldList.begin(); it != fWorldList.end(); ++it)
    {
        if (it->second && it->second->fFormat == kMCFormatJava)
            worldNames.push_back(it->first);
    }
    std::sort(worldNames.begin(), worldNames.end());
    if (worldNames.empty())
        return false;

    const std::string selectedWorld = fCurrentWorldName;
    const MCDimension selectedDimension = fCurrentDimension;

    fRenderBatchCancelRequested = false;
    fRenderBatchCompletedWorlds = 0;
    fRenderBatchFailedWorlds = 0;
    fRenderBatchTotalWorlds = (int)worldNames.size();
    fRenderBatchRunning = true;
    fRenderLaunchPending = true;

    fRenderBatchThread = std::thread([this, worldNames, selectedWorld, selectedDimension]()
    {
        printf("[CraftMasterWorlds] Update All worker started: worlds=%zu.\n", worldNames.size());
        fflush(stdout);

        for (size_t worldIndex = 0; worldIndex < worldNames.size(); ++worldIndex)
        {
            if (fRenderBatchCancelRequested.load())
                break;

            const std::string& worldName = worldNames[worldIndex];
            const std::string prefix = "Update All: world " + std::to_string(worldIndex + 1) +
                                       " / " + std::to_string(worldNames.size()) + " (" + worldName + ")";

            if (!RenderWorldAllDimensions(worldName, selectedDimension, prefix))
                ++fRenderBatchFailedWorlds;
            ++fRenderBatchCompletedWorlds;
        }

        fCurrentWorldName = selectedWorld;
        fCurrentDimension = selectedDimension;
        fRenderLaunchPending = false;
        printf("[CraftMasterWorlds] Update All finished: completed=%d total=%d failed=%d.\n",
               fRenderBatchCompletedWorlds.load(), fRenderBatchTotalWorlds.load(), fRenderBatchFailedWorlds.load());
        fflush(stdout);
        fRenderBatchRunning = false;
    });

    printf("[CraftMasterWorlds] Update All worker launched.\n");
    fflush(stdout);
    return true;
}

void CraftMasterWorlds::RenderCurrentMapIfMissingOld()
{
    if(GetCurrentWorld())
    {
        std::string mapPathPartial, mapNamePart;
        GetMapPNGPath(fCurrentWorldName, GetCurrentDimension(), mapPathPartial, mapNamePart);
        std::string mapPath = mapPathPartial + " World Map.png";
        std::string statePath = mapPathPartial + " Map State.txt";
        
        std::string folderPath(mapPath);
        
        std::string separator("/");
    #if WIN32
        separator = "\\";
    #endif
        folderPath = folderPath.substr(0,folderPath.find_last_of(separator));
        MCCreateDirectory(folderPath);
        
        printf("RenderCurrentMapIfMissing %s \n", mapPath.c_str());

        // Always load full world data before dumping POIs.
        // If the map image already exists, we can skip expensive rendering,
        // but we still need regions loaded so signs/chests/villages are populated.
        MCLog("Loading Regions.", statePath);
        if (LoadCurrentMap())
        {
            MCLog("LoadCurrentMap failed.", statePath);
            return;
        }

        if(!FileExists(mapPath))
        {
            MCImageType whichImage = kImageTypeAll;

            MCLog("Updating Renderings.", statePath);
            GetCurrentWorld()->UpdateVisualizations(GetCurrentDimension(), whichImage);

            MCLog("Writing Map to Disk.", statePath);
            GetCurrentWorld()->DumpMaps(mapPathPartial, GetCurrentDimension());
            MCLog("Maps Updated", statePath);
        }
        else
        {
            MCLog("Map exists. Refreshing POIs from loaded regions.", statePath);
            GetCurrentWorld()->GenerateDepthAndBlockIDs(GetCurrentDimension());
            GetCurrentWorld()->DumpMaps(mapPathPartial, GetCurrentDimension());
            MCLog("POIs Updated", statePath);
        }
    }
}

void CraftMasterWorlds::SaveCurrentMapAsPNG()
{
    
//#ifndef IS_CEF_HELPER
    std::vector<std::string> file_types;
    std::string mapExtension(".png");
    std::string space(" ");
    file_types.push_back(mapExtension);
    
    
    std::string dimensionName;
    GetDimensionName(fCurrentDimension,dimensionName);

    std::string sourceMapName = fCurrentWorldName + space + dimensionName + mapExtension;

    
    std::string mapNameExtension("Color Contours");
//    GetCurrentMapPNGPath(gSourceFileToCopy, mapNameExtension);
//    
//    CefRefPtr<PNGDialogCallback> png_dialog_callback(new PNGDialogCallback(NULL));
//    CefRefPtr<CefBrowser> browser = AppGetBrowser();
//
//    browser->GetHost()->RunFileDialog(FILE_DIALOG_SAVE, "Save Minecraft Map",
//                                        sourceMapName, file_types,
//										#ifdef WIN32
//										0,
//										#endif
//										png_dialog_callback.get());
//#endif
}
