/*

CraftMaster's Block class
- Extract from Minecraft - along with textures, items and entities
- Block Properties
- Block Get/Find Methods

*/

#include "CraftMaster/FormatSupport/minecraft/MCBlocks.h"
//#include "CraftMasterHandler.h"
#include "CraftMaster/Assets/CraftMasterPalettes.h"

#include <string>
#include <algorithm>
#include <set>
#include <filesystem>

#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <set>

#ifndef WIN32
#include <unistd.h>
#endif
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/FormatSupport/minecraft/MCWorld.h"
#include "CraftMaster/Assets/CraftMasterImageLoader.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBTReader.h"
#include "CraftMaster/FormatSupport/minecraft/MCSchematic.h"

#include "CraftMaster/Assets/CraftMasterZip.h"


static std::string StripNamespace(const std::string& s)
{
    const std::string prefix = "minecraft:";
    if (s.rfind(prefix, 0) == 0)
        return s.substr(prefix.size());
    return s;
}

#define ASSERT assert

/**************************************************

Constructor/Destructor

**************************************************/

CraftMasterBlocks::CraftMasterBlocks()
{
    fCraftMasterBlocksInitialized=false;
}

CraftMasterBlocks::~CraftMasterBlocks()
{
    Terminate();
}


/**************************************************

Initialize/Terminate

**************************************************/

std::string CraftMasterBlocks::Initialize()
{
    if(fCraftMasterBlocksInitialized)
        Terminate();
    
    fGenerateBlocks = 0;
//Find the Minecraft installation and deternine latest version
    fIsMinecraftInstalled = GetMinecraftLatestMinecraftVersionPath(fMinecraftPath, fVersionString);
    
    fVersionString = "26.1";
    fBlockJSONPath = MCGetCraftMasterResourcesJSONPath(fVersionString);
    if(!FileExists(fBlockJSONPath)) {
        if(ReadBlocksJSON() != 0) {
            CopyMinecraftData();
        }
    } else {
        ReadBlocksJSON();
    }
    LoadBedrockReferenceFiles();
    
    fCraftMasterBlocksInitialized=true;
    return fVersionString;
}


void CraftMasterBlocks::Terminate()
{
    for(size_t i=0; i< fBlockList.size(); i++)
        delete fBlockList[i];

    fBlockList.clear();

    fBlockMap.clear();
    fBlockNameMap.clear();
    fBlockMinecraftIDMap.clear();
    fBlockIndexMap.clear();
    fBlockColorMap.clear();
    fTextureList.clear();
    fTemplateList.clear();
    fMultipartList.clear();
    fBlockStatesList.clear();
    fBlockDataMap.clear();
    fBlockFileDataIDMap.clear();
}

MCBlock* CraftMasterBlocks::GetBlockByMinecraftID(const std::string& minecraftID)
{
    std::vector<std::string> candidates;
    BuildMinecraftLookupCandidates(minecraftID, candidates);

    for (size_t i = 0; i < candidates.size(); ++i)
    {
        auto it = fBlockMinecraftIDMap.find(candidates[i]);
        if (it != fBlockMinecraftIDMap.end() && it->second)
            return it->second;
    }

    for (size_t i = 0; i < candidates.size(); ++i)
    {
        auto it = fBlockMap.find(candidates[i]);
        if (it != fBlockMap.end() && it->second)
            return it->second;
    }

    for (size_t i = 0; i < candidates.size(); ++i)
    {
        auto it = fBlockNameMap.find(candidates[i]);
        if (it != fBlockNameMap.end() && it->second)
            return it->second;
    }

    return NULL;
}
void CraftMasterBlocks::BuildMinecraftLookupCandidates(const std::string& minecraftID,
                                                       std::vector<std::string>& outCandidates)
{
    outCandidates.clear();

    if (minecraftID.empty())
        return;

    outCandidates.push_back(minecraftID);

    std::string shortName = minecraftID;
    size_t colon = shortName.find(':');
    if (colon != std::string::npos)
        shortName = shortName.substr(colon + 1);

    if (shortName != minecraftID)
        outCandidates.push_back(shortName);

    if (minecraftID.find(':') == std::string::npos)
        outCandidates.push_back(std::string("minecraft:") + minecraftID);

    if (shortName == "grass_block")
    {
        outCandidates.push_back("minecraft:grass");
        outCandidates.push_back("grass");
    }

    if (shortName.size() > 4 && shortName.substr(shortName.size() - 4) == "_log")
    {
        std::string woodType = shortName.substr(0, shortName.size() - 4);
        outCandidates.push_back("minecraft:log");
        outCandidates.push_back("log");
        outCandidates.push_back(std::string("minecraft:") + woodType + "_wood");
    }

    if (shortName.size() > 5 && shortName.substr(shortName.size() - 5) == "_wood")
    {
        outCandidates.push_back("minecraft:wood");
        outCandidates.push_back("wood");
    }

    if (shortName == "water_cauldron")
    {
        outCandidates.push_back("minecraft:cauldron");
        outCandidates.push_back("cauldron");
    }

    if (shortName == "lava_cauldron")
    {
        outCandidates.push_back("minecraft:cauldron");
        outCandidates.push_back("cauldron");
    }

    if (shortName == "powder_snow_cauldron")
    {
        outCandidates.push_back("minecraft:cauldron");
        outCandidates.push_back("cauldron");
    }
}
bool CraftMasterBlocks::WriteGeneratedResourcesNewJSON()
{
#if !defined(DEBUG) && !defined(_DEBUG)
    return true;
#else
    std::string outputPath;
    if (!GetGeneratedResourcesNewOutputPath(outputPath))
        return false;

    FILE* f = fopen(outputPath.c_str(), "wb");
    if (!f)
        return false;

    char writeBuffer[65536];
    rapidjson::FileWriteStream os(f, writeBuffer, sizeof(writeBuffer));
    rapidjson::PrettyWriter<rapidjson::FileWriteStream> writer(os);

    writer.StartObject();
    writer.Key("blocks");
    writer.StartArray();

    for (size_t i = 0; i < fBlockList.size(); ++i)
    {
        MCBlock* block = fBlockList[i];
        if (!block)
            continue;

        std::string bedrockID;
        std::map<std::string,std::string> bedrockStates;
        std::vector<std::string> bedrockAliases;
        BuildAutoBedrockExportData(block, bedrockID, bedrockStates, bedrockAliases);

        writer.StartObject();

        writer.Key("name");
        writer.String(block->GetBlockName().c_str());

        char colorString[16];
        sprintf(colorString, "#%02x%02x%02x",
                block->GetBlockColor().red,
                block->GetBlockColor().green,
                block->GetBlockColor().blue);

        writer.Key("color");
        writer.String(colorString);

        writer.Key("alpha");
        writer.Int(block->GetBlockColor().alpha);

        writer.Key("path");
        writer.String(block->GetBlockPath().c_str());

        writer.Key("ground");
        writer.Int(block->GetBlockIsGround() ? 1 : 0);

        writer.Key("template");
        writer.String(block->GetBlockTemplate().c_str());

        writer.Key("blockstate");
        writer.String(block->GetBlockState().c_str());

        writer.Key("minecraft_id");
        writer.String(block->GetMinecraftID().c_str());

        char blockIndexString[32];
        sprintf(blockIndexString, "%d", block->GetBlockID());
        writer.Key("blockindex");
        writer.String(blockIndexString);

        writer.Key("bedrock_id");
        writer.String(bedrockID.c_str());

        writer.Key("bedrock_states");
        writer.StartObject();
        for (std::map<std::string,std::string>::iterator it = bedrockStates.begin();
             it != bedrockStates.end();
             ++it)
        {
            writer.Key(it->first.c_str());
            writer.String(it->second.c_str());
        }
        writer.EndObject();

        writer.Key("bedrock_aliases");
        writer.StartArray();
        for (size_t a = 0; a < bedrockAliases.size(); ++a)
            writer.String(bedrockAliases[a].c_str());
        writer.EndArray();

        writer.Key("aliases");
        writer.StartArray();
        writer.EndArray();

        writer.EndObject();
    }

    writer.EndArray();
    writer.EndObject();

    fclose(f);

    MCLog(std::string("WriteGeneratedResourcesNewJSON: wrote generated ResourcesNew to ") + outputPath);
    return true;
#endif
}
bool CraftMasterBlocks::GetGeneratedResourcesNewOutputPath(std::string& outPath)
{
#if !defined(DEBUG) && !defined(_DEBUG)
    outPath.clear();
    return false;
#else
    std::string craftMasterDataPath;
    GetCraftMasterDataPath(craftMasterDataPath);

    std::string mergesRoot = MCJoinPath(craftMasterDataPath, "ResourceMerges");
    MCCreateDirectory(mergesRoot);

    time_t now = time(NULL);
    struct tm timeInfo;
#if WIN32
    localtime_s(&timeInfo, &now);
#else
    localtime_r(&now, &timeInfo);
#endif

    char timestamp[64];
    strftime(timestamp, sizeof(timestamp), "%Y%m%d_%H%M%S", &timeInfo);

    std::string mergeFolder = MCJoinPath(mergesRoot, timestamp);
    MCCreateDirectory(mergeFolder);

    outPath = MCJoinPath(mergeFolder, "Resources.json");
    return true;
#endif
}

MCBlock* CraftMasterBlocks::GetBlockByPackedIndex(int packedIndex)
{
    auto it = fBlockIndexMap.find(packedIndex);
    if (it != fBlockIndexMap.end())
        return it->second;

    if (packedIndex >= 0 && packedIndex < (int)fBlockList.size())
        return fBlockList[packedIndex];

    return NULL;
}

void CraftMasterBlocks::RegisterBlockAlias(const std::string& alias, MCBlock* block)
{
    if (!block || alias.empty())
        return;

    // Exact namespaced alias
    fBlockMinecraftIDMap[alias] = block;
    fBlockMap[alias] = block;

    // Short alias
    std::string shortAlias = alias;
    size_t colon = shortAlias.find(':');
    if (colon != std::string::npos)
        shortAlias = shortAlias.substr(colon + 1);

    fBlockNameMap[shortAlias] = block;
    fBlockMap[shortAlias] = block;
}

bool CraftMasterBlocks::ResolvePackedIndexFromMinecraftID(const std::string& minecraftID, int& packedIndex)
{
    packedIndex = 0;

    MCBlock* block = GetBlockByMinecraftID(minecraftID);
    if (!block)
        return false;

    packedIndex = block->GetBlockID();
    return true;
}

//struct RGBA
//{
//    unsigned char r = 0;
//    unsigned char g = 0;
//    unsigned char b = 0;
//    unsigned char a = 0;
//};

struct BlockColorFallback
{
    const char* name;
    MCColor24 color;
    bool skip;
};

static const BlockColorFallback kBlockColorFallbacks[] =
{
    { "minecraft:air",             {  0,   0,   0,   0 }, true  },
    { "minecraft:cave_air",        {  0,   0,   0,   0 }, true  },
    { "minecraft:void_air",        {  0,   0,   0,   0 }, true  },

    { "minecraft:water",           { 64,  64, 255, 255 }, false },
    { "minecraft:lava",            {255,  96,   0, 255 }, false },

    { "minecraft:nether_portal",   { 96,   0, 160, 255 }, false },
    { "minecraft:end_portal",      { 16,  16,  16, 255 }, false },
    { "minecraft:end_gateway",     {180, 180, 180, 255 }, false },

    { "minecraft:barrier",         {255,   0,   0, 255 }, false },
    { "minecraft:structure_void",  {255, 255, 255,  64 }, false },
    { "minecraft:light",           {255, 255, 180, 255 }, false }
};


static bool LoadJsonFile(const std::string& filePath, rapidjson::Document& doc)
{
    FILE* pFile = fopen(filePath.c_str(), "rb");
    if (!pFile)
        return false;

    char buffer[65536];
    rapidjson::FileReadStream is(pFile, buffer, sizeof(buffer));
    doc.ParseStream<0>(is);
    fclose(pFile);

    return !doc.HasParseError() && doc.IsObject();
}

// Helper: recursively check for duplicate keys in JSON objects.
static bool MCJSONValueHasDuplicateObjectKeys(const rapidjson::Value& value)
{
    if (value.IsObject())
    {
        std::set<std::string> seenKeys;
        for (rapidjson::Value::ConstMemberIterator it = value.MemberBegin();
             it != value.MemberEnd();
             ++it)
        {
            if (it->name.IsString())
            {
                const std::string key = it->name.GetString();
                if (seenKeys.find(key) != seenKeys.end())
                    return true;

                seenKeys.insert(key);
            }

            if (MCJSONValueHasDuplicateObjectKeys(it->value))
                return true;
        }
    }
    else if (value.IsArray())
    {
        for (rapidjson::SizeType i = 0; i < value.Size(); ++i)
        {
            if (MCJSONValueHasDuplicateObjectKeys(value[i]))
                return true;
        }
    }

    return false;
}

static std::string NormalizeModelRefToPath(const std::string& modelRef, const std::string& minecraftRoot)
{
    std::string ref = StripNamespace(modelRef);
    return minecraftRoot + "/assets/minecraft/models/" + ref + ".json";
}

