//
//  CraftMasterPlayers.cpp
//  CraftMaster
//

#include "CinterForge/CinterForgePythonBridge.h"
#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/FormatSupport/minecraft/MCPlayers.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <map>
#include <vector>
#include <set>
#include <zlib.h>

using namespace rapidjson;



static std::map<std::string, MCResolvedProfileCacheEntry> gResolvedProfileCache;
static std::set<std::string> gDiscontinuedProfileNames;

static std::string MCTrimStringStatic(const std::string &s)
{
    size_t start = 0;
    while (start < s.size() && std::isspace((unsigned char)s[start]))
        start++;

    size_t end = s.size();
    while (end > start && std::isspace((unsigned char)s[end - 1]))
        end--;

    return s.substr(start, end - start);
}

static std::string MCLowerStringStatic(const std::string &s)
{
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c)
                   { return (char)std::tolower(c); });
    return out;
}

static bool MCLooksLikeUUIDNoDashesStatic(const std::string &s)
{
    if (s.size() != 32)
        return false;
    for (size_t i = 0; i < s.size(); i++)
        if (!std::isxdigit((unsigned char)s[i]))
            return false;
    return true;
}

static bool MCIsDashedUUIDStatic(const std::string &s)
{
    if (s.size() != 36)
        return false;
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (i == 8 || i == 13 || i == 18 || i == 23)
        {
            if (s[i] != '-')
                return false;
        }
        else if (!std::isxdigit((unsigned char)s[i]))
        {
            return false;
        }
    }
    return true;
}

static std::string MCAddUUIDDashesStatic(const std::string &s)
{
    if (!MCLooksLikeUUIDNoDashesStatic(s))
        return s;
    return s.substr(0, 8) + "-" + s.substr(8, 4) + "-" + s.substr(12, 4) + "-" + s.substr(16, 4) + "-" + s.substr(20, 12);
}

static std::string MCNormalizeUUIDStatic(std::string s)
{
    s = MCLowerStringStatic(s);
    while (!s.empty() && std::isspace((unsigned char)s.back()))
        s.pop_back();
    while (!s.empty() && std::isspace((unsigned char)s.front()))
        s.erase(s.begin());
    if (MCLooksLikeUUIDNoDashesStatic(s))
        return MCAddUUIDDashesStatic(s);
    if (MCIsDashedUUIDStatic(s))
        return s;
    return "";
}

static bool MCIsLikelyPlayerNameStatic(const std::string &s)
{
    std::string t = MCTrimStringStatic(s);
    if (t.empty() || t.size() > 32)
        return false;
    for (size_t i = 0; i < t.size(); i++)
    {
        unsigned char c = (unsigned char)t[i];
        if (!(std::isalnum(c) || c == '_'))
            return false;
    }
    return true;
}

static std::string MCJSONEscapeStatic(const std::string &s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); i++)
    {
        unsigned char c = (unsigned char)s[i];
        switch (c)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            out += (c < 0x20 ? '?' : (char)c);
            break;
        }
    }
    return out;
}

static std::string MCPercentEncode(const std::string &s)
{
    static const char *hex = "0123456789ABCDEF";
    std::string out;
    for (size_t i = 0; i < s.size(); i++)
    {
        unsigned char c = (unsigned char)s[i];
        if ((c >= 'A' && c <= 'Z') ||
            (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~')
        {
            out += (char)c;
        }
        else
        {
            out += '%';
            out += hex[(c >> 4) & 0xF];
            out += hex[c & 0xF];
        }
    }
    return out;
}

static std::string MCStripUUIDDashes(const std::string &s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); i++)
        if (s[i] != '-')
            out += s[i];
    return out;
}

static std::string MCExtractTextureHashFromURL(const std::string &url)
{
    size_t slash = url.find_last_of('/');
    if (slash == std::string::npos)
        return "";
    std::string tail = MCLowerStringStatic(url.substr(slash + 1));
    if (tail.size() < 20)
        return "";
    for (size_t i = 0; i < tail.size(); i++)
        if (!std::isxdigit((unsigned char)tail[i]))
            return "";
    return tail;
}
static std::string MCGetProfileCacheFolder()
{
    std::string root;
    GetCraftMasterDataPath(root);
#ifdef WIN32
    if (!root.empty() && root[root.size() - 1] != '\\')
        root += "\\";
#else
    if (!root.empty() && root[root.size() - 1] != '/')
        root += "/";
#endif
    MCCreateDirectory(root);
    return root;
}

static std::string MCGetProfileCachePath()
{
#ifdef WIN32
    return MCGetProfileCacheFolder() + "UserData.json";
#else
    return MCGetProfileCacheFolder() + "UserData.json";
#endif
}


static std::string MCNormalizeProfileNameKey(const std::string &playerName)
{
    return MCLowerStringStatic(MCTrimStringStatic(playerName));
}

static bool MCIsDiscontinuedProfileName(const std::string &playerName)
{
    std::string key = MCNormalizeProfileNameKey(playerName);
    if (key.empty())
        return false;
    return gDiscontinuedProfileNames.find(key) != gDiscontinuedProfileNames.end();
}

static void MCMarkDiscontinuedProfileName(const std::string &playerName)
{
    std::string key = MCNormalizeProfileNameKey(playerName);
    if (key.empty())
        return;
    gDiscontinuedProfileNames.insert(key);
}


static bool MCBuildResolvedProfileFromProfileObject(const Value &profileObj, MCResolvedProfileCacheEntry &entry)
{
    entry = MCResolvedProfileCacheEntry();
    if (!profileObj.IsObject())
        return false;

    if (profileObj.HasMember("uuid") && profileObj["uuid"].IsString())
        entry.uuid = MCNormalizeUUIDStatic(profileObj["uuid"].GetString());
    else if (profileObj.HasMember("uuid_nodash") && profileObj["uuid_nodash"].IsString())
        entry.uuid = MCNormalizeUUIDStatic(profileObj["uuid_nodash"].GetString());
    else if (profileObj.HasMember("id") && profileObj["id"].IsString())
        entry.uuid = MCNormalizeUUIDStatic(profileObj["id"].GetString());

    if (profileObj.HasMember("name") && profileObj["name"].IsString())
        entry.name = profileObj["name"].GetString();
    if (profileObj.HasMember("skin_hash") && profileObj["skin_hash"].IsString())
        entry.skinHash = MCLowerStringStatic(profileObj["skin_hash"].GetString());
    if (profileObj.HasMember("skin_url") && profileObj["skin_url"].IsString())
        entry.skinURL = profileObj["skin_url"].GetString();
    if (profileObj.HasMember("model") && profileObj["model"].IsString())
        entry.model = profileObj["model"].GetString();
    if (profileObj.HasMember("source") && profileObj["source"].IsString())
        entry.source = profileObj["source"].GetString();

    if (entry.skinHash == "" && entry.skinURL != "")
        entry.skinHash = MCExtractTextureHashFromURL(entry.skinURL);

    return entry.uuid != "";
}

static bool MCBuildResolvedProfileFromAnyJSON(const Value &root, MCResolvedProfileCacheEntry &entry)
{
    entry = MCResolvedProfileCacheEntry();
    if (!root.IsObject())
        return false;

    if (root.HasMember("profile") && root["profile"].IsObject())
    {
        if (MCBuildResolvedProfileFromProfileObject(root["profile"], entry))
        {
            if (entry.source == "")
                entry.source = "python_bridge";
            return true;
        }
    }

    if (MCBuildResolvedProfileFromProfileObject(root, entry))
    {
        if (entry.source == "")
            entry.source = "userdata_cache";
        return true;
    }

    if (root.HasMember("body") && root["body"].IsString())
    {
        Document bodyDoc;
        bodyDoc.Parse(root["body"].GetString());
        if (bodyDoc.IsObject() && MCBuildResolvedProfileFromAnyJSON(bodyDoc, entry))
            return true;
    }

    return false;
}

static bool MCLoadResolvedProfileCache()
{
    gResolvedProfileCache.clear();
    gDiscontinuedProfileNames.clear();

    std::string path = MCGetProfileCachePath();
    FILE *pFile = fopen(path.c_str(), "rb");
    if (!pFile)
        return false;

    Document d;
    char buffer[65536];
    FileReadStream is(pFile, buffer, 65536);
    d.ParseStream<0>(is);
    fclose(pFile);

    if (d.IsObject() && d.HasMember("profiles") && d["profiles"].IsObject())
    {
        const Value &profiles = d["profiles"];
        for (Value::ConstMemberIterator it = profiles.MemberBegin(); it != profiles.MemberEnd(); ++it)
        {
            MCResolvedProfileCacheEntry e;
            if (MCBuildResolvedProfileFromAnyJSON(it->value, e))
            {
                if (e.uuid == "" && it->name.IsString())
                    e.uuid = MCNormalizeUUIDStatic(it->name.GetString());
                if (e.uuid != "")
                    gResolvedProfileCache[e.uuid] = e;
            }
        }
    }
    else if (d.IsObject())
    {
        MCResolvedProfileCacheEntry e;
        if (MCBuildResolvedProfileFromAnyJSON(d, e) && e.uuid != "")
            gResolvedProfileCache[e.uuid] = e;
    }

    if (d.IsObject() && d.HasMember("discontinued_names") && d["discontinued_names"].IsArray())
    {
        const Value &discontinued = d["discontinued_names"];
        for (Value::ConstValueIterator it = discontinued.Begin(); it != discontinued.End(); ++it)
        {
            if (it->IsString())
                MCMarkDiscontinuedProfileName(it->GetString());
        }
    }

    MCLog("MCProfileCache reload path=" + path +
          " loadedProfiles=" + std::to_string((int)gResolvedProfileCache.size()) +
          " discontinuedNames=" + std::to_string((int)gDiscontinuedProfileNames.size()));
    return !gResolvedProfileCache.empty();
}

static bool MCSaveResolvedProfileCache()
{
    std::string path = MCGetProfileCachePath();
    FILE *f = fopen(path.c_str(), "wb");
    if (!f)
        return false;

    fprintf(f, "{\n\"profiles\":{");
    bool first = true;
    for (std::map<std::string, MCResolvedProfileCacheEntry>::iterator it = gResolvedProfileCache.begin();
         it != gResolvedProfileCache.end(); ++it)
    {
        if (!first)
            fprintf(f, ",");
        first = false;
        const MCResolvedProfileCacheEntry &e = it->second;
        fprintf(f,
                "\n\"%s\":{\"uuid\":\"%s\",\"name\":\"%s\",\"skin_hash\":\"%s\",\"skin_url\":\"%s\",\"model\":\"%s\",\"source\":\"%s\"}",
                MCJSONEscapeStatic(it->first).c_str(),
                MCJSONEscapeStatic(e.uuid).c_str(),
                MCJSONEscapeStatic(e.name).c_str(),
                MCJSONEscapeStatic(e.skinHash).c_str(),
                MCJSONEscapeStatic(e.skinURL).c_str(),
                MCJSONEscapeStatic(e.model).c_str(),
                MCJSONEscapeStatic(e.source).c_str());
    }
    fprintf(f, "\n},\n\"discontinued_names\":[");
    bool firstDiscontinued = true;
    for (std::set<std::string>::iterator it = gDiscontinuedProfileNames.begin();
         it != gDiscontinuedProfileNames.end(); ++it)
    {
        if (!firstDiscontinued)
            fprintf(f, ",");
        firstDiscontinued = false;
        fprintf(f, "\"%s\"", MCJSONEscapeStatic(*it).c_str());
    }
    fprintf(f, "]\n}\n");
    fclose(f);
    return true;
}

