#pragma once

#include "CraftMaster/FormatSupport/minecraft/MCWorld.h"

#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/rapidjson.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/document.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/filereadstream.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/filewritestream.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/reader.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/writer.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/prettywriter.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/stringbuffer.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace leveldb
{
    class DB;
    class Iterator;
}

struct BedrockExportBlockInfo
{
    std::string bedrockID;
    std::map<std::string,std::string> bedrockStates;
};

struct BedrockPaletteEntry
{
    std::string name;
    std::map<std::string, std::string> states;
};

struct BedrockExportStateRule
{
    std::string javaState;
    std::string bedrockState;
    std::map<std::string, std::string> valueMap;
    
    bool hasWhen = false;
    std::string whenJavaState;
    std::string whenEquals;

    std::string overrideBedrockID;
    std::map<std::string, std::string> setBedrockStates;
    std::vector<std::string> removeBedrockStates;

};

struct BedrockExportAllowedState
{
    std::string name;
    std::string type;
};

struct BedrockExportBlockDef
{
    std::string bedrockName;
    std::map<std::string, std::string> states;
    std::map<std::string, std::string> defaults;
    std::vector<BedrockExportStateRule> stateRules;
    std::vector<BedrockExportAllowedState> allowedStates;
    std::vector<std::string> stripJavaStates;
    std::string conversionGroup;
    int lightEmission;
    bool lightRequiresLitState;
};

class MCBedrockChunk;

class MCBedrockWorld : public MCWorld
{
public:
    MCBedrockWorld();
    virtual ~MCBedrockWorld();

    virtual int LoadLevel(char *path, std::string folderName, MCDimension dim) override;
    virtual int LoadWorld(char *path, std::string folderName, MCDimension dim) override;
    virtual void UnloadRegions() override;
    virtual void CalculateWorldBounds(MCRect &worldBounds, MCDimension dim, std::string levelName) override;
    virtual void CollectRenderableChunks(MCDimension dim, std::vector<MCChunkRenderTask>& outTasks) override;

    bool OpenDatabase();
    void CloseDatabase();
    bool IsBedrockWorldFolder(const std::string& worldFolderPath) const;
    leveldb::DB* GetDB() const;

    std::string GetStateLogPath(MCDimension dim) const;
    void GetMapPathInfo(MCDimension dim, std::string& outMapPathPartial, std::string& outMapNamePart) const;
    std::string GetWorldDBPath() const;
    int GetBedrockDimensionID(MCDimension dim) const;
    bool BuildChunkKeyPrefix(int chunkX,
                             int chunkZ,
                             MCDimension dim,
                             std::string& outPrefix,
                             size_t& outTagOffset) const;

public:
    void WriteEmptyBedrockSubchunk(const std::string& prefix,
                                   int sectionY,
                                   size_t tagOffset) const;
    bool InitFromTemplate(const std::string& templateMCWorldPath,
                          const std::string& outputWorldFolderPath,
                          const std::string& exportWorldName,
                          const std::string& logPath);
    bool OpenExistingExportWorld(const std::string& outputWorldFolderPath,
                                 const std::string& exportWorldName,
                                 MCDimension dim,
                                 const std::string& logPath);

    bool PackageToMCWorld(const std::string& outputMCWorldPath,
                          const std::string& logPath);
    bool CreateNewWorld(const std::string& worldFolderPath,
                        const std::string& worldName,
                        int64_t seed = 0);

    bool WriteLevelDat(const std::string& worldName,
                       int64_t seed,
                       int spawnX,
                       int spawnY,
                       int spawnZ);

    bool WriteFlatTestChunk(int chunkX,
                            int chunkZ,
                            MCDimension dim,
                            int groundY = 4);

    bool ExportFlatTestWorld(const std::string& worldFolderPath,
                             const std::string& worldName,
                             int chunkX = 0,
                             int chunkZ = 0,
                             int groundY = 4,
                             int64_t seed = 0);