static std::string NormalizeTextureRefToPath(const std::string& texRef, const std::string& minecraftRoot)
{
    std::string ref = StripNamespace(texRef);
    return minecraftRoot + "/assets/minecraft/textures/" + ref + ".png";
}

static void MergeModelObjects(const rapidjson::Value& src, rapidjson::Value& dst, rapidjson::Document::AllocatorType& allocator)
{
    for (auto it = src.MemberBegin(); it != src.MemberEnd(); ++it)
    {
        const char* key = it->name.GetString();

        if (!dst.HasMember(key))
        {
            rapidjson::Value nameCopy;
            nameCopy.SetString(key, allocator);

            rapidjson::Value valueCopy;
            valueCopy.CopyFrom(it->value, allocator);

            dst.AddMember(nameCopy, valueCopy, allocator);
            continue;
        }

        if (dst[key].IsObject() && it->value.IsObject())
        {
            MergeModelObjects(it->value, dst[key], allocator);
        }
        else
        {
            dst[key].CopyFrom(it->value, allocator);
        }
    }
}

static bool ResolveModelRecursive(
    const std::string& filePath,
    const std::string& minecraftRoot,
    rapidjson::Document& resolvedDoc,
    std::set<std::string>& visited)
{
    if (visited.count(filePath))
        return false;

    visited.insert(filePath);

    rapidjson::Document localDoc;
    if (!LoadJsonFile(filePath, localDoc))
        return false;

    rapidjson::Document parentResolved;
    bool hasParent = false;

    if (localDoc.HasMember("parent") && localDoc["parent"].IsString())
    {
        std::string parentRef = localDoc["parent"].GetString();

        if (parentRef.rfind("builtin/", 0) == 0)
        {
            // Special engine / builtin render model. Let caller fall back.
            return false;
        }

        std::string parentPath = NormalizeModelRefToPath(parentRef, minecraftRoot);
        if (!ResolveModelRecursive(parentPath, minecraftRoot, parentResolved, visited))
            return false;

        hasParent = true;
    }

    resolvedDoc.SetObject();
    auto& allocator = resolvedDoc.GetAllocator();

    if (hasParent)
        resolvedDoc.CopyFrom(parentResolved, allocator);

    MergeModelObjects(localDoc, resolvedDoc, allocator);
    return true;
}

static std::string ResolveTextureAlias(
    const std::map<std::string, std::string>& textures,
    const std::string& keyOrAlias)
{
    std::string current = keyOrAlias;
    std::set<std::string> seen;

    while (!current.empty() && current[0] == '#')
    {
        std::string key = current.substr(1);

        if (seen.count(key))
            return "";

        seen.insert(key);

        auto it = textures.find(key);
        if (it == textures.end())
            return "";

        current = it->second;
    }

    return current;
}

static bool ExtractTextureNameFromResolvedModel(const rapidjson::Document& jsonDocument, std::string& blockTextureName)
{
    blockTextureName.clear();

    if (!jsonDocument.IsObject())
        return false;

    std::map<std::string, std::string> textures;
    if (jsonDocument.HasMember("textures") && jsonDocument["textures"].IsObject())
    {
        const rapidjson::Value& texObj = jsonDocument["textures"];
        for (auto it = texObj.MemberBegin(); it != texObj.MemberEnd(); ++it)
        {
            if (it->name.IsString() && it->value.IsString())
                textures[it->name.GetString()] = it->value.GetString();
        }
    }

    static const char* kPreferredKeys[] =
    {
        "all",
        "top",
        "end",
        "side",
        "particle"
    };

    for (const char* key : kPreferredKeys)
    {
        auto it = textures.find(key);
        if (it != textures.end())
        {
            std::string resolved = ResolveTextureAlias(textures, it->second);
            if (!resolved.empty())
            {
                blockTextureName = resolved;
                return true;
            }
        }
    }

    for (const auto& kv : textures)
    {
        std::string resolved = ResolveTextureAlias(textures, kv.second);
        if (!resolved.empty())
        {
            blockTextureName = resolved;
            return true;
        }
    }

    return false;
}

static bool ResolveModelFromBlockstate(
    const std::string& blockstatePath,
    const std::string& minecraftRoot,
    std::string& outModelPath)
{
    outModelPath.clear();

    rapidjson::Document doc;
    if (!LoadJsonFile(blockstatePath, doc))
        return false;

    // Prefer variants[""] then first variant object, else first model in array.
    if (doc.HasMember("variants") && doc["variants"].IsObject())
    {
        const rapidjson::Value& variants = doc["variants"];

        const rapidjson::Value* chosen = nullptr;

        if (variants.HasMember(""))
            chosen = &variants[""];

        if (!chosen && variants.MemberBegin() != variants.MemberEnd())
            chosen = &variants.MemberBegin()->value;

        if (chosen)
        {
            if (chosen->IsObject() && chosen->HasMember("model") && (*chosen)["model"].IsString())
            {
                outModelPath = NormalizeModelRefToPath((*chosen)["model"].GetString(), minecraftRoot);
                return true;
            }

            if (chosen->IsArray() && !chosen->Empty())
            {
                const rapidjson::Value& first = (*chosen)[0];
                if (first.IsObject() && first.HasMember("model") && first["model"].IsString())
                {
                    outModelPath = NormalizeModelRefToPath(first["model"].GetString(), minecraftRoot);
                    return true;
                }
            }
        }
    }

    // Multipart: pick first "apply" model we can find.
    if (doc.HasMember("multipart") && doc["multipart"].IsArray())
    {
        const rapidjson::Value& multipart = doc["multipart"];
        for (rapidjson::SizeType i = 0; i < multipart.Size(); ++i)
        {
            const rapidjson::Value& entry = multipart[i];
            if (!entry.IsObject() || !entry.HasMember("apply"))
                continue;

            const rapidjson::Value& apply = entry["apply"];

            if (apply.IsObject() && apply.HasMember("model") && apply["model"].IsString())
            {
                outModelPath = NormalizeModelRefToPath(apply["model"].GetString(), minecraftRoot);
                return true;
            }

            if (apply.IsArray() && !apply.Empty())
            {
                const rapidjson::Value& first = apply[0];
                if (first.IsObject() && first.HasMember("model") && first["model"].IsString())
                {
                    outModelPath = NormalizeModelRefToPath(first["model"].GetString(), minecraftRoot);
                    return true;
                }
            }
        }
    }

    return false;
}

static bool LookupFallbackColor(const std::string& blockName, MCColor24& outColor, bool& skip)
{
    for (const auto& entry : kBlockColorFallbacks)
    {
        if (blockName == entry.name)
        {
            outColor = entry.color;
            skip = entry.skip;
            return true;
        }
    }

    skip = false;
    return false;
}

// Replace this with your existing PNG loader.
// Return true on success and fill outColor with the average of the first 16x16 frame, ignoring fully transparent pixels.
bool CraftMasterBlocks::LoadPNGAndAverageFirst16x16(const std::string& textureName, MCColor24& outColor)
{
    std::string key = textureName;

    const std::string prefix = "minecraft:block/";
    if (key.rfind(prefix, 0) == 0)
        key = key.substr(prefix.size());

    key += ".png";

    if (fTextureColorMap.count(key) > 0)
    {
        outColor = fTextureColorMap[key];
        return true;
    }

    return false;
}

// minecraftRoot should be the folder containing /assets/minecraft and /data/minecraft
// Example:
//   <home>/.minecraft/versions/<version>/<unpacked-version>
//
// blockName examples:
//   minecraft:stone
//   minecraft:oak_log
//   minecraft:water
//
// Returns true if a color was produced.
// Returns false for blocks to ignore or on total failure.
bool CraftMasterBlocks::GetMinecraftBlockColor(
    const std::string& minecraftRoot,
    const std::string& blockName,
    MCColor24& outColor)
{
    auto it = fBlockColors.find(blockName);
        if(it == fBlockColors.end())
            return false;

    outColor = it->second;
        return true;
}

void CraftMasterBlocks::CreateTempDirectories()
{
    std::string craftmasterTempPath;
    GetCraftMasterTempPath(craftmasterTempPath);
    MCCreateDirectory(craftmasterTempPath);

    std::string tempDirMC = craftmasterTempPath + "Minecraft";
    MCCreateDirectory(tempDirMC);

    std::string separator("/");
#if WIN32
    separator = "\\";
#endif

    std::string tempDirTemplates = tempDirMC + separator + "Templates";
    MCCreateDirectory(tempDirTemplates);

    std::string tempDirCM = craftmasterTempPath + "CraftMaster";
    RemoveFileOrDirectory(tempDirCM);
    MCCreateDirectory(tempDirCM);

}

bool CraftMasterBlocks::BlockIsGround(std::string blockName_i)
{
    // Check for these nonground blocks (treated like air)
    std::string blockName = "minecraft:" + blockName_i;
    const std::vector<std::string> airNames = {
        "minecraft:torch",
        "minecraft:wall_torch",
        "minecraft:redstone_torch",
        "minecraft:rail",
        "minecraft:powered_rail",
        "minecraft:detector_rail",
        "minecraft:activator_rail",
        "minecraft:redstone_wire",
        "minecraft:tripwire",
        "minecraft:ladder",
        "minecraft:vine",
        "minecraft:scaffolding",
        "minecraft:flower_pot",
        "minecraft:item_frame"
    };

    // If the block is in the air-like list, it's not ground.
    if (std::find(airNames.begin(), airNames.end(), blockName) != airNames.end())
        return false;
 
    return true;
 }