static bool MCRequestProfileByNameViaPythonBridge(const std::string &playerName)
{
    
#if !CINTERFORGE_FULL_APP
    std::string trimmed = MCTrimStringStatic(playerName);
    if (!MCIsLikelyPlayerNameStatic(trimmed))
        return false;

    if (MCIsDiscontinuedProfileName(trimmed))
    {
        MCLog("MCProfileLookupByName skipped discontinued name=" + trimmed);
        return false;
    }

    std::string outJson;
    std::string cmd = "user?op=mc_lookup_player_name&player_name=" +
                      MCPercentEncode(trimmed) +
                      "&cache_path=" +
                      MCPercentEncode(MCGetProfileCachePath());

    MCLog("MCProfileLookupByName request name=" + trimmed +
          " cache=" + MCGetProfileCachePath());

    bool ok = CinterPy_HandleCinterCommandFromCpp(cmd, "", outJson);

    MCLog("MCProfileLookupByName bridge returned ok=" + std::to_string(ok ? 1 : 0) +
          " outJsonBytes=" + std::to_string((int)outJson.size()));
    if (!outJson.empty())
        MCLog("MCProfileLookupByName outJson=" + outJson.substr(0, 500));

    if (!outJson.empty())
    {
        Document d;
        d.Parse(outJson.c_str());
        if (d.IsObject())
        {
            MCResolvedProfileCacheEntry e;
            if (MCBuildResolvedProfileFromAnyJSON(d, e) && e.uuid != "")
            {
                if (e.source == "")
                    e.source = "python_bridge";
                gResolvedProfileCache[e.uuid] = e;
                MCSaveResolvedProfileCache();
            }
        }
    }

    MCLoadResolvedProfileCache();

    std::string lowered = MCLowerStringStatic(trimmed);
    for (std::map<std::string, MCResolvedProfileCacheEntry>::iterator it = gResolvedProfileCache.begin();
         it != gResolvedProfileCache.end(); ++it)
    {
        if (MCLowerStringStatic(it->second.name) == lowered)
            return true;
    }

    MCLog("MCProfileLookupByName failed; marking discontinued name=" + trimmed);
    MCMarkDiscontinuedProfileName(trimmed);
    MCSaveResolvedProfileCache();
#endif 
    return false;
}

static bool MCGetResolvedProfileForName(const std::string &playerName, MCResolvedProfileCacheEntry &outProfile)
{
    outProfile = MCResolvedProfileCacheEntry();

    std::string trimmed = MCTrimStringStatic(playerName);
    if (!MCIsLikelyPlayerNameStatic(trimmed))
        return false;

    if (MCIsDiscontinuedProfileName(trimmed))
        return false;

    std::string lowered = MCLowerStringStatic(trimmed);

    for (std::map<std::string, MCResolvedProfileCacheEntry>::iterator it = gResolvedProfileCache.begin();
         it != gResolvedProfileCache.end(); ++it)
    {
        if (MCLowerStringStatic(it->second.name) == lowered)
        {
            outProfile = it->second;
            return true;
        }
    }

    if (!MCRequestProfileByNameViaPythonBridge(trimmed))
        return false;

    for (std::map<std::string, MCResolvedProfileCacheEntry>::iterator it = gResolvedProfileCache.begin();
         it != gResolvedProfileCache.end(); ++it)
    {
        if (MCLowerStringStatic(it->second.name) == lowered)
        {
            outProfile = it->second;
            return true;
        }
    }

    return false;
}

static std::string ReadGZipTextFile(const std::string &filePath)
{
    gzFile gz = gzopen(filePath.c_str(), "rb");
    if (!gz)
        return "";

    std::string out;
    char buffer[8192];
    int bytesRead = 0;
    while ((bytesRead = gzread(gz, buffer, sizeof(buffer))) > 0)
        out.append(buffer, bytesRead);

    gzclose(gz);
    return out;
}

static CraftMasterPlayers *gCraftMasterPlayers = NULL;
CraftMasterPlayers *GetCraftMasterPlayers()
{
    if (!gCraftMasterPlayers)
        gCraftMasterPlayers = new CraftMasterPlayers();
    return gCraftMasterPlayers;
}

static MCNode *MCFindNodeAny(MCNodeMap &map, const char *a, const char *b = NULL, const char *c = NULL)
{
    MCNodeMap::iterator it = map.find(a);
    if (it != map.end())
        return it->second;
    if (b)
    {
        it = map.find(b);
        if (it != map.end())
            return it->second;
    }
    if (c)
    {
        it = map.find(c);
        if (it != map.end())
            return it->second;
    }
    return NULL;
}

static MCNodeMap *MCResolveRootMap(MCNodeMap &rootMap)
{
    MCNode *dataNode = MCFindNodeAny(rootMap, "Data", "data", "Player");
    if (dataNode && dataNode->GetType() == TAG_COMPOUND)
        return &((MCCompoundNode *)dataNode)->GetNodeMap();
    return &rootMap;
}

static std::string MCGetStringFromNode(MCNode *node)
{
    if (node && node->GetType() == TAG_STRING)
        return ((MCStringNode *)node)->GetValue();
    return "";
}

static int MCGetIntFromNode(MCNode *node, int def = 0)
{
    if (!node)
        return def;
    switch (node->GetType())
    {
    case TAG_BYTE:
        return ((MCByteNode *)node)->GetValue();
    case TAG_SHORT:
        return ((MCShortNode *)node)->GetValue();
    case TAG_INT:
        return ((MCIntNode *)node)->GetValue();
    default:
        return def;
    }
}

static double MCGetDoubleFromNode(MCNode *node, double def = 0.0)
{
    if (!node)
        return def;
    switch (node->GetType())
    {
    case TAG_FLOAT:
        return ((MCFloatNode *)node)->GetValue();
    case TAG_DOUBLE:
        return ((MCDoubleNode *)node)->GetValue();
    case TAG_BYTE:
        return ((MCByteNode *)node)->GetValue();
    case TAG_SHORT:
        return ((MCShortNode *)node)->GetValue();
    case TAG_INT:
        return ((MCIntNode *)node)->GetValue();
    case TAG_LONG:
        return (double)((MCLongNode *)node)->GetValue();
    default:
        return def;
    }
}

MCPlayerInfo::MCPlayerInfo() : id(-1), hasPlayerdata(false), hasStats(false), hasAdvancements(false),
                               hasPosition(false), posX(0.0), posY(0.0), posZ(0.0), yaw(0.0), pitch(0.0),
                               playerGameType(-1), health(0.0f), foodLevel(0), saturationLevel(0.0f), xpLevel(0), xpTotal(0),
                               hasSpawn(false), spawnX(0), spawnY(0), spawnZ(0)
{
}

CraftMasterPlayers::CraftMasterPlayers() {}
CraftMasterPlayers::~CraftMasterPlayers() { Terminate(); }

void CraftMasterPlayers::Initialize()
{
    Terminate();
    MCLoadResolvedProfileCache();
    fLoadedSnapshot = ReadPlayersJSON();
    if (!fLoadedSnapshot)
    {
        // First run has no persisted player inventory. Build it synchronously once;
        // later launches use Players.json immediately and refresh in the background.
        ScanForPlayerUpdates();
    }
}
void CraftMasterPlayers::Terminate()
{
    fPlayerList.clear();
    fSkinList.clear();
    fCandidateNamesFromLogs.clear();
}
bool CraftMasterPlayers::ReadJSONBoolFlexible(const rapidjson::Value &obj, const char *key, bool defaultValue) const
{
    if (!obj.HasMember(key))
        return defaultValue;

    const rapidjson::Value &v = obj[key];

    if (v.IsBool())
        return v.GetBool();

    if (v.IsInt())
        return v.GetInt() != 0;

    if (v.IsUint())
        return v.GetUint() != 0;

    if (v.IsInt64())
        return v.GetInt64() != 0;

    if (v.IsUint64())
        return v.GetUint64() != 0;

    return defaultValue;
}

int CraftMasterPlayers::ReadJSONIntFlexible(const rapidjson::Value &obj, const char *key, int defaultValue) const
{
    if (!obj.HasMember(key))
        return defaultValue;

    const rapidjson::Value &v = obj[key];

    if (v.IsInt())
        return v.GetInt();

    if (v.IsUint())
        return (int)v.GetUint();

    if (v.IsInt64())
        return (int)v.GetInt64();

    if (v.IsUint64())
        return (int)v.GetUint64();

    if (v.IsBool())
        return v.GetBool() ? 1 : 0;

    if (v.IsNumber())
        return (int)v.GetDouble();

    return defaultValue;
}

double CraftMasterPlayers::ReadJSONDoubleFlexible(const rapidjson::Value &obj, const char *key, double defaultValue) const
{
    if (!obj.HasMember(key))
        return defaultValue;

    const rapidjson::Value &v = obj[key];

    if (v.IsNumber())
        return v.GetDouble();

    if (v.IsBool())
        return v.GetBool() ? 1.0 : 0.0;

    return defaultValue;
}

std::string CraftMasterPlayers::GetPlayerFolderPath(const MCPlayerInfo &player) const
{
    std::string base = const_cast<CraftMasterPlayers*>(this)->GetPlayersJSONFolder();
#ifdef WIN32
    std::string folder = base + "Players\\";
#else
    std::string folder = base + "Players/";
#endif

    std::string playerFolder = player.playerName;
    if (playerFolder == "" && !player.names.empty())
        playerFolder = *player.names.begin();
    if (playerFolder == "")
        playerFolder = player.uuid;
    if (playerFolder == "")
        playerFolder = "UnknownPlayer";

    for (size_t i = 0; i < playerFolder.size(); i++)
    {
        unsigned char c = (unsigned char)playerFolder[i];
        if (!(std::isalnum(c) || c == '_' || c == '-' || c == '.'))
            playerFolder[i] = '_';
    }

#ifdef WIN32
    folder += playerFolder + "\\";
#else
    folder += playerFolder + "/";
#endif
    
    MCCreateDirectory(folder);
    return folder;
}

std::string CraftMasterPlayers::GetPlayerSkinsFolderPath(const MCPlayerInfo &player) const
{
    return GetPlayerFolderPath(player);
}

