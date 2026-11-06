#include "CraftMaster/FormatSupport/minecraft/MCBedrockWorld.h"
#include "CraftMaster/FormatSupport/minecraft/MCBedrockChunk.h"

#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Assets/CraftMasterZip.h"
#include "CraftMaster/Assets/CraftMasterDirectory.h"

#include "leveldb/db.h"
#include "leveldb/options.h"
#include "leveldb/iterator.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <vector>
#include <map>
#include <memory>
#include <string>
#include <sstream>
#include <cstdlib>
static bool MCBedrockShouldTraceExportBlock(const std::string &javaLookupName);
static bool MCBedrockStringEndsWith(const std::string &s, const std::string &suffix);
static bool MCBedrockStringContains(const std::string &s, const std::string &needle);
static bool MCBedrockStateValueIsTrue(const std::string &v);

static std::string MCBedrockDebugStatesToString(const std::map<std::string, std::string> &states);

MCBedrockWorld::MCBedrockWorld()
    : fDB(NULL)
{
}

MCBedrockWorld::~MCBedrockWorld()
{
    CloseDatabase();
}

int MCBedrockWorld::LoadLevel(char *path, std::string folderName, MCDimension dim)
{
    int result = MCWorld::LoadLevel(path, folderName, dim);
    if (result)
        return result;

    fDBPath = GetDBPath();
    fBedrockChunkMap.clear();

    return 0;
}

int MCBedrockWorld::LoadWorld(char *path, std::string folderName, MCDimension dim)
{
    if (!path)
        return 1;

    int result = LoadLevel(path, folderName, dim);
    if (result)
        return result;

    fDBPath = GetDBPath();

    if (!OpenDatabase())
        return 1;

    fBedrockChunkMap.clear();
    return 0;
}

void MCBedrockWorld::UnloadRegions()
{
    fBedrockChunkMap.clear();
}

void MCBedrockWorld::CalculateWorldBounds(MCRect &worldBounds, MCDimension dim, std::string)
{
    worldBounds.left = 0;
    worldBounds.top = 0;
    worldBounds.right = 0;
    worldBounds.bottom = 0;

    std::vector<BedrockChunkCoord> coords;
    if (!EnumerateChunkCoords(dim, coords) || coords.empty())
        return;

    int minChunkX = coords[0].chunkX;
    int maxChunkX = coords[0].chunkX;
    int minChunkZ = coords[0].chunkZ;
    int maxChunkZ = coords[0].chunkZ;

    for (size_t i = 1; i < coords.size(); ++i)
    {
        if (coords[i].chunkX < minChunkX)
            minChunkX = coords[i].chunkX;
        if (coords[i].chunkX > maxChunkX)
            maxChunkX = coords[i].chunkX;
        if (coords[i].chunkZ < minChunkZ)
            minChunkZ = coords[i].chunkZ;
        if (coords[i].chunkZ > maxChunkZ)
            maxChunkZ = coords[i].chunkZ;
    }

    worldBounds.left = minChunkX * 16;
    worldBounds.top = minChunkZ * 16;
    worldBounds.right = (maxChunkX + 1) * 16;
    worldBounds.bottom = (maxChunkZ + 1) * 16;
}

void MCBedrockWorld::CollectRenderableChunks(MCDimension dim, std::vector<MCChunkRenderTask> &outTasks)
{
    outTasks.clear();

    std::vector<BedrockChunkCoord> coords;
    if (!EnumerateChunkCoords(dim, coords))
        return;

    for (size_t i = 0; i < coords.size(); ++i)
    {
        MCBedrockChunk *chunk = GetOrCreateChunk(coords[i]);
        if (!chunk)
            continue;

        outTasks.push_back(MCChunkRenderTask(chunk, coords[i].chunkX, coords[i].chunkZ));
    }

    std::sort(outTasks.begin(), outTasks.end(),
              [](const MCChunkRenderTask &a, const MCChunkRenderTask &b)
              {
                  if (a.chunkZ != b.chunkZ)
                      return a.chunkZ < b.chunkZ;
                  return a.chunkX < b.chunkX;
              });
}

bool MCBedrockWorld::OpenDatabase()
{
    if (fDB)
        return true;

    if (fDBPath.empty())
        fDBPath = GetDBPath();

    if (fDBPath.empty())
        return false;

    leveldb::Options options;
    options.create_if_missing = false;

    leveldb::DB *db = NULL;
    leveldb::Status status = leveldb::DB::Open(options, fDBPath, &db);
    if (!status.ok())
        return false;

    fDB = db;
    return true;
}

