#ifndef __MCSchematicWriter__
#define __MCSchematicWriter__

#include "CraftMaster/Core/CraftMasterTypes.h"
#include "CraftMaster/Assets/CraftMasterAsset.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBT.h"
#include "CraftMaster/FormatSupport/minecraft/MCSchematic.h"
#include "CraftMaster/FormatSupport/minecraft/MCBlock.h"
//#include "CraftMaster/FormatSupport/cmproxy/proxycommand.h"
#include <string>
#include <memory>


class MCCommandQueueEntry {
public:
    MCCommandQueueEntry(std::string command, std::string response, MC3DIntPoint &location) { fCommandBlockType = "SEQUENCE"; fCommand = command; fResponse=response; fLocation=location; }
    ~MCCommandQueueEntry() {}

    std::string fCommand;
    std::string fResponse;
    MC3DIntPoint fLocation;
    std::string fCommandBlockType;
};

class CraftMasterPaletteEntry {
public:
	CraftMasterPaletteEntry() {}
	~CraftMasterPaletteEntry() {}
	
	std::string					fBlockName;
	MCColor24					fBlockColor;
	MCColor24					fModelColor;
	
};

typedef std::vector<CraftMasterPaletteEntry> CraftMasterPaletteList;
typedef std::map<std::string,CraftMasterPaletteEntry> CraftMasterPaletteMap;

class MCSchematic : public MCAsset {
public:
        MCSchematic();
        MCSchematic(int sx,int sy,int sz,std::string blockName);
        ~MCSchematic();

    int             Load(std::string path);
    int             LoadStructure(std::string path);
	void			Scale(MC3DIntPoint &schematicSize);
    int             Collapse();
    int             SaveSchematic(std::string path);
    int             SaveCOB(std::string path);
    int             SaveOBJ(std::string path);
    int             SaveStructure(std::string path, std::string &commandString, int rotation);
    int             SaveCommands(std::string cmdPath);
    int             RotateCommands(std::string path, std::string &commandString, int schematicRotation);
    void            AllocateSchematic(int x,int y,int z);
    std::string     GetDimensionsString();
    void            SetBlockAndDataValue(int blockIndex,std::string blockID,unsigned char dataValue);
    void            GetBlockAndDataValue(int blockIndex,std::string &blockID,unsigned char &dataValue);
    void            GetDimensions(int &X,int &Y,int &Z);
    void            InitializeSecondPoint();
    
    void            CreateFromCPC(std::string cpcPath);

    void            AddTileEntity(MCCompoundNode *tileEntityNode);
    void            AddEntity(MCCompoundNode *entityNode);
    
    std::string     GetTagString(int x, int y, int z,std::string &variantKey);
    MCBlock         *GetJSONAndVariant(int x,int y,int z,int blockIndex,std::string blockID,int dataValue, std::string &JSONFile, std::string &variantKey, std::string &minecraftID);
    
    void			GenerateFillCommands(MC3DIntPoint &location,std::string &cmcPath, int rotation, std::vector<MCCommandQueueEntry> &commands);
    void            GetCommandBlockFloorBounds(MC3DIntPoint &start, MC3DIntPoint &end);
	void			GetBlockList(CraftMasterPaletteList		&schematicBlockList);
	void			MapBlocks(CraftMasterPaletteList		&schematicBlockList);
	
    void            FreeSchematicMemory();
	
	short			sceneX;
    short			sceneY;
    short			sceneZ;
	
	//JSON properties
	std::string						fModelName;
	std::string						fDescription;
	std::string						fTags;
	int								fPrivate;
	std::string						fPassowrd;
	int								fBlockSize;
	int								fWallThickness;
	
	int								fIncludeTorches;
	int								fWidth;
	int								fLength;
	int								fHeight;
	
private:
	
	int								SaveStructureChunk(std::string path, MC3DIntPoint offset,MC3DIntPoint size,std::shared_ptr<MCStructure> ***structureGrid,std::string command="");

	void							GetVairantPairsFromMultipart(std::string multipartString, MCKeyValuePair & variantPairs);
    
    void							AdjustVariantsForStairNeighbors(std::string JSONFile,
                                                                    std::string blockID,
                                                                    int ,//dataValue,
                                                                    std::vector<std::string> blockArrayi,
                                                                    unsigned char *dataArrayi,
                                                                    int outerIndexToCheck,
                                                                    int innerIndexToCheck,
                                                                    std::string directionCheckRight,
                                                                    std::string directionCheckLeft,
                                                                    MCKeyValuePair &variantPairs);
	
    std::string						ConstructVariantKey(MCKeyValuePair &variantPairs);
    std::string						GetVariantPairs(std::string blockID, int dataValue, MCKeyValuePair & variantPairs);

    std::string						StartMultiCommandBlock(MC3DIntPoint floorStartLocation);
    std::string						StartCommandColumn(MC3DIntPoint &location);
    std::string						AddCommandToColumn(std::string &command);
    std::string						EndCommandColumn(int commandsAdded);
    std::string						EndMultiCommandBlock(int commandsAdded);
	
    int								numBlocks;
    long							numData;
    long							numEntities;
    long							numTileEntities;
    char							*biomes;
    unsigned char					*dataArray;
    std::vector<std::string>        blockArray;
//DEPRECATED
//    unsigned char					*blockArray;
    
    std::vector<MCImageBuffer>		slices;
    MCImageBuffer					textureBuffer;
    MC3DIntPoint					*secondPoint;
    MC3DIntPoint					*firstPoint;
    
    MCListNode						*entities;
    MCListNode						*tileEntities;
    
    MCNodeMap						entityMap;
    MCNodeMap						tileEntityMap;
    
    
    MC3DIntPoint					floorStartLocation;
    MC3DIntPoint					floorEndLocation;
	
    MCNodeMap						fStructureNodeMap;
    MCNodeList						fStructureNodeList;
	
	MC3DIntPoint					fLastOffset;
};

class MCFillCommand {
public:
	MCFillCommand() {}
	MCFillCommand(MC3DIntPoint p1, MC3DIntPoint p2, std::string &block, int data, std::string &entityData);

    MCFillCommand(std::vector<std::string> &paramList);
    ~MCFillCommand() {}
    
    void			GetCommandStrings(std::vector<std::string> &commands, bool fillCommand);
    void            Rotate(int rotation, MCSchematic &scematic);
	int				Volume();
	
    int				x,y,z,x2,y2,z2;
    float			fx,fy,fz,fx2,fy2,fz2;
    std::string     blockName;
    int             dataValue;
    std::string     tagString;

};
void ReplaceStringInPlace(std::string& subject, const std::string& search,
                          const std::string& replace);
void                        GetVariantValues(std::string variantKey, MCKeyValuePair &variantPairs);
//void    ExportSlice(char* path, int layerId, MCImageBuffer* sliceBuffer, int numSlices);
//int     DoSchematicTest(char **pngPath, int numSlices, char *clutPath, char *paletteToUse, char *datPath, bool dumpToConsole);
//void    ConvertSchematic(std::string regionPath, std::string jsonPath,  MCSchematic &schematic);
//void    WriteSchematic(std::string schematicPath, MCSchematic &schematic);

#endif