bool CraftMasterPlayers::ReadPlayersJSON()
{
    std::string playersJSONPath = GetPlayersJSONPath();
    FILE *pFile = fopen(playersJSONPath.c_str(), "rb");
    if (!pFile)
        return false;

    rapidjson::Document d;
    char buffer[65536];
    rapidjson::FileReadStream is(pFile, buffer, 65536);
    d.ParseStream<0>(is);
    fclose(pFile);

    if (!d.IsObject())
        return false;

    fSkinList.clear();
    fPlayerList.clear();
    fCandidateNamesFromLogs.clear();

    if (d.HasMember("skins") && d["skins"].IsArray())
    {
        const rapidjson::Value &arr = d["skins"];
        for (rapidjson::SizeType i = 0; i < arr.Size(); i++)
        {
            const rapidjson::Value &obj = arr[i];
            if (!obj.IsObject())
                continue;

            MCSkinInfo s;
            s.id = ReadJSONIntFlexible(obj, "id", (int)fSkinList.size());

            if (obj.HasMember("hash") && obj["hash"].IsString())
                s.hash = LowerString(obj["hash"].GetString());

            if (obj.HasMember("cachePath") && obj["cachePath"].IsString())
                s.cachePath = obj["cachePath"].GetString();

            if (obj.HasMember("copiedPath") && obj["copiedPath"].IsString())
                s.copiedPath = obj["copiedPath"].GetString();

            if (obj.HasMember("bestName") && obj["bestName"].IsString())
                s.bestName = obj["bestName"].GetString();

            if (obj.HasMember("bestUUID") && obj["bestUUID"].IsString())
                s.bestUUID = MCNormalizeUUIDStatic(obj["bestUUID"].GetString());

            if (obj.HasMember("timestamp") && obj["timestamp"].IsString())
                s.timestamp = obj["timestamp"].GetString();

            s.fileSize = (long long)ReadJSONDoubleFlexible(obj, "fileSize", 0.0);
            s.copied = ReadJSONBoolFlexible(obj, "copied", false);

            if (obj.HasMember("names") && obj["names"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["names"].Size(); j++)
                    if (obj["names"][j].IsString())
                        s.names.insert(obj["names"][j].GetString());
            }

            if (obj.HasMember("uuids") && obj["uuids"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["uuids"].Size(); j++)
                    if (obj["uuids"][j].IsString())
                    {
                        std::string uuid = MCNormalizeUUIDStatic(obj["uuids"][j].GetString());
                        if (uuid != "")
                            s.uuids.insert(uuid);
                    }
            }

            if (obj.HasMember("sources") && obj["sources"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["sources"].Size(); j++)
                    if (obj["sources"][j].IsString())
                        s.sources.insert(obj["sources"][j].GetString());
            }

            if (obj.HasMember("candidateNames") && obj["candidateNames"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["candidateNames"].Size(); j++)
                    if (obj["candidateNames"][j].IsString())
                        s.candidateNames.insert(obj["candidateNames"][j].GetString());
            }

            if (obj.HasMember("candidateUUIDs") && obj["candidateUUIDs"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["candidateUUIDs"].Size(); j++)
                    if (obj["candidateUUIDs"][j].IsString())
                    {
                        std::string uuid = MCNormalizeUUIDStatic(obj["candidateUUIDs"][j].GetString());
                        if (uuid != "")
                            s.candidateUUIDs.insert(uuid);
                    }
            }

            if (obj.HasMember("candidatePlayerIDs") && obj["candidatePlayerIDs"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["candidatePlayerIDs"].Size(); j++)
                    if (obj["candidatePlayerIDs"][j].IsInt())
                        s.candidatePlayerIDs.insert(obj["candidatePlayerIDs"][j].GetInt());
            }

            fSkinList.push_back(s);
        }
    }

    if (d.HasMember("players") && d["players"].IsArray())
    {
        const rapidjson::Value &arr = d["players"];
        for (rapidjson::SizeType i = 0; i < arr.Size(); i++)
        {
            const rapidjson::Value &obj = arr[i];
            if (!obj.IsObject())
                continue;

            MCPlayerInfo p;
            p.id = ReadJSONIntFlexible(obj, "id", (int)fPlayerList.size());

            std::string uuid = "";
            std::string playerName = "";

            if (obj.HasMember("playerName") && obj["playerName"].IsString())
                playerName = obj["playerName"].GetString();

            if (obj.HasMember("uuid") && obj["uuid"].IsString())
                uuid = MCNormalizeUUIDStatic(obj["uuid"].GetString());

            if (uuid == "" && playerName == "" && obj.HasMember("uuid") && obj["uuid"].IsString())
            {
                std::string legacy = obj["uuid"].GetString();
                if (MCIsLikelyPlayerNameStatic(legacy))
                    playerName = legacy;
            }

            if (uuid == "" && playerName == "")
                continue;

            p.uuid = uuid;
            p.playerName = playerName;

            p.hasPlayerdata = ReadJSONBoolFlexible(obj, "hasPlayerdata", false);
            p.hasStats = ReadJSONBoolFlexible(obj, "hasStats", false);
            p.hasAdvancements = ReadJSONBoolFlexible(obj, "hasAdvancements", false);
            p.hasPosition = ReadJSONBoolFlexible(obj, "hasPosition", false);
            p.hasSpawn = ReadJSONBoolFlexible(obj, "hasSpawn", false);

            if (obj.HasMember("playerdataPath") && obj["playerdataPath"].IsString())
                p.playerdataPath = obj["playerdataPath"].GetString();

            if (obj.HasMember("statsPath") && obj["statsPath"].IsString())
                p.statsPath = obj["statsPath"].GetString();

            if (obj.HasMember("advancementsPath") && obj["advancementsPath"].IsString())
                p.advancementsPath = obj["advancementsPath"].GetString();

            if (obj.HasMember("dimension") && obj["dimension"].IsString())
                p.dimension = obj["dimension"].GetString();

            p.playerGameType = ReadJSONIntFlexible(obj, "playerGameType", -1);
            p.health = (float)ReadJSONDoubleFlexible(obj, "health", 0.0);
            p.foodLevel = ReadJSONIntFlexible(obj, "foodLevel", 0);
            p.saturationLevel = (float)ReadJSONDoubleFlexible(obj, "saturationLevel", 0.0);
            p.xpLevel = ReadJSONIntFlexible(obj, "xpLevel", 0);
            p.xpTotal = ReadJSONIntFlexible(obj, "xpTotal", 0);

            p.posX = ReadJSONDoubleFlexible(obj, "posX", 0.0);
            p.posY = ReadJSONDoubleFlexible(obj, "posY", 0.0);
            p.posZ = ReadJSONDoubleFlexible(obj, "posZ", 0.0);
            p.yaw = ReadJSONDoubleFlexible(obj, "yaw", 0.0);
            p.pitch = ReadJSONDoubleFlexible(obj, "pitch", 0.0);

            p.spawnX = ReadJSONIntFlexible(obj, "spawnX", 0);
            p.spawnY = ReadJSONIntFlexible(obj, "spawnY", 0);
            p.spawnZ = ReadJSONIntFlexible(obj, "spawnZ", 0);

            if (obj.HasMember("currentSkinHash") && obj["currentSkinHash"].IsString())
                p.currentSkinHash = obj["currentSkinHash"].GetString();

            if (obj.HasMember("currentSkinURL") && obj["currentSkinURL"].IsString())
                p.currentSkinURL = obj["currentSkinURL"].GetString();

            if (obj.HasMember("currentSkinModel") && obj["currentSkinModel"].IsString())
                p.currentSkinModel = obj["currentSkinModel"].GetString();

            if (obj.HasMember("downloadedCurrentSkinPath") && obj["downloadedCurrentSkinPath"].IsString())
                p.downloadedCurrentSkinPath = obj["downloadedCurrentSkinPath"].GetString();

            if (obj.HasMember("names") && obj["names"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["names"].Size(); j++)
                    if (obj["names"][j].IsString())
                        p.names.insert(obj["names"][j].GetString());
            }

            if (p.playerName != "")
                p.names.insert(p.playerName);

            if (obj.HasMember("worlds") && obj["worlds"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["worlds"].Size(); j++)
                    if (obj["worlds"][j].IsString())
                        p.worlds.insert(obj["worlds"][j].GetString());
            }

            if (obj.HasMember("sources") && obj["sources"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["sources"].Size(); j++)
                    if (obj["sources"][j].IsString())
                        p.sources.insert(obj["sources"][j].GetString());
            }

            if (obj.HasMember("skins") && obj["skins"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["skins"].Size(); j++)
                    if (obj["skins"][j].IsInt())
                        p.skins.insert(obj["skins"][j].GetInt());
            }

            if (obj.HasMember("candidateSkins") && obj["candidateSkins"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["candidateSkins"].Size(); j++)
                    if (obj["candidateSkins"][j].IsInt())
                        p.candidateSkins.insert(obj["candidateSkins"][j].GetInt());
            }

            if (obj.HasMember("inventorySummary") && obj["inventorySummary"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["inventorySummary"].Size(); j++)
                    if (obj["inventorySummary"][j].IsString())
                        p.inventorySummary.push_back(obj["inventorySummary"][j].GetString());
            }

            if (obj.HasMember("enderInventorySummary") && obj["enderInventorySummary"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["enderInventorySummary"].Size(); j++)
                    if (obj["enderInventorySummary"][j].IsString())
                        p.enderInventorySummary.push_back(obj["enderInventorySummary"][j].GetString());
            }

            if (obj.HasMember("skullOwnersFoundInData") && obj["skullOwnersFoundInData"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["skullOwnersFoundInData"].Size(); j++)
                    if (obj["skullOwnersFoundInData"][j].IsString())
                        p.skullOwnersFoundInData.push_back(obj["skullOwnersFoundInData"][j].GetString());
            }

            if (obj.HasMember("statsMap") && obj["statsMap"].IsObject())
            {
                for (rapidjson::Value::ConstMemberIterator it = obj["statsMap"].MemberBegin(); it != obj["statsMap"].MemberEnd(); ++it)
                {
                    if (it->name.IsString() && it->value.IsNumber())
                        p.stats[it->name.GetString()] = (long long)it->value.GetDouble();
                }
            }

            if (obj.HasMember("completedAdvancements") && obj["completedAdvancements"].IsArray())
            {
                for (rapidjson::SizeType j = 0; j < obj["completedAdvancements"].Size(); j++)
                    if (obj["completedAdvancements"][j].IsString())
                        p.completedAdvancements.insert(obj["completedAdvancements"][j].GetString());
            }

            if (obj.HasMember("advancementCriteriaCounts") && obj["advancementCriteriaCounts"].IsObject())
            {
                for (rapidjson::Value::ConstMemberIterator it = obj["advancementCriteriaCounts"].MemberBegin(); it != obj["advancementCriteriaCounts"].MemberEnd(); ++it)
                {
                    if (it->name.IsString() && it->value.IsInt())
                        p.advancementCriteriaCounts[it->name.GetString()] = it->value.GetInt();
                }
            }

            fPlayerList.push_back(p);
        }
    }

    if (d.HasMember("candidateNamesFromLogs") && d["candidateNamesFromLogs"].IsArray())
    {
        for (rapidjson::SizeType i = 0; i < d["candidateNamesFromLogs"].Size(); i++)
            if (d["candidateNamesFromLogs"][i].IsString())
                fCandidateNamesFromLogs.insert(d["candidateNamesFromLogs"][i].GetString());
    }

    return true;
    
}

std::string CraftMasterPlayers::JSONEscape(const std::string &s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); i++)
    {
        unsigned char c = (unsigned char)s[i];
        switch (c)
        {
        case '\"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            out += (c < 0x20 ? '?' : (char)c);
            break;
        }
    }
    return out;
}

std::string CraftMasterPlayers::ReadWholeFile(std::string filePath)
{
    std::ifstream in(filePath.c_str(), std::ios::binary);
    if (!in)
        return "";
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string CraftMasterPlayers::LowerString(const std::string &s) const
{
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c)
                   { return (char)std::tolower(c); });
    return out;
}

bool CraftMasterPlayers::LooksLikeUUIDNoDashes(const std::string &s) const
{
    if (s.size() != 32)
        return false;
    for (size_t i = 0; i < s.size(); i++)
        if (!std::isxdigit((unsigned char)s[i]))
            return false;
    return true;
}

bool CraftMasterPlayers::LooksLikeSHA1(const std::string &s)
{
    if (s.size() != 40)
        return false;
    for (size_t i = 0; i < s.size(); i++)
        if (!std::isxdigit((unsigned char)s[i]))
            return false;
    return true;
}

std::string CraftMasterPlayers::AddUUIDDashes(const std::string &s) const
{
    if (!LooksLikeUUIDNoDashes(s))
        return s;
    return s.substr(0, 8) + "-" + s.substr(8, 4) + "-" + s.substr(12, 4) + "-" + s.substr(16, 4) + "-" + s.substr(20, 12);
}

long long CraftMasterPlayers::GetFileSizeSafe(std::string filePath)
{
    try
    {
        if (std::filesystem::exists(filePath))
            return (long long)std::filesystem::file_size(filePath);
    }
    catch (...)
    {
    }
    return 0;
}

std::string CraftMasterPlayers::GetFileTimestampSafe(std::string filePath)
{
    if (!FileExists(filePath))
        return "";
    return GetModDateString(filePath);
}

std::string CraftMasterPlayers::GetPlayersJSONFolder()
{
    std::string www;
    GetCraftMasterDataPath(www);
    return www;
}
std::string CraftMasterPlayers::GetPlayersJSONPath() { return GetPlayersJSONFolder() + "Players.json"; }

std::string CraftMasterPlayers::GetMinecraftRootPath()
{
#ifdef WIN32
    const char *appData = getenv("APPDATA");
    if (!appData)
        return "";
    return std::string(appData) + "\\.minecraft\\";
#elif __APPLE__
    const char *home = getenv("HOME");
    if (!home)
        return "";
    return std::string(home) + "/Library/Application Support/minecraft/";
#else
    const char *home = getenv("HOME");
    if (!home)
        return "";
    return std::string(home) + "/.minecraft/";
#endif
}