bool MCBedrockWorld::InitFromTemplate(const std::string &templateMCWorldPath,
                                      const std::string &outputWorldFolderPath,
                                      const std::string &outputWorldName,
                                      const std::string &logPath)
{
    CloseDatabase();

    fWorldFolderPath = outputWorldFolderPath;
    fFolderName = outputWorldName;
    fName = outputWorldName;

    if (!MCPrepareBedrockTemplateWorld(templateMCWorldPath,
                                       outputWorldFolderPath,
                                       outputWorldName,
                                       logPath))
    {
        MCLog("Bedrock writer: template staging failed.", logPath);
        return false;
    }

    {
        const std::string levelNamePath = MCJoinPath(outputWorldFolderPath, "levelname.txt");
        FILE *levelNameFile = fopen(levelNamePath.c_str(), "wb");
        if (!levelNameFile)
        {
            MCLog("Bedrock writer: failed to open levelname.txt for writing.", logPath);
            return false;
        }

        if (!outputWorldName.empty())
            fwrite(outputWorldName.data(), 1, outputWorldName.size(), levelNameFile);

        fclose(levelNameFile);

        MCLog("Bedrock writer: wrote staged levelname.txt with export world name.", logPath);
        MCLog(std::string("Bedrock writer: staged display name = ") + outputWorldName, logPath);
    }

    {
        const std::string levelDatPath = MCJoinPath(outputWorldFolderPath, "level.dat");
        FILE *levelDatFile = fopen(levelDatPath.c_str(), "rb");
        if (!levelDatFile)
        {
            MCLog("Bedrock writer: failed to open staged level.dat for patching.", logPath);
            return false;
        }

        fseek(levelDatFile, 0, SEEK_END);
        const long levelDatSizeLong = ftell(levelDatFile);
        fseek(levelDatFile, 0, SEEK_SET);

        if (levelDatSizeLong <= 0)
        {
            fclose(levelDatFile);
            MCLog("Bedrock writer: staged level.dat is empty.", logPath);
            return false;
        }

        std::vector<unsigned char> levelDatBytes((size_t)levelDatSizeLong);
        const size_t levelDatRead = fread(levelDatBytes.data(), 1, levelDatBytes.size(), levelDatFile);
        fclose(levelDatFile);

        if (levelDatRead != levelDatBytes.size())
        {
            MCLog("Bedrock writer: failed to read staged level.dat for patching.", logPath);
            return false;
        }

        bool patchedLevelName = false;
        bool patchedGameType = false;
        bool patchedPlayerGameType = false;
        bool patchedForceGameType = false;
        bool patchedTime = false;
        bool patchedRainLevel = false;
        bool patchedLightningLevel = false;
        bool patchedRainTime = false;
        bool patchedLightningTime = false;
        bool patchedHasBeenLoadedInCreative = false;

        if (!outputWorldName.empty())
        {
            const std::string levelNameTag = "LevelName";

            for (size_t i = 0; i + 1 + 2 + levelNameTag.size() + 2 <= levelDatBytes.size(); ++i)
            {
                if (levelDatBytes[i] != 8)
                    continue;

                const uint16_t nameLen = (uint16_t)levelDatBytes[i + 1] |
                                         ((uint16_t)levelDatBytes[i + 2] << 8);
                if (nameLen != (uint16_t)levelNameTag.size())
                    continue;

                const size_t nameStart = i + 3;
                if (memcmp(levelDatBytes.data() + nameStart,
                           levelNameTag.data(),
                           levelNameTag.size()) != 0)
                {
                    continue;
                }

                const size_t valueLenOffset = nameStart + levelNameTag.size();
                if (valueLenOffset + 2 > levelDatBytes.size())
                {
                    MCLog("Bedrock writer: malformed LevelName tag in staged level.dat.", logPath);
                    return false;
                }

                const uint16_t oldValueLen = (uint16_t)levelDatBytes[valueLenOffset] |
                                             ((uint16_t)levelDatBytes[valueLenOffset + 1] << 8);
                const size_t valueStart = valueLenOffset + 2;
                const size_t valueEnd = valueStart + oldValueLen;
                if (valueEnd > levelDatBytes.size())
                {
                    MCLog("Bedrock writer: malformed LevelName value in staged level.dat.", logPath);
                    return false;
                }

                levelDatBytes[valueLenOffset] = (unsigned char)(outputWorldName.size() & 0xff);
                levelDatBytes[valueLenOffset + 1] = (unsigned char)((outputWorldName.size() >> 8) & 0xff);

                levelDatBytes.erase(levelDatBytes.begin() + (ptrdiff_t)valueStart,
                                    levelDatBytes.begin() + (ptrdiff_t)valueEnd);
                levelDatBytes.insert(levelDatBytes.begin() + (ptrdiff_t)valueStart,
                                     outputWorldName.begin(),
                                     outputWorldName.end());

                patchedLevelName = true;
                break;
            }
        }

        const struct
        {
            const char *tagName;
            int32_t value;
            bool *patchedFlag;
        } intTagPatches[] = {
            {"GameType", 1, &patchedGameType},
            {"PlayerGameType", 1, &patchedPlayerGameType},
            {"ForceGameType", 1, &patchedForceGameType},
            {"Time", 6000, &patchedTime},
            {"rainLevel", 0, &patchedRainLevel},
            {"lightningLevel", 0, &patchedLightningLevel},
            {"rainTime", 0, &patchedRainTime},
            {"lightningTime", 0, &patchedLightningTime}
            //            { "hasBeenLoadedInCreative", 1, &patchedHasBeenLoadedInCreative }
        };

        for (size_t patchIndex = 0; patchIndex < sizeof(intTagPatches) / sizeof(intTagPatches[0]); ++patchIndex)
        {
            const std::string tagName = intTagPatches[patchIndex].tagName;
            for (size_t i = 0; i + 1 + 2 + tagName.size() + 4 <= levelDatBytes.size(); ++i)
            {
                if (levelDatBytes[i] != 3)
                    continue;

                const uint16_t nameLen = (uint16_t)levelDatBytes[i + 1] |
                                         ((uint16_t)levelDatBytes[i + 2] << 8);
                if (nameLen != (uint16_t)tagName.size())
                    continue;

                const size_t nameStart = i + 3;
                if (memcmp(levelDatBytes.data() + nameStart, tagName.data(), tagName.size()) != 0)
                    continue;

                const size_t valueOffset = nameStart + tagName.size();
                levelDatBytes[valueOffset + 0] = (unsigned char)(intTagPatches[patchIndex].value & 0xff);
                levelDatBytes[valueOffset + 1] = (unsigned char)((intTagPatches[patchIndex].value >> 8) & 0xff);
                levelDatBytes[valueOffset + 2] = (unsigned char)((intTagPatches[patchIndex].value >> 16) & 0xff);
                levelDatBytes[valueOffset + 3] = (unsigned char)((intTagPatches[patchIndex].value >> 24) & 0xff);
                *(intTagPatches[patchIndex].patchedFlag) = true;
                break;
            }
        }

        if (levelDatBytes.size() >= 8)
        {
            const uint32_t payloadSize = (uint32_t)(levelDatBytes.size() - 8);
            levelDatBytes[4] = (unsigned char)(payloadSize & 0xff);
            levelDatBytes[5] = (unsigned char)((payloadSize >> 8) & 0xff);
            levelDatBytes[6] = (unsigned char)((payloadSize >> 16) & 0xff);
            levelDatBytes[7] = (unsigned char)((payloadSize >> 24) & 0xff);
        }
        else
        {
            MCLog("Bedrock writer: staged level.dat too small to update payload length.", logPath);
            return false;
        }

        FILE *levelDatWriteFile = fopen(levelDatPath.c_str(), "wb");
        if (!levelDatWriteFile)
        {
            MCLog("Bedrock writer: failed to reopen staged level.dat for writing.", logPath);
            return false;
        }

        const size_t levelDatWritten = fwrite(levelDatBytes.data(), 1, levelDatBytes.size(), levelDatWriteFile);
        fclose(levelDatWriteFile);

        if (levelDatWritten != levelDatBytes.size())
        {
            MCLog("Bedrock writer: failed to write patched staged level.dat.", logPath);
            return false;
        }

        MCLog("Bedrock writer: patched staged level.dat payload length.", logPath);
        MCLog(std::string("Bedrock writer: level.dat payload bytes = ") + std::to_string(levelDatBytes.size() - 8), logPath);
        if (patchedLevelName)
            MCLog(std::string("Bedrock writer: level.dat LevelName = ") + outputWorldName, logPath);
        else
            MCLog("Bedrock writer: LevelName tag not found in staged level.dat.", logPath);

        if (patchedGameType)
            MCLog("Bedrock writer: patched GameType = 1 (Creative).", logPath);
        else
            MCLog("Bedrock writer: GameType tag not found in staged level.dat.", logPath);

        if (patchedPlayerGameType)
            MCLog("Bedrock writer: patched PlayerGameType = 1 (Creative).", logPath);
        else
            MCLog("Bedrock writer: PlayerGameType tag not found in staged level.dat.", logPath);

        if (patchedForceGameType)
            MCLog("Bedrock writer: patched ForceGameType = 1.", logPath);
        else
            MCLog("Bedrock writer: ForceGameType tag not found in staged level.dat.", logPath);

        if (patchedTime)
            MCLog("Bedrock writer: patched Time = 6000 (day).", logPath);
        else
            MCLog("Bedrock writer: Time tag not found in staged level.dat.", logPath);

        if (patchedRainLevel)
            MCLog("Bedrock writer: patched rainLevel = 0.", logPath);
        else
            MCLog("Bedrock writer: rainLevel tag not found in staged level.dat.", logPath);

        if (patchedLightningLevel)
            MCLog("Bedrock writer: patched lightningLevel = 0.", logPath);
        else
            MCLog("Bedrock writer: lightningLevel tag not found in staged level.dat.", logPath);

        if (patchedRainTime)
            MCLog("Bedrock writer: patched rainTime = 0.", logPath);
        else
            MCLog("Bedrock writer: rainTime tag not found in staged level.dat.", logPath);

        if (patchedLightningTime)
            MCLog("Bedrock writer: patched lightningTime = 0.", logPath);
        else
            MCLog("Bedrock writer: lightningTime tag not found in staged level.dat.", logPath);

        if (patchedHasBeenLoadedInCreative)
            MCLog("Bedrock writer: patched hasBeenLoadedInCreative = 1.", logPath);
        else
            MCLog("Bedrock writer: hasBeenLoadedInCreative tag not found in staged level.dat.", logPath);
    }

    fDBPath = GetDBPath();

    leveldb::Options options;
    options.create_if_missing = true;

    leveldb::DB *db = NULL;
    leveldb::Status status = leveldb::DB::Open(options, fDBPath, &db);
    if (!status.ok() || !db)
    {
        MCLog("Bedrock writer: failed to open staged LevelDB at " + fDBPath, logPath);
        return false;
    }

    fDB = db;

    MCLog("Bedrock writer: initialized from template " + templateMCWorldPath, logPath);
    MCLog("Bedrock writer: staging folder " + fWorldFolderPath, logPath);

    if (!LoadResourceOverrides())
        MCLog("Bedrock writer: failed to load any Bedrock export mappings.", logPath);
    return true;
}

bool MCBedrockWorld::OpenExistingExportWorld(const std::string &outputWorldFolderPath,
                                              const std::string &exportWorldName,
                                              MCDimension dim,
                                              const std::string &logPath)
{
    CloseDatabase();

    // This is an already-created Bedrock staging world, not a Java source world.
    // Do not route it back through MCWorld::LoadWorld/LoadLevel: that path parses
    // Java world metadata and can reject the valid staged Bedrock folder before
    // the additional dimension ever reaches LevelDB.
    fWorldFolderPath = outputWorldFolderPath;
    fFolderName = exportWorldName;
    fName = exportWorldName;
    fDBPath = GetDBPath();
    fBedrockChunkMap.clear();

    if (!FileExists(MCJoinPath(fWorldFolderPath, "level.dat")) ||
        !std::filesystem::is_directory(fDBPath))
    {
        MCLog("Bedrock writer: existing staging world is incomplete at " + outputWorldFolderPath, logPath);
        return false;
    }

    if (!OpenDatabase())
    {
        MCLog("Bedrock writer: failed to open existing staged LevelDB at " + fDBPath, logPath);
        return false;
    }

    if (!LoadResourceOverrides())
    {
        MCLog("Bedrock writer: failed to load mappings for existing staged export world.", logPath);
        CloseDatabase();
        return false;
    }

    {
        std::ostringstream message;
        message << "Bedrock writer: opened existing staged export world "
                << outputWorldFolderPath
                << " for dimension " << (int)dim;
        MCLog(message.str(), logPath);
    }
    return true;
}

