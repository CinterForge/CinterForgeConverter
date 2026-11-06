//
//  CraftMasterPlayers.h
//  CraftMaster
//

#ifndef __CraftMasterPlayers__
#define __CraftMasterPlayers__

#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBTReader.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBT.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/document.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/filereadstream.h"

#include <map>
#include <set>
#include <string>
#include <vector>

struct MCSkinInfo
{
    int id;
    std::string hash;
    std::string cachePath;
    std::string copiedPath;
    std::string bestName;
    std::string bestUUID;
    std::set<std::string> names;
    std::set<std::string> uuids;
    std::set<std::string> sources;
    long long fileSize;
    std::string timestamp;
    bool copied;

    MCSkinInfo() : id(-1), fileSize(0), copied(false) {}
    
    
     std::set<std::string> candidateNames;
     std::set<std::string> candidateUUIDs;
     std::set<int> candidatePlayerIDs;
    

};

struct MCPlayerInfo
{
    int id;
    std::string uuid;
    std::set<std::string> names;
    std::set<std::string> worlds;
    std::set<std::string> sources;
    std::set<int> skins;
    std::set<int> candidateSkins;
    std::string playerName;
    std::string currentSkinHash;
    std::string currentSkinURL;
    std::string currentSkinModel;
    std::string downloadedCurrentSkinPath;
    bool hasPlayerdata;
    bool hasStats;
    bool hasAdvancements;

    std::string playerdataPath;
    std::string statsPath;
    std::string advancementsPath;

    std::map<std::string, long long> stats;
    std::set<std::string> completedAdvancements;
    std::map<std::string, int> advancementCriteriaCounts;

    bool hasPosition;
    double posX, posY, posZ, yaw, pitch;
    std::string dimension;
    int playerGameType;
    float health;
    int foodLevel;
    float saturationLevel;
    int xpLevel;
    int xpTotal;

    bool hasSpawn;
    int spawnX, spawnY, spawnZ;

    std::vector<std::string> inventorySummary;
    std::vector<std::string> enderInventorySummary;
    std::vector<std::string> skullOwnersFoundInData;

    MCPlayerInfo();
};
struct MCLogScanInfo
{
    std::string path;
    std::string timestamp;
    long long size;
    long long offset;
    bool done;

    MCLogScanInfo()
    {
        size = 0;
        offset = 0;
        done = false;
    }
};

struct MCResolvedProfileCacheEntry
{
    std::string uuid;     // dashed, lowercase
    std::string name;     // current Mojang name
    std::string skinHash; // trailing textures.minecraft.net hash
    std::string skinURL;  // full skin URL
    std::string model;    // "" or "slim"
    std::string source;   // userdata_cache / python_bridge / mojang_name_lookup
};

class CraftMasterPlayers
{
public:
    CraftMasterPlayers();
    virtual ~CraftMasterPlayers();

    void Initialize();
    bool LoadedSnapshot() const { return fLoadedSnapshot; }
    void Terminate();

    bool ReadPlayersJSON();
    bool WritePlayersJSON();
    bool ScanForPlayerUpdates();

    void ScanLocalMinecraftData();
    void ScanSkinCache();
    void ScanUsercache();
    void ScanWorldPlayers();
    void ScanLogsForNames();

    std::string GetMinecraftRootPath();
    std::string GetSkinCachePath();
    std::string GetUsercachePath();
    std::string GetLogsPath();
    std::string GetPlayersJSONPath();
    std::string GetPlayersJSONFolder();

    void AddOrUpdatePlayerUUID(std::string uuid);
    void AddPlayerNameForUUID(std::string uuid, std::string name);
    void AddPlayerWorldForUUID(std::string uuid, std::string worldName);
    void AddPlayerSourceForUUID(std::string uuid, std::string sourceName);
    void AddPlayerSkinForUUID(std::string uuid, int skinID);

    bool CopyNamedSkin(MCSkinInfo &skinInfo);

    MCPlayerInfo *GetPlayer(std::string uuid);
    MCSkinInfo *GetSkin(int skinID);
    
    static std::string JSONEscape(const std::string &s);
protected:
    bool fLoadedSnapshot = false;
protected:
protected:
    
    bool ReadJSONBoolFlexible(const rapidjson::Value &obj, const char *key, bool defaultValue) const;
    int ReadJSONIntFlexible(const rapidjson::Value &obj, const char *key, int defaultValue) const;
    double ReadJSONDoubleFlexible(const rapidjson::Value &obj, const char *key, double defaultValue) const;

    std::string GetPlayerFolderPath(const MCPlayerInfo &player) const;
    std::string GetPlayerSkinsFolderPath(const MCPlayerInfo &player) const;