std::string CraftMasterPlayers::GetSkinCachePath()
{
#ifdef WIN32
    return GetMinecraftRootPath() + "assets\\skins\\";
#else
    return GetMinecraftRootPath() + "assets/skins/";
#endif
}

std::string CraftMasterPlayers::GetUsercachePath() { return GetMinecraftRootPath() + "usercache.json"; }

std::string CraftMasterPlayers::GetLogsPath()
{
#ifdef WIN32
    return GetMinecraftRootPath() + "logs\\";
#else
    return GetMinecraftRootPath() + "logs/";
#endif
}

int CraftMasterPlayers::FindPlayerID(std::string uuid)
{
    uuid = MCNormalizeUUIDStatic(uuid);
    if (uuid == "")
        return -1;
    for (int i = 0; i < (int)fPlayerList.size(); i++)
        if (MCNormalizeUUIDStatic(fPlayerList[i].uuid) == uuid)
            return i;
    return -1;
}

int CraftMasterPlayers::FindPlayerIDByName(std::string playerName)
{
    std::string lowered = LowerString(MCTrimStringStatic(playerName));
    if (lowered == "")
        return -1;

    for (int i = 0; i < (int)fPlayerList.size(); i++)
    {
        if (LowerString(MCTrimStringStatic(fPlayerList[i].playerName)) == lowered)
            return i;

        for (std::set<std::string>::iterator it = fPlayerList[i].names.begin(); it != fPlayerList[i].names.end(); ++it)
            if (LowerString(MCTrimStringStatic(*it)) == lowered)
                return i;
    }
    return -1;
}

int CraftMasterPlayers::FindSkinIDForHash(std::string hash)
{
    hash = LowerString(hash);
    for (int i = 0; i < (int)fSkinList.size(); i++)
        if (LowerString(fSkinList[i].hash) == hash)
            return i;
    return -1;
}

MCPlayerInfo *CraftMasterPlayers::GetPlayer(std::string uuid)
{
    int i = FindPlayerID(uuid);
    if (i < 0)
        return NULL;
    return &fPlayerList[i];
}

MCPlayerInfo *CraftMasterPlayers::GetPlayerByName(std::string playerName)
{
    int i = FindPlayerIDByName(playerName);
    if (i < 0)
        return NULL;
    return &fPlayerList[i];
}

MCSkinInfo *CraftMasterPlayers::GetSkin(int skinID)
{
    if (skinID < 0 || skinID >= (int)fSkinList.size())
        return NULL;
    return &fSkinList[skinID];
}

void CraftMasterPlayers::AddOrUpdatePlayerUUID(std::string uuid)
{
    uuid = MCNormalizeUUIDStatic(uuid);
    if (uuid == "")
        return;

    int existing = FindPlayerID(uuid);
    if (existing >= 0)
        return;

    MCPlayerInfo p;
    p.id = (int)fPlayerList.size();
    p.uuid = uuid;
    fPlayerList.push_back(p);
}

MCPlayerInfo *CraftMasterPlayers::GetOrCreatePlayerByName(const std::string &playerName)
{
    std::string clean = MCTrimStringStatic(playerName);
    if (!MCIsLikelyPlayerNameStatic(clean))
        return NULL;

    int id = FindPlayerIDByName(clean);
    if (id >= 0)
    {
        MCPlayerInfo *p = &fPlayerList[id];
        if (p->playerName == "")
            p->playerName = clean;
        p->names.insert(clean);
        return p;
    }

    MCPlayerInfo p;
    p.id = (int)fPlayerList.size();
    p.playerName = clean;
    p.names.insert(clean);
    fPlayerList.push_back(p);
    return &fPlayerList.back();
}

void CraftMasterPlayers::EnsurePlayerHasNameAndUUID(const std::string &uuid, const std::string &playerName)
{
    std::string normUUID = MCNormalizeUUIDStatic(uuid);
    std::string cleanName = MCTrimStringStatic(playerName);

    MCPlayerInfo *byUUID = normUUID != "" ? GetPlayer(normUUID) : NULL;
    MCPlayerInfo *byName = cleanName != "" ? GetPlayerByName(cleanName) : NULL;

    if (byUUID && byName && byUUID != byName)
    {
        if (byUUID->playerName == "" && byName->playerName != "")
            byUUID->playerName = byName->playerName;

        byUUID->names.insert(byName->names.begin(), byName->names.end());
        byUUID->worlds.insert(byName->worlds.begin(), byName->worlds.end());
        byUUID->sources.insert(byName->sources.begin(), byName->sources.end());
        byUUID->skins.insert(byName->skins.begin(), byName->skins.end());

        if (byUUID->currentSkinHash == "")
            byUUID->currentSkinHash = byName->currentSkinHash;
        if (byUUID->currentSkinURL == "")
            byUUID->currentSkinURL = byName->currentSkinURL;
        if (byUUID->currentSkinModel == "")
            byUUID->currentSkinModel = byName->currentSkinModel;
        if (byUUID->downloadedCurrentSkinPath == "")
            byUUID->downloadedCurrentSkinPath = byName->downloadedCurrentSkinPath;

        int removeIndex = byName->id;
        fPlayerList.erase(fPlayerList.begin() + removeIndex);
        for (int i = 0; i < (int)fPlayerList.size(); i++)
            fPlayerList[i].id = i;
        byUUID = GetPlayer(normUUID);
    }

    if (!byUUID && normUUID != "")
    {
        AddOrUpdatePlayerUUID(normUUID);
        byUUID = GetPlayer(normUUID);
    }

    if (!byUUID && cleanName != "")
    {
        byUUID = GetOrCreatePlayerByName(cleanName);
    }

    if (byUUID)
    {
        if (normUUID != "" && byUUID->uuid == "")
            byUUID->uuid = normUUID;
        if (cleanName != "")
        {
            if (byUUID->playerName == "")
                byUUID->playerName = cleanName;
            byUUID->names.insert(cleanName);
        }
    }
}

void CraftMasterPlayers::AddPlayerNameForUUID(std::string uuid, std::string name)
{
    EnsurePlayerHasNameAndUUID(uuid, name);
}

void CraftMasterPlayers::AddPlayerWorldForUUID(std::string uuid, std::string worldName)
{
    AddOrUpdatePlayerUUID(uuid);
    MCPlayerInfo *p = GetPlayer(uuid);
    if (p && worldName != "")
        p->worlds.insert(worldName);
}

void CraftMasterPlayers::AddPlayerSourceForUUID(std::string uuid, std::string sourceName)
{
    AddOrUpdatePlayerUUID(uuid);
    MCPlayerInfo *p = GetPlayer(uuid);
    if (p && sourceName != "")
        p->sources.insert(sourceName);
}

void CraftMasterPlayers::AddPlayerSkinForUUID(std::string uuid, int skinID)
{
    AddOrUpdatePlayerUUID(uuid);
    MCPlayerInfo *p = GetPlayer(uuid);
    if (p && skinID >= 0)
        p->skins.insert(skinID);
}

void CraftMasterPlayers::AddPlayerSourceForName(std::string playerName, std::string sourceName)
{
    MCPlayerInfo *p = GetOrCreatePlayerByName(playerName);
    if (p && sourceName != "")
        p->sources.insert(sourceName);
}

bool CraftMasterPlayers::LoadNBTFile(const std::string &filePath, MCNodeMap &nodeMap, MCNodeList &nodeList)
{
    FILE *f = fopen(filePath.c_str(), "rb");
    if (!f)
        return false;
    int result = LoadNBT(f, nodeMap, nodeList);
    fclose(f);
    return result == 0;
}

void CraftMasterPlayers::FreeNBTNodeList(MCNodeList &nodeList)
{
    if (nodeList.size())
        delete nodeList[0];
    nodeList.clear();
}

static void MCWriteJSONStringArray(FILE *f, const std::set<std::string> &values)
{
    fprintf(f, "[");
    bool first = true;
    for (std::set<std::string>::const_iterator it = values.begin(); it != values.end(); ++it)
    {
        if (!first)
            fprintf(f, ",");
        first = false;
        fprintf(f, "\"%s\"", MCJSONEscapeStatic(*it).c_str());
    }
    fprintf(f, "]");
}

static void MCWriteIntSetArray(FILE *f, const std::set<int> &values)
{
    fprintf(f, "[");
    bool first = true;
    for (std::set<int>::const_iterator it = values.begin(); it != values.end(); ++it)
    {
        if (!first)
            fprintf(f, ",");
        first = false;
        fprintf(f, "%d", *it);
    }
    fprintf(f, "]");
}


std::string CraftMasterPlayers::BuildSkinFileName(const MCPlayerInfo &player, const std::string &skinHash) 
{
    if (skinHash != "")
        return skinHash + ".png";

    std::string base = player.playerName;
    if (base == "" && !player.names.empty())
        base = *player.names.begin();
    if (base == "")
        base = "UnknownPlayer";

    for (size_t i = 0; i < base.size(); i++)
    {
        unsigned char c = (unsigned char)base[i];
        if (!(std::isalnum(c) || c == '_' || c == '-' || c == '.'))
            base[i] = '_';
    }

    std::string stamp = GetFileTimestampSafe(GetPlayersJSONPath());
    if (stamp == "")
        stamp = "skin";

    for (size_t i = 0; i < stamp.size(); i++)
    {
        unsigned char c = (unsigned char)stamp[i];
        if (!(std::isalnum(c) || c == '_' || c == '-' || c == '.'))
            stamp[i] = '_';
    }

    return base + "_" + stamp + ".png";
}
bool CraftMasterPlayers::DownloadCurrentSkinForResolvedProfile(MCPlayerInfo &player, const MCResolvedProfileCacheEntry &resolved)
{
#if !CINTERFORGE_FULL_APP
    if (resolved.skinURL == "")
        return false;

    std::string outPath = GetOwnedSkinPathForPlayer(player, resolved.skinHash);

    std::string cmd = "user?op=mc_download_skin&url=" +
                      MCPercentEncode(resolved.skinURL) +
                      "&output_path=" +
                      MCPercentEncode(outPath) +
                      "&player_name=" +
                      MCPercentEncode(player.playerName) +
                      "&texture_name=" +
                      MCPercentEncode(resolved.skinHash);

    std::string outJson;
    bool ok = CinterPy_HandleCinterCommandFromCpp(cmd, "", outJson);
    if (!ok || outJson == "")
        return false;

    rapidjson::Document d;
    d.Parse(outJson.c_str());
    if (!d.IsObject())
        return false;

    if (!d.HasMember("ok") || !d["ok"].IsBool() || !d["ok"].GetBool())
        return false;

    player.downloadedCurrentSkinPath = outPath;
    player.currentSkinHash = resolved.skinHash;
    player.currentSkinURL = resolved.skinURL;
    player.currentSkinModel = resolved.model;
#endif
    return true;
}
bool CraftMasterPlayers::ScanForPlayerUpdates()
{
    size_t oldPlayers = fPlayerList.size();
    size_t oldSkins = fSkinList.size();

    MCLoadResolvedProfileCache();
    ScanLocalMinecraftData();

    std::set<std::string> allCandidateNames = fCandidateNamesFromLogs;

    for (int i = 0; i < (int)fPlayerList.size(); i++)
    {
        MCPlayerInfo &p = fPlayerList[i];
        if (p.playerName != "" && MCIsLikelyPlayerNameStatic(p.playerName))
            allCandidateNames.insert(p.playerName);

        for (std::set<std::string>::iterator it = p.names.begin(); it != p.names.end(); ++it)
            if (MCIsLikelyPlayerNameStatic(*it))
                allCandidateNames.insert(*it);
    }

    for (std::map<std::string, MCResolvedProfileCacheEntry>::iterator it = gResolvedProfileCache.begin();
         it != gResolvedProfileCache.end(); ++it)
    {
        if (MCIsLikelyPlayerNameStatic(it->second.name))
            allCandidateNames.insert(it->second.name);
    }

    for (std::set<std::string>::iterator it = allCandidateNames.begin();
         it != allCandidateNames.end(); ++it)
    {
        const std::string candidateName = *it;
        if (!MCIsLikelyPlayerNameStatic(candidateName))
            continue;

        MCPlayerInfo *namePlayer = GetOrCreatePlayerByName(candidateName);
        if (namePlayer)
            namePlayer->sources.insert("candidate_name");

        MCResolvedProfileCacheEntry resolved;
        if (!MCGetResolvedProfileForName(candidateName, resolved))
        {
            if (MCIsDiscontinuedProfileName(candidateName) && namePlayer)
            {
                namePlayer->sources.insert("discontinued");
                namePlayer->sources.insert("lookup_failed");
            }
            continue;
        }

        if (resolved.uuid == "")
            continue;

        EnsurePlayerHasNameAndUUID(resolved.uuid, candidateName);
        EnsurePlayerHasNameAndUUID(resolved.uuid, resolved.name);

        MCPlayerInfo *player = GetPlayer(resolved.uuid);
        if (!player)
            continue;

        if (player->playerName == "" && candidateName != "")
            player->playerName = candidateName;
        if (player->playerName == "" && resolved.name != "")
            player->playerName = resolved.name;

        player->names.insert(candidateName);
        if (resolved.name != "")
            player->names.insert(resolved.name);

        player->sources.insert(resolved.source != "" ? resolved.source : "mojang_name_lookup");

        player->currentSkinHash = resolved.skinHash;
        player->currentSkinURL = resolved.skinURL;
        player->currentSkinModel = resolved.model;

        if (resolved.skinHash != "")
        {
            int skinID = FindSkinIDForHash(resolved.skinHash);
            if (skinID >= 0)
            {
                AddPlayerSkinForUUID(resolved.uuid, skinID);

                MCSkinInfo *skin = GetSkin(skinID);
                if (skin)
                {
                    skin->uuids.insert(resolved.uuid);
                    skin->names.insert(candidateName);
                    if (resolved.name != "")
                        skin->names.insert(resolved.name);

                    if (skin->bestUUID == "")
                        skin->bestUUID = resolved.uuid;

                    if (skin->bestName == "" && resolved.name != "")
                        skin->bestName = resolved.name;
                    if (skin->bestName == "" && candidateName != "")
                        skin->bestName = candidateName;

                    skin->sources.insert(resolved.source != "" ? resolved.source : "mojang_name_lookup");
                }
            }
        }

        DownloadCurrentSkinForResolvedProfile(*player, resolved);
    }

    MCSaveResolvedProfileCache();
    RelocateAllOwnedSkinsIntoPlayerFolders();
    ExportPerPlayerDataFiles();
    WritePlayersJSON();
    CleanupLegacySkinsFolder();

    return oldPlayers != fPlayerList.size() || oldSkins != fSkinList.size();
}

