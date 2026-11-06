/*

This class manages the block, item and entity data
 - Extract blocks and textures from Minecraft
 - Detemrine if Mincraft is installed
 - Methods for looking up blocks in various ways
 
 */



#ifndef __CraftMasterBlocks__
#define __CraftMasterBlocks__

//#include "CraftMasterApp.h"
#include "CraftMaster/Assets/CraftMasterPalettes.h"

#include <string>
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/FormatSupport/minecraft/MCWorld.h"
//#include "cmproxy.h"

#include <sys/stat.h>
#include <vector>
#include <unordered_map>
#include <map>
#include <set>
#include <string>

struct MCBedrockStateInfo
{
    std::string name;
    std::string type;
    std::vector<std::string> validValues;
    std::vector<std::string> associatedBlocks;
};

struct MCBedrockAuxStateVariant
{
    std::string blockName;
    int auxValue = -1;
    std::map<std::string, std::string> states;
};

class CraftMasterBlocks {
public:
    CraftMasterBlocks();
    ~CraftMasterBlocks();
    std::string													Initialize();
	bool													Initialized() { return fCraftMasterBlocksInitialized; }
    void													Terminate();

	//Block Information Retrieval
	MCBlock													*GetBlock(std::string &blockID, int blockData);
    MCBlock                                                 *GetBlockByIndex(int index);
    MCBlock													*FindBlock(CraftMasterPaletteList	&palette,MCColor24 &colorToFind);
    MCBlock													*FindBlockWithKey(std::string key);
	MCBlock													*FindBlockByName(std::string blockName);
	MCBlock													*FindBlockByColor(std::string color);
	MCBlock													*FindBlockByFileAndDataID(std::string fileName,int dataID);
	MCBlock													*FindBlockWithProperties(MCNodeMap &keyValuePairs, std::string minecraftID,int &dataValue);
    
    MCBlock*                                                GetBlockByPackedIndex(int packedIndex);
    bool                                                    ResolvePackedIndexFromMinecraftID(const std::string& minecraftID, int& packedIndex);
    
	std::string												GetDataValueTags(const std::string &lookupString);
	std::string												GetVariantKey(const std::string &lookupString);
	std::unordered_map<std::string, MCBlock*>							&GetBlockMap() {return fBlockMap; }
	
	//Block Data I/O
    void													ScanForBlockModels();
    int														ReadBlocksJSON();
    int														WriteBlocksJSON();
    
	//Minecraft
	bool													IsMinecraftInstalled() { return fIsMinecraftInstalled; }
    bool                                                    HasBlockList() {return fBlockList.size() > 0;}
    
    bool                                                    ApplyBlockOverridesJSON(const std::string& overrideJSONPath);
    bool GetMergedResourcesOutputPath(std::string& outPath);
    bool WriteMergedBlocksJSON(const rapidjson::Document& baseDocument,
                               const rapidjson::Document* overrideDocument);
    
    virtual MCBlock* GetBlockByMinecraftID(const std::string& minecraftID);

    bool WriteGeneratedResourcesNewJSON();
    bool GetGeneratedResourcesNewOutputPath(std::string& outPath);
    
    bool LoadBedrockReferenceFiles();
    bool LoadBedrockAuxValueToBlockStateMap(const std::string& markdownPath);
    bool LoadBedrockIntrinsicBlockStates(const std::string& markdownPath);
    bool LoadBedrockBlockStateAndTraitListings(const std::string& markdownPath);
    bool GetBedrockIntrinsicStateInfo(const std::string& stateName, MCBedrockStateInfo& outInfo) const;
    bool GetBedrockAuxStateVariant(const std::string& blockName, int auxValue, MCBedrockAuxStateVariant& outVariant) const;
    bool IsBedrockTraitStateName(const std::string& stateName) const;
    bool IsBedrockStateAllowedForBlock(const std::string& blockName, const std::string& stateName) const;
    
protected:
    void BuildMinecraftLookupCandidates(const std::string& minecraftID,
                                        std::vector<std::string>& outCandidates);
    void BuildAutoBedrockExportData(MCBlock* block,
                                    std::string& outBedrockID,
                                    std::map<std::string,std::string>& outBedrockStates,
                                    std::vector<std::string>& outBedrockAliases);
private:
    std::map<std::string, MCBedrockStateInfo>                       fBedrockIntrinsicStateInfo;
    std::map<std::string, std::map<int, MCBedrockAuxStateVariant> > fBedrockAuxStateVariants;
    std::set<std::string>                                           fBedrockTraitStateNames;
    