    bool ExportRenderableChunk(MCChunk* chunk, MCDimension dim);
    bool JavaPaletteEntryIsLit(const MCPaletteEntry& srcEntry) const;
    void PackNibbleLightArray(const std::vector<uint8_t>& lightValues,
                              std::string& outPacked) const;
protected:
    struct BedrockChunkCoord
    {
        int chunkX = 0;
        int chunkZ = 0;
        MCDimension dimension = kDimensionOverworld;

        bool operator<(const BedrockChunkCoord& other) const
        {
            if (dimension != other.dimension)
                return dimension < other.dimension;
            if (chunkZ != other.chunkZ)
                return chunkZ < other.chunkZ;
            return chunkX < other.chunkX;
        }
    };

    bool EnumerateChunkCoords(MCDimension dim, std::vector<BedrockChunkCoord>& outCoords);
    MCBedrockChunk* GetOrCreateChunk(const BedrockChunkCoord& coord);
    std::string GetDBPath() const;
    bool WriteChunkFromJavaChunk(MCChunk* chunk, MCDimension dim);
    bool ExportChunkFromJavaChunk(MCChunk* chunk, MCDimension dim);

protected:
    bool ResolveBedrockExportBlock(const std::string& minecraftID,
                                   BedrockExportBlockInfo& outInfo) const;
    bool ResolveBedrockExportBlock(const MCPaletteEntry& srcEntry,
                                   BedrockExportBlockInfo& outInfo) const;
    void AppendLE16(std::string& out, uint16_t v) const;
    void AppendLE32(std::string& out, uint32_t v) const;
    void AppendNBTName(std::string& out, const std::string& name) const;
    void AppendNBTTagString(std::string& out, const std::string& name, const std::string& value) const;
    void AppendNBTTagInt(std::string& out, const std::string& name, int32_t value) const;
    void BeginNBTCompound(std::string& out, const std::string& name) const;
    void EndNBTCompound(std::string& out) const;
    void AppendStatePayload(std::string& out, const std::string& key, const std::string& value) const;
    bool GetJavaStateString(const MCPaletteEntry& srcEntry,
                                            const std::string& key,
                            std::string& outValue);
    void ApplyJavaStatesToBedrockEntry(const MCPaletteEntry& srcEntry,
                                                       BedrockPaletteEntry& ioEntry);
    leveldb::DB* fDB;
    std::string fDBPath;
    std::string fWorldFolderPath;
    std::map<BedrockChunkCoord, std::unique_ptr<MCBedrockChunk>> fBedrockChunkMap;
    
    std::map<std::string, BedrockExportBlockDef> fResourceOverrides;
    std::map<int, BedrockExportBlockDef> fResourceOverridesByBlockIndex;

    bool LoadResourceOverrides();
    bool GetBedrockBlockForPaletteEntry(const MCPaletteEntry& srcEntry,
                                        BedrockExportBlockDef& outDef);
    bool GetBedrockBlockFromJava(const std::string& javaName,
                                 BedrockExportBlockDef& outDef);
    
    void AppendPaletteEntryNBT(std::string& out,
                               const BedrockPaletteEntry& block,
                               int32_t versionTag) const;
    std::string MakeBedrockPaletteKey(const BedrockPaletteEntry& entry) const;
    int ComputeBedrockBitsPerBlock(size_t paletteSize) const;
    void DecodeJavaVoxelIndex(int voxelIndex,
                              int& localX,
                              int& localY,
                              int& localZ) const;

    void ApplyDataDrivenJavaStateRulesToBedrockEntry(const MCPaletteEntry& srcEntry, BedrockPaletteEntry& ioEntry, const BedrockExportBlockDef& def, bool hasDef);
    
    void PruneInvalidStatesForBlock(BedrockPaletteEntry& ioEntry);
    void StripJavaOnlyStatesFromBedrockEntry(BedrockPaletteEntry& ioEntry, const BedrockExportBlockDef& def);
    
};