void CraftMasterBlocks::CopyMinecraftData()
{
    
    std::string craftmasterDataPath;
    GetCraftMasterDataPath(craftmasterDataPath);
    MCCreateDirectory(craftmasterDataPath);
    
    std::string craftmasterTempPath;
    GetCraftMasterTempPath(craftmasterTempPath);
    MCCreateDirectory(craftmasterTempPath);
    
//Check Minecraft for a new version
//If there is a new version,unzip it
    std::string skipExtension(".class");
    std::string minecraftZip("Minecraft");
    std::string separator("/");
#if WIN32
    separator = "\\";
#endif
    std::string unzipPath = craftmasterTempPath + minecraftZip;
    
    //Create a destination folder to copy textures to - if not there already
    MCCreateDirectory(unzipPath);
    
    unzipPath = unzipPath + separator + fVersionString;
    
    bool mineCraftUpdated = false;
    std::vector<std::string> versions;
    if(GetDirectoryListing(unzipPath, versions, false) != 0)
    {
        mineCraftUpdated = true;
        MCCreateDirectory(unzipPath);
        MCUnzip(fMinecraftPath,unzipPath,skipExtension);
    }

//Load in the block data
//Start with our internal database
    std::string blockIDMapPartial("/BlockDataMap.json");
    fBlockDataMapPath = craftmasterDataPath + blockIDMapPartial;
    
//Copy the block states
    std::string blockStatesPartialPath("/assets/minecraft/blockstates");
    fBlockStatesPath = unzipPath + blockStatesPartialPath;

    std::string craftMasterTemplateRoot = craftmasterTempPath + "Minecraft" + separator + "Templates";
    MCCreateDirectory(craftmasterTempPath);
    MCCreateDirectory(craftMasterTemplateRoot);

    std::string blockStatesTemplatesPath = craftMasterTemplateRoot + separator + "blockstates";
    std::string dirtPath = blockStatesTemplatesPath + "/sign_wall.json";
    if(mineCraftUpdated || !FileExists(dirtPath))
    {
        CopyFileOrDirectory(fBlockStatesPath, blockStatesTemplatesPath);
    }
    
    
    //Copy the block models
    std::string blockModelsPartialPath("/assets/minecraft/models/block");
    fBlockModelsPath = unzipPath + blockModelsPartialPath;
    std::string blockTemplatesPath = craftMasterTemplateRoot + separator + "block";
    std::string cubePath = blockTemplatesPath + "/sign_wall.json";
    if(mineCraftUpdated || !FileExists(cubePath))
    {
        CopyFileOrDirectory(fBlockModelsPath, blockTemplatesPath);
    }
    
    //Copy the block textures
    std::string texturePartialPath("/assets/minecraft/textures/block");
    fTexturesPath = unzipPath + texturePartialPath;
    std::string blockTexturePath = craftMasterTemplateRoot + separator + "block";
    std::string stonePath = blockTexturePath + "/end_portal.png";
    if(mineCraftUpdated || !FileExists(stonePath))
    {
        CopyFileOrDirectory(fTexturesPath, blockTexturePath);
    }
    
    
//Maybe some day we care....
//Copy the item models
//    std::string itemModelsPartialPath("/assets/minecraft/models/item");
//    fItemModelsPath = unzipPath + blockModelsPartialPath;
//    std::string itemTemplatesPath = "./CraftMaster/Temp/Minecraft/Templates/item";
//    cubePath = itemTemplatesPath + "/bedrock.json";
//    if(mineCraftUpdated || !FileExists(cubePath))
//    {
//        CopyFileOrDirectory(fItemModelsPath, itemTemplatesPath);
//    }
////Copy the entity textures
//    std::string entityTexturePartialPath("/assets/minecraft/textures/entity");
//    std::string entityTexturesPathMC = unzipPath + entityTexturePartialPath;
//    std::string entityTexturePath = "./CraftMaster/Temp/Minecraft/Templates/entity";
//    std::string stevePath = blockTexturePath + "/steve.png";
//    if(mineCraftUpdated || !FileExists(stonePath))
//    {
//        CopyFileOrDirectory(entityTexturesPathMC, entityTexturePath);
//    }
//
//
////Copy the item textures
//    std::string itemTexturePartialPath("/assets/minecraft/textures/items");
//    fItemTexturesPath = unzipPath + itemTexturePartialPath;
//    std::string itemTexturePath = "./CraftMaster/Temp/Minecraft/Templates/items";
//    std::string bedPath = itemTexturePath + "/bed.png";
//    if(mineCraftUpdated || !FileExists(bedPath))
//    {
//        CopyFileOrDirectory(fItemTexturesPath, itemTexturePath);
//    }


//If the Minecraft data exists, clear all data and fill in installed block information
    if(GetDirectoryListing(unzipPath, versions, false) == 0)
    {
        
        CreateTempDirectories();
        
        //Update the texture list and write out the resources json
        fTextureList.clear();
        fBlockStatesList.clear();
        fBlockModelsList.clear();
        
        
        GetDirectoryListing(fTexturesPath, fTextureList, false);
        GetDirectoryListing(fBlockStatesPath, fBlockStatesList, false);
        GetDirectoryListing(fBlockModelsPath, fBlockModelsList, false);
        
        fMultipartList.clear();
        fTemplateList.clear();
        for(size_t i=0;i<fBlockStatesList.size();i++)
            AddBlockStatesFilesToTemplateList(fBlockStatesList[i],fTemplateList,fMultipartList);
        
        
        fTextureColorMap.clear();
        fBlockList.clear();
        GenerteMasterTextures();
        
        //2390
        for(size_t i=0;i< fBlockStatesList.size();i++) {

            std::string blockPath = fBlockStatesPath + "/" + fBlockStatesList[i];
            ResolvePath(blockPath);
            std::string blockName = fBlockStatesList[i].substr(0, fBlockStatesList[i].find_last_of("."));

            // Normalize ID (DO NOT assume filename == ID)
            std::string minecraftID = NormalizeMinecraftID(blockName);
            
            MCColor24 blockColor= {0,0,0,0};
            rapidjson::Document jsonDocument;
            GetMinecraftBlockColor(unzipPath, minecraftID, blockColor); //Must parse
            int blockIsGround = BlockIsGround(blockName);
            
            
            std::map<std::string,std::string> blockStateProps;
            
            std::string blockTemplate;// = fTemplateList[i];
            std::string blockState;// = fBlockStatesList[i];
            int blockID=(int)i;
            
            std::string colorString;
            int increment = 1;
            if(blockColor.blue > 128)
                increment = -1;
            GetColorString(blockColor, colorString);
            while(fBlockColorMap.find(colorString) != fBlockColorMap.end()) {
                blockColor.blue+=increment;
                GetColorString(blockColor, colorString);
            }
            
            MCBlock *newBlock = MCBlock::CreateBlock(blockName,
                                                        blockColor,
                                                        blockPath,
                                                        blockIsGround,
                                                        blockTemplate,
                                                        blockState,
                                                        blockStateProps,
                                                        minecraftID,
                                                        (int)i);
            fBlockList.push_back(newBlock);
            std::string key = minecraftID+blockState;
            fBlockMap.emplace(key,newBlock);
            fBlockNameMap.emplace(blockName,newBlock);
            key = blockTemplate+blockState;
            fBlockFileDataIDMap.emplace(key,newBlock);
            fBlockColorMap.emplace(colorString,newBlock);
            
        }
        
//            std::string tempDirCM = "./CraftMaster/Temp";
//            RemoveFileOrDirectory(tempDirCM);
        std::string tempDir = "./Temp";
        RemoveFileOrDirectory(tempDir);
        
        std::string separator("/");
    #if WIN32
        separator = "\\";
    #endif
        std::string folderPath = fBlockJSONPath.substr(0,fBlockJSONPath.find_last_of(separator));
        MCCreateDirectory(folderPath);
        WriteBlocksJSON();
        
        ReadBlocksJSON();
        
        
    }
}

void CraftMasterBlocks::CopyServerAndEula()
{

#ifdef WIN32
    std::string frameworksPath;
    GetCurrentAppResourcesPath(frameworksPath);

    std::string minecraftSavesDir;
    GetMinecraftSavesPath(minecraftSavesDir);

    std::string minecraftEulaDestPath = minecraftSavesDir + "eula.txt";
    std::string minecraftServerDestPath = minecraftSavesDir + "minecraft_server.jar";

    std::string minecraftEulaPartialPath = "/minecraft_server.win/eula.txt";
    std::string minecraftEulaSrcPath = frameworksPath + minecraftEulaPartialPath;

    std::string minecraftServerPartialPath = "/minecraft_server.win/minecraft_server.jar";
    std::string minecraftServerSrcPath = frameworksPath + minecraftServerPartialPath;

    CopyFileOrDirectory(minecraftEulaSrcPath, minecraftEulaDestPath);
    CopyFileOrDirectory(minecraftServerSrcPath, minecraftServerDestPath);

#endif
}


void CraftMasterBlocks::GenerteMasterTextures()
{
    int textureSize = 16;
    MCImageBuffer masterTextureBuffer;
    masterTextureBuffer.imageSize.h=1024;
    masterTextureBuffer.imageSize.v=1024;
    
    long texturesPerRow = masterTextureBuffer.imageSize.h/textureSize;
    masterTextureBuffer.rowBytes = masterTextureBuffer.imageSize.h * 4;
    masterTextureBuffer.bitsPerPixel = 8;
    masterTextureBuffer.channels=4;
    masterTextureBuffer.pixels = new unsigned char[masterTextureBuffer.rowBytes * masterTextureBuffer.imageSize.v];
    memset(masterTextureBuffer.pixels, 0, masterTextureBuffer.rowBytes * masterTextureBuffer.imageSize.v);
    
    MCImageBuffer textureBuffer;
    textureBuffer.imageSize.h=textureSize;
    textureBuffer.imageSize.v=textureSize;
    textureBuffer.channels=4;
    textureBuffer.rowBytes = textureBuffer.imageSize.h * 4;
    textureBuffer.bitsPerPixel = 8;
    //Allocate extra memory for animations liek water and lava
    textureBuffer.pixels = new unsigned char[1024 * textureBuffer.rowBytes * textureBuffer.imageSize.v];
    memset(textureBuffer.pixels, 0, textureBuffer.rowBytes * textureBuffer.imageSize.v);
    
    std::string wwwPath;
    GetCraftMasterTempPath(wwwPath);
    size_t packedIndex = 0;
    for(size_t i=0;i<fTextureList.size();i++)
    {
#if WIN32
        std::string texturePath = wwwPath + "Minecraft\\Templates\\block\\" + fTextureList[i];
#else
        std::string texturePath = wwwPath + "Minecraft/Templates/block/" + fTextureList[i];
#endif
        size_t lastindex = texturePath.find_last_of(".");
        std::string extension = texturePath.substr(lastindex+1);
        
        if (strncmp(extension.c_str(), "png", 256) != 0)
            continue;
       packedIndex++;
        
        {
        
            FILE *f = fopen(texturePath.c_str(), "rb");
            if (f)
            {
                size_t x = packedIndex % texturesPerRow;
                size_t y = packedIndex / texturesPerRow;
                x *= textureSize;
                y *= textureSize;

                //int y = textureSize * (i * textureSize) / masterTextureBuffer.imageSize.h;

                //unsigned char *pixelPtr = masterTextureBuffer.pixels + x * 4  + y * masterTextureBuffer.rowBytes;

                long fileWidth, fileHeight, channels;
                ReadPNG(f, &textureBuffer.pixels, fileWidth, fileHeight, channels);
                fclose(f);
                if (fileWidth > 0 && fileHeight > 0)
                {
                    textureBuffer.imageSize.h = fileWidth;
                    textureBuffer.imageSize.v = fileHeight;
                    textureBuffer.rowBytes = textureBuffer.imageSize.h * channels;
                    textureBuffer.channels = (int)channels;
                    
                    MCRect srcRect(0, 0, 0, 0);
                    srcRect.left = 0;
                    srcRect.top = 0;
                    srcRect.right = fileWidth;
                    srcRect.bottom = fileHeight;
                    if (srcRect.right > 16) srcRect.right = 16;
                    if (srcRect.bottom > 16) srcRect.bottom = 16;
//
//                    if (srcRect.right < srcRect.bottom) srcRect.bottom = srcRect.right;
//                    if (srcRect.bottom < srcRect.right) srcRect.right = srcRect.bottom;
                    
                    MCRect destRect(0, 0, 0, 0);
                    destRect.left = (int)x;
                    destRect.top = (int)y;
                    destRect.right = (int)(x + textureSize);
                    destRect.bottom = (int)(y + textureSize);
                    
                    MCScaleImageBilinear(&textureBuffer, &srcRect, &masterTextureBuffer, &destRect, false);
                    
                    MCRect colorRect(0, 1, 0, 1);
                    
                    
                    uint32 pixel;
                    MCImageBuffer pixelBuffer;
                    pixelBuffer.imageSize.h=1;
                    pixelBuffer.imageSize.v=1;
                    pixelBuffer.rowBytes = 4;
                    pixelBuffer.bitsPerPixel = 8;
                    pixelBuffer.channels = 4;
                    pixelBuffer.pixels = (unsigned char*)&pixel;
                    
                    
                    MCScaleImageBilinear(&textureBuffer, &srcRect, &pixelBuffer, &colorRect, false);
                    
                    unsigned long b=(pixel&0x000000ff);
                    unsigned long g=(pixel&0x0000ff00)>>8;
                    unsigned long r=(pixel&0x00ff0000)>>16;
                    unsigned long a=(pixel&0xff000000)>>24;
                    
                    MCColor24 color;
                    color.red = (int)r;
                    color.green = (int)g;
                    color.blue = (int)b;
                    color.alpha = (int)a;
                    if(color.alpha) {
                        color.alpha = 255;
                    }
                    std::string textureName = fTextureList[i];
                    fTextureColorMap.insert(std::make_pair(textureName, color));
                        
                } else {
                    printf("texture not loaded %s\n", texturePath.c_str());
                }
               
            }
            else {
                printf("texture not found %s\n", texturePath.c_str());
            }
        }
    }
    
    
    std::string outPath = wwwPath + "CraftMaster/master_texture.png";
    WritePNG((char*)outPath.c_str(), masterTextureBuffer );
    
    for(int y=0;y<masterTextureBuffer.imageSize.v;y++)
    {
        for(int x=0;x<masterTextureBuffer.imageSize.h;x++)
        {
            long index = x * 4 + y * masterTextureBuffer.rowBytes;
            if(masterTextureBuffer.pixels[index] == 0 &&
               masterTextureBuffer.pixels[index+1] == 0 &&
               masterTextureBuffer.pixels[index+2] == 0)
               {
               masterTextureBuffer.pixels[index] = 255;
               masterTextureBuffer.pixels[index+1] = 255;
               masterTextureBuffer.pixels[index+2] = 255;
               }
            masterTextureBuffer.pixels[index + 3] = 255;
        }
    }
    
    outPath = wwwPath + "CraftMaster/master_opaque.png";
    WritePNG((char*)outPath.c_str(), masterTextureBuffer );

    delete []masterTextureBuffer.pixels;
    delete []textureBuffer.pixels;
}

/**************************************************

Block Retrieval

**************************************************/

MCBlock         *CraftMasterBlocks::GetBlock(std::string &blockName, int blockData)
{
    return FindBlockByName(blockName);
}


MCBlock* CraftMasterBlocks::GetBlockByIndex(int index)
{
    auto it = fBlockIndexMap.find(index);
    if (it != fBlockIndexMap.end())
        return it->second;

    if (index >= 0 && index < (int)fBlockList.size())
        return fBlockList[index];

    return NULL;
}

static long long ColorDistance(MCColor24 &c1,MCColor24 &c2)
{
    int dr = c1.red - c2.red;
    int dg = c1.green - c2.green;
    int db = c1.blue - c2.blue;
    return dr*dr + dg*dg + db*db;
}

MCBlock         *CraftMasterBlocks::FindBlock(CraftMasterPaletteList    &palette,MCColor24 &colorToFind)
{
    long long minDistance=99999999;
    
    if(!palette.size())
    {
        int returnBlockIndex = 0;
        for(int i=0;i<(int)fBlockList.size();i++)
        {
            if(fBlockList[i]->GetBlockColor().alpha == 0)
                continue;
                
            MCColor24 blockColor = fBlockList[i]->GetBlockColor();
            
            long long distance = ColorDistance(colorToFind,blockColor);
            if(distance < minDistance)
            {
                returnBlockIndex = i;
                minDistance = distance;
            }
        }
        return fBlockList[returnBlockIndex];
    }
    else
    {
        MCBlock *foundBlock = fBlockList[1];
        for(int i=0;i<(int)palette.size();i++)
        {
            std::string blockName = palette[i].fBlockName;
            if(fBlockNameMap.find(blockName) == fBlockNameMap.end())
                continue;
            
            long long distance = ColorDistance(colorToFind,palette[i].fBlockColor);
            if(distance < minDistance)
            {
                foundBlock = fBlockNameMap[blockName];
                minDistance = distance;
            }
        }
        return foundBlock;
    }
}