    bool                                                    RegisterBlockFromJSON(const rapidjson::Value& blockObj);
    void                                                    CreateTempDirectories();
	void													CopyServerAndEula();
    bool                                                    LoadBlockColors();
    bool                                                    GetMinecraftBlockColor(
                                                                const std::string& minecraftRoot,
                                                                const std::string& blockName,
                                                                MCColor24& outColor);
    bool                                                    LoadPNGAndAverageFirst16x16(const std::string& textureName, MCColor24& outColor);
    bool                                                    BlockIsGround(std::string blockName);
	//Blocks
	void													AddBlockStatesFilesToTemplateList(std::string blockstateFile,std::vector<std::string> &templateList,std::vector<std::string> &multipartList);
    int														ReadBlockDataMap();
    
    void RegisterBlockAlias(const std::string& alias, MCBlock* block);
    
    
    std::string												fBlockJSONPath;
	std::vector<MCBlock*>									fBlockList;
//	std::map<int, MCBlock*>									fBlockMapIndex;
    
    std::map<std::string, MCBlock*> fBlockMinecraftIDMap;
    std::map<int, MCBlock*>         fBlockIndexMap;
    
	std::unordered_map<std::string, MCBlock*>							fBlockMap;
	std::unordered_map<std::string, MCBlock*>							fBlockNameMap;
	std::unordered_map<std::string, MCBlock*>							fBlockColorMap;
	std::unordered_map<std::string, MCBlock*>							fBlockFileDataIDMap;
    std::string												fBlockDataMapPath;
    std::unordered_map<std::string,MCBlockDataMapEntry*>	fBlockDataMap;

    std::unordered_map<std::string, MCColor24>                        fBlockColors;
	//Minecraft
    void													GenerteMasterTextures();
	void													CopyMinecraftData();
	bool													fIsMinecraftInstalled;
	std::string												fMinecraftPath;
    std::string												fVersionString;
    std::string												fTexturesPath;
    std::string												fItemModelsPath;
    std::string												fItemTexturesPath;
    std::string												fBlockModelsPath;
    std::string												fBlockStatesPath;
    std::string												fBuiltinBlockStatesPath;
    std::vector<std::string>								fTextureList;
    std::map<std::string,MCColor24>                         fTextureColorMap;
    std::vector<std::string>								fTemplateList;
    std::vector<std::string>								fBlockStatesList;
    std::vector<std::string>								fMultipartList;
    std::vector<std::string>                                fBlockModelsList;
    
	int														fGenerateBlocks;
	
    
    bool ReadEntireTextFile(const std::string& path, std::string& outText) const;
    std::string TrimStringCopy(std::string s) const;
    std::vector<std::string> SplitStringSimple(const std::string& s, char delim) const;
    std::vector<std::string> SplitAndTrimList(const std::string& s, char delim) const;

    bool ParseMarkdownTableRow(const std::string& line, std::vector<std::string>& outColumns) const;

    void ParseBracketedStates(const std::string& fullStateText,
                                                 std::map<std::string, std::string>& outStates) const;

    std::string NormalizeMinecraftID(std::string id) const;
    std::string NormalizeBedrockBlockAssociationName(std::string name) const;
	bool													fCraftMasterBlocksInitialized;
};

#  ifdef __cplusplus
extern "C" {
#  endif /* __cplusplus */

bool NodesMatchVariants(MCNodeMap &nodes,MCKeyValuePair pairs);

#  ifdef __cplusplus
}
#  endif /* __cplusplus */

#endif