void CraftMasterPlayers::ScanLocalMinecraftData()
{
    ScanSkinCache();
    ScanUsercache();
    ScanWorldPlayers();
    ScanLogsForNames();
}

void CraftMasterPlayers::ScanSkinCache()
{
    std::string skinCachePath = GetSkinCachePath();
    if (!std::filesystem::exists(skinCachePath))
        return;

    for (auto const &entry : std::filesystem::recursive_directory_iterator(skinCachePath))
    {
        if (!entry.is_regular_file())
            continue;
        std::string fileName = entry.path().filename().string();
        if (!LooksLikeSHA1(fileName))
            continue;
        if (FindSkinIDForHash(fileName) >= 0)
            continue;

        MCSkinInfo skin;
        skin.id = (int)fSkinList.size();
        skin.hash = LowerString(fileName);
        skin.cachePath = entry.path().string();
        skin.sources.insert("skin_cache");
        skin.fileSize = GetFileSizeSafe(skin.cachePath);
        skin.timestamp = GetFileTimestampSafe(skin.cachePath);
        fSkinList.push_back(skin);
    }
}

void CraftMasterPlayers::ScanUsercache()
{
    std::string path = GetUsercachePath();
    FILE *pFile = fopen(path.c_str(), "rb");
    if (!pFile)
        return;

    Document d;
    char buffer[65536];
    FileReadStream is(pFile, buffer, 65536);
    d.ParseStream<0>(is);
    fclose(pFile);

    if (!d.IsArray())
        return;
    for (SizeType i = 0; i < d.Size(); i++)
    {
        const Value &e = d[i];
        if (!e.IsObject())
            continue;
        if (!e.HasMember("uuid") || !e["uuid"].IsString())
            continue;
        if (!e.HasMember("name") || !e["name"].IsString())
            continue;

        std::string uuid = MCNormalizeUUIDStatic(e["uuid"].GetString());
        std::string name = e["name"].GetString();

        EnsurePlayerHasNameAndUUID(uuid, name);
        AddPlayerSourceForUUID(uuid, "usercache");

        MCPlayerInfo *p = GetPlayer(uuid);
        if (p)
            AddSkinEvidenceForPlayer(*p, name, uuid);
    }
}

void CraftMasterPlayers::ScanWorldFolderForPlayers(std::string worldName, std::string folderPath, std::string sourceName)
{
    std::vector<std::string> fileNames;
    GetDirectoryListing(folderPath, fileNames);
    for (int i = 0; i < (int)fileNames.size(); i++)
    {
        std::string fileName = fileNames[i];
        std::string stem = fileName.substr(0, fileName.find_last_of('.'));
        std::string uuid = LowerString(stem);
        if (LooksLikeUUIDNoDashes(uuid))
            uuid = AddUUIDDashes(uuid);

        AddOrUpdatePlayerUUID(uuid);
        AddPlayerWorldForUUID(uuid, worldName);
        AddPlayerSourceForUUID(uuid, sourceName);

        MCPlayerInfo *p = GetPlayer(uuid);
        if (!p)
            continue;

        std::string fullPath = folderPath;
#ifdef WIN32
        if (fullPath.size() && fullPath[fullPath.size() - 1] != '\\')
            fullPath += "\\";
#else
        if (fullPath.size() && fullPath[fullPath.size() - 1] != '/')
            fullPath += "/";
#endif
        fullPath += fileName;

        if (sourceName == "data")
        {
            p->hasPlayerdata = true;
            p->playerdataPath = fullPath;
            ParsePlayerdataForPlayer(*p);
        }
        else if (sourceName == "stats")
        {
            p->hasStats = true;
            p->statsPath = fullPath;
            ParseStatsJSONForPlayer(*p);
        }
        else if (sourceName == "advancements")
        {
            p->hasAdvancements = true;
            p->advancementsPath = fullPath;
            ParseAdvancementsJSONForPlayer(*p);
        }
    }
}

void CraftMasterPlayers::ScanWorldPlayers()
{
    std::string savePath;
    GetMinecraftSavesPath(savePath);

    std::vector<std::string> worldNames;
    if (GetDirectoryListing(savePath, worldNames, true))
        return;

#ifdef WIN32
    std::string sep = "\\";
#else
    std::string sep = "/";
#endif

    for (int i = 0; i < (int)worldNames.size(); i++)
    {
        std::string worldFolderPath = savePath + worldNames[i];
        ScanWorldFolderForPlayers(worldNames[i], worldFolderPath + sep + "players" + sep + "data", "data");
        ScanWorldFolderForPlayers(worldNames[i], worldFolderPath + sep + "players" + sep + "stats", "stats");
        ScanWorldFolderForPlayers(worldNames[i], worldFolderPath + sep + "players" + sep + "advancements", "advancements");
    }
}

void CraftMasterPlayers::ParseUUIDAndNameFromLogLine(const std::string &line)
{
    std::string marker = "UUID of player ";
    size_t pos = line.find(marker);
    if (pos == std::string::npos)
        return;
    size_t nameStart = pos + marker.size();
    size_t isPos = line.find(" is ", nameStart);
    if (isPos == std::string::npos)
        return;

    std::string name = line.substr(nameStart, isPos - nameStart);
    std::string uuid = line.substr(isPos + 4);
    while (uuid.size() && std::isspace((unsigned char)uuid[uuid.size() - 1]))
        uuid.erase(uuid.size() - 1);
    while (name.size() && std::isspace((unsigned char)name[name.size() - 1]))
        name.erase(name.size() - 1);

    uuid = MCNormalizeUUIDStatic(uuid);
    if (name != "" && uuid != "")
    {
        EnsurePlayerHasNameAndUUID(uuid, name);
        AddPlayerSourceForUUID(uuid, "logs");
        MCPlayerInfo *p = GetPlayer(uuid);
        if (p)
            AddSkinEvidenceForPlayer(*p, name, uuid);
    }
}

void CraftMasterPlayers::ParseJoinedGameFromLogLine(const std::string &line)
{
    std::string marker = " joined the game";
    size_t pos = line.find(marker);
    if (pos == std::string::npos)
        return;

    std::string candidate = line.substr(0, pos);

    size_t bracket = candidate.find_last_of("] ");
    if (bracket != std::string::npos)
        candidate = candidate.substr(bracket + 1);

    candidate = MCTrimStringStatic(candidate);

    while (!candidate.empty() && !std::isalnum((unsigned char)candidate[0]) && candidate[0] != '_')
        candidate.erase(candidate.begin());
    while (!candidate.empty() && !std::isalnum((unsigned char)candidate[candidate.size() - 1]) && candidate[candidate.size() - 1] != '_')
        candidate.erase(candidate.size() - 1, 1);

    if (MCIsLikelyPlayerNameStatic(candidate))
    {
        fCandidateNamesFromLogs.insert(candidate);
        AddPlayerSourceForName(candidate, "logs_joined");
    }
}

void CraftMasterPlayers::ScanLogsForNames()
{
    std::string logsPath = GetLogsPath();
    if (!std::filesystem::exists(logsPath))
        return;

    for (auto const &entry : std::filesystem::directory_iterator(logsPath))
    {
        if (!entry.is_regular_file())
            continue;

        std::string fileName = LowerString(entry.path().filename().string());
        std::string text;

        if (fileName.size() >= 7 && fileName.substr(fileName.size() - 7) == ".log.gz")
            text = ReadGZipTextFile(entry.path().string());
        else if (fileName.find(".log") != std::string::npos)
            text = ReadWholeFile(entry.path().string());
        else
            continue;

        if (text == "")
            continue;

        std::stringstream ss(text);
        std::string line;
        while (std::getline(ss, line))
        {
            ParseUUIDAndNameFromLogLine(line);
            ParseJoinedGameFromLogLine(line);
        }
    }
}

void CraftMasterPlayers::ParseStatsJSONForPlayer(MCPlayerInfo &player)
{
    if (player.statsPath == "")
        return;
    FILE *pFile = fopen(player.statsPath.c_str(), "rb");
    if (!pFile)
        return;

    Document d;
    char buffer[65536];
    FileReadStream is(pFile, buffer, 65536);
    d.ParseStream<0>(is);
    fclose(pFile);

    if (!d.IsObject() || !d.HasMember("stats") || !d["stats"].IsObject())
        return;

    const Value &statsObject = d["stats"];
    for (Value::ConstMemberIterator catIt = statsObject.MemberBegin(); catIt != statsObject.MemberEnd(); ++catIt)
    {
        if (!catIt->name.IsString() || !catIt->value.IsObject())
            continue;
        std::string category = catIt->name.GetString();
        const Value &categoryObject = catIt->value;
        for (Value::ConstMemberIterator statIt = categoryObject.MemberBegin(); statIt != categoryObject.MemberEnd(); ++statIt)
        {
            if (!statIt->name.IsString() || !statIt->value.IsNumber())
                continue;
            player.stats[category + "/" + statIt->name.GetString()] = (long long)statIt->value.GetDouble();
        }
    }
}