    std::string BuildSkinFileName(const MCPlayerInfo &player, const std::string &skinHash) ;
    std::string GetPlayersExportFolder();
    std::string GetPlayerExportFolder(const MCPlayerInfo &player) const;
    bool PlayerMatchesLogLine(const MCPlayerInfo &player, const std::string &line) const;
    void WriteJSONStringArray(FILE *f, const std::set<std::string> &values);
    void WriteJSONStringArray(FILE *f, const std::vector<std::string> &values);
    void WriteJSONIntSetArray(FILE *f, const std::set<int> &values);
    void ExportPerPlayerDataFiles();
    void ExportPlayerDataFile(const MCPlayerInfo &player);
    
    int FindPlayerIDByName(std::string playerName);
    MCPlayerInfo *GetPlayerByName(std::string playerName);
    MCPlayerInfo *GetOrCreatePlayerByName(const std::string &playerName);
    void EnsurePlayerHasNameAndUUID(const std::string &uuid, const std::string &playerName);
    void AddPlayerSourceForName(std::string playerName, std::string sourceName);
    bool DownloadCurrentSkinForResolvedProfile(MCPlayerInfo &player, const MCResolvedProfileCacheEntry &resolved);
    
    bool IsDashedUUID(const std::string &s) const;
    
    bool ParseGZipLogFileOnce(const std::string &logPath);
    bool ParsePlainLogFileIncremental(const std::string &logPath);
    
    void ParseTextureEvidenceFromLogLines(const std::vector<std::string> &lines);
    
    bool ParseLogFile(std::string logPath);
    int FindPlayerID(std::string uuid);
    int FindSkinIDForHash(std::string hash);
    void ScanWorldFolderForPlayers(std::string worldName, std::string folderPath, std::string sourceName);
    void ScanLevelDatForPlayer(std::string worldName, std::string levelDatPath);
    bool LoadNBTFile(const std::string &filePath, MCNodeMap &nodeMap, MCNodeList &nodeList);
    void FreeNBTNodeList(MCNodeList &nodeList);
    void ParseStatsJSONForPlayer(MCPlayerInfo &player);
    void ParseAdvancementsJSONForPlayer(MCPlayerInfo &player);
    void ParsePlayerdataForPlayer(MCPlayerInfo &player);
    void ParseLevelDatPlayerNBT(MCPlayerInfo &player, MCNodeMap &rootNodeMap);
    void ParseUUIDAndNameFromLogLine(const std::string &line);
    void ParseJoinedGameFromLogLine(const std::string &line);
    void ExtractInventoryFromPlayerdataNode(MCPlayerInfo &player, MCNode *inventoryNode, bool isEnder);
    void ExtractHeadOwnerFromItemNode(MCPlayerInfo &player, MCCompoundNode *itemNode);
    void AddSkinEvidenceForPlayer(MCPlayerInfo &player, std::string playerName, std::string playerUUID);
    void MergeLoadedPlayerInfo(MCPlayerInfo &dest, const MCPlayerInfo &src);
    
    void ResolvePlayerSkinLinks();
    void AddCandidateSkinForUUID(std::string uuid, int skinID);
    bool PlayerHasName(const MCPlayerInfo &player, const std::string &name) const;
    bool SkinHasName(const MCSkinInfo &skin, const std::string &name) const;
    bool SkinHasUUID(const MCSkinInfo &skin, const std::string &uuid) const;
    bool IsSkinClaimedConfirmed(const MCSkinInfo &skin) const;
    
    std::string ReadWholeFile(std::string filePath);
    bool LooksLikeUUIDNoDashes(const std::string &s) const;
    bool LooksLikeSHA1(const std::string &s);
    std::string AddUUIDDashes(const std::string &s) const;
    std::string LowerString(const std::string &s) const;
    std::string UUIDFromIntArrayNode(MCNode *node);
    long long GetFileSizeSafe(std::string filePath);
    std::string GetFileTimestampSafe(std::string filePath);
    
    std::string GetPlayersFolderPath() const;
    std::string GetPlayerFolderPath2(const MCPlayerInfo &player) const;
    std::string GetPlayerExportJSONPath(const MCPlayerInfo &player) const;
    std::string GetOwnedSkinPathForPlayer(const MCPlayerInfo &player, const std::string &skinHash) const;
    std::string GetRelativePathFromPlayersRoot(const std::string &path) const;

    MCPlayerInfo *FindOwnerForSkin(const MCSkinInfo &skin);

    void RelocateAllOwnedSkinsIntoPlayerFolders();
    void CleanupLegacySkinsFolder();
    
    std::vector<MCPlayerInfo> fPlayerList;
    std::vector<MCSkinInfo> fSkinList;
    std::set<std::string> fCandidateNamesFromLogs;
    std::map<std::string, MCLogScanInfo> fLogScanState;
};

CraftMasterPlayers *GetCraftMasterPlayers();

#endif