bool NodesMatchVariants(MCNodeMap &nodes,MCKeyValuePair pairs)
{
    typedef MCNodeMap::iterator it_propertyPairs;
    for(it_propertyPairs iterator = nodes.begin(); iterator != nodes.end(); iterator++)
    {
        std::string key = iterator->first;
        std::string nodeValue;
        
        MCNode *valueNode = iterator->second;
        if(valueNode->GetType() == TAG_STRING)
        {
            nodeValue = ((MCStringNode*)valueNode)->GetValue();
            if(pairs.find(key) != pairs.end())
            {
                if(nodeValue != pairs[key])
                    return false;
            }
        }
    }
    
    //Made it this far - I guess it passed
    return true;
}

MCBlock *CraftMasterBlocks::FindBlockWithProperties(MCNodeMap &keyValuePairs, std::string minecraftID, int &dataValue)
{
    for(int i=0;i<72;i++)
    {
        std::string blockKey = minecraftID + std::to_string(i);
        if(fBlockMap.find(blockKey) == fBlockMap.end())
            blockKey = minecraftID + "0";
            
//        if(fBlockMap.find(blockKey) != fBlockMap.end())
//        {
//            MCBlock *block = fBlockMap[blockKey];
//
//            std::string lookupString = std::to_string(block->GetBlockID()) + ":" + std::to_string(i);
//            if(block && fBlockDataMap.find(lookupString)!=fBlockDataMap.end())
//            {
//                MCKeyValuePair variantPairs;
//                GetVariantValues(fBlockDataMap[lookupString]->key, variantPairs);
//                if(NodesMatchVariants(keyValuePairs,variantPairs))
//                {
//                    dataValue = i;
//                    return block;
//                }
//            }
//        }
    }
    
    
    return fBlockList[0];

}
MCBlock        *CraftMasterBlocks::FindBlockWithKey(std::string blockKey)
{
    if(fBlockMap.find(blockKey) != fBlockMap.end())
    {
        return fBlockMap[blockKey];
    }
    return fBlockList[0];
}
MCBlock* CraftMasterBlocks::FindBlockByName(std::string blockName)
{
    auto search = fBlockNameMap.find(blockName);
    if (search != fBlockNameMap.end())
        return search->second;

    return NULL;
}

MCBlock        *CraftMasterBlocks::FindBlockByColor(std::string color)
{
    if(fBlockColorMap[color])
    {
        return fBlockColorMap[color];
    }
    return fBlockList[0];
}
MCBlock        *CraftMasterBlocks::FindBlockByFileAndDataID(std::string fileName,int dataID)
{
    std::string key = fileName + std::to_string(dataID);
    if(fBlockFileDataIDMap.find(key) != fBlockFileDataIDMap.end())
    {
        return fBlockFileDataIDMap[key];
    }
    else
    {
        key = fileName + "0";
        if(fBlockFileDataIDMap.find(key) != fBlockFileDataIDMap.end())
            return fBlockFileDataIDMap[key];
    }
    return fBlockList[0];
}

void CraftMasterBlocks::ScanForBlockModels()
{
    for(int i=0;i<(int)fBlockList.size();i++)
    {
        std::string blockName = fBlockList[i]->GetBlockName();
        std::string blockFolderPath = "./Blocks/" + blockName + "/";
        std::string blockPath = blockFolderPath + blockName + ".obj";
        if(FileExists(blockPath))
        {
        
            fBlockList[i]->SetBlockPath(blockPath);
        }
    }
}

void CraftMasterBlocks::AddBlockStatesFilesToTemplateList(std::string blockstateFile,std::vector<std::string> &templateList,std::vector<std::string> &multipartList)
{
    std::string filePath = fBlockStatesPath + "/" + blockstateFile;
    FILE* pFile = fopen(filePath.c_str(), "rb");
    if(!pFile)
    {
        filePath = fBuiltinBlockStatesPath + "/" + blockstateFile;
        pFile = fopen(filePath.c_str(), "rb");
    }
    if(!pFile)
        return;
    char buffer[65536];
    rapidjson::FileReadStream is(pFile,buffer,65536);
    rapidjson::Document jsonDocument;
    jsonDocument.ParseStream<0>(is);
    if(jsonDocument.HasParseError())
        return;
    
    if(jsonDocument.HasMember("variants"))
    {
        const rapidjson::Value& variants = jsonDocument["variants"];    // Using a reference for consecutive access is handy and faster.

        for (rapidjson::Value::ConstMemberIterator itr = variants.MemberBegin();
                itr != variants.MemberEnd(); ++itr)
            {
                std::string fileName = blockstateFile.substr(0,blockstateFile.find_last_of("."));
                std::string templateListEntry = fileName + "." + itr->name.GetString();
                templateList.push_back(templateListEntry);
            }
    }
    else if(jsonDocument.HasMember("multipart"))
    {
        //const rapidjson::Value& multiparts = jsonDocument["multipart"];    // Using a reference for consecutive access is handy and faster.
        
        rapidjson::StringBuffer buffer2;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer2);
        jsonDocument.Accept(writer);
        std::string multipartString = std::string(buffer2.GetString()) + "\n";
        
        std::string fileName = blockstateFile.substr(0,blockstateFile.find_last_of("."));
        std::string multipartEntry = "multipart=" + urlEncode(multipartString) + ":" + blockstateFile + ":0";
        multipartList.push_back(multipartEntry);
    }
    
    fclose(pFile);
}


std::string  CraftMasterBlocks::GetVariantKey(const std::string &lookupString)
{

    auto search = fBlockDataMap.find(lookupString);
    if(search != fBlockDataMap.end()) {
        return search->second->key;
    }
    
    return std::string("Unknown Block");
}

std::string  CraftMasterBlocks::GetDataValueTags(const std::string &lookupString)
{

    auto search = fBlockDataMap.find(lookupString);
    if(search != fBlockDataMap.end()) {
        return search->second->blockStateName;
    }
    
    return std::string("Unknown Block");
}


/**************************************************

//Block Data I/O

**************************************************/

bool CraftMasterBlocks::RegisterBlockFromJSON(const rapidjson::Value& blockObj)
{
    if (!blockObj.HasMember("minecraft_id"))
        return false;

    std::string minecraftID = blockObj["minecraft_id"].GetString();

    MCBlock* block = new MCBlock();
    block->SetMinecraftID(minecraftID);
    block->SetBedrockID(minecraftID);

    int alpha = 0;
    if (blockObj.HasMember("alpha"))
        alpha = blockObj["alpha"].GetInt();

    if (blockObj.HasMember("color"))
    {
        MCColor24 outputColor;
        ParseColorString(blockObj["color"].GetString(), outputColor);
        outputColor.alpha = alpha;
        block->SetBlockColor(outputColor);
    }

    if (blockObj.HasMember("name") && blockObj["name"].IsString())
        block->SetBlockName(blockObj["name"].GetString());

    if (blockObj.HasMember("path") && blockObj["path"].IsString())
        block->SetBlockPath(blockObj["path"].GetString());

    if (blockObj.HasMember("template") && blockObj["template"].IsString())
        block->SetBlockTemplate(blockObj["template"].GetString());

    if (blockObj.HasMember("blockstate") && blockObj["blockstate"].IsString())
        block->SetBlockState(blockObj["blockstate"].GetString());

    if (blockObj.HasMember("ground"))
        block->SetBlockIsGround(blockObj["ground"].GetInt() != 0);

    if (blockObj.HasMember("blockindex"))
        block->SetBlockID(atoi(blockObj["blockindex"].GetString()));

    if (blockObj.HasMember("bedrock_id") && blockObj["bedrock_id"].IsString())
        block->SetBedrockID(blockObj["bedrock_id"].GetString());

    if (blockObj.HasMember("bedrock_states") && blockObj["bedrock_states"].IsObject())
    {
        std::map<std::string,std::string> bedrockStates;
        const rapidjson::Value& stateObj = blockObj["bedrock_states"];
        for (rapidjson::Value::ConstMemberIterator it = stateObj.MemberBegin(); it != stateObj.MemberEnd(); ++it)
        {
            if (!it->name.IsString())
                continue;

            if (it->value.IsString())
                bedrockStates[it->name.GetString()] = it->value.GetString();
            else if (it->value.IsBool())
                bedrockStates[it->name.GetString()] = it->value.GetBool() ? "true" : "false";
            else if (it->value.IsInt())
                bedrockStates[it->name.GetString()] = std::to_string(it->value.GetInt());
        }
        block->SetBedrockStateProperties(bedrockStates);
    }

    fBlockMinecraftIDMap[minecraftID] = block;

    std::string shortName = minecraftID;
    size_t colon = shortName.find(':');
    if (colon != std::string::npos)
        shortName = shortName.substr(colon + 1);

    fBlockMap[shortName] = block;

    if (blockObj.HasMember("aliases") && blockObj["aliases"].IsArray())
    {
        const rapidjson::Value& aliases = blockObj["aliases"];
        for (rapidjson::SizeType i = 0; i < aliases.Size(); i++)
        {
            std::string alias = aliases[i].GetString();

            fBlockMinecraftIDMap[alias] = block;

            std::string aliasShort = alias;
            size_t colon2 = aliasShort.find(':');
            if (colon2 != std::string::npos)
                aliasShort = aliasShort.substr(colon2 + 1);

            fBlockMap[aliasShort] = block;
        }
    }

    fBlockList.push_back(block);
    return true;
}