void CraftMasterPlayers::ParseAdvancementsJSONForPlayer(MCPlayerInfo &player)
{
    if (player.advancementsPath == "")
        return;
    FILE *pFile = fopen(player.advancementsPath.c_str(), "rb");
    if (!pFile)
        return;

    Document d;
    char buffer[65536];
    FileReadStream is(pFile, buffer, 65536);
    d.ParseStream<0>(is);
    fclose(pFile);

    if (!d.IsObject())
        return;
    for (Value::ConstMemberIterator advIt = d.MemberBegin(); advIt != d.MemberEnd(); ++advIt)
    {
        if (!advIt->name.IsString() || !advIt->value.IsObject())
            continue;
        std::string advName = advIt->name.GetString();
        const Value &advObject = advIt->value;

        if (advObject.HasMember("done") && advObject["done"].IsBool() && advObject["done"].GetBool())
            player.completedAdvancements.insert(advName);

        int criteriaCount = 0;
        if (advObject.HasMember("criteria") && advObject["criteria"].IsObject())
        {
            const Value &criteriaObject = advObject["criteria"];
            for (Value::ConstMemberIterator critIt = criteriaObject.MemberBegin(); critIt != criteriaObject.MemberEnd(); ++critIt)
                criteriaCount++;
        }
        player.advancementCriteriaCounts[advName] = criteriaCount;
    }
}

void CraftMasterPlayers::AddSkinEvidenceForPlayer(MCPlayerInfo &player, std::string playerName, std::string playerUUID)
{
    if (playerUUID != "")
        playerUUID = MCNormalizeUUIDStatic(playerUUID);
    if (playerName != "")
    {
        player.names.insert(playerName);
        if (player.playerName == "")
            player.playerName = playerName;
    }

    for (int i = 0; i < (int)fSkinList.size(); i++)
    {
        bool changed = false;
        if (playerName != "")
        {
            fSkinList[i].names.insert(playerName);
            if (fSkinList[i].bestName == "")
                fSkinList[i].bestName = playerName;
            changed = true;
        }
        if (playerUUID != "")
        {
            fSkinList[i].uuids.insert(playerUUID);
            if (fSkinList[i].bestUUID == "")
                fSkinList[i].bestUUID = playerUUID;
            changed = true;
        }
        if (changed)
        {
            fSkinList[i].sources.insert("player_evidence");
            if (player.uuid != "")
                AddPlayerSkinForUUID(player.uuid, fSkinList[i].id);
        }
    }
}

void CraftMasterPlayers::ExtractHeadOwnerFromItemNode(MCPlayerInfo &player, MCCompoundNode *itemNode)
{
    if (!itemNode)
        return;

    MCNodeMap &itemMap = itemNode->GetNodeMap();
    std::string itemID = MCGetStringFromNode(MCFindNodeAny(itemMap, "id", "Id"));
    if (itemID.find("player_head") == std::string::npos && itemID.find("skull") == std::string::npos)
        return;

    MCNode *tagNode = MCFindNodeAny(itemMap, "tag", "Tag");
    MCNode *componentsNode = MCFindNodeAny(itemMap, "components", "Components");
    MCNodeMap *headMap = NULL;

    if (tagNode && tagNode->GetType() == TAG_COMPOUND)
    {
        MCNodeMap &tagMap = ((MCCompoundNode *)tagNode)->GetNodeMap();
        MCNode *ownerNode = MCFindNodeAny(tagMap, "SkullOwner", "Owner");
        if (ownerNode && ownerNode->GetType() == TAG_COMPOUND)
            headMap = &((MCCompoundNode *)ownerNode)->GetNodeMap();
    }

    if (!headMap && componentsNode && componentsNode->GetType() == TAG_COMPOUND)
    {
        MCNodeMap &compMap = ((MCCompoundNode *)componentsNode)->GetNodeMap();
        MCNode *profileNode = MCFindNodeAny(compMap, "minecraft:profile", "profile");
        if (profileNode && profileNode->GetType() == TAG_COMPOUND)
            headMap = &((MCCompoundNode *)profileNode)->GetNodeMap();
    }

    if (!headMap)
        return;

    std::string ownerName = MCGetStringFromNode(MCFindNodeAny(*headMap, "Name", "name"));
    std::string ownerUUID = MCGetStringFromNode(MCFindNodeAny(*headMap, "Id", "id"));
    if (LooksLikeUUIDNoDashes(ownerUUID))
        ownerUUID = AddUUIDDashes(ownerUUID);

    if (ownerName != "")
    {
        player.skullOwnersFoundInData.push_back(ownerName);
        player.names.insert(ownerName);
        if (player.playerName == "")
            player.playerName = ownerName;
    }

    if (ownerUUID != "")
    {
        EnsurePlayerHasNameAndUUID(ownerUUID, ownerName);
        AddPlayerSourceForUUID(ownerUUID, "player_head");
        AddSkinEvidenceForPlayer(player, ownerName, ownerUUID);
    }
    else if (ownerName != "")
    {
        GetOrCreatePlayerByName(ownerName);
        AddPlayerSourceForName(ownerName, "player_head_name_only");
        AddSkinEvidenceForPlayer(player, ownerName, "");
    }
}

void CraftMasterPlayers::ExtractInventoryFromPlayerdataNode(MCPlayerInfo &player, MCNode *inventoryNode, bool isEnder)
{
    if (!inventoryNode || inventoryNode->GetType() != TAG_LIST)
        return;

    MCListNode *inventoryList = (MCListNode *)inventoryNode;
    MCNodeList &items = inventoryList->GetValue();

    for (size_t i = 0; i < items.size(); i++)
    {
        if (!items[i] || items[i]->GetType() != TAG_COMPOUND)
            continue;
        MCCompoundNode *itemNode = (MCCompoundNode *)items[i];
        MCNodeMap &itemMap = itemNode->GetNodeMap();

        std::string itemID = MCGetStringFromNode(MCFindNodeAny(itemMap, "id", "Id"));
        int count = MCGetIntFromNode(MCFindNodeAny(itemMap, "Count", "count"), 1);
        int slot = MCGetIntFromNode(MCFindNodeAny(itemMap, "Slot", "slot"), -1);

        std::string summary = itemID;
        if (count > 1)
            summary += " x" + std::to_string(count);
        if (slot >= 0)
            summary += " @slot " + std::to_string(slot);

        if (isEnder)
            player.enderInventorySummary.push_back(summary);
        else
            player.inventorySummary.push_back(summary);

        ExtractHeadOwnerFromItemNode(player, itemNode);
    }
}

void CraftMasterPlayers::ParsePlayerdataForPlayer(MCPlayerInfo &player)
{
    if (player.playerdataPath == "")
        return;

    MCNodeMap nodeMap;
    MCNodeList nodeList;
    if (!LoadNBTFile(player.playerdataPath, nodeMap, nodeList))
        return;

    player.hasPlayerdata = true;
    MCNodeMap *playerMap = MCResolveRootMap(nodeMap);
    if (!playerMap)
    {
        FreeNBTNodeList(nodeList);
        return;
    }

    MCNode *posNodeRaw = MCFindNodeAny(*playerMap, "Pos", "pos");
    if (posNodeRaw && posNodeRaw->GetType() == TAG_LIST)
    {
        MCListNode *posNode = (MCListNode *)posNodeRaw;
        MCNodeList &vals = posNode->GetValue();
        if (vals.size() >= 3)
        {
            player.hasPosition = true;
            player.posX = MCGetDoubleFromNode(vals[0], 0.0);
            player.posY = MCGetDoubleFromNode(vals[1], 0.0);
            player.posZ = MCGetDoubleFromNode(vals[2], 0.0);
        }
    }

    MCNode *rotNodeRaw = MCFindNodeAny(*playerMap, "Rotation", "rotation");
    if (rotNodeRaw && rotNodeRaw->GetType() == TAG_LIST)
    {
        MCListNode *rotNode = (MCListNode *)rotNodeRaw;
        MCNodeList &vals = rotNode->GetValue();
        if (vals.size() >= 2)
        {
            player.yaw = MCGetDoubleFromNode(vals[0], 0.0);
            player.pitch = MCGetDoubleFromNode(vals[1], 0.0);
        }
    }

    player.health = (float)MCGetDoubleFromNode(MCFindNodeAny(*playerMap, "Health", "health"), player.health);
    player.foodLevel = MCGetIntFromNode(MCFindNodeAny(*playerMap, "foodLevel", "FoodLevel"), player.foodLevel);
    player.saturationLevel = (float)MCGetDoubleFromNode(MCFindNodeAny(*playerMap, "foodSaturationLevel", "FoodSaturationLevel"), player.saturationLevel);
    player.xpLevel = MCGetIntFromNode(MCFindNodeAny(*playerMap, "XpLevel", "xpLevel"), player.xpLevel);
    player.xpTotal = MCGetIntFromNode(MCFindNodeAny(*playerMap, "XpTotal", "xpTotal"), player.xpTotal);
    player.playerGameType = MCGetIntFromNode(MCFindNodeAny(*playerMap, "playerGameType", "PlayerGameType"), player.playerGameType);
    player.dimension = MCGetStringFromNode(MCFindNodeAny(*playerMap, "Dimension", "dimension"));

    MCNode *spawnXNode = MCFindNodeAny(*playerMap, "SpawnX", "spawnX");
    MCNode *spawnYNode = MCFindNodeAny(*playerMap, "SpawnY", "spawnY");
    MCNode *spawnZNode = MCFindNodeAny(*playerMap, "SpawnZ", "spawnZ");
    if (spawnXNode && spawnYNode && spawnZNode)
    {
        player.hasSpawn = true;
        player.spawnX = MCGetIntFromNode(spawnXNode, 0);
        player.spawnY = MCGetIntFromNode(spawnYNode, 0);
        player.spawnZ = MCGetIntFromNode(spawnZNode, 0);
    }

    MCNode *inventoryNode = MCFindNodeAny(*playerMap, "Inventory", "inventory");
    if (inventoryNode)
        ExtractInventoryFromPlayerdataNode(player, inventoryNode, false);

    MCNode *enderNode = MCFindNodeAny(*playerMap, "EnderItems", "EnderInventory", "ender_items");
    if (enderNode)
        ExtractInventoryFromPlayerdataNode(player, enderNode, true);

    FreeNBTNodeList(nodeList);
}

bool CraftMasterPlayers::CopyNamedSkin(MCSkinInfo &skinInfo)
{
    if (skinInfo.cachePath == "")
        return false;

    MCPlayerInfo *owner = NULL;

    if (skinInfo.bestUUID != "")
        owner = GetPlayer(skinInfo.bestUUID);

    if (!owner && skinInfo.bestName != "")
        owner = GetPlayerByName(skinInfo.bestName);

    if (!owner)
    {
        for (std::set<std::string>::iterator it = skinInfo.uuids.begin(); it != skinInfo.uuids.end(); ++it)
        {
            owner = GetPlayer(*it);
            if (owner)
                break;
        }
    }

    if (!owner)
    {
        for (std::set<std::string>::iterator it = skinInfo.names.begin(); it != skinInfo.names.end(); ++it)
        {
            owner = GetPlayerByName(*it);
            if (owner)
                break;
        }
    }

    if (!owner)
        return false;

    std::string playerFolder = GetPlayerFolderPath(*owner);
    MCCreateDirectory(playerFolder);

    std::string destPath = playerFolder + skinInfo.hash + ".png";

    if (!CopyFileOrDirectory(skinInfo.cachePath, destPath, false))
        return false;

    skinInfo.copiedPath = destPath;
    skinInfo.copied = true;

    if (skinInfo.bestUUID == "" && owner->uuid != "")
        skinInfo.bestUUID = owner->uuid;

    if (skinInfo.bestName == "")
    {
        if (owner->playerName != "")
            skinInfo.bestName = owner->playerName;
        else if (!owner->names.empty())
            skinInfo.bestName = *owner->names.begin();
    }

    return true;
}