bool MCBedrockWorld::PackageToMCWorld(const std::string &outputMCWorldPath,
                                      const std::string &logPath)
{
    if (fWorldFolderPath.empty())
        return false;

    {
        std::vector<BedrockChunkCoord> exportedCoords;
        if (OpenDatabase() && EnumerateChunkCoords(kDimensionOverworld, exportedCoords) && !exportedCoords.empty())
        {
            int minChunkX = exportedCoords[0].chunkX;
            int maxChunkX = exportedCoords[0].chunkX;
            int minChunkZ = exportedCoords[0].chunkZ;
            int maxChunkZ = exportedCoords[0].chunkZ;

            for (size_t i = 1; i < exportedCoords.size(); ++i)
            {
                if (exportedCoords[i].chunkX < minChunkX)
                    minChunkX = exportedCoords[i].chunkX;
                if (exportedCoords[i].chunkX > maxChunkX)
                    maxChunkX = exportedCoords[i].chunkX;
                if (exportedCoords[i].chunkZ < minChunkZ)
                    minChunkZ = exportedCoords[i].chunkZ;
                if (exportedCoords[i].chunkZ > maxChunkZ)
                    maxChunkZ = exportedCoords[i].chunkZ;
            }

            const int spawnChunkX = (minChunkX + maxChunkX) / 2;
            const int spawnChunkZ = (minChunkZ + maxChunkZ) / 2;
            const int spawnX = spawnChunkX * 16 + 8;
            const int spawnZ = spawnChunkZ * 16 + 8;
            int spawnY = 64;

            std::string spawnPrefix;
            size_t spawnTagOffset = 0;
            if (BuildChunkKeyPrefix(spawnChunkX, spawnChunkZ, kDimensionOverworld, spawnPrefix, spawnTagOffset))
            {
                std::string heightKey = spawnPrefix;
                heightKey.push_back((char)0x2d);

                std::string heightValue;
                leveldb::Status heightGetStatus = fDB->Get(leveldb::ReadOptions(), heightKey, &heightValue);
                if (heightGetStatus.ok() && heightValue.size() >= 512)
                {
                    const int localX = spawnX & 15;
                    const int localZ = spawnZ & 15;
                    const size_t hmIndex = (size_t)(localZ * 16 + localX) * 2;
                    if (hmIndex + 1 < heightValue.size())
                    {
                        const uint16_t sampledHeight = (uint16_t)(unsigned char)heightValue[hmIndex] |
                                                       ((uint16_t)(unsigned char)heightValue[hmIndex + 1] << 8);
                        spawnY = (int)sampledHeight + 2;
                    }
                }
            }

            const std::string levelDatPath = MCJoinPath(fWorldFolderPath, "level.dat");
            FILE *levelDatFile = fopen(levelDatPath.c_str(), "rb");
            if (levelDatFile)
            {
                fseek(levelDatFile, 0, SEEK_END);
                const long levelDatSizeLong = ftell(levelDatFile);
                fseek(levelDatFile, 0, SEEK_SET);

                if (levelDatSizeLong > 0)
                {
                    std::vector<unsigned char> levelDatBytes((size_t)levelDatSizeLong);
                    const size_t levelDatRead = fread(levelDatBytes.data(), 1, levelDatBytes.size(), levelDatFile);
                    fclose(levelDatFile);

                    if (levelDatRead == levelDatBytes.size())
                    {
                        const char *spawnTags[3] = {"SpawnX", "SpawnY", "SpawnZ"};
                        const int32_t spawnValues[3] = {(int32_t)spawnX, (int32_t)spawnY, (int32_t)spawnZ};

                        for (int tagIndex = 0; tagIndex < 3; ++tagIndex)
                        {
                            const std::string tagName = spawnTags[tagIndex];
                            for (size_t i = 0; i + 1 + 2 + tagName.size() + 4 <= levelDatBytes.size(); ++i)
                            {
                                if (levelDatBytes[i] != 3)
                                    continue;

                                const uint16_t nameLen = (uint16_t)levelDatBytes[i + 1] |
                                                         ((uint16_t)levelDatBytes[i + 2] << 8);
                                if (nameLen != (uint16_t)tagName.size())
                                    continue;

                                const size_t nameStart = i + 3;
                                if (memcmp(levelDatBytes.data() + nameStart, tagName.data(), tagName.size()) != 0)
                                    continue;

                                const size_t valueOffset = nameStart + tagName.size();
                                levelDatBytes[valueOffset + 0] = (unsigned char)(spawnValues[tagIndex] & 0xff);
                                levelDatBytes[valueOffset + 1] = (unsigned char)((spawnValues[tagIndex] >> 8) & 0xff);
                                levelDatBytes[valueOffset + 2] = (unsigned char)((spawnValues[tagIndex] >> 16) & 0xff);
                                levelDatBytes[valueOffset + 3] = (unsigned char)((spawnValues[tagIndex] >> 24) & 0xff);
                                break;
                            }
                        }

                        FILE *levelDatWriteFile = fopen(levelDatPath.c_str(), "wb");
                        if (levelDatWriteFile)
                        {
                            fwrite(levelDatBytes.data(), 1, levelDatBytes.size(), levelDatWriteFile);
                            fclose(levelDatWriteFile);

                            char msg[256];
                            sprintf(msg,
                                    "Bedrock writer: patched spawn to (%d,%d,%d) using exported chunk bounds.",
                                    spawnX,
                                    spawnY,
                                    spawnZ);
                            MCLog(msg, logPath);
                        }
                    }
                    else
                    {
                        fclose(levelDatFile);
                    }
                }
                else
                {
                    fclose(levelDatFile);
                }
            }

            fDB->Delete(leveldb::WriteOptions(), std::string("~local_player"));
            MCLog("Bedrock writer: removed ~local_player so Bedrock uses patched level.dat spawn.", logPath);
        }
    }

    CloseDatabase();

    // --- Inject CinterForge world thumbnail ---
    {
        std::string mapPathPartial, mapNamePart;
        GetMapPNGPath(fFolderName, kDimensionOverworld, mapPathPartial, mapNamePart);

        std::string sourcePNG = mapPathPartial + " World Map.png";
        std::string destIcon = MCJoinPath(fWorldFolderPath, "world_icon.jpeg");

        if (FileExists(sourcePNG))
        {
            if (!CopyFileOrDirectory(sourcePNG, destIcon, false, true))
            {
                MCLog("Failed to copy world map as world_icon.jpeg", GetStateLogPath(kDimensionOverworld));
            }
            else
            {
                MCLog("Injected world map as Bedrock world icon", GetStateLogPath(kDimensionOverworld));
            }
        }
        else
        {
            MCLog("World map PNG not found for thumbnail injection", GetStateLogPath(kDimensionOverworld));
        }
    }

    std::vector<std::string> packageFiles;
    if (!MCCollectBedrockWorldPackageFiles(fWorldFolderPath, packageFiles))
    {
        MCLog("Bedrock writer: package file collection failed.", logPath);
        return false;
    }

    if (FileExists(outputMCWorldPath))
        RemoveFileOrDirectory(outputMCWorldPath);

    std::string zipRootPath = fWorldFolderPath;
#if WIN32
    if (!zipRootPath.empty() && zipRootPath[zipRootPath.size() - 1] != '\\')
        zipRootPath += "\\";
#else
    if (!zipRootPath.empty() && zipRootPath[zipRootPath.size() - 1] != '/')
        zipRootPath += "/";
#endif

    if (!MCZip(outputMCWorldPath, packageFiles, zipRootPath))
    {
        MCLog("Bedrock writer: MCZip failed for " + outputMCWorldPath, logPath);
        return false;
    }

    MCLog("Bedrock writer: packaged mcworld at " + outputMCWorldPath, logPath);
    return true;
}

void MCBedrockWorld::CloseDatabase()
{
    if (fDB)
    {
        delete fDB;
        fDB = NULL;
    }

    fBedrockChunkMap.clear();
}

bool MCBedrockWorld::IsBedrockWorldFolder(const std::string &worldFolderPath) const
{
    const std::string dbPath = MCJoinPath(worldFolderPath, "db");
    const std::string levelDatPath = MCJoinPath(worldFolderPath, "level.dat");
    return IsDirectory(dbPath) && FileExists(levelDatPath);
}

leveldb::DB *MCBedrockWorld::GetDB() const
{
    return fDB;
}

std::string MCBedrockWorld::GetStateLogPath(MCDimension dim) const
{
    std::string mapPathPartial, mapNamePart;
    GetMapPathInfo(dim, mapPathPartial, mapNamePart);
    return mapPathPartial + " Map State.txt";
}

void MCBedrockWorld::GetMapPathInfo(MCDimension dim,
                                    std::string &outMapPathPartial,
                                    std::string &outMapNamePart) const
{
    GetMapPNGPath(fFolderName, dim, outMapPathPartial, outMapNamePart);
}

int MCBedrockWorld::GetBedrockDimensionID(MCDimension dim) const
{
    if (dim == kDimensionNether)
        return 1;
    if (dim == kDimensionEnd)
        return 2;
    return 0;
}

bool MCBedrockWorld::BuildChunkKeyPrefix(int chunkX,
                                         int chunkZ,
                                         MCDimension dim,
                                         std::string &outPrefix,
                                         size_t &outTagOffset) const
{
    outPrefix.clear();
    outTagOffset = 0;

    if (dim == kDimensionOverworld)
    {
        outPrefix.resize(8);
        memcpy(&outPrefix[0], &chunkX, 4);
        memcpy(&outPrefix[4], &chunkZ, 4);
        outTagOffset = 8;
        return true;
    }

    const int32_t dimID = GetBedrockDimensionID(dim);
    if (dimID <= 0)
        return false;

    outPrefix.resize(12);
    memcpy(&outPrefix[0], &chunkX, 4);
    memcpy(&outPrefix[4], &chunkZ, 4);
    memcpy(&outPrefix[8], &dimID, 4);
    outTagOffset = 12;
    return true;
}

bool MCBedrockWorld::EnumerateChunkCoords(MCDimension dim, std::vector<BedrockChunkCoord> &outCoords)
{
    outCoords.clear();

    if (!fDB && !OpenDatabase())
        return false;

    const std::string statePath = GetStateLogPath(dim);

    std::unique_ptr<leveldb::Iterator> it(fDB->NewIterator(leveldb::ReadOptions()));

    const unsigned char kSubchunkTag = 0x2F;

    int totalKeys = 0;
    int acceptedKeys = 0;

    for (it->SeekToFirst(); it->Valid(); it->Next())
    {
        ++totalKeys;

        const leveldb::Slice keySlice = it->key();
        const unsigned char *data = (const unsigned char *)keySlice.data();
        const size_t size = keySlice.size();

        if (dim == kDimensionOverworld)
        {
            if (size < 9)
                continue;

            if (data[8] != kSubchunkTag)
                continue;

            int32_t chunkX;
            int32_t chunkZ;

            memcpy(&chunkX, data + 0, 4);
            memcpy(&chunkZ, data + 4, 4);

            BedrockChunkCoord coord;
            coord.chunkX = chunkX;
            coord.chunkZ = chunkZ;
            coord.dimension = dim;

            outCoords.push_back(coord);
            ++acceptedKeys;
        }
        else
        {
            if (size < 13)
                continue;

            int32_t dimID;
            memcpy(&dimID, data + 8, 4);

            const int expectedDim = GetBedrockDimensionID(dim);
            if (dimID != expectedDim)
                continue;

            if (data[12] != kSubchunkTag)
                continue;

            int32_t chunkX;
            int32_t chunkZ;

            memcpy(&chunkX, data + 0, 4);
            memcpy(&chunkZ, data + 4, 4);

            BedrockChunkCoord coord;
            coord.chunkX = chunkX;
            coord.chunkZ = chunkZ;
            coord.dimension = dim;

            outCoords.push_back(coord);
            ++acceptedKeys;
        }
    }

    std::sort(outCoords.begin(), outCoords.end(),
              [](const BedrockChunkCoord &a, const BedrockChunkCoord &b)
              {
                  if (a.chunkZ != b.chunkZ)
                      return a.chunkZ < b.chunkZ;
                  return a.chunkX < b.chunkX;
              });

    outCoords.erase(std::unique(outCoords.begin(), outCoords.end(),
                                [](const BedrockChunkCoord &a, const BedrockChunkCoord &b)
                                {
                                    return a.chunkX == b.chunkX &&
                                           a.chunkZ == b.chunkZ &&
                                           a.dimension == b.dimension;
                                }),
                    outCoords.end());

    {
        char buf[256];
        sprintf(buf,
                "Bedrock EnumerateChunkCoords FINAL: totalKeys=%d acceptedKeys=%d uniqueCoords=%zu",
                totalKeys,
                acceptedKeys,
                outCoords.size());
        MCLog(buf, statePath);
    }

    return true;
}