int CraftMasterBlocks::ReadBlocksJSON()
{
    FILE* pFile = fopen(fBlockJSONPath.c_str(), "rb");
    if (!pFile)
        return 1;

    char buffer[65536];
    rapidjson::FileReadStream is(pFile, buffer, sizeof(buffer));
    rapidjson::Document jsonDocument;
    jsonDocument.ParseStream<0>(is);
    fclose(pFile);

    if (!jsonDocument.IsObject() || !jsonDocument.HasMember("blocks") || !jsonDocument["blocks"].IsArray())
        return 1;

#if defined(DEBUG) || defined(_DEBUG)
    const bool baseResourcesHasDuplicateKeys = MCJSONValueHasDuplicateObjectKeys(jsonDocument);
    if (baseResourcesHasDuplicateKeys)
        MCLog(std::string("ReadBlocksJSON: duplicate JSON keys detected in base Resources.json; forcing clean merged export. Path=") + fBlockJSONPath);
#endif

    rapidjson::Document overrideDocument;
    bool hasOverride = false;

    const std::string overridePath = MCJoinPath(MCParentPath(fBlockJSONPath), "ResourcesNew.json");
    if (FileExists(overridePath))
    {
        FILE* overrideFile = fopen(overridePath.c_str(), "rb");
        if (overrideFile)
        {
            char overrideBuffer[65536];
            rapidjson::FileReadStream overrideStream(overrideFile, overrideBuffer, sizeof(overrideBuffer));
            overrideDocument.ParseStream<0>(overrideStream);
            fclose(overrideFile);

            if (overrideDocument.IsObject() &&
                overrideDocument.HasMember("blocks") &&
                overrideDocument["blocks"].IsArray())
            {
                hasOverride = true;
                MCLog(std::string("ReadBlocksJSON: using override file ") + overridePath);
            }
            else
            {
                MCLog(std::string("ReadBlocksJSON: override file invalid, ignoring: ") + overridePath);
            }
        }
    }

    fBlockList.clear();
    fBlockMap.clear();
    fBlockNameMap.clear();
    fBlockMinecraftIDMap.clear();
    fBlockIndexMap.clear();
    fBlockColorMap.clear();
    fBlockFileDataIDMap.clear();

    // ------------------------------------------------------------
    // PASS 1: build live blocks ONLY from base Resources.json
    // This preserves map-render authored truth.
    // ------------------------------------------------------------
    const rapidjson::Value& baseBlocks = jsonDocument["blocks"];
    for (rapidjson::SizeType i = 0; i < baseBlocks.Size(); ++i)
    {
        const rapidjson::Value& blockObject = baseBlocks[i];
        if (!blockObject.IsObject())
            continue;

        if (!blockObject.HasMember("name") ||
            !blockObject.HasMember("color") ||
            !blockObject.HasMember("alpha") ||
            !blockObject.HasMember("ground") ||
            !blockObject.HasMember("path") ||
            !blockObject.HasMember("template") ||
            !blockObject.HasMember("blockstate") ||
            !blockObject.HasMember("minecraft_id") ||
            !blockObject.HasMember("blockindex"))
        {
            continue;
        }

        std::string blockName     = blockObject["name"].GetString();
        std::string colorString   = blockObject["color"].GetString();
        int alpha                 = blockObject["alpha"].GetInt();
        int blockIsGround         = blockObject["ground"].GetInt();
        std::string blockPath     = blockObject["path"].GetString();
        std::string blockTemplate = blockObject["template"].GetString();
        std::string blockState    = blockObject["blockstate"].GetString();
        std::string minecraftID   = blockObject["minecraft_id"].GetString();
        std::string blockIndexStr = blockObject["blockindex"].GetString();

        int blockIndex = atoi(blockIndexStr.c_str());

        MCColor24 blockColor;
        ParseColorString(colorString, blockColor);
        blockColor.alpha = alpha;

        std::map<std::string, std::string> blockStateProperties;

        MCBlock* newBlock = MCBlock::CreateBlock(blockName,
                                                 blockColor,
                                                 blockPath,
                                                 blockIsGround,
                                                 blockTemplate,
                                                 blockState,
                                                 blockStateProperties,
                                                 minecraftID,
                                                 blockIndex);
        if (!newBlock)
            continue;

        // Default Bedrock export fields start from base identity.
        newBlock->SetBedrockID(minecraftID);
        newBlock->SetBedrockStateProperties(std::map<std::string, std::string>());

        if (blockObject.HasMember("bedrock_id") && blockObject["bedrock_id"].IsString())
            newBlock->SetBedrockID(blockObject["bedrock_id"].GetString());

        if (blockObject.HasMember("bedrock_states") && blockObject["bedrock_states"].IsObject())
        {
            std::map<std::string,std::string> bedrockStates;
            const rapidjson::Value& stateObj = blockObject["bedrock_states"];
            for (rapidjson::Value::ConstMemberIterator it = stateObj.MemberBegin(); it != stateObj.MemberEnd(); ++it)
            {
                if (!it->name.IsString())
                    continue;

                if (it->value.IsString())
                    bedrockStates[it->name.GetString()] = it->value.GetString();
                else if (it->value.IsBool())
                    bedrockStates[it->name.GetString()] = it->value.GetBool() ? "true" : "false";
                else if (it->value.IsInt())
                    bedrockStates[it->name.GetString()] = std::to_string(it->value.GetInt());
                else if (it->value.IsUint())
                    bedrockStates[it->name.GetString()] = std::to_string(it->value.GetUint());
            }
            newBlock->SetBedrockStateProperties(bedrockStates);
        }

        if ((int)fBlockList.size() <= blockIndex)
            fBlockList.resize(blockIndex + 1, NULL);

        fBlockList[blockIndex] = newBlock;
        fBlockNameMap[blockName] = newBlock;
        fBlockMinecraftIDMap[minecraftID] = newBlock;
        fBlockIndexMap[blockIndex] = newBlock;

        std::string key = minecraftID + blockState;
        fBlockMap[key] = newBlock;
        fBlockMap[minecraftID] = newBlock;
        fBlockMap[blockName] = newBlock;

        key = blockTemplate + blockState;
        fBlockFileDataIDMap[key] = newBlock;
        fBlockColorMap[colorString] = newBlock;

        if (blockObject.HasMember("aliases") && blockObject["aliases"].IsArray())
        {
            const rapidjson::Value& aliases = blockObject["aliases"];
            for (rapidjson::SizeType a = 0; a < aliases.Size(); ++a)
            {
                if (!aliases[a].IsString())
                    continue;

                std::string alias = aliases[a].GetString();
                RegisterBlockAlias(alias, newBlock);

                if (!blockState.empty())
                    fBlockMap[alias + blockState] = newBlock;
            }
        }
    }

    // ------------------------------------------------------------
    // PASS 2: apply ResourcesNew.json as BEDROCK-ONLY augmentation.
    // DO NOT replace block visuals or map-render data.
    // ------------------------------------------------------------
    if (hasOverride)
    {
        const rapidjson::Value& overrideBlocks = overrideDocument["blocks"];
        for (rapidjson::SizeType i = 0; i < overrideBlocks.Size(); ++i)
        {
            const rapidjson::Value& blockObject = overrideBlocks[i];
            if (!blockObject.IsObject() ||
                !blockObject.HasMember("minecraft_id") ||
                !blockObject["minecraft_id"].IsString())
            {
                continue;
            }

            std::string minecraftID = blockObject["minecraft_id"].GetString();
            MCBlock* block = GetBlockByMinecraftID(minecraftID);
            if (!block)
                continue;

            if (blockObject.HasMember("bedrock_id") && blockObject["bedrock_id"].IsString())
            {
                std::string bedrockID = blockObject["bedrock_id"].GetString();
                block->SetBedrockID(bedrockID);

                if (!bedrockID.empty())
                    RegisterBlockAlias(bedrockID, block);

                std::string bedrockShortName = bedrockID;
                size_t bedrockColon = bedrockShortName.find(':');
                if (bedrockColon != std::string::npos)
                    bedrockShortName = bedrockShortName.substr(bedrockColon + 1);

                if (!bedrockShortName.empty())
                    RegisterBlockAlias(bedrockShortName, block);
            }

            std::map<std::string, std::string> bedrockStates;
            if (blockObject.HasMember("bedrock_states") && blockObject["bedrock_states"].IsObject())
            {
                const rapidjson::Value& bedrockStatesObj = blockObject["bedrock_states"];
                for (rapidjson::Value::ConstMemberIterator it = bedrockStatesObj.MemberBegin();
                     it != bedrockStatesObj.MemberEnd();
                     ++it)
                {
                    std::string stateKey = it->name.GetString();
                    std::string stateValue;

                    if (it->value.IsString())
                        stateValue = it->value.GetString();
                    else if (it->value.IsBool())
                        stateValue = it->value.GetBool() ? "true" : "false";
                    else if (it->value.IsInt())
                        stateValue = std::to_string(it->value.GetInt());
                    else if (it->value.IsUint())
                        stateValue = std::to_string(it->value.GetUint());
                    else if (it->value.IsInt64())
                        stateValue = std::to_string((long long)it->value.GetInt64());
                    else if (it->value.IsUint64())
                        stateValue = std::to_string((unsigned long long)it->value.GetUint64());
                    else
                        continue;

                    bedrockStates[stateKey] = stateValue;
                }
            }
            block->SetBedrockStateProperties(bedrockStates);

            if (blockObject.HasMember("bedrock_aliases") && blockObject["bedrock_aliases"].IsArray())
            {
                const rapidjson::Value& bedrockAliases = blockObject["bedrock_aliases"];
                for (rapidjson::SizeType a = 0; a < bedrockAliases.Size(); ++a)
                {
                    if (!bedrockAliases[a].IsString())
                        continue;

                    RegisterBlockAlias(bedrockAliases[a].GetString(), block);
                }
            }
        }
    }

    fTextureList.clear();
    if (jsonDocument.HasMember("textures") && jsonDocument["textures"].IsArray())
    {
        const rapidjson::Value& textures = jsonDocument["textures"];
        for (rapidjson::SizeType i = 0; i < textures.Size(); i++)
            fTextureList.push_back(textures[i]["name"].GetString());
    }

    fTemplateList.clear();
    if (jsonDocument.HasMember("templates") && jsonDocument["templates"].IsArray())
    {
        const rapidjson::Value& templates = jsonDocument["templates"];
        for (rapidjson::SizeType i = 0; i < templates.Size(); i++)
            fTemplateList.push_back(templates[i]["name"].GetString());
    }

#if defined(DEBUG) || defined(_DEBUG)
    if (hasOverride || baseResourcesHasDuplicateKeys)
        WriteMergedBlocksJSON(jsonDocument, hasOverride ? &overrideDocument : NULL);
#endif

    return 0;
}



int CraftMasterBlocks::WriteBlocksJSON()
{
    
    std::string separator("/");
#if WIN32
    separator = "\\";
#endif
    std::string folderPath = fBlockJSONPath.substr(0,fBlockJSONPath.find_last_of(separator));
    MCCreateDirectory(folderPath);
    FILE *f = fopen(fBlockJSONPath.c_str(),"wb");
    if(!f)
        return 0;
    fprintf(f,"{ \"blocks\": [ \r\n");
    
    for(int i=0;i<(int)fBlockList.size();i++)
    {
        if(i!=0)
            fprintf(f,",\r\n");
            
        fprintf(f,"{\"name\": \"%s\", \"color\": \"#%02x%02x%02x\" , \"alpha\": %d, \"path\": \"%s\", \"ground\": %d, \"template\": \"%s\", \"blockstate\": \"%s\", \"minecraft_id\": \"%s\", \"blockindex\": \"%d\"  \n} ",
            fBlockList[i]->GetBlockName().c_str(),
            fBlockList[i]->GetBlockColor().red,
            fBlockList[i]->GetBlockColor().green,
            fBlockList[i]->GetBlockColor().blue,
            fBlockList[i]->GetBlockColor().alpha,
            fBlockList[i]->GetBlockPath().c_str(),
            fBlockList[i]->GetBlockIsGround(),
            fBlockList[i]->GetBlockTemplate().c_str(),
            fBlockList[i]->GetBlockState().c_str(),
            fBlockList[i]->GetMinecraftID().c_str(),
            i
            );
    }
    fprintf(f,"\r]\r\n");
//    
//    //Write out the textures
//    fprintf(f,", \"textures\": [ \r\n");
//    
//    for(int i=0;i<(int)fTextureList.size();i++)
//    {
//        if(i!=0)
//            fprintf(f,",\r");
//            
//        fprintf(f,"{\"name\": \"%s\" }", fTextureList[i].c_str() );
//    }
//    fprintf(f,"\r]\r\n");
//    
//    //Write out the templates
//    fprintf(f,", \"templates\": [ \r\n");
//    
//    for(int i=0;i<(int)fTemplateList.size();i++)
//    {
//        if(i!=0)
//            fprintf(f,",\r");
//            
//        fprintf(f,"{\"name\": \"%s\" }", fTemplateList[i].c_str() );
//    }
//    fprintf(f,"\r]\r\n");
//    
//    //Write out the multiparts
//    fprintf(f,", \"multiparts\": [ \r\n");
//    
//    for(int i=0;i<(int)fMultipartList.size();i++)
//    {
//        if(i!=0)
//            fprintf(f,",\r");
//            
//        fprintf(f,"{\"name\": \"%s\" }", fMultipartList[i].c_str() );
//    }
//    fprintf(f,"\r]\r\n");
//    
//     //Write out the blockstates
//    fprintf(f,", \"blockstates\": [ \r\n");
//    
//    for(int i=0;i<(int)fBlockStatesList.size();i++)
//    {
//        if(i!=0)
//            fprintf(f,",\r");
//            
//        fprintf(f,"{\"name\": \"%s\" }", fBlockStatesList[i].c_str() );
//    }
//    fprintf(f,"\r]\r\n");
//    
//    fprintf(f,", \"generatethumbs\": %d \r\n", fGenerateBlocks);
    
    
    
    //Wrap it up
    fprintf(f,"}\r\n");
    
    fflush(f);
    fclose(f);
    
    return 1;
}