std::string CraftMasterPlayers::GetPlayerExportFolder(const MCPlayerInfo &player) const
{
    std::string baseName = player.playerName;

    if (baseName == "" && !player.names.empty())
        baseName = *player.names.begin();

    if (baseName == "")
        baseName = player.uuid;

    if (baseName == "")
        baseName = "Player_" + std::to_string(player.id);

    std::string safeName = baseName;
    for (size_t i = 0; i < safeName.size(); i++)
    {
        unsigned char c = (unsigned char)safeName[i];
        if (!(std::isalnum(c) || c == '_' || c == '-' || c == '.'))
            safeName[i] = '_';
    }

    std::string folder = const_cast<CraftMasterPlayers*>(this)->GetPlayersExportFolder();
#ifdef WIN32
    folder += safeName + "\\";
#else
    folder += safeName + "/";
#endif
    return folder;
}
std::string CraftMasterPlayers::GetPlayersExportFolder()
{
    std::string folder = GetPlayersJSONFolder();
#ifdef WIN32
    if (!folder.empty() && folder[folder.size() - 1] != '\\')
        folder += "\\";
    folder += "Players\\";
#else
    if (!folder.empty() && folder[folder.size() - 1] != '/')
        folder += "/";
    folder += "Players/";
#endif
    MCCreateDirectory(folder);
    return folder;
}


bool CraftMasterPlayers::WritePlayersJSON()
{
    std::string path = GetPlayersJSONPath();
    MCCreateDirectory(GetPlayersJSONFolder());
    FILE *f = fopen(path.c_str(), "wb");
    if (!f)
        return false;

    fprintf(f, "{\n\"skins\":[");
    for (int i = 0; i < (int)fSkinList.size(); i++)
    {
        MCSkinInfo &s = fSkinList[i];
        if (i)
            fprintf(f, ",");

        fprintf(f, "\n{");
        fprintf(f, "\"id\":%d", s.id);
        fprintf(f, ",\"hash\":\"%s\"", JSONEscape(s.hash).c_str());
        fprintf(f, ",\"cachePath\":\"%s\"", JSONEscape(s.cachePath).c_str());

        fprintf(f, ",\"copiedPath\":");
        if (s.copiedPath != "")
            fprintf(f, "\"%s\"", JSONEscape(GetRelativePathFromPlayersRoot(s.copiedPath)).c_str());
        else
            fprintf(f, "null");

        fprintf(f, ",\"bestName\":");
        if (s.bestName != "")
            fprintf(f, "\"%s\"", JSONEscape(s.bestName).c_str());
        else
            fprintf(f, "null");

        fprintf(f, ",\"bestUUID\":");
        if (s.bestUUID != "")
            fprintf(f, "\"%s\"", JSONEscape(s.bestUUID).c_str());
        else
            fprintf(f, "null");

        fprintf(f, ",\"copied\":%d", s.copied ? 1 : 0);
        fprintf(f, ",\"timestamp\":\"%s\"", JSONEscape(s.timestamp).c_str());
        fprintf(f, ",\"fileSize\":%lld", s.fileSize);

        fprintf(f, ",\"names\":");
        WriteJSONStringArray(f, s.names);

        fprintf(f, ",\"uuids\":");
        WriteJSONStringArray(f, s.uuids);

        fprintf(f, ",\"sources\":");
        WriteJSONStringArray(f, s.sources);

        fprintf(f, "}");
    }

    fprintf(f, "\n],\n\"players\":[");
    for (int i = 0; i < (int)fPlayerList.size(); i++)
    {
        MCPlayerInfo &p = fPlayerList[i];
        if (i)
            fprintf(f, ",");

        fprintf(f, "\n{");
        fprintf(f, "\"id\":%d", p.id);

        fprintf(f, ",\"uuid\":");
        if (p.uuid != "")
            fprintf(f, "\"%s\"", JSONEscape(p.uuid).c_str());
        else
            fprintf(f, "null");

        fprintf(f, ",\"playerName\":");
        if (p.playerName != "")
            fprintf(f, "\"%s\"", JSONEscape(p.playerName).c_str());
        else
            fprintf(f, "null");

        fprintf(f, ",\"names\":");
        WriteJSONStringArray(f, p.names);

        fprintf(f, ",\"worlds\":");
        WriteJSONStringArray(f, p.worlds);

        fprintf(f, ",\"sources\":");
        WriteJSONStringArray(f, p.sources);

        fprintf(f, ",\"skins\":");
        WriteJSONIntSetArray(f, p.skins);

        fprintf(f, ",\"currentSkinHash\":");
        if (p.currentSkinHash != "")
            fprintf(f, "\"%s\"", JSONEscape(p.currentSkinHash).c_str());
        else
            fprintf(f, "null");

        fprintf(f, ",\"currentSkinURL\":");
        if (p.currentSkinURL != "")
            fprintf(f, "\"%s\"", JSONEscape(p.currentSkinURL).c_str());
        else
            fprintf(f, "null");

        fprintf(f, ",\"currentSkinModel\":");
        if (p.currentSkinModel != "")
            fprintf(f, "\"%s\"", JSONEscape(p.currentSkinModel).c_str());
        else
            fprintf(f, "null");

        fprintf(f, ",\"downloadedCurrentSkinPath\":");
        if (p.downloadedCurrentSkinPath != "")
            fprintf(f, "\"%s\"", JSONEscape(GetRelativePathFromPlayersRoot(p.downloadedCurrentSkinPath)).c_str());
        else
            fprintf(f, "null");

        fprintf(f, ",\"playerJsonPath\":\"%s\"",
                JSONEscape(GetRelativePathFromPlayersRoot(GetPlayerExportJSONPath(p))).c_str());

        fprintf(f, ",\"hasPlayerdata\":%d", p.hasPlayerdata ? 1 : 0);
        fprintf(f, ",\"hasStats\":%d", p.hasStats ? 1 : 0);
        fprintf(f, ",\"hasAdvancements\":%d", p.hasAdvancements ? 1 : 0);

        fprintf(f, "}");
    }

    fprintf(f, "\n],\n\"candidateNamesFromLogs\":[");
    bool first = true;
    for (std::set<std::string>::iterator it = fCandidateNamesFromLogs.begin(); it != fCandidateNamesFromLogs.end(); ++it)
    {
        if (!first)
            fprintf(f, ",");
        first = false;
        fprintf(f, "\"%s\"", JSONEscape(*it).c_str());
    }

    fprintf(f, "]\n}\n");
    fclose(f);
    return true;
}

bool CraftMasterPlayers::PlayerMatchesLogLine(const MCPlayerInfo &player, const std::string &line) const
{
    auto matchesToken = [&](const std::string &name) -> bool
    {
        if (name == "")
            return false;

        size_t pos = 0;
        while ((pos = line.find(name, pos)) != std::string::npos)
        {
            bool leftOK = (pos == 0);
            if (!leftOK)
            {
                unsigned char c = (unsigned char)line[pos - 1];
                leftOK = !(std::isalnum(c) || c == '_');
            }

            size_t endPos = pos + name.size();
            bool rightOK = (endPos >= line.size());
            if (!rightOK)
            {
                unsigned char c = (unsigned char)line[endPos];
                rightOK = !(std::isalnum(c) || c == '_');
            }

            if (leftOK && rightOK)
                return true;

            pos = endPos;
        }
        return false;
    };

    std::string playerName = player.playerName;
    std::vector<std::string> names;
    names.reserve(player.names.size());
    for (std::set<std::string>::const_iterator it = player.names.begin(); it != player.names.end(); ++it)
        names.push_back(*it);

    if (playerName != "" && matchesToken(playerName))
        return true;

    for (size_t i = 0; i < names.size(); i++)
    {
        if (matchesToken(names[i]))
            return true;
    }

    return false;
}

void CraftMasterPlayers::WriteJSONStringArray(FILE *f, const std::set<std::string> &values)
{
    fprintf(f, "[");
    bool first = true;
    for (std::set<std::string>::const_iterator it = values.begin(); it != values.end(); ++it)
    {
        if (!first)
            fprintf(f, ",");
        first = false;
        fprintf(f, "\"%s\"", JSONEscape(*it).c_str());
    }
    fprintf(f, "]");
}

void CraftMasterPlayers::WriteJSONStringArray(FILE *f, const std::vector<std::string> &values)
{
    fprintf(f, "[");
    bool first = true;
    for (size_t i = 0; i < values.size(); i++)
    {
        if (!first)
            fprintf(f, ",");
        first = false;
        fprintf(f, "\"%s\"", JSONEscape(values[i]).c_str());
    }
    fprintf(f, "]");
}

void CraftMasterPlayers::WriteJSONIntSetArray(FILE *f, const std::set<int> &values)
{
    fprintf(f, "[");
    bool first = true;
    for (std::set<int>::const_iterator it = values.begin(); it != values.end(); ++it)
    {
        if (!first)
            fprintf(f, ",");
        first = false;
        fprintf(f, "%d", *it);
    }
    fprintf(f, "]");
}

void CraftMasterPlayers::ExportPerPlayerDataFiles()
{
    std::string exportRoot = GetPlayersExportFolder();
    MCCreateDirectory(exportRoot);

    for (size_t i = 0; i < fPlayerList.size(); i++)
        ExportPlayerDataFile(fPlayerList[i]);
}