MCBedrockChunk *MCBedrockWorld::GetOrCreateChunk(const BedrockChunkCoord &coord)
{
    auto found = fBedrockChunkMap.find(coord);
    if (found != fBedrockChunkMap.end())
        return found->second.get();

    std::unique_ptr<MCBedrockChunk> chunk(new MCBedrockChunk());
    chunk->xPos = coord.chunkX;
    chunk->zPos = coord.chunkZ;
    chunk->SetOwningBedrockWorld(this);

    MCBedrockChunk *raw = chunk.get();
    fBedrockChunkMap[coord] = std::move(chunk);
    return raw;
}

std::string MCBedrockWorld::GetDBPath() const
{
    return MCJoinPath(fWorldFolderPath, "db");
}

bool MCBedrockWorld::ExportRenderableChunk(MCChunk *chunk, MCDimension dim)
{
    if (!chunk)
        return false;

    return WriteChunkFromJavaChunk(chunk, dim);
}

bool MCBedrockWorld::WriteChunkFromJavaChunk(MCChunk *chunk, MCDimension dim)
{
    if (!chunk)
        return false;

    if (fResourceOverrides.empty())
        LoadResourceOverrides();

    if (!fDB && !OpenDatabase())
        return false;

    std::string statePath;
    if (!fFolderName.empty())
        statePath = GetStateLogPath(dim);

    const int bx = chunk->xPos;
    const int bz = chunk->zPos;

    std::vector<MCDecodedSection> decodedSections;
    if (!chunk->GetDecodedSections(decodedSections))
    {
        char msg[256];
        sprintf(msg,
                "WriteChunkFromJavaChunk: no decoded sections for chunk (%d,%d).",
                chunk->xPos,
                chunk->zPos);
        MCLog(msg, statePath);
        return false;
    }

    std::string prefix;
    size_t tagOffset = 0;
    if (!BuildChunkKeyPrefix(chunk->xPos, chunk->zPos, dim, prefix, tagOffset))
        return false;

    const unsigned char kSubchunkTag = 0x2f;
    const unsigned char kHeightmapTag = 0x2d;
    const size_t exactKeySize = tagOffset + 2;

    for (int y = -64; y <= 320; y += 16) // or your actual section range
    {
        std::string key = prefix;
        key.push_back((char)0x2f);
        key.push_back((char)(y / 16));

        fDB->Delete(leveldb::WriteOptions(), key);
    }

    std::vector<uint16_t> heightmap(16 * 16, 0);
    CraftMasterBlocks *blocks = GetCraftMasterBlocks();

    // Build sectionY -> section lookup and min/max section range
    std::map<int, const MCDecodedSection *> sectionMap;
    bool haveAnyValidSection = false;
    int minSectionY = 0;
    int maxSectionY = 0;

    for (size_t i = 0; i < decodedSections.size(); ++i)
    {
        const MCDecodedSection &section = decodedSections[i];
        if (!section.valid)
            continue;

        sectionMap[section.sectionY] = &section;

        if (!haveAnyValidSection)
        {
            minSectionY = section.sectionY;
            maxSectionY = section.sectionY;
            haveAnyValidSection = true;
        }
        else
        {
            if (section.sectionY < minSectionY)
                minSectionY = section.sectionY;
            if (section.sectionY > maxSectionY)
                maxSectionY = section.sectionY;
        }
    }

    if (!haveAnyValidSection)
    {
        char msg[256];
        sprintf(msg,
                "WriteChunkFromJavaChunk: no valid decoded sections for chunk (%d,%d).",
                chunk->xPos,
                chunk->zPos);
        MCLog(msg, statePath);
        return false;
    }

    // Force a continuous vertical stack so Bedrock does not see missing
    // subchunks as void gaps. Expand a little around actual content so flat
    // worlds keep their lower terrain.
    if (minSectionY > -4)
        minSectionY = -4;
    if (maxSectionY < 20)
        maxSectionY = 20;

    int writtenSubchunks = 0;

    for (int sectionY = minSectionY; sectionY <= maxSectionY; ++sectionY)
    {
        std::map<int, const MCDecodedSection *>::iterator secIt = sectionMap.find(sectionY);
        if (secIt == sectionMap.end())
        {
            WriteEmptyBedrockSubchunk(prefix, sectionY, tagOffset);
            ++writtenSubchunks;
            continue;
        }

        const MCDecodedSection &section = *(secIt->second);

        const size_t javaPaletteSize = section.palette.size();
        if (javaPaletteSize == 0)
        {
            WriteEmptyBedrockSubchunk(prefix, sectionY, tagOffset);
            ++writtenSubchunks;
            continue;
        }

        std::vector<BedrockPaletteEntry> bedrockPalette;
        std::map<std::string, uint32_t> bedrockPaletteLookup;
        std::vector<uint32_t> javaPaletteToBedrock(javaPaletteSize, 0);
        std::vector<uint8_t> javaPaletteIsAir(javaPaletteSize, 0);
        std::vector<uint32_t> bedrockIndices(4096, 0);
        std::vector<uint8_t> javaPaletteLightEmission(javaPaletteSize, 0);
        std::vector<uint8_t> javaPaletteLightRequiresLitState(javaPaletteSize, 0);

        BedrockPaletteEntry airEntry;
        airEntry.name = "minecraft:air";
        bedrockPalette.push_back(airEntry);
        bedrockPaletteLookup["minecraft:air"] = 0;

        for (size_t paletteIdx = 0; paletteIdx < javaPaletteSize; ++paletteIdx)
        {
            const MCPaletteEntry &srcEntry = section.palette[paletteIdx];

            if (srcEntry.isAir)
            {
                javaPaletteToBedrock[paletteIdx] = 0;
                javaPaletteIsAir[paletteIdx] = 1;
                continue;
            }

            BedrockPaletteEntry exportEntry;
            exportEntry.name = srcEntry.fullName.empty() ? "minecraft:air" : srcEntry.fullName;

            if (srcEntry.block)
            {
                const std::string bedrockID = srcEntry.block->GetBedrockID();
                if (!bedrockID.empty())
                    exportEntry.name = bedrockID;
                else if (!srcEntry.block->GetMinecraftID().empty())
                    exportEntry.name = srcEntry.block->GetMinecraftID();
            }
            if (exportEntry.name == "minecraft:cave_air" || exportEntry.name == "minecraft:void_air")
                exportEntry.name = "minecraft:air";

            BedrockExportBlockDef overrideDef;
            BedrockExportBlockInfo blockInfo;
            std::string javaLookupName = srcEntry.fullName;
            size_t b = javaLookupName.find('[');
            if (b != std::string::npos)
                javaLookupName = javaLookupName.substr(0, b);
            const bool hasOverrideDef = GetBedrockBlockForPaletteEntry(srcEntry, overrideDef);
            const bool shouldTrace = MCBedrockShouldTraceExportBlock(javaLookupName);

            if (ResolveBedrockExportBlock(srcEntry, blockInfo))
            {
                if (!blockInfo.bedrockID.empty())
                    exportEntry.name = blockInfo.bedrockID;

                exportEntry.states = blockInfo.bedrockStates;
            }

            if (hasOverrideDef)
            {
                if (!overrideDef.bedrockName.empty())
                    exportEntry.name = overrideDef.bedrockName;

                for (std::map<std::string, std::string>::const_iterator it = overrideDef.states.begin();
                     it != overrideDef.states.end();
                     ++it)
                {
                    exportEntry.states[it->first] = it->second;
                }

                javaPaletteLightEmission[paletteIdx] =
                    (uint8_t)std::max(0, std::min(15, overrideDef.lightEmission));
                javaPaletteLightRequiresLitState[paletteIdx] =
                    overrideDef.lightRequiresLitState ? 1 : 0;
            }
            else if (blockInfo.bedrockID.empty() && exportEntry.states.empty())
            {
                MCLog(std::string("Bedrock export: no blockindex or resource mapping for ") + javaLookupName, statePath);
            }

            // Apply dynamic Java state conversion. Java->Bedrock block-name mapping
            // must come from Resources.json / ResourcesNew.json only.
            if (shouldTrace)
            {
                std::string trace =
                    std::string("Bedrock export trace BEFORE java=") + javaLookupName +
                    " full=" + srcEntry.fullName +
                    " blockindex=" + std::to_string(srcEntry.hasCMBlockIndex ? srcEntry.cmBlockIndex : 0) +
                    " hasOverride=" + (hasOverrideDef ? "true" : "false") +
                    " conversion=" + (hasOverrideDef ? overrideDef.conversionGroup : "") +
                    " bedrock=" + exportEntry.name +
                    " states=" + MCBedrockDebugStatesToString(exportEntry.states);
                MCLog(trace, statePath);
            }

            ApplyJavaStatesToBedrockEntry(srcEntry, exportEntry);

            if (shouldTrace)
            {
                std::string trace =
                    std::string("Bedrock export trace AFTER java=") + javaLookupName +
                    " full=" + srcEntry.fullName +
                    " bedrock=" + exportEntry.name +
                    " states=" + MCBedrockDebugStatesToString(exportEntry.states);
                MCLog(trace, statePath);
            }

            if (exportEntry.name == javaLookupName && !hasOverrideDef)
            {
                MCLog(std::string("Bedrock export unmapped Java block, leaving identity: ") + javaLookupName, statePath);
            }
            const std::string paletteKey = MakeBedrockPaletteKey(exportEntry);
            std::map<std::string, uint32_t>::iterator found = bedrockPaletteLookup.find(paletteKey);
            uint32_t bedrockPaletteIndex = 0;

            if (found == bedrockPaletteLookup.end())
            {
                bedrockPaletteIndex = (uint32_t)bedrockPalette.size();
                bedrockPalette.push_back(exportEntry);
                bedrockPaletteLookup[paletteKey] = bedrockPaletteIndex;
            }
            else
            {
                bedrockPaletteIndex = found->second;
            }

            javaPaletteToBedrock[paletteIdx] = bedrockPaletteIndex;
            javaPaletteIsAir[paletteIdx] = srcEntry.isAir ? 1 : 0;
        }

        if (bedrockPalette.empty())
        {
            BedrockPaletteEntry forcedAirEntry;
            forcedAirEntry.name = "minecraft:air";
            bedrockPalette.push_back(forcedAirEntry);
        }

        for (int voxelIndex = 0; voxelIndex < 4096; ++voxelIndex)
        {
            int paletteIndex = 0;

            if (section.palette.size() > 1)
            {
                if (section.bitsPerEntry <= 0 || section.entriesPerLong <= 0 || !section.packedData)
                    return false;

                const int longIndex = voxelIndex / section.entriesPerLong;
                const int entryIndexInLong = voxelIndex % section.entriesPerLong;
                if (longIndex < 0 || longIndex >= section.packedCount)
                    return false;

                const uint64_t packedWord = (uint64_t)section.packedData[longIndex];
                const uint64_t mask = (section.bitsPerEntry >= 64)
                                          ? 0xffffffffffffffffULL
                                          : ((1ULL << section.bitsPerEntry) - 1ULL);

                paletteIndex = (int)((packedWord >> (entryIndexInLong * section.bitsPerEntry)) & mask);
                if (paletteIndex < 0 || paletteIndex >= (int)javaPaletteSize)
                    paletteIndex = 0;
            }

            int localX = 0;
            int localY = 0;
            int localZ = 0;
            DecodeJavaVoxelIndex(voxelIndex, localX, localY, localZ);

            const int rawIndex = localY + localZ * 16 + localX * 256;
            bedrockIndices[(size_t)rawIndex] = javaPaletteToBedrock[(size_t)paletteIndex];

            if (!javaPaletteIsAir[(size_t)paletteIndex])
            {
                const int worldY = section.sectionY * 16 + localY;
                const int hmIndex = localZ * 16 + localX;
                const uint16_t hmValue =
                    (uint16_t)(worldY < 0 ? 0 : (worldY > 65535 ? 65535 : worldY));

                if (hmValue > heightmap[(size_t)hmIndex])
                    heightmap[(size_t)hmIndex] = hmValue;
            }
        }

        const int bitsPerBlock = ComputeBedrockBitsPerBlock(bedrockPalette.size());

        std::string value;
        value.reserve(8192);

        value.push_back((char)9);
        value.push_back((char)1);
        value.push_back((char)((signed char)section.sectionY));

        const unsigned char storageHeader = (unsigned char)(bitsPerBlock << 1);
        value.push_back((char)storageHeader);

        const int valuesPerWord = 32 / bitsPerBlock;
        if (valuesPerWord <= 0)
            return false;

        const uint32_t mask = (bitsPerBlock == 32)
                                  ? 0xffffffffu
                                  : (uint32_t)((1u << bitsPerBlock) - 1u);
        const int wordCount = (4096 + valuesPerWord - 1) / valuesPerWord;

        for (int wordIndex = 0; wordIndex < wordCount; ++wordIndex)
        {
            uint32_t packedWord = 0;
            for (int valueIndex = 0; valueIndex < valuesPerWord; ++valueIndex)
            {
                const int globalIndex = wordIndex * valuesPerWord + valueIndex;
                if (globalIndex >= 4096)
                    break;

                const uint32_t packedIndex = bedrockIndices[(size_t)globalIndex] & mask;
                packedWord |= (packedIndex << (valueIndex * bitsPerBlock));
            }

            AppendLE32(value, packedWord);
        }

        AppendLE32(value, (uint32_t)bedrockPalette.size());

        const int32_t blockVersion = 17959425;
        for (size_t palIdx = 0; palIdx < bedrockPalette.size(); ++palIdx)
            AppendPaletteEntryNBT(value, bedrockPalette[palIdx], blockVersion);

        std::string key = prefix;
        key.push_back((char)kSubchunkTag);
        key.push_back((char)((signed char)section.sectionY));

        leveldb::Status putStatus = fDB->Put(leveldb::WriteOptions(), key, value);
        if (!putStatus.ok())
        {
            char msg[256];
            sprintf(msg,
                    "WriteChunkFromJavaChunk: failed Put for javaChunk=(%d,%d) bedrockChunk=(%d,%d) sectionY=%d.",
                    chunk->xPos,
                    chunk->zPos,
                    bx,
                    bz,
                    section.sectionY);
            MCLog(msg, statePath);
            return false;
        }

        ++writtenSubchunks;
    }

    std::string heightKey = prefix;
    heightKey.push_back((char)kHeightmapTag);

    std::string heightValue;
    heightValue.reserve(16 * 16 * 2);
    for (size_t i = 0; i < heightmap.size(); ++i)
    {
        const uint16_t h = heightmap[i];
        heightValue.push_back((char)(h & 0xff));
        heightValue.push_back((char)((h >> 8) & 0xff));
    }

    leveldb::Status heightStatus = fDB->Put(leveldb::WriteOptions(), heightKey, heightValue);
    if (!heightStatus.ok())
    {
        char msg[256];
        sprintf(msg,
                "WriteChunkFromJavaChunk: failed heightmap Put for javaChunk=(%d,%d) bedrockChunk=(%d,%d).",
                chunk->xPos,
                chunk->zPos,
                bx,
                bz);
        MCLog(msg, statePath);
        return false;
    }

    {
        std::string versionKey = prefix;
        versionKey.push_back((char)0x2c);
        std::string versionValue(1, (char)40);
        leveldb::Status versionStatus = fDB->Put(leveldb::WriteOptions(), versionKey, versionValue);
        if (!versionStatus.ok())
        {
            char msg[256];
            sprintf(msg,
                    "WriteChunkFromJavaChunk: failed Version Put for javaChunk=(%d,%d) bedrockChunk=(%d,%d).",
                    chunk->xPos,
                    chunk->zPos,
                    bx,
                    bz);
            MCLog(msg, statePath);
            return false;
        }
    }

    {
        std::string finalizedKey = prefix;
        finalizedKey.push_back((char)0x36);
        std::string finalizedValue(4, '\0');
        const int32_t finalizedState = 2;
        finalizedValue[0] = (char)(finalizedState & 0xff);
        finalizedValue[1] = (char)((finalizedState >> 8) & 0xff);
        finalizedValue[2] = (char)((finalizedState >> 16) & 0xff);
        finalizedValue[3] = (char)((finalizedState >> 24) & 0xff);
        leveldb::Status finalizedStatus = fDB->Put(leveldb::WriteOptions(), finalizedKey, finalizedValue);
        if (!finalizedStatus.ok())
        {
            char msg[256];
            sprintf(msg,
                    "WriteChunkFromJavaChunk: failed FinalizedState Put for javaChunk=(%d,%d) bedrockChunk=(%d,%d).",
                    chunk->xPos,
                    chunk->zPos,
                    bx,
                    bz);
            MCLog(msg, statePath);
            return false;
        }
    }

    char msg[256];
    sprintf(msg,
            "WriteChunkFromJavaChunk: javaChunk=(%d,%d) -> bedrockChunk=(%d,%d) wrote %d subchunks.",
            chunk->xPos,
            chunk->zPos,
            bx,
            bz,
            writtenSubchunks);
    MCLog(msg, statePath);

    return (writtenSubchunks > 0);
}