bool CraftMasterBlocks::ApplyBlockOverridesJSON(const std::string& overrideJSONPath)
{
    if (!FileExists(overrideJSONPath))
        return true;

    FILE* pFile = fopen(overrideJSONPath.c_str(), "rb");
    char buffer[65536];
    if (!pFile)
        return false;

    rapidjson::FileReadStream is(pFile, buffer, 65536);
    rapidjson::Document jsonDocument;
    jsonDocument.ParseStream<0>(is);
    fclose(pFile);

    if (!jsonDocument.IsObject() || !jsonDocument.HasMember("blocks") || !jsonDocument["blocks"].IsArray())
        return false;

    const rapidjson::Value& blocks = jsonDocument["blocks"];
    for (rapidjson::SizeType i = 0; i < blocks.Size(); i++)
    {
        const rapidjson::Value& blockObject = blocks[i];
        if (!blockObject.IsObject())
            continue;

        if (!blockObject.HasMember("minecraft_id") || !blockObject["minecraft_id"].IsString())
            continue;

        std::string minecraftID = blockObject["minecraft_id"].GetString();

        MCBlock* newBlock = NULL;
        if (blockObject.HasMember("name") &&
            blockObject.HasMember("color") &&
            blockObject.HasMember("alpha") &&
            blockObject.HasMember("ground") &&
            blockObject.HasMember("path") &&
            blockObject.HasMember("template") &&
            blockObject.HasMember("blockstate") &&
            blockObject.HasMember("blockindex"))
        {
            MCColor24 blockColor;
            std::string colorString = blockObject["color"].GetString();
            ParseColorString(colorString, blockColor);
            blockColor.alpha = blockObject["alpha"].GetInt();

            std::map<std::string,std::string> blockStateProperties;

            newBlock = MCBlock::CreateBlock(blockObject["name"].GetString(),
                                            blockColor,
                                            blockObject["path"].GetString(),
                                            blockObject["ground"].GetInt(),
                                            blockObject["template"].GetString(),
                                            blockObject["blockstate"].GetString(),
                                            blockStateProperties,
                                            minecraftID,
                                            atoi(blockObject["blockindex"].GetString()));
        }

        if (!newBlock)
            continue;

        if (blockObject.HasMember("bedrock_id") && blockObject["bedrock_id"].IsString())
            newBlock->SetBedrockID(blockObject["bedrock_id"].GetString());

        if (blockObject.HasMember("bedrock_states") && blockObject["bedrock_states"].IsObject())
        {
            std::map<std::string,std::string> bedrockStates;
            const rapidjson::Value& stateObj = blockObject["bedrock_states"];
            for (rapidjson::Value::ConstMemberIterator it = stateObj.MemberBegin(); it != stateObj.MemberEnd(); ++it)
            {
                if (!it->name.IsString())
                    continue;

                if (it->value.IsString())
                    bedrockStates[it->name.GetString()] = it->value.GetString();
                else if (it->value.IsBool())
                    bedrockStates[it->name.GetString()] = it->value.GetBool() ? "true" : "false";
                else if (it->value.IsInt())
                    bedrockStates[it->name.GetString()] = std::to_string(it->value.GetInt());
            }
            newBlock->SetBedrockStateProperties(bedrockStates);
        }

        const int blockIndex = newBlock->GetBlockID();
        const std::string blockName = newBlock->GetBlockName();
        const std::string blockState = newBlock->GetBlockState();

        if ((int)fBlockList.size() <= blockIndex)
            fBlockList.resize(blockIndex + 1, NULL);
        fBlockList[blockIndex] = newBlock;

        fBlockNameMap[blockName] = newBlock;
        fBlockMinecraftIDMap[minecraftID] = newBlock;
        fBlockIndexMap[blockIndex] = newBlock;
        fBlockMap[minecraftID + blockState] = newBlock;
        fBlockMap[minecraftID] = newBlock;
        fBlockMap[blockName] = newBlock;
        fBlockFileDataIDMap[newBlock->GetBlockTemplate() + blockState] = newBlock;

        if (blockObject.HasMember("aliases") && blockObject["aliases"].IsArray())
        {
            const rapidjson::Value& aliases = blockObject["aliases"];
            for (rapidjson::SizeType a = 0; a < aliases.Size(); ++a)
            {
                if (!aliases[a].IsString())
                    continue;
                RegisterBlockAlias(aliases[a].GetString(), newBlock);
                if (!blockState.empty())
                    fBlockMap[std::string(aliases[a].GetString()) + blockState] = newBlock;
            }
        }
    }

    return true;
}
bool CraftMasterBlocks::GetMergedResourcesOutputPath(std::string& outPath)
{
#if !defined(DEBUG) && !defined(_DEBUG)
    outPath.clear();
    return false;
#else
    std::string craftMasterDataPath;
    GetCraftMasterDataPath(craftMasterDataPath);

    std::string mergesRoot = MCJoinPath(craftMasterDataPath, "ResourceMerges");
    MCCreateDirectory(mergesRoot);

    time_t now = time(NULL);
    struct tm timeInfo;
#if WIN32
    localtime_s(&timeInfo, &now);
#else
    localtime_r(&now, &timeInfo);
#endif

    char timestamp[64];
    strftime(timestamp, sizeof(timestamp), "%Y%m%d_%H%M%S", &timeInfo);

    std::string mergeFolder = MCJoinPath(mergesRoot, timestamp);
    MCCreateDirectory(mergeFolder);

    outPath = MCJoinPath(mergeFolder, "Resources.json");
    return true;
#endif
}

// ============================================================================
// CraftMaster Resources merge fix
//
// Paste the helper functions below immediately above CraftMasterBlocks::WriteMergedBlocksJSON,
// then replace the entire WriteMergedBlocksJSON function with the version below.
//
// Goal:
//   - Preserve every base Resources.json row. Do NOT drop duplicate minecraft_id rows,
//     because blockindex is render truth.
//   - Overlay bedrock_id / bedrock_states / bedrock_aliases from ResourcesNew.
//   - Merge export objects instead of replacing them:
//       * Rails/doors keep old base state_rules.
//       * Potted plants keep new export.block_entity.
//       * Slabs keep new double-slab state_rules.
// ============================================================================

static bool CMJSONValueIsNonEmpty(const rapidjson::Value& value)
{
    if (value.IsNull())
        return false;
    if (value.IsObject())
        return value.MemberCount() > 0;
    if (value.IsArray())
        return value.Size() > 0;
    if (value.IsString())
        return value.GetStringLength() > 0;
    return true;
}

static void CMWriteMergedStringArrayUnique(rapidjson::PrettyWriter<rapidjson::FileWriteStream>& writer,
                                           const rapidjson::Value* baseArray,
                                           const rapidjson::Value* overrideArray)
{
    writer.StartArray();

    std::set<std::string> written;

    if (baseArray && baseArray->IsArray())
    {
        for (rapidjson::SizeType i = 0; i < baseArray->Size(); ++i)
        {
            const rapidjson::Value& v = (*baseArray)[i];
            if (!v.IsString())
                continue;

            std::string s = v.GetString();
            if (written.insert(s).second)
                writer.String(s.c_str());
        }
    }

    if (overrideArray && overrideArray->IsArray())
    {
        for (rapidjson::SizeType i = 0; i < overrideArray->Size(); ++i)
        {
            const rapidjson::Value& v = (*overrideArray)[i];
            if (!v.IsString())
                continue;

            std::string s = v.GetString();
            if (written.insert(s).second)
                writer.String(s.c_str());
        }
    }

    writer.EndArray();
}

static void CMWriteMergedJSONObject(rapidjson::PrettyWriter<rapidjson::FileWriteStream>& writer,
                                    const rapidjson::Value* baseObj,
                                    const rapidjson::Value* overrideObj)
{
    writer.StartObject();

    std::set<std::string> written;

    if (baseObj && baseObj->IsObject())
    {
        for (rapidjson::Value::ConstMemberIterator it = baseObj->MemberBegin();
             it != baseObj->MemberEnd();
             ++it)
        {
            if (!it->name.IsString())
                continue;

            const std::string key = it->name.GetString();
            if (written.find(key) != written.end())
                continue;

            writer.Key(key.c_str());

            if (overrideObj && overrideObj->IsObject() && overrideObj->HasMember(key.c_str()))
            {
                const rapidjson::Value& overrideValue = (*overrideObj)[key.c_str()];
                if (CMJSONValueIsNonEmpty(overrideValue))
                    overrideValue.Accept(writer);
                else
                    it->value.Accept(writer);
            }
            else
            {
                it->value.Accept(writer);
            }

            written.insert(key);
        }
    }

    if (overrideObj && overrideObj->IsObject())
    {
        for (rapidjson::Value::ConstMemberIterator it = overrideObj->MemberBegin();
             it != overrideObj->MemberEnd();
             ++it)
        {
            if (!it->name.IsString())
                continue;

            const std::string key = it->name.GetString();
            if (written.find(key) != written.end())
                continue;

            if (!CMJSONValueIsNonEmpty(it->value))
                continue;

            writer.Key(key.c_str());
            it->value.Accept(writer);
            written.insert(key);
        }
    }

    writer.EndObject();
}

static void CMWriteMergedJSONArrayAppend(rapidjson::PrettyWriter<rapidjson::FileWriteStream>& writer,
                                         const rapidjson::Value* baseArray,
                                         const rapidjson::Value* overrideArray)
{
    writer.StartArray();

    if (baseArray && baseArray->IsArray())
    {
        for (rapidjson::SizeType i = 0; i < baseArray->Size(); ++i)
            (*baseArray)[i].Accept(writer);
    }

    if (overrideArray && overrideArray->IsArray())
    {
        for (rapidjson::SizeType i = 0; i < overrideArray->Size(); ++i)
            (*overrideArray)[i].Accept(writer);
    }

    writer.EndArray();
}

static const rapidjson::Value* CMFindObjectMember(const rapidjson::Value* obj, const char* key)
{
    if (!obj || !obj->IsObject())
        return NULL;

    rapidjson::Value::ConstMemberIterator it = obj->FindMember(key);
    if (it == obj->MemberEnd())
        return NULL;

    return &it->value;
}

static void CMWriteMergedExportObject(rapidjson::PrettyWriter<rapidjson::FileWriteStream>& writer,
                                      const rapidjson::Value* baseExport,
                                      const rapidjson::Value* overrideExport)
{
    writer.StartObject();

    std::set<std::string> customKeys;
    customKeys.insert("defaults");
    customKeys.insert("state_rules");
    customKeys.insert("strip_java_states");
    customKeys.insert("aux_state_examples");
    customKeys.insert("allowed_bedrock_states");
    customKeys.insert("block_entity");
    customKeys.insert("analysis");
    customKeys.insert("wiki_source");

    std::set<std::string> written;

    // Copy normal base export keys first. If override has a non-empty value, it wins.
    if (baseExport && baseExport->IsObject())
    {
        for (rapidjson::Value::ConstMemberIterator it = baseExport->MemberBegin();
             it != baseExport->MemberEnd();
             ++it)
        {
            if (!it->name.IsString())
                continue;

            const std::string key = it->name.GetString();
            if (customKeys.find(key) != customKeys.end())
                continue;

            writer.Key(key.c_str());

            const rapidjson::Value* overrideValue = CMFindObjectMember(overrideExport, key.c_str());
            if (overrideValue && CMJSONValueIsNonEmpty(*overrideValue))
                overrideValue->Accept(writer);
            else
                it->value.Accept(writer);

            written.insert(key);
        }
    }

    // Add normal override-only keys.
    if (overrideExport && overrideExport->IsObject())
    {
        for (rapidjson::Value::ConstMemberIterator it = overrideExport->MemberBegin();
             it != overrideExport->MemberEnd();
             ++it)
        {
            if (!it->name.IsString())
                continue;

            const std::string key = it->name.GetString();
            if (customKeys.find(key) != customKeys.end())
                continue;
            if (written.find(key) != written.end())
                continue;
            if (!CMJSONValueIsNonEmpty(it->value))
                continue;

            writer.Key(key.c_str());
            it->value.Accept(writer);
            written.insert(key);
        }
    }

    // defaults: merge base + override; override wins per key.
    writer.Key("defaults");
    CMWriteMergedJSONObject(writer, CMFindObjectMember(baseExport, "defaults"), CMFindObjectMember(overrideExport, "defaults"));

    // allowed_bedrock_states: prefer non-empty override metadata; otherwise preserve base.
    {
        const rapidjson::Value* overrideAllowed = CMFindObjectMember(overrideExport, "allowed_bedrock_states");
        const rapidjson::Value* baseAllowed = CMFindObjectMember(baseExport, "allowed_bedrock_states");

        writer.Key("allowed_bedrock_states");
        if (overrideAllowed && overrideAllowed->IsArray() && overrideAllowed->Size() > 0)
            overrideAllowed->Accept(writer);
        else if (baseAllowed && baseAllowed->IsArray())
            baseAllowed->Accept(writer);
        else
            writer.StartArray(), writer.EndArray();
    }

    // state_rules: append. This is the critical fix:
    //   base rails/doors rules survive
    //   override slab double rules are added
    writer.Key("state_rules");
    CMWriteMergedJSONArrayAppend(writer, CMFindObjectMember(baseExport, "state_rules"), CMFindObjectMember(overrideExport, "state_rules"));

    // strip_java_states: append unique strings.
    writer.Key("strip_java_states");
    CMWriteMergedStringArrayUnique(writer, CMFindObjectMember(baseExport, "strip_java_states"), CMFindObjectMember(overrideExport, "strip_java_states"));

    // aux_state_examples: preserve base and append override if any.
    writer.Key("aux_state_examples");
    CMWriteMergedJSONArrayAppend(writer, CMFindObjectMember(baseExport, "aux_state_examples"), CMFindObjectMember(overrideExport, "aux_state_examples"));

    // block_entity: override is authoritative when present.
    {
        const rapidjson::Value* overrideBE = CMFindObjectMember(overrideExport, "block_entity");
        const rapidjson::Value* baseBE = CMFindObjectMember(baseExport, "block_entity");
        if (overrideBE && overrideBE->IsObject() && overrideBE->MemberCount() > 0)
        {
            writer.Key("block_entity");
            overrideBE->Accept(writer);
        }
        else if (baseBE && baseBE->IsObject() && baseBE->MemberCount() > 0)
        {
            writer.Key("block_entity");
            baseBE->Accept(writer);
        }
    }

    // analysis/wiki_source: override is more current when present.
    {
        const rapidjson::Value* overrideAnalysis = CMFindObjectMember(overrideExport, "analysis");
        const rapidjson::Value* baseAnalysis = CMFindObjectMember(baseExport, "analysis");
        writer.Key("analysis");
        if (overrideAnalysis && overrideAnalysis->IsObject() && overrideAnalysis->MemberCount() > 0)
            overrideAnalysis->Accept(writer);
        else if (baseAnalysis && baseAnalysis->IsObject())
            baseAnalysis->Accept(writer);
        else
            writer.StartObject(), writer.EndObject();

        const rapidjson::Value* overrideWiki = CMFindObjectMember(overrideExport, "wiki_source");
        const rapidjson::Value* baseWiki = CMFindObjectMember(baseExport, "wiki_source");
        writer.Key("wiki_source");
        if (overrideWiki && overrideWiki->IsObject() && overrideWiki->MemberCount() > 0)
            overrideWiki->Accept(writer);
        else if (baseWiki && baseWiki->IsObject())
            baseWiki->Accept(writer);
        else
            writer.StartObject(), writer.EndObject();
    }

    writer.EndObject();
}