void CraftMasterPlayers::ExportPlayerDataFile(const MCPlayerInfo &player)
{
    std::string playerFolder = GetPlayerExportFolder(player);
    MCCreateDirectory(playerFolder);

    std::string outPath = playerFolder;
#ifdef WIN32
    if (!outPath.empty() && outPath[outPath.size() - 1] != '\\')
        outPath += "\\";
    outPath += "PlayerData.json";
#else
    if (!outPath.empty() && outPath[outPath.size() - 1] != '/')
        outPath += "/";
    outPath += "PlayerData.json";
#endif

    std::vector<std::string> matchedLogEntries;
    std::string logsPath = const_cast<CraftMasterPlayers*>(this)->GetLogsPath();

    if (std::filesystem::exists(logsPath))
    {
        for (auto const &entry : std::filesystem::directory_iterator(logsPath))
        {
            if (!entry.is_regular_file())
                continue;

            std::string fileName = entry.path().filename().string();
            std::string lowerName = const_cast<CraftMasterPlayers*>(this)->LowerString(fileName);
            std::string text;

            if (lowerName.size() >= 7 && lowerName.substr(lowerName.size() - 7) == ".log.gz")
            {
                gzFile gz = gzopen(entry.path().string().c_str(), "rb");
                if (gz)
                {
                    char buffer[8192];
                    int bytesRead = 0;
                    while ((bytesRead = gzread(gz, buffer, sizeof(buffer))) > 0)
                        text.append(buffer, bytesRead);
                    gzclose(gz);
                }
            }
            else if (lowerName.size() >= 4 && lowerName.substr(lowerName.size() - 4) == ".log")
            {
                text = const_cast<CraftMasterPlayers*>(this)->ReadWholeFile(entry.path().string());
            }
            else
            {
                continue;
            }

            if (text == "")
                continue;

            std::stringstream ss(text);
            std::string line;
            while (std::getline(ss, line))
            {
                if (PlayerMatchesLogLine(player, line))
                {
                    matchedLogEntries.push_back(fileName + ": " + line);
                }
            }
        }
    }

    FILE *f = fopen(outPath.c_str(), "wb");
    if (!f)
        return;

    fprintf(f, "{\n");

    fprintf(f, "\"id\":%d,\n", player.id);

    fprintf(f, "\"uuid\":");
    if (player.uuid != "")
        fprintf(f, "\"%s\"", JSONEscape(player.uuid).c_str());
    else
        fprintf(f, "null");

    fprintf(f, ",\n\"playerName\":");
    if (player.playerName != "")
        fprintf(f, "\"%s\"", JSONEscape(player.playerName).c_str());
    else
        fprintf(f, "null");

    fprintf(f, ",\n\"names\":");
    WriteJSONStringArray(f, player.names);

    fprintf(f, ",\n\"worlds\":");
    WriteJSONStringArray(f, player.worlds);

    fprintf(f, ",\n\"sources\":");
    WriteJSONStringArray(f, player.sources);

    fprintf(f, ",\n\"skins\":");
    WriteJSONIntSetArray(f, player.skins);

    fprintf(f, ",\n\"candidateSkins\":");
    WriteJSONIntSetArray(f, player.candidateSkins);

    fprintf(f, ",\n\"hasPlayerdata\":%d", player.hasPlayerdata ? 1 : 0);
    fprintf(f, ",\n\"hasStats\":%d", player.hasStats ? 1 : 0);
    fprintf(f, ",\n\"hasAdvancements\":%d", player.hasAdvancements ? 1 : 0);

    fprintf(f, ",\n\"playerdataPath\":");
    if (player.playerdataPath != "")
        fprintf(f, "\"%s\"", JSONEscape(player.playerdataPath).c_str());
    else
        fprintf(f, "null");

    fprintf(f, ",\n\"statsPath\":");
    if (player.statsPath != "")
        fprintf(f, "\"%s\"", JSONEscape(player.statsPath).c_str());
    else
        fprintf(f, "null");

    fprintf(f, ",\n\"advancementsPath\":");
    if (player.advancementsPath != "")
        fprintf(f, "\"%s\"", JSONEscape(player.advancementsPath).c_str());
    else
        fprintf(f, "null");

    fprintf(f, ",\n\"dimension\":\"%s\"", JSONEscape(player.dimension).c_str());
    fprintf(f, ",\n\"playerGameType\":%d", player.playerGameType);
    fprintf(f, ",\n\"health\":%f", player.health);
    fprintf(f, ",\n\"foodLevel\":%d", player.foodLevel);
    fprintf(f, ",\n\"saturationLevel\":%f", player.saturationLevel);
    fprintf(f, ",\n\"xpLevel\":%d", player.xpLevel);
    fprintf(f, ",\n\"xpTotal\":%d", player.xpTotal);

    fprintf(f, ",\n\"hasPosition\":%d", player.hasPosition ? 1 : 0);
    fprintf(f, ",\n\"posX\":%f", player.posX);
    fprintf(f, ",\n\"posY\":%f", player.posY);
    fprintf(f, ",\n\"posZ\":%f", player.posZ);
    fprintf(f, ",\n\"yaw\":%f", player.yaw);
    fprintf(f, ",\n\"pitch\":%f", player.pitch);

    fprintf(f, ",\n\"hasSpawn\":%d", player.hasSpawn ? 1 : 0);
    fprintf(f, ",\n\"spawnX\":%d", player.spawnX);
    fprintf(f, ",\n\"spawnY\":%d", player.spawnY);
    fprintf(f, ",\n\"spawnZ\":%d", player.spawnZ);

    fprintf(f, ",\n\"currentSkinHash\":");
    if (player.currentSkinHash != "")
        fprintf(f, "\"%s\"", JSONEscape(player.currentSkinHash).c_str());
    else
        fprintf(f, "null");

    fprintf(f, ",\n\"currentSkinURL\":");
    if (player.currentSkinURL != "")
        fprintf(f, "\"%s\"", JSONEscape(player.currentSkinURL).c_str());
    else
        fprintf(f, "null");

    fprintf(f, ",\n\"currentSkinModel\":");
    if (player.currentSkinModel != "")
        fprintf(f, "\"%s\"", JSONEscape(player.currentSkinModel).c_str());
    else
        fprintf(f, "null");

    fprintf(f, ",\n\"downloadedCurrentSkinPath\":");
    if (player.downloadedCurrentSkinPath != "")
        fprintf(f, "\"%s\"", JSONEscape(player.downloadedCurrentSkinPath).c_str());
    else
        fprintf(f, "null");

    fprintf(f, ",\n\"inventorySummary\":");
    WriteJSONStringArray(f, player.inventorySummary);

    fprintf(f, ",\n\"enderInventorySummary\":");
    WriteJSONStringArray(f, player.enderInventorySummary);

    fprintf(f, ",\n\"skullOwnersFoundInData\":");
    WriteJSONStringArray(f, player.skullOwnersFoundInData);

    fprintf(f, ",\n\"statsMap\":{");
    bool first = true;
    for (std::map<std::string, long long>::const_iterator it = player.stats.begin(); it != player.stats.end(); ++it)
    {
        if (!first)
            fprintf(f, ",");
        first = false;
        fprintf(f, "\"%s\":%lld", JSONEscape(it->first).c_str(), it->second);
    }
    fprintf(f, "}");

    fprintf(f, ",\n\"completedAdvancements\":");
    WriteJSONStringArray(f, player.completedAdvancements);

    fprintf(f, ",\n\"advancementCriteriaCounts\":{");
    first = true;
    for (std::map<std::string, int>::const_iterator it = player.advancementCriteriaCounts.begin(); it != player.advancementCriteriaCounts.end(); ++it)
    {
        if (!first)
            fprintf(f, ",");
        first = false;
        fprintf(f, "\"%s\":%d", JSONEscape(it->first).c_str(), it->second);
    }
    fprintf(f, "}");

    fprintf(f, ",\n\"logEntries\":");
    WriteJSONStringArray(f, matchedLogEntries);

    fprintf(f, "\n}\n");
    fclose(f);
}

std::string CraftMasterPlayers::GetPlayersFolderPath() const
{
    std::string root = const_cast<CraftMasterPlayers*>(this)->GetPlayersJSONFolder();
#ifdef WIN32
    if (!root.empty() && root[root.size() - 1] != '\\')
        root += "\\";
    root += "Players\\";
#else
    if (!root.empty() && root[root.size() - 1] != '/')
        root += "/";
    root += "Players/";
#endif
    MCCreateDirectory(root);
    return root;
}

std::string CraftMasterPlayers::GetPlayerFolderPath2(const MCPlayerInfo &player) const
{
    std::string folder = GetPlayersFolderPath();

    std::string playerFolder = player.playerName;
    if (playerFolder == "" && !player.names.empty())
        playerFolder = *player.names.begin();
    if (playerFolder == "")
        playerFolder = player.uuid;
    if (playerFolder == "")
        playerFolder = "UnknownPlayer";

    for (size_t i = 0; i < playerFolder.size(); i++)
    {
        unsigned char c = (unsigned char)playerFolder[i];
        if (!(std::isalnum(c) || c == '_' || c == '-' || c == '.'))
            playerFolder[i] = '_';
    }

#ifdef WIN32
    folder += playerFolder + "\\";
#else
    folder += playerFolder + "/";
#endif
    return folder;
}

std::string CraftMasterPlayers::GetPlayerExportJSONPath(const MCPlayerInfo &player) const
{
    std::string folder = GetPlayerFolderPath(player);
#ifdef WIN32
    if (!folder.empty() && folder[folder.size() - 1] != '\\')
        folder += "\\";
#else
    if (!folder.empty() && folder[folder.size() - 1] != '/')
        folder += "/";
#endif
    return folder + "PlayerData.json";
}

std::string CraftMasterPlayers::GetOwnedSkinPathForPlayer(const MCPlayerInfo &player, const std::string &skinHash) const
{
    std::string folder = GetPlayerFolderPath(player);
    MCCreateDirectory(folder);

#ifdef WIN32
    if (!folder.empty() && folder[folder.size() - 1] != '\\')
        folder += "\\";
#else
    if (!folder.empty() && folder[folder.size() - 1] != '/')
        folder += "/";
#endif

    std::string safeHash = skinHash;
    if (safeHash == "")
        safeHash = "unknown_skin";

    return folder + safeHash + ".png";
}

std::string CraftMasterPlayers::GetRelativePathFromPlayersRoot(const std::string &path) const
{
    if (path == "")
        return "";

    std::string root = const_cast<CraftMasterPlayers*>(this)->GetPlayersJSONFolder();

#ifdef WIN32
    std::string normRoot = root;
    std::string normPath = path;
    std::replace(normRoot.begin(), normRoot.end(), '/', '\\');
    std::replace(normPath.begin(), normPath.end(), '/', '\\');
    if (!normRoot.empty() && normRoot[normRoot.size() - 1] != '\\')
        normRoot += "\\";
    if (normPath.find(normRoot) == 0)
        return normPath.substr(normRoot.size());
    return path;
#else
    std::string normRoot = root;
    if (!normRoot.empty() && normRoot[normRoot.size() - 1] != '/')
        normRoot += "/";
    if (path.find(normRoot) == 0)
        return path.substr(normRoot.size());
    return path;
#endif
}

MCPlayerInfo *CraftMasterPlayers::FindOwnerForSkin(const MCSkinInfo &skin)
{
    if (skin.bestUUID != "")
    {
        MCPlayerInfo *p = GetPlayer(skin.bestUUID);
        if (p)
            return p;
    }

    if (skin.bestName != "")
    {
        for (int i = 0; i < (int)fPlayerList.size(); i++)
        {
            MCPlayerInfo &p = fPlayerList[i];
            if (p.playerName == skin.bestName)
                return &p;
            if (p.names.find(skin.bestName) != p.names.end())
                return &p;
        }
    }

    for (std::set<std::string>::const_iterator uit = skin.uuids.begin(); uit != skin.uuids.end(); ++uit)
    {
        MCPlayerInfo *p = GetPlayer(*uit);
        if (p)
            return p;
    }

    for (std::set<std::string>::const_iterator nit = skin.names.begin(); nit != skin.names.end(); ++nit)
    {
        for (int i = 0; i < (int)fPlayerList.size(); i++)
        {
            MCPlayerInfo &p = fPlayerList[i];
            if (p.playerName == *nit)
                return &p;
            if (p.names.find(*nit) != p.names.end())
                return &p;
        }
    }

    return NULL;
}

void CraftMasterPlayers::RelocateAllOwnedSkinsIntoPlayerFolders()
{
    for (int i = 0; i < (int)fSkinList.size(); i++)
    {
        MCSkinInfo &skin = fSkinList[i];
        MCPlayerInfo *owner = FindOwnerForSkin(skin);
        if (!owner)
            continue;

        std::string destPath = GetOwnedSkinPathForPlayer(*owner, skin.hash);

        bool alreadyThere = false;
#ifdef WIN32
        std::string a = skin.copiedPath;
        std::string b = destPath;
        std::replace(a.begin(), a.end(), '/', '\\');
        std::replace(b.begin(), b.end(), '/', '\\');
        alreadyThere = (a == b);
#else
        alreadyThere = (skin.copiedPath == destPath);
#endif

        if (!alreadyThere)
        {
            if (skin.cachePath != "" && FileExists(skin.cachePath))
            {
                CopyFileOrDirectory(skin.cachePath, destPath, false);
            }
            else if (skin.copiedPath != "" && FileExists(skin.copiedPath))
            {
                CopyFileOrDirectory(skin.copiedPath, destPath, false);
            }
            else
            {
                continue;
            }
        }

        skin.copiedPath = destPath;
        skin.copied = true;

        if (owner->downloadedCurrentSkinPath == "" && owner->currentSkinHash == skin.hash)
            owner->downloadedCurrentSkinPath = destPath;
    }
}
void CraftMasterPlayers::CleanupLegacySkinsFolder()
{
    std::string root = GetPlayersJSONFolder();

#ifdef WIN32
    if (!root.empty() && root[root.size() - 1] != '\\')
        root += "\\";
    std::string legacy = root + "Skins\\";
#else
    if (!root.empty() && root[root.size() - 1] != '/')
        root += "/";
    std::string legacy = root + "Skins/";
#endif

    if (!std::filesystem::exists(legacy))
        return;

    try
    {
        std::filesystem::remove_all(legacy);
    }
    catch (...)
    {
    }
}