bool MCBedrockWorld::GetJavaStateString(const MCPaletteEntry &srcEntry,
                                        const std::string &key,
                                        std::string &outValue)
{
    outValue.clear();

    std::map<std::string, std::string>::const_iterator it = srcEntry.javaStates.find(key);
    if (it != srcEntry.javaStates.end())
    {
        outValue = it->second;
        return true;
    }

    const std::string quotedKey = std::string("\"") + key + "\"";
    it = srcEntry.javaStates.find(quotedKey);
    if (it != srcEntry.javaStates.end())
    {
        outValue = it->second;
        if (!outValue.empty() && outValue.front() == '"')
            outValue.erase(outValue.begin());
        if (!outValue.empty() && outValue.back() == '"')
            outValue.pop_back();
        return true;
    }

    const size_t lb = srcEntry.fullName.find('[');
    const size_t rb = srcEntry.fullName.rfind(']');
    if (lb != std::string::npos && rb != std::string::npos && rb > lb)
    {
        const std::string stateText = srcEntry.fullName.substr(lb + 1, rb - lb - 1);
        size_t cursor = 0;
        while (cursor < stateText.size())
        {
            size_t comma = stateText.find(',', cursor);
            if (comma == std::string::npos)
                comma = stateText.size();

            std::string pair = stateText.substr(cursor, comma - cursor);
            size_t eq = pair.find('=');
            if (eq != std::string::npos)
            {
                std::string k = pair.substr(0, eq);
                std::string v = pair.substr(eq + 1);

                while (!k.empty() && (k.front() == ' ' || k.front() == '\t' || k.front() == '"'))
                    k.erase(k.begin());
                while (!k.empty() && (k.back() == ' ' || k.back() == '\t' || k.back() == '"'))
                    k.pop_back();

                while (!v.empty() && (v.front() == ' ' || v.front() == '\t' || v.front() == '"'))
                    v.erase(v.begin());
                while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '"'))
                    v.pop_back();

                if (k == key)
                {
                    outValue = v;
                    return true;
                }
            }

            cursor = comma + 1;
        }
    }

    return false;
}
void MCBedrockWorld::WriteEmptyBedrockSubchunk(const std::string &prefix,
                                               int sectionY,
                                               size_t) const
{
    if (!fDB)
        return;

    std::string value;
    value.reserve(1024);

    value.push_back((char)9);                       // version
    value.push_back((char)1);                       // storage count
    value.push_back((char)((signed char)sectionY)); // subchunk Y

    const int bitsPerBlock = 1;
    const unsigned char storageHeader = (unsigned char)(bitsPerBlock << 1);
    value.push_back((char)storageHeader);

    // 4096 blocks, all palette index 0 (air)
    const int valuesPerWord = 32 / bitsPerBlock;                      // 32
    const int wordCount = (4096 + valuesPerWord - 1) / valuesPerWord; // 128
    for (int i = 0; i < wordCount; ++i)
        AppendLE32(value, 0);

    AppendLE32(value, 1); // palette size

    BedrockPaletteEntry airEntry;
    airEntry.name = "minecraft:air";
    AppendPaletteEntryNBT(value, airEntry, 17959425);

    std::string key = prefix;
    key.push_back((char)0x2f);
    key.push_back((char)((signed char)sectionY));

    fDB->Put(leveldb::WriteOptions(), key, value);
}
static bool MCBedrockStringEndsWith(const std::string &s, const std::string &suffix)
{
    return s.size() >= suffix.size() &&
           s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

static bool MCBedrockStringContains(const std::string &s, const std::string &needle)
{
    return s.find(needle) != std::string::npos;
}

static bool MCBedrockStateValueIsTrue(const std::string &v)
{
    return v == "true" || v == "1";
}

static std::string MCBedrockDebugStatesToString(const std::map<std::string, std::string> &states)
{
    std::string out = "{";
    bool first = true;
    for (std::map<std::string, std::string>::const_iterator it = states.begin();
         it != states.end();
         ++it)
    {
        if (!first)
            out += ", ";
        first = false;
        out += it->first;
        out += "=";
        out += it->second;
    }
    out += "}";
    return out;
}

static std::string StripMinecraftNamespace(const std::string &s)
{
    const std::string prefix = "minecraft:";
    if (s.rfind(prefix, 0) == 0)
        return s.substr(prefix.size());
    return s;
}
static bool MCBedrockShouldTraceExportBlock(const std::string &javaName)
{
    const std::string shortName = StripMinecraftNamespace(javaName);
    return shortName == "oak_stairs" ||
           shortName == "oak_door" ||
           shortName == "torch" ||
           shortName == "wall_torch" ||
           shortName == "wheat" ||
           shortName == "beetroots" ||
           shortName == "oak_trapdoor" ||
           shortName == "oak_fence_gate" ||
           shortName == "oak_slab" ||
           shortName == "oak_log" ||
           shortName == "cobblestone_wall" ||
           shortName == "dropper";
}

void MCBedrockWorld::ApplyJavaStatesToBedrockEntry(const MCPaletteEntry &srcEntry, BedrockPaletteEntry &ioEntry)
{
    BedrockExportBlockDef def;
    bool hasDef = GetBedrockBlockForPaletteEntry(srcEntry, def);
    ApplyDataDrivenJavaStateRulesToBedrockEntry(srcEntry, ioEntry, def, hasDef);
    StripJavaOnlyStatesFromBedrockEntry(ioEntry, def);
    PruneInvalidStatesForBlock(ioEntry);
}
void MCBedrockWorld::ApplyDataDrivenJavaStateRulesToBedrockEntry(const MCPaletteEntry &srcEntry,
                                                                 BedrockPaletteEntry &ioEntry,
                                                                 const BedrockExportBlockDef &def,
                                                                 bool hasDef)
{
    if (!hasDef)
        return;

    if (!def.defaults.empty())
        ioEntry.states = def.defaults;
    else if (!def.states.empty())
        ioEntry.states = def.states;

    for (size_t ruleIndex = 0; ruleIndex < def.stateRules.size(); ++ruleIndex)
    {
        const BedrockExportStateRule &rule = def.stateRules[ruleIndex];

        // --------------------------------------------------------------------
        // New conditional rule format:
        //
        // {
        //   "when": { "java_state": "type", "equals": "double" },
        //   "bedrock_id": "minecraft:smooth_stone_double_slab",
        //   "set_bedrock_states": { ... },
        //   "remove_bedrock_states": [ ... ]
        // }
        //
        // This is what fixes Java *_slab[type=double] -> Bedrock *_double_slab.
        // --------------------------------------------------------------------
        if (rule.hasWhen)
        {
            std::string javaValue;
            if (!GetJavaStateString(srcEntry, rule.whenJavaState, javaValue))
                continue;

            if (javaValue != rule.whenEquals)
                continue;

            if (!rule.overrideBedrockID.empty())
                ioEntry.name = rule.overrideBedrockID;

            for (std::map<std::string, std::string>::const_iterator it = rule.setBedrockStates.begin();
                 it != rule.setBedrockStates.end();
                 ++it)
            {
                ioEntry.states[it->first] = it->second;
            }

            for (size_t i = 0; i < rule.removeBedrockStates.size(); ++i)
                ioEntry.states.erase(rule.removeBedrockStates[i]);

            continue;
        }

        // --------------------------------------------------------------------
        // Old/simple rule format:
        //
        // {
        //   "java_state": "facing",
        //   "bedrock_state": "facing_direction",
        //   "value_map": { ... }
        // }
        // --------------------------------------------------------------------
        if (rule.javaState.empty() || rule.bedrockState.empty())
            continue;

        std::string javaValue;
        if (!GetJavaStateString(srcEntry, rule.javaState, javaValue))
            continue;

        std::string bedrockValue = javaValue;
        if (!rule.valueMap.empty())
        {
            std::map<std::string, std::string>::const_iterator mapped = rule.valueMap.find(javaValue);
            if (mapped == rule.valueMap.end())
                continue;
            bedrockValue = mapped->second;
        }

        ioEntry.states[rule.bedrockState] = bedrockValue;
    }

    if (!def.allowedStates.empty())
    {
        std::map<std::string, bool> allowed;
        for (size_t i = 0; i < def.allowedStates.size(); ++i)
            allowed[def.allowedStates[i].name] = true;

        for (std::map<std::string, std::string>::iterator it = ioEntry.states.begin();
             it != ioEntry.states.end();)
        {
            if (allowed.find(it->first) == allowed.end())
                it = ioEntry.states.erase(it);
            else
                ++it;
        }
    }
}


void MCBedrockWorld::PruneInvalidStatesForBlock(BedrockPaletteEntry &ioEntry)
{
    CraftMasterBlocks *blocks = GetCraftMasterBlocks();
    if (!blocks)
        return;

    MCBedrockStateInfo probe;
    const bool hasIntrinsicRef = blocks->GetBedrockIntrinsicStateInfo("direction", probe);
    const bool hasTraitRef = blocks->IsBedrockTraitStateName("north_bit");
    if (!hasIntrinsicRef && !hasTraitRef)
        return;

    std::vector<std::string> invalidKeys;
    for (std::map<std::string, std::string>::const_iterator it = ioEntry.states.begin();
         it != ioEntry.states.end();
         ++it)
    {
        if (!blocks->IsBedrockStateAllowedForBlock(ioEntry.name, it->first))
            invalidKeys.push_back(it->first);
    }

    for (size_t i = 0; i < invalidKeys.size(); ++i)
        ioEntry.states.erase(invalidKeys[i]);
}

void MCBedrockWorld::StripJavaOnlyStatesFromBedrockEntry(BedrockPaletteEntry &ioEntry, const BedrockExportBlockDef &def)
{
    if (def.stripJavaStates.empty())
        return;

    for (size_t i = 0; i < def.stripJavaStates.size(); ++i)
    {
        ioEntry.states.erase(def.stripJavaStates[i]);
    }
}

void CraftMasterBlocks::BuildAutoBedrockExportData(MCBlock *block,
                                                   std::string &outBedrockID,
                                                   std::map<std::string, std::string> &outBedrockStates,
                                                   std::vector<std::string> &outBedrockAliases)
{
    outBedrockAliases.clear();
    outBedrockStates.clear();

    if (!block)
    {
        outBedrockID = "minecraft:air";
        return;
    }

    const std::string minecraftID = block->GetMinecraftID();
    outBedrockID = minecraftID;

    std::string shortName = minecraftID;
    size_t colon = shortName.find(':');
    if (colon != std::string::npos)
        shortName = shortName.substr(colon + 1);

    outBedrockAliases.push_back(minecraftID);
    outBedrockAliases.push_back(shortName);
}
void MCBedrockWorld::AppendLE16(std::string &out, uint16_t v) const
{
    out.push_back((char)(v & 0xff));
    out.push_back((char)((v >> 8) & 0xff));
}

void MCBedrockWorld::AppendLE32(std::string &out, uint32_t v) const
{
    out.push_back((char)(v & 0xff));
    out.push_back((char)((v >> 8) & 0xff));
    out.push_back((char)((v >> 16) & 0xff));
    out.push_back((char)((v >> 24) & 0xff));
}

void MCBedrockWorld::AppendNBTName(std::string &out, const std::string &name) const
{
    AppendLE16(out, (uint16_t)name.size());
    out.append(name.data(), name.size());
}

void MCBedrockWorld::AppendNBTTagString(std::string &out, const std::string &name, const std::string &value) const
{
    out.push_back((char)8);
    AppendNBTName(out, name);
    AppendNBTName(out, value);
}

void MCBedrockWorld::AppendNBTTagInt(std::string &out, const std::string &name, int32_t value) const
{
    out.push_back((char)3);
    AppendNBTName(out, name);
    AppendLE32(out, (uint32_t)value);
}

void MCBedrockWorld::BeginNBTCompound(std::string &out, const std::string &name) const
{
    out.push_back((char)10);
    AppendNBTName(out, name);
}

void MCBedrockWorld::EndNBTCompound(std::string &out) const
{
    out.push_back((char)0);
}

void MCBedrockWorld::AppendStatePayload(std::string &out, const std::string &key, const std::string &value) const
{
    CraftMasterBlocks *blocks = GetCraftMasterBlocks();
    MCBedrockStateInfo intrinsicInfo;
    const bool hasIntrinsicInfo =
        (blocks != NULL) && blocks->GetBedrockIntrinsicStateInfo(key, intrinsicInfo);

    bool isInteger = !value.empty();
    size_t start = 0;
    if (!value.empty() && value[0] == '-')
        start = 1;

    for (size_t i = start; i < value.size(); ++i)
    {
        if (value[i] < '0' || value[i] > '9')
        {
            isInteger = false;
            break;
        }
    }

    if (value == "true" || value == "false")
    {
        out.push_back((char)1);
        AppendNBTName(out, key);
        out.push_back((value == "true") ? (char)1 : (char)0);
        return;
    }

    if (hasIntrinsicInfo && intrinsicInfo.type == "bool")
    {
        out.push_back((char)1);
        AppendNBTName(out, key);
        out.push_back(MCBedrockStateValueIsTrue(value) ? (char)1 : (char)0);
        return;
    }

    if (isInteger)
    {
        long v = std::strtol(value.c_str(), NULL, 10);
        // Force rail_direction (and similar) to INT
        if ((hasIntrinsicInfo && intrinsicInfo.type == "int") ||
            key == "direction" ||
            key == "facing_direction" ||
            key == "rail_direction" ||
            key == "weirdo_direction" ||
            key == "ground_sign_direction" ||
            key == "redstone_signal" ||
            key == "repeater_delay" ||
            key == "growth" ||
            key == "age" ||
            key == "moisturized_amount" ||
            key == "height" ||
            key == "stability" ||
            key == "vine_direction_bits" ||
            key == "cluster_count" ||
            key == "candles" ||
            key == "honey_level" ||
            key == "respawn_anchor_charge" ||
            key == "composter_fill_level" ||
            key == "fill_level")
        {
            out.push_back((char)3); // INT
            AppendNBTName(out, key);
            AppendLE32(out, (uint32_t)v);
            return;
        }

        if (v >= -32768 && v <= 32767)
        {
            out.push_back((char)2);
            AppendNBTName(out, key);
            AppendLE16(out, (uint16_t)((int16_t)v));
            return;
        }

        out.push_back((char)3);
        AppendNBTName(out, key);
        AppendLE32(out, (uint32_t)((int32_t)v));
        return;
    }

    AppendNBTTagString(out, key, value);
}
void MCBedrockWorld::AppendPaletteEntryNBT(std::string &out,
                                           const BedrockPaletteEntry &block,
                                           int32_t versionTag) const
{
    out.push_back((char)10);
    AppendNBTName(out, "");

    AppendNBTTagString(out, "name", block.name);

    out.push_back((char)10);
    AppendNBTName(out, "states");
    for (std::map<std::string, std::string>::const_iterator it = block.states.begin();
         it != block.states.end();
         ++it)
    {
        AppendStatePayload(out, it->first, it->second);
    }
    out.push_back((char)0);

    out.push_back((char)3);
    AppendNBTName(out, "version");
    AppendLE32(out, (uint32_t)versionTag);

    out.push_back((char)0);
}

std::string MCBedrockWorld::MakeBedrockPaletteKey(const BedrockPaletteEntry &entry) const
{
    std::string key = entry.name;
    for (std::map<std::string, std::string>::const_iterator it = entry.states.begin();
         it != entry.states.end();
         ++it)
    {
        key += "|";
        key += it->first;
        key += "=";
        key += it->second;
    }
    return key;
}

int MCBedrockWorld::ComputeBedrockBitsPerBlock(size_t paletteSize) const
{
    if (paletteSize <= 1)
        return 1;

    uint32_t maxPaletteIndex = (uint32_t)paletteSize - 1;
    int bitsPerBlock = 0;
    while (maxPaletteIndex > 0)
    {
        ++bitsPerBlock;
        maxPaletteIndex >>= 1;
    }

    if (bitsPerBlock < 1)
        bitsPerBlock = 1;
    if (bitsPerBlock == 7)
        bitsPerBlock = 8;
    if (bitsPerBlock > 8 && bitsPerBlock < 16)
        bitsPerBlock = 16;

    return bitsPerBlock;
}

void MCBedrockWorld::DecodeJavaVoxelIndex(int voxelIndex,
                                          int &localX,
                                          int &localY,
                                          int &localZ) const
{
    localY = voxelIndex / 256;
    const int yzRemainder = voxelIndex - localY * 256;
    localZ = yzRemainder / 16;
    localX = yzRemainder - localZ * 16;
}
bool MCBedrockWorld::ResolveBedrockExportBlock(const std::string &minecraftID,
                                               BedrockExportBlockInfo &outInfo) const
{
    outInfo.bedrockID = minecraftID;
    outInfo.bedrockStates.clear();

    CraftMasterBlocks *blocks = GetCraftMasterBlocks();
    if (!blocks)
        return false;

    MCBlock *block = blocks->GetBlockByMinecraftID(minecraftID);
    if (!block)
        return false;

    if (!block->GetBedrockID().empty())
        outInfo.bedrockID = block->GetBedrockID();

    outInfo.bedrockStates = block->GetBedrockStateProperties();
    return true;
}

bool MCBedrockWorld::ResolveBedrockExportBlock(const MCPaletteEntry &srcEntry,
                                               BedrockExportBlockInfo &outInfo) const
{
    outInfo.bedrockID = srcEntry.fullName.empty() ? "minecraft:air" : srcEntry.fullName;
    outInfo.bedrockStates.clear();

    CraftMasterBlocks *blocks = GetCraftMasterBlocks();

    MCBlock *block = srcEntry.block;
    if (!block && blocks && srcEntry.hasCMBlockIndex)
        block = blocks->GetBlockByIndex(srcEntry.cmBlockIndex);

    if (!block && blocks && !srcEntry.fullName.empty())
        block = blocks->GetBlockByMinecraftID(srcEntry.fullName);

    if (!block && blocks && !srcEntry.shortName.empty())
    {
        std::string full = "minecraft:" + srcEntry.shortName;
        block = blocks->GetBlockByMinecraftID(full);

        if (!block)
            block = blocks->FindBlockByName(srcEntry.shortName);
    }

    if (!block)
        return false;

    if (!block->GetBedrockID().empty())
        outInfo.bedrockID = block->GetBedrockID();

    outInfo.bedrockStates = block->GetBedrockStateProperties();
    return true;
}
bool MCBedrockWorld::LoadResourceOverrides()
{
    fResourceOverrides.clear();
    fResourceOverridesByBlockIndex.clear();

    auto readJsonScalarAsString = [](const rapidjson::Value &value, std::string &outValue) -> bool
    {
        if (value.IsString())
        {
            outValue = value.GetString();
            return true;
        }
        if (value.IsBool())
        {
            outValue = value.GetBool() ? "true" : "false";
            return true;
        }
        if (value.IsInt())
        {
            outValue = std::to_string(value.GetInt());
            return true;
        }
        if (value.IsUint())
        {
            outValue = std::to_string(value.GetUint());
            return true;
        }
        if (value.IsInt64())
        {
            outValue = std::to_string((long long)value.GetInt64());
            return true;
        }
        if (value.IsUint64())
        {
            outValue = std::to_string((unsigned long long)value.GetUint64());
            return true;
        }
        return false;
    };

    auto readStringMap = [&readJsonScalarAsString](const rapidjson::Value &obj,
                                                   std::map<std::string, std::string> &outMap)
    {
        if (!obj.IsObject())
            return;

        for (rapidjson::Value::ConstMemberIterator it = obj.MemberBegin();
             it != obj.MemberEnd();
             ++it)
        {
            if (!it->name.IsString())
                continue;

            std::string stringValue;
            if (readJsonScalarAsString(it->value, stringValue))
                outMap[it->name.GetString()] = stringValue;
        }
    };

    auto readStringArray = [](const rapidjson::Value &arr,
                              std::vector<std::string> &outValues)
    {
        if (!arr.IsArray())
            return;

        for (rapidjson::SizeType i = 0; i < arr.Size(); ++i)
        {
            if (arr[i].IsString())
                outValues.push_back(arr[i].GetString());
        }
    };

    auto resetDef = [](BedrockExportBlockDef &def, const std::string &javaName)
    {
        def.bedrockName = javaName;
        def.states.clear();
        def.defaults.clear();
        def.stateRules.clear();
        def.allowedStates.clear();
        def.stripJavaStates.clear();
        def.conversionGroup.clear();
        def.lightEmission = 0;
        def.lightRequiresLitState = false;
    };

    auto loadMappingsFromFile = [this,
                                 &readJsonScalarAsString,
                                 &readStringMap,
                                 &readStringArray,
                                 &resetDef](const std::string &path) -> bool
    {
        FILE *f = fopen(path.c_str(), "rb");
        if (!f)
            return false;

        char buffer[65536];
        rapidjson::FileReadStream stream(f, buffer, sizeof(buffer));

        rapidjson::Document doc;
        doc.ParseStream(stream);
        fclose(f);

        if (!doc.IsObject() || !doc.HasMember("blocks") || !doc["blocks"].IsArray())
            return false;

        const rapidjson::Value &blocks = doc["blocks"];
        for (rapidjson::SizeType i = 0; i < blocks.Size(); ++i)
        {
            const rapidjson::Value &val = blocks[i];
            if (!val.IsObject())
                continue;

            if (!val.HasMember("minecraft_id") || !val["minecraft_id"].IsString())
                continue;

            const std::string javaName = val["minecraft_id"].GetString();
            const int blockIndex =
                (val.HasMember("blockindex") && val["blockindex"].IsString())
                    ? atoi(val["blockindex"].GetString())
                    : ((val.HasMember("blockindex") && val["blockindex"].IsInt())
                           ? val["blockindex"].GetInt()
                           : 0);

            BedrockExportBlockDef def;
            resetDef(def, javaName);

            if (val.HasMember("bedrock_id") && val["bedrock_id"].IsString())
                def.bedrockName = val["bedrock_id"].GetString();

            if (val.HasMember("bedrock_states") && val["bedrock_states"].IsObject())
            {
                readStringMap(val["bedrock_states"], def.states);
                def.defaults = def.states;
            }

            if (val.HasMember("export") && val["export"].IsObject())
            {
                const rapidjson::Value &exportObj = val["export"];

                if (exportObj.HasMember("defaults") && exportObj["defaults"].IsObject())
                {
                    def.defaults.clear();
                    readStringMap(exportObj["defaults"], def.defaults);
                    def.states = def.defaults;
                }

                if (exportObj.HasMember("conversion_mode") && exportObj["conversion_mode"].IsString())
                    def.conversionGroup = exportObj["conversion_mode"].GetString();
                else if (exportObj.HasMember("conversion_group") && exportObj["conversion_group"].IsString())
                    def.conversionGroup = exportObj["conversion_group"].GetString();

                if (exportObj.HasMember("allowed_bedrock_states") && exportObj["allowed_bedrock_states"].IsArray())
                {
                    const rapidjson::Value &allowedStates = exportObj["allowed_bedrock_states"];
                    for (rapidjson::SizeType a = 0; a < allowedStates.Size(); ++a)
                    {
                        if (!allowedStates[a].IsObject())
                            continue;

                        BedrockExportAllowedState allowedState;
                        if (allowedStates[a].HasMember("name") && allowedStates[a]["name"].IsString())
                            allowedState.name = allowedStates[a]["name"].GetString();
                        if (allowedStates[a].HasMember("type") && allowedStates[a]["type"].IsString())
                            allowedState.type = allowedStates[a]["type"].GetString();

                        if (!allowedState.name.empty())
                            def.allowedStates.push_back(allowedState);
                    }
                }

                if (exportObj.HasMember("state_rules") && exportObj["state_rules"].IsArray())
                {
                    const rapidjson::Value &stateRules = exportObj["state_rules"];
                    for (rapidjson::SizeType r = 0; r < stateRules.Size(); ++r)
                    {
                        const rapidjson::Value &ruleObj = stateRules[r];
                        if (!ruleObj.IsObject())
                            continue;

                        BedrockExportStateRule rule;

                        // Old/simple rule format:
                        // {
                        //   "java_state": "facing",
                        //   "bedrock_state": "facing_direction",
                        //   "value_map": { ... }
                        // }
                        if (ruleObj.HasMember("java_state") && ruleObj["java_state"].IsString())
                            rule.javaState = ruleObj["java_state"].GetString();
                        if (ruleObj.HasMember("bedrock_state") && ruleObj["bedrock_state"].IsString())
                            rule.bedrockState = ruleObj["bedrock_state"].GetString();

                        if (ruleObj.HasMember("value_map") && ruleObj["value_map"].IsObject())
                            readStringMap(ruleObj["value_map"], rule.valueMap);

                        // New conditional rule format:
                        // {
                        //   "when": { "java_state": "type", "equals": "double" },
                        //   "bedrock_id": "minecraft:smooth_stone_double_slab",
                        //   "set_bedrock_states": { ... },
                        //   "remove_bedrock_states": [ ... ]
                        // }
                        if (ruleObj.HasMember("when") && ruleObj["when"].IsObject())
                        {
                            const rapidjson::Value &whenObj = ruleObj["when"];

                            if (whenObj.HasMember("java_state") && whenObj["java_state"].IsString())
                            {
                                rule.hasWhen = true;
                                rule.whenJavaState = whenObj["java_state"].GetString();
                            }

                            if (whenObj.HasMember("equals"))
                            {
                                std::string equalsValue;
                                if (readJsonScalarAsString(whenObj["equals"], equalsValue))
                                {
                                    rule.hasWhen = true;
                                    rule.whenEquals = equalsValue;
                                }
                            }
                        }

                        if (ruleObj.HasMember("bedrock_id") && ruleObj["bedrock_id"].IsString())
                            rule.overrideBedrockID = ruleObj["bedrock_id"].GetString();

                        if (ruleObj.HasMember("set_bedrock_states") && ruleObj["set_bedrock_states"].IsObject())
                            readStringMap(ruleObj["set_bedrock_states"], rule.setBedrockStates);

                        if (ruleObj.HasMember("remove_bedrock_states") && ruleObj["remove_bedrock_states"].IsArray())
                            readStringArray(ruleObj["remove_bedrock_states"], rule.removeBedrockStates);

                        const bool isOldStyleRule = (!rule.javaState.empty() && !rule.bedrockState.empty());
                        const bool isWhenRule =
                            rule.hasWhen &&
                            !rule.whenJavaState.empty() &&
                            (!rule.overrideBedrockID.empty() ||
                             !rule.setBedrockStates.empty() ||
                             !rule.removeBedrockStates.empty());

                        if (isOldStyleRule || isWhenRule)
                            def.stateRules.push_back(rule);
                    }
                }

                if (exportObj.HasMember("strip_java_states") && exportObj["strip_java_states"].IsArray())
                    readStringArray(exportObj["strip_java_states"], def.stripJavaStates);

                if (exportObj.HasMember("light_emission") && exportObj["light_emission"].IsInt())
                    def.lightEmission = exportObj["light_emission"].GetInt();

                if (exportObj.HasMember("light_requires_lit_state") && exportObj["light_requires_lit_state"].IsBool())
                    def.lightRequiresLitState = exportObj["light_requires_lit_state"].GetBool();
            }

            if (val.HasMember("bedrock_light_emission") && val["bedrock_light_emission"].IsInt())
                def.lightEmission = val["bedrock_light_emission"].GetInt();

            if (val.HasMember("bedrock_light_requires_lit_state") && val["bedrock_light_requires_lit_state"].IsBool())
                def.lightRequiresLitState = val["bedrock_light_requires_lit_state"].GetBool();

            auto registerJavaOverride = [this, &def](const std::string &key)
            {
                if (key.empty())
                    return;

                fResourceOverrides[key] = def;

                const size_t colon = key.find(':');
                if (colon != std::string::npos && colon + 1 < key.size())
                    fResourceOverrides[key.substr(colon + 1)] = def;
            };

            registerJavaOverride(javaName);

            if (blockIndex > 0)
                fResourceOverridesByBlockIndex[blockIndex] = def;

            if (val.HasMember("aliases") && val["aliases"].IsArray())
            {
                const rapidjson::Value &aliases = val["aliases"];
                for (rapidjson::SizeType a = 0; a < aliases.Size(); ++a)
                {
                    if (aliases[a].IsString())
                        registerJavaOverride(aliases[a].GetString());
                }
            }

            if (val.HasMember("java_aliases") && val["java_aliases"].IsArray())
            {
                const rapidjson::Value &javaAliases = val["java_aliases"];
                for (rapidjson::SizeType a = 0; a < javaAliases.Size(); ++a)
                {
                    if (javaAliases[a].IsString())
                        registerJavaOverride(javaAliases[a].GetString());
                }
            }
        }

        return true;
    };

    std::string wwwDir;
    GetCurrentWWWPath(wwwDir);

    const std::string versionFolder = "26.1";
    const std::string craftMasterAssetsPath = MCJoinPath(MCJoinPath(wwwDir, "Assets"), "CraftMaster");
    const std::string versionAssetsPath = MCJoinPath(craftMasterAssetsPath, versionFolder);
    const std::string baseResourcesPath = MCJoinPath(versionAssetsPath, "Resources.json");
    const std::string overrideResourcesPath = MCJoinPath(versionAssetsPath, "ResourcesNew.json");

    bool loadedAnything = false;

    if (loadMappingsFromFile(baseResourcesPath))
    {
        loadedAnything = true;
        MCLog(std::string("Loaded Bedrock export base resources from ") + baseResourcesPath);
    }
    else
    {
        MCLog(std::string("Failed to load Bedrock export base resources from ") + baseResourcesPath);
    }

    if (loadMappingsFromFile(overrideResourcesPath))
    {
        loadedAnything = true;
        MCLog(std::string("Loaded Bedrock export overrides from ") + overrideResourcesPath);
    }
    else
    {
        MCLog(std::string("No Bedrock export override file at ") + overrideResourcesPath);
    }

    MCLog(std::string("Loaded Bedrock export mappings count=") + std::to_string(fResourceOverrides.size()));
    return loadedAnything;
}


bool MCBedrockWorld::GetBedrockBlockForPaletteEntry(const MCPaletteEntry &srcEntry,
                                                    BedrockExportBlockDef &outDef)
{
    if (fResourceOverrides.empty() && fResourceOverridesByBlockIndex.empty())
        LoadResourceOverrides();

    int blockIndex = 0;
    if (srcEntry.hasCMBlockIndex)
        blockIndex = srcEntry.cmBlockIndex;
    else if (srcEntry.block)
        blockIndex = srcEntry.block->GetBlockID();

    if (blockIndex > 0)
    {
        std::map<int, BedrockExportBlockDef>::iterator bit = fResourceOverridesByBlockIndex.find(blockIndex);
        if (bit != fResourceOverridesByBlockIndex.end())
        {
            outDef = bit->second;
            return true;
        }
    }

    return GetBedrockBlockFromJava(srcEntry.fullName, outDef);
}

bool MCBedrockWorld::JavaPaletteEntryIsLit(const MCPaletteEntry &srcEntry) const

{

    // For now, default to lit.

    // Later, if you carry Java blockstate properties through MCPaletteEntry,

    // read the actual "lit" / "lit=true" / "powered" style properties here.

    (void)srcEntry;

    return true;
}

void MCBedrockWorld::PackNibbleLightArray(const std::vector<uint8_t> &lightValues,

                                          std::string &outPacked) const

{

    outPacked.assign(2048, '\0');

    for (int i = 0; i < 4096; i += 2)

    {

        const uint8_t a = (uint8_t)(lightValues[(size_t)i] & 0x0F);

        const uint8_t b = (uint8_t)(lightValues[(size_t)i + 1] & 0x0F);

        outPacked[(size_t)(i / 2)] = (char)(a | (b << 4));
    }
}
bool MCBedrockWorld::GetBedrockBlockFromJava(const std::string &javaName,
                                             BedrockExportBlockDef &outDef)
{
    if (fResourceOverrides.empty())
        LoadResourceOverrides();

    std::string normalizedJavaName = javaName;
    const size_t stateBracket = normalizedJavaName.find('[');
    if (stateBracket != std::string::npos)
        normalizedJavaName = normalizedJavaName.substr(0, stateBracket);

    std::map<std::string, BedrockExportBlockDef>::iterator it = fResourceOverrides.find(normalizedJavaName);
    if (it != fResourceOverrides.end())
    {
        outDef = it->second;
        return true;
    }

    std::string shortName = normalizedJavaName;
    size_t colon = shortName.find(':');
    if (colon != std::string::npos && colon + 1 < shortName.size())
        shortName = shortName.substr(colon + 1);

    it = fResourceOverrides.find(shortName);
    if (it != fResourceOverrides.end())
    {
        outDef = it->second;
        return true;
    }

    outDef.bedrockName.clear();
    outDef.states.clear();
    outDef.defaults.clear();
    outDef.stateRules.clear();
    outDef.allowedStates.clear();
    outDef.stripJavaStates.clear();
    outDef.conversionGroup.clear();
    outDef.lightEmission = 0;
    outDef.lightRequiresLitState = false;
    return false;
}