bool CraftMasterBlocks::WriteMergedBlocksJSON(const rapidjson::Document& baseDocument,
                                              const rapidjson::Document* overrideDocument)
{
#if !defined(DEBUG) && !defined(_DEBUG)
    (void)baseDocument;
    (void)overrideDocument;
    return true;
#else
    std::string outputPath;
    if (!GetMergedResourcesOutputPath(outputPath))
        return false;

    FILE* f = fopen(outputPath.c_str(), "wb");
    if (!f)
        return false;

    char writeBuffer[65536];
    rapidjson::FileWriteStream os(f, writeBuffer, sizeof(writeBuffer));
    rapidjson::PrettyWriter<rapidjson::FileWriteStream> writer(os);

    std::map<std::string, const rapidjson::Value*> overrideByID;

    if (overrideDocument &&
        overrideDocument->IsObject() &&
        overrideDocument->HasMember("blocks") &&
        (*overrideDocument)["blocks"].IsArray())
    {
        const rapidjson::Value& overrideBlocks = (*overrideDocument)["blocks"];
        for (rapidjson::SizeType i = 0; i < overrideBlocks.Size(); ++i)
        {
            const rapidjson::Value& obj = overrideBlocks[i];
            if (!obj.IsObject() ||
                !obj.HasMember("minecraft_id") ||
                !obj["minecraft_id"].IsString())
            {
                continue;
            }

            // Last override wins. ResourcesNew should already be deduped.
            overrideByID[obj["minecraft_id"].GetString()] = &obj;
        }
    }

    writer.StartObject();

    writer.Key("blocks");
    writer.StartArray();

    std::set<std::string> baseIDsSeen;

    // PASS 1: write EVERY base block row.
    // Do not skip duplicate minecraft_id rows here: blockindex is render truth.
    if (baseDocument.HasMember("blocks") && baseDocument["blocks"].IsArray())
    {
        const rapidjson::Value& baseBlocks = baseDocument["blocks"];

        for (rapidjson::SizeType i = 0; i < baseBlocks.Size(); ++i)
        {
            const rapidjson::Value& baseObj = baseBlocks[i];
            if (!baseObj.IsObject())
                continue;

            std::string minecraftID;
            if (baseObj.HasMember("minecraft_id") && baseObj["minecraft_id"].IsString())
                minecraftID = baseObj["minecraft_id"].GetString();

            const rapidjson::Value* overrideObj = NULL;
            if (!minecraftID.empty())
            {
                std::map<std::string, const rapidjson::Value*>::const_iterator oit = overrideByID.find(minecraftID);
                if (oit != overrideByID.end())
                    overrideObj = oit->second;
            }

            writer.StartObject();

            // Copy every base field once, except fields rebuilt below.
            std::set<std::string> emittedBaseKeys;
            for (rapidjson::Value::ConstMemberIterator it = baseObj.MemberBegin();
                 it != baseObj.MemberEnd();
                 ++it)
            {
                if (!it->name.IsString())
                    continue;

                const std::string key = it->name.GetString();

                if (key == "bedrock_id" ||
                    key == "bedrock_states" ||
                    key == "bedrock_aliases" ||
                    key == "export")
                {
                    continue;
                }

                if (emittedBaseKeys.find(key) != emittedBaseKeys.end())
                    continue;

                emittedBaseKeys.insert(key);
                writer.Key(key.c_str());
                it->value.Accept(writer);
            }

            // bedrock_id: override wins when present.
            if (overrideObj &&
                overrideObj->HasMember("bedrock_id") &&
                (*overrideObj)["bedrock_id"].IsString())
            {
                writer.Key("bedrock_id");
                (*overrideObj)["bedrock_id"].Accept(writer);
            }
            else if (baseObj.HasMember("bedrock_id"))
            {
                writer.Key("bedrock_id");
                baseObj["bedrock_id"].Accept(writer);
            }

            // bedrock_states: override wins when present.
            if (overrideObj &&
                overrideObj->HasMember("bedrock_states") &&
                (*overrideObj)["bedrock_states"].IsObject())
            {
                writer.Key("bedrock_states");
                (*overrideObj)["bedrock_states"].Accept(writer);
            }
            else if (baseObj.HasMember("bedrock_states") && baseObj["bedrock_states"].IsObject())
            {
                writer.Key("bedrock_states");
                baseObj["bedrock_states"].Accept(writer);
            }

            // bedrock_aliases: override wins when present.
            if (overrideObj &&
                overrideObj->HasMember("bedrock_aliases") &&
                (*overrideObj)["bedrock_aliases"].IsArray())
            {
                writer.Key("bedrock_aliases");
                (*overrideObj)["bedrock_aliases"].Accept(writer);
            }
            else if (baseObj.HasMember("bedrock_aliases") && baseObj["bedrock_aliases"].IsArray())
            {
                writer.Key("bedrock_aliases");
                baseObj["bedrock_aliases"].Accept(writer);
            }

            // export: field-aware merge.
            {
                const rapidjson::Value* baseExport = NULL;
                const rapidjson::Value* overrideExport = NULL;

                if (baseObj.HasMember("export") && baseObj["export"].IsObject())
                    baseExport = &baseObj["export"];

                if (overrideObj &&
                    overrideObj->HasMember("export") &&
                    (*overrideObj)["export"].IsObject())
                {
                    overrideExport = &(*overrideObj)["export"];
                }

                if (baseExport || overrideExport)
                {
                    writer.Key("export");
                    CMWriteMergedExportObject(writer, baseExport, overrideExport);
                }
            }

            writer.EndObject();

            if (!minecraftID.empty())
                baseIDsSeen.insert(minecraftID);
        }
    }

    // PASS 2: append override-only blocks, but do not append an ID already present in base.
    if (overrideDocument &&
        overrideDocument->IsObject() &&
        overrideDocument->HasMember("blocks") &&
        (*overrideDocument)["blocks"].IsArray())
    {
        const rapidjson::Value& overrideBlocks = (*overrideDocument)["blocks"];
        std::set<std::string> appendedOverrideIDs;

        for (rapidjson::SizeType i = 0; i < overrideBlocks.Size(); ++i)
        {
            const rapidjson::Value& obj = overrideBlocks[i];
            if (!obj.IsObject() ||
                !obj.HasMember("minecraft_id") ||
                !obj["minecraft_id"].IsString())
            {
                continue;
            }

            const std::string minecraftID = obj["minecraft_id"].GetString();

            if (baseIDsSeen.find(minecraftID) != baseIDsSeen.end())
                continue;

            if (appendedOverrideIDs.find(minecraftID) != appendedOverrideIDs.end())
                continue;

            writer.StartObject();

            std::set<std::string> emittedOverrideKeys;
            for (rapidjson::Value::ConstMemberIterator it = obj.MemberBegin();
                 it != obj.MemberEnd();
                 ++it)
            {
                if (!it->name.IsString())
                    continue;

                const std::string key = it->name.GetString();
                if (emittedOverrideKeys.find(key) != emittedOverrideKeys.end())
                    continue;

                emittedOverrideKeys.insert(key);
                writer.Key(key.c_str());
                it->value.Accept(writer);
            }

            writer.EndObject();
            appendedOverrideIDs.insert(minecraftID);
        }
    }

    writer.EndArray();

    // Copy non-block top-level data from base.
    std::set<std::string> emittedTopKeys;
    emittedTopKeys.insert("blocks");

    for (rapidjson::Value::ConstMemberIterator it = baseDocument.MemberBegin();
         it != baseDocument.MemberEnd();
         ++it)
    {
        if (!it->name.IsString())
            continue;

        const std::string key = it->name.GetString();
        if (emittedTopKeys.find(key) != emittedTopKeys.end())
            continue;

        emittedTopKeys.insert(key);
        writer.Key(key.c_str());
        it->value.Accept(writer);
    }

    writer.EndObject();

    fclose(f);

    MCLog(std::string("WriteMergedBlocksJSON: wrote merged Resources.json with merged export metadata to ") + outputPath);
    return true;
#endif
}


bool CraftMasterBlocks::ReadEntireTextFile(const std::string& path, std::string& outText) const
{
    outText.clear();

    FILE* f = fopen(path.c_str(), "rb");
    if (!f)
        return false;

    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (len < 0)
    {
        fclose(f);
        return false;
    }

    outText.resize((size_t)len);
    if (len > 0)
        fread(&outText[0], 1, (size_t)len, f);

    fclose(f);
    return true;
}

std::string CraftMasterBlocks::TrimStringCopy(std::string s) const
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
        s.erase(s.begin());

    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
        s.pop_back();

    return s;
}

std::vector<std::string> CraftMasterBlocks::SplitStringSimple(const std::string& s, char delim) const
{
    std::vector<std::string> out;
    std::string cur;

    for (size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] == delim)
        {
            out.push_back(cur);
            cur.clear();
        }
        else
        {
            cur.push_back(s[i]);
        }
    }

    out.push_back(cur);
    return out;
}

std::vector<std::string> CraftMasterBlocks::SplitAndTrimList(const std::string& s, char delim) const
{
    std::vector<std::string> raw = SplitStringSimple(s, delim);
    std::vector<std::string> out;
    for (size_t i = 0; i < raw.size(); ++i)
    {
        std::string v = TrimStringCopy(raw[i]);
        if (!v.empty())
            out.push_back(v);
    }
    return out;
}

bool CraftMasterBlocks::ParseMarkdownTableRow(const std::string& line, std::vector<std::string>& outColumns) const
{
    outColumns.clear();

    if (line.empty() || line[0] != '|')
        return false;

    std::vector<std::string> split = SplitStringSimple(line, '|');
    if (split.size() < 3)
        return false;

    for (size_t i = 1; i + 1 < split.size(); ++i)
        outColumns.push_back(TrimStringCopy(split[i]));

    bool separatorRow = true;
    for (size_t i = 0; i < outColumns.size(); ++i)
    {
        for (size_t j = 0; j < outColumns[i].size(); ++j)
        {
            char c = outColumns[i][j];
            if (c != ':' && c != '-' && c != ' ')
            {
                separatorRow = false;
                break;
            }
        }
        if (!separatorRow)
            break;
    }

    return !separatorRow;
}

void CraftMasterBlocks::ParseBracketedStates(const std::string& fullStateText,
                                             std::map<std::string, std::string>& outStates) const
{
    outStates.clear();

    size_t lb = fullStateText.find('[');
    size_t rb = fullStateText.rfind(']');
    if (lb == std::string::npos || rb == std::string::npos || rb <= lb)
        return;

    std::string stateBody = fullStateText.substr(lb + 1, rb - lb - 1);
    std::vector<std::string> pairs = SplitStringSimple(stateBody, ',');

    for (size_t i = 0; i < pairs.size(); ++i)
    {
        std::string p = TrimStringCopy(pairs[i]);
        size_t eq = p.find('=');
        if (eq == std::string::npos)
            continue;

        std::string key = TrimStringCopy(p.substr(0, eq));
        std::string value = TrimStringCopy(p.substr(eq + 1));

        if (!key.empty() && key.front() == '"') key.erase(key.begin());
        if (!key.empty() && key.back() == '"') key.pop_back();

        if (!value.empty() && value.front() == '"') value.erase(value.begin());
        if (!value.empty() && value.back() == '"') value.pop_back();

        outStates[key] = value;
    }
}

std::string CraftMasterBlocks::NormalizeMinecraftID(std::string id) const
{
    id = TrimStringCopy(id);
    if (id.empty())
        return id;

    if (id.find(':') == std::string::npos)
        id = "minecraft:" + id;

    return id;
}

std::string CraftMasterBlocks::NormalizeBedrockBlockAssociationName(std::string name) const
{
    name = TrimStringCopy(name);
    if (name.empty())
        return name;

    if (name.find(':') != std::string::npos)
        name = name.substr(name.find(':') + 1);

    for (size_t i = 0; i < name.size(); ++i)
    {
        char& c = name[i];
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        else if (c == ' ' || c == '-')
            c = '_';
    }

    return name;
}

bool CraftMasterBlocks::LoadBedrockReferenceFiles()
{
    fBedrockIntrinsicStateInfo.clear();
    fBedrockAuxStateVariants.clear();
    fBedrockTraitStateNames.clear();

    bool ok = true;

    const std::string auxPath = MCGetCraftMasterAuxValueToBlockStateMapPath(fVersionString);
    const std::string intrinsicPath = MCGetCraftMasterIntrinsicBlockStatesListPath(fVersionString);
    const std::string traitsPath = MCGetCraftMasterBlockStateAndTraitListingsPath(fVersionString);
    const std::string wikiHtmlPath =
        MCJoinPath(MCGetCraftMasterAssetVersionRoot(fVersionString), "Block states – Minecraft Wiki.html");

    if (FileExists(auxPath))
    {
        if (!LoadBedrockAuxValueToBlockStateMap(auxPath))
        {
            MCLog(std::string("LoadBedrockReferenceFiles: failed parsing ") + auxPath);
            ok = false;
        }
    }

    if (FileExists(intrinsicPath))
    {
        if (!LoadBedrockIntrinsicBlockStates(intrinsicPath))
        {
            MCLog(std::string("LoadBedrockReferenceFiles: failed parsing ") + intrinsicPath);
            ok = false;
        }
    }

    if (FileExists(traitsPath))
    {
        if (!LoadBedrockBlockStateAndTraitListings(traitsPath))
        {
            MCLog(std::string("LoadBedrockReferenceFiles: failed parsing ") + traitsPath);
            ok = false;
        }
    }

    if (fBedrockIntrinsicStateInfo.empty() && FileExists(wikiHtmlPath))
    {
        std::string html;
        if (ReadEntireTextFile(wikiHtmlPath, html))
        {
            auto replaceAll = [](std::string& text, const std::string& from, const std::string& to)
            {
                if (from.empty())
                    return;

                size_t pos = 0;
                while ((pos = text.find(from, pos)) != std::string::npos)
                {
                    text.replace(pos, from.size(), to);
                    pos += to.size();
                }
            };

            auto stripTags = [&replaceAll](std::string text) -> std::string
            {
                replaceAll(text, "<br />", ",");
                replaceAll(text, "<br/>", ",");
                replaceAll(text, "<br>", ",");
                replaceAll(text, "</li><li>", ",");
                replaceAll(text, "<li>", "");
                replaceAll(text, "</li>", "");
                replaceAll(text, "&nbsp;", " ");
                replaceAll(text, "&#32;", " ");
                replaceAll(text, "&amp;", "&");
                replaceAll(text, "&quot;", "\"");
                replaceAll(text, "&#39;", "'");

                std::string out;
                out.reserve(text.size());
                bool inTag = false;
                for (size_t i = 0; i < text.size(); ++i)
                {
                    const char c = text[i];
                    if (c == '<')
                    {
                        inTag = true;
                        continue;
                    }

                    if (c == '>')
                    {
                        inTag = false;
                        continue;
                    }

                    if (!inTag)
                        out.push_back(c);
                }

                return out;
            };

            auto inferType = [](const std::vector<std::string>& values) -> std::string
            {
                if (values.empty())
                    return std::string();

                bool allBool = true;
                bool allInt = true;
                for (size_t i = 0; i < values.size(); ++i)
                {
                    const std::string& value = values[i];
                    if (!(value == "true" || value == "false"))
                        allBool = false;

                    size_t start = 0;
                    if (!value.empty() && value[0] == '-')
                        start = 1;

                    if (start >= value.size())
                    {
                        allInt = false;
                        continue;
                    }

                    for (size_t j = start; j < value.size(); ++j)
                    {
                        if (value[j] < '0' || value[j] > '9')
                        {
                            allInt = false;
                            break;
                        }
                    }
                }

                if (allBool)
                    return "bool";
                if (allInt)
                    return "int";
                return "string";
            };

            size_t rowPos = 0;
            while ((rowPos = html.find("<tr", rowPos)) != std::string::npos)
            {
                const size_t rowStart = html.find('>', rowPos);
                const size_t rowEnd = html.find("</tr>", rowStart == std::string::npos ? rowPos : rowStart);
                if (rowStart == std::string::npos || rowEnd == std::string::npos)
                    break;

                const std::string row = html.substr(rowStart + 1, rowEnd - rowStart - 1);
                const size_t boldStart = row.find("<b>");
                const size_t boldEnd = (boldStart == std::string::npos) ? std::string::npos : row.find("</b>", boldStart);
                if (boldStart == std::string::npos || boldEnd == std::string::npos)
                {
                    rowPos = rowEnd + 5;
                    continue;
                }

                const std::string stateName = TrimStringCopy(stripTags(row.substr(boldStart + 3, boldEnd - boldStart - 3)));
                if (stateName.empty() || stateName == "Name" || stateName == "Metadata Bits" || stateName == "Default value")
                {
                    rowPos = rowEnd + 5;
                    continue;
                }

                std::vector<std::string> cells;
                size_t cellPos = 0;
                while ((cellPos = row.find("<td", cellPos)) != std::string::npos)
                {
                    const size_t cellStart = row.find('>', cellPos);
                    const size_t cellEnd = row.find("</td>", cellStart == std::string::npos ? cellPos : cellStart);
                    if (cellStart == std::string::npos || cellEnd == std::string::npos)
                        break;

                    cells.push_back(TrimStringCopy(stripTags(row.substr(cellStart + 1, cellEnd - cellStart - 1))));
                    cellPos = cellEnd + 5;
                }

                if (cells.size() < 3)
                {
                    rowPos = rowEnd + 5;
                    continue;
                }

                size_t allowedIndex = 1;
                if (cells.size() >= 4)
                    allowedIndex = 2;

                std::vector<std::string> validValues = SplitAndTrimList(cells[allowedIndex], ',');
                std::vector<std::string> cleanedValues;
                for (size_t i = 0; i < validValues.size(); ++i)
                {
                    const std::string value = TrimStringCopy(validValues[i]);
                    if (value.empty() || value == "Unsupported" || value == "Not Supported" || value == "—")
                        continue;
                    cleanedValues.push_back(value);
                }

                if (cleanedValues.empty())
                {
                    rowPos = rowEnd + 5;
                    continue;
                }

                MCBedrockStateInfo& info = fBedrockIntrinsicStateInfo[stateName];
                info.name = stateName;
                if (info.type.empty())
                    info.type = inferType(cleanedValues);

                std::set<std::string> existing(info.validValues.begin(), info.validValues.end());
                for (size_t i = 0; i < cleanedValues.size(); ++i)
                {
                    if (existing.insert(cleanedValues[i]).second)
                        info.validValues.push_back(cleanedValues[i]);
                }

                rowPos = rowEnd + 5;
            }

            MCLog(std::string("LoadBedrockReferenceFiles: parsed wiki html fallback ") + wikiHtmlPath +
                  " states=" + std::to_string(fBedrockIntrinsicStateInfo.size()));
        }
        else
        {
            MCLog(std::string("LoadBedrockReferenceFiles: failed reading wiki html fallback ") + wikiHtmlPath);
            ok = false;
        }
    }

    std::stringstream ss;
    ss << "LoadBedrockReferenceFiles: aux blocks=" << fBedrockAuxStateVariants.size()
       << " intrinsic states=" << fBedrockIntrinsicStateInfo.size()
       << " trait states=" << fBedrockTraitStateNames.size();
    MCLog(ss.str());
    MCLog(std::string("LoadBedrockReferenceFiles: loaded ") + auxPath);
    MCLog(std::string("LoadBedrockReferenceFiles: loaded ") + intrinsicPath);
    MCLog(std::string("LoadBedrockReferenceFiles: loaded ") + traitsPath);
    return ok;
}

bool CraftMasterBlocks::LoadBedrockAuxValueToBlockStateMap(const std::string& markdownPath)
{
    std::string text;
    if (!ReadEntireTextFile(markdownPath, text))
        return false;

    std::stringstream stream(text);
    std::string line;
    bool sawHeader = false;

    while (std::getline(stream, line))
    {
        std::vector<std::string> cols;
        if (!ParseMarkdownTableRow(line, cols))
            continue;

        if (cols.size() < 4)
            continue;

        if (cols[0] == "Block Name + Aux-Value")
        {
            sawHeader = true;
            continue;
        }

        if (!sawHeader)
            continue;

        std::string blockName = NormalizeMinecraftID(cols[1]);
        int auxValue = atoi(cols[2].c_str());

        MCBedrockAuxStateVariant variant;
        variant.blockName = blockName;
        variant.auxValue = auxValue;
        ParseBracketedStates(cols[3], variant.states);

        fBedrockAuxStateVariants[blockName][auxValue] = variant;
    }

    return true;
}

bool CraftMasterBlocks::LoadBedrockIntrinsicBlockStates(const std::string& markdownPath)
{
    std::string text;
    if (!ReadEntireTextFile(markdownPath, text))
        return false;

    std::stringstream stream(text);
    std::string line;
    bool sawHeader = false;

    while (std::getline(stream, line))
    {
        std::vector<std::string> cols;
        if (!ParseMarkdownTableRow(line, cols))
            continue;

        if (cols.size() < 4)
            continue;

        if (cols[0] == "State")
        {
            sawHeader = true;
            continue;
        }

        if (!sawHeader)
            continue;

        MCBedrockStateInfo info;
        info.name = TrimStringCopy(cols[0]);
        info.type = TrimStringCopy(cols[1]);
        info.validValues = SplitAndTrimList(cols[2], ',');
        info.associatedBlocks = SplitAndTrimList(cols[3], ',');

        if (!info.name.empty())
        {
            MCBedrockStateInfo& existing = fBedrockIntrinsicStateInfo[info.name];
            existing.name = info.name;

            if (!info.type.empty())
                existing.type = info.type;

            if (!info.validValues.empty())
                existing.validValues = info.validValues;
        }
    }

    return true;
}

bool CraftMasterBlocks::LoadBedrockBlockStateAndTraitListings(const std::string& markdownPath)
{
    std::string text;
    if (!ReadEntireTextFile(markdownPath, text))
        return false;

    std::stringstream stream(text);
    std::string line;

    enum ParseMode
    {
        kParseNone,
        kParseBlockStates,
        kParseTraitStates
    };

    ParseMode mode = kParseNone;

    while (std::getline(stream, line))
    {
        if (line.find("## Block states") != std::string::npos)
        {
            mode = kParseBlockStates;
            continue;
        }

        if (line.find("#### Placement direction block states") != std::string::npos ||
            line.find("#### Placement position states") != std::string::npos ||
            line.find("#### Connection block states") != std::string::npos)
        {
            mode = kParseTraitStates;
            continue;
        }

        std::vector<std::string> cols;
        if (!ParseMarkdownTableRow(line, cols))
            continue;

        if (mode == kParseBlockStates)
        {
            if (cols.size() < 4)
                continue;
            if (cols[0] == "Block State Name")
                continue;

            MCBedrockStateInfo info;
            info.name = TrimStringCopy(cols[0]);
            info.type = TrimStringCopy(cols[1]);
            info.validValues = SplitAndTrimList(cols[2], ',');
            if (!info.name.empty())
                fBedrockIntrinsicStateInfo[info.name] = info;
        }
        else if (mode == kParseTraitStates)
        {
            if (cols.size() < 4)
                continue;
            if (cols[0] == "Block State Name")
                continue;

            std::string stateName = TrimStringCopy(cols[0]);
            if (!stateName.empty())
                fBedrockTraitStateNames.insert(stateName);
        }
    }

    return true;
}

bool CraftMasterBlocks::GetBedrockIntrinsicStateInfo(const std::string& stateName,
                                                     MCBedrockStateInfo& outInfo) const
{
    std::map<std::string, MCBedrockStateInfo>::const_iterator it = fBedrockIntrinsicStateInfo.find(stateName);
    if (it == fBedrockIntrinsicStateInfo.end())
        return false;

    outInfo = it->second;
    return true;
}

bool CraftMasterBlocks::IsBedrockTraitStateName(const std::string& stateName) const
{
    return fBedrockTraitStateNames.find(stateName) != fBedrockTraitStateNames.end();
}

bool CraftMasterBlocks::IsBedrockStateAllowedForBlock(const std::string& blockName,
                                                      const std::string& stateName) const
{
    if (stateName.empty())
        return false;

    if (IsBedrockTraitStateName(stateName))
        return true;

    std::map<std::string, MCBedrockStateInfo>::const_iterator it = fBedrockIntrinsicStateInfo.find(stateName);
    if (it == fBedrockIntrinsicStateInfo.end())
        return false;

    const MCBedrockStateInfo& info = it->second;
    if (info.associatedBlocks.empty())
        return true;

    const std::string normalizedBlock = NormalizeBedrockBlockAssociationName(blockName);
    if (normalizedBlock.empty())
        return true;

    for (size_t i = 0; i < info.associatedBlocks.size(); ++i)
    {
        const std::string normalizedAssoc =
            NormalizeBedrockBlockAssociationName(info.associatedBlocks[i]);
        if (normalizedAssoc == normalizedBlock)
            return true;
    }

    return false;
}

bool CraftMasterBlocks::GetBedrockAuxStateVariant(const std::string& blockName,
                                                  int auxValue,
                                                  MCBedrockAuxStateVariant& outVariant) const
{
    std::string normalized = NormalizeMinecraftID(blockName);

    std::map<std::string, std::map<int, MCBedrockAuxStateVariant> >::const_iterator blockIt =
        fBedrockAuxStateVariants.find(normalized);
    if (blockIt == fBedrockAuxStateVariants.end())
        return false;

    std::map<int, MCBedrockAuxStateVariant>::const_iterator auxIt = blockIt->second.find(auxValue);
    if (auxIt == blockIt->second.end())
        return false;

    outVariant = auxIt->second;
    return true;
}
