//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//

#ifndef __MCBlock__
#define __MCBlock__

#include "CraftMaster/Core/CraftMasterTypes.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBT.h"
#include <string>
/*
Blocks contain things like colors,
*/



typedef  std::map<std::string, std::string> MCKeyValuePair;


class MCBlockDataMapEntry {
public:
    MCBlockDataMapEntry() {}
    ~MCBlockDataMapEntry() {}
    
    std::string					        key;
    std::string					        JSONFile;
    std::string                         blockName;
    std::string                         blockStateName;
    std::map<std::string,std::string>   blockStateProps;
	
};



class MCBlock{
public:
	MCBlock(const MCBlock &other);
	MCBlock();
	~MCBlock();
    void SetBlockProperties(std::string brickName, MCColor24 blockColor, std::string blockPath, int isGround, std::string blockTemplate,std::string blockState,std::map<std::string,std::string> blockStateProperties, std::string minecraftID, int BlockIndex);

    static MCBlock *CreateBlock(std::string brickName, MCColor24 blockColor, std::string blockPath, int isGround, std::string blockTemplate,std::string blockState,std::map<std::string,std::string> blockStateProperties, std::string minecraftID, int BlockIndex);
//	int GetBlockID() { return fBlockID; }
//	int GetBlockData() { return fBlockData; }
	MCColor24 GetBlockColor() const { return fBlockColor; }
    void SetBlockColor(MCColor24 color) { fBlockColor = color; }
    void SetAlpha(int value) { fBlockColor.alpha = value; }
    
    std::string GetBlockName() { return fBlockName; }
    void SetBlockName(std::string name) { fBlockName = name; }
    
    std::string GetBlockPath() { return fBlockPath; }
    void SetBlockPath(std::string name) { fBlockPath = name; }
    
    std::string GetBlockTemplate() { return fBlockTemplate; }
    void SetBlockTemplate(std::string name) { fBlockTemplate = name; }
    
    std::string GetBlockState() { return fBlockState; }
    void SetBlockState(std::string name) { fBlockState = name; }
    
    std::map<std::string,std::string> GetBlockStateProperties() { return fBlockStateProperties; }
    void SetBlockStateProperties(std::map<std::string,std::string> props) { fBlockStateProperties = props; }
    
    bool GetBlockIsGround() { return fBlockIsGround; }
    void SetBlockIsGround(bool isGround) { fBlockIsGround = isGround; }
    
    
    std::string GetMinecraftID() { return fMinecraftID; }
    void SetMinecraftID(std::string name) { fMinecraftID = name; }
    
	
    virtual int    Rotate(int rotation, int dataValue);
    virtual int    RotateBlock90Y(int dataValue) { return dataValue; }
 	
	//Temporary storage during schematic obj writing
	MC3DIntPoint				blockLocation;
    
    int GetBlockID() { return fBlockID;}
    void SetBlockID(int newID) { fBlockID = newID;}
    
    std::string GetBedrockID() const { return fBedrockID; }
    void SetBedrockID(const std::string& name) { fBedrockID = name; }

    std::map<std::string,std::string> GetBedrockStateProperties() const { return fBedrockStateProperties; }
    void SetBedrockStateProperties(const std::map<std::string,std::string>& props) { fBedrockStateProperties = props; }

protected:
	int							Rotate90YEWSN(int blockData_i);
	int							Rotate90YNSWE(int blockData_i);
	int							Rotate90YSWNE(int blockData_i);
	int							Rotate90YWNES(int blockData_i);
	int							Rotate90YESWN(int blockData_i);
    
    void						InitializeBlockTexture(MCImageBuffer &blockTexture);
//	int							        fBlockID;
//    int							        fBlockData;
    MCColor24					        fBlockColor;
    bool						        fBlockIsGround;
    std::string					        fBlockName;
    std::string					        fBlockPath;
    std::string					        fBlockTemplate;
    std::string					        fBlockState;
    std::map<std::string,std::string>   fBlockStateProperties;
    std::string					        fMinecraftID;
    int                                 fBlockID;
    
	int							        fRotationBase;
    
    std::string                         fBedrockID;
    std::map<std::string,std::string>   fBedrockStateProperties;
	
};

//All the blocks
class NSWE25 : public MCBlock { public: int    RotateBlock90Y(int dataValue);};
class NSWEMOD4 : public MCBlock { public:  int    RotateBlock90Y(int dataValue);};
class EWSN471215 : public MCBlock { public:  int    RotateBlock90Y(int dataValue);};
class EWSN251013 : public MCBlock { public:  int    RotateBlock90Y(int dataValue);};
class EWSN14 : public MCBlock { public:  int    RotateBlock90Y(int dataValue);};
class EWSNMOD4 : public MCBlock { public:  int    RotateBlock90Y(int dataValue);};
class SWNEMOD4 : public MCBlock { public:  int    RotateBlock90Y(int dataValue);};
class ESWNMOD4 : public MCBlock { public:  int    RotateBlock90Y(int dataValue);};
class FACING225 : public MCBlock { public: int    RotateBlock90Y(int dataValue);};
class WNESMOD4 : public MCBlock { public:  int    RotateBlock90Y(int dataValue);};

class furnace : public NSWE25 { };
class lit_furnace : public NSWE25 { };
class dispenser : public NSWE25 { };
class ladder : public NSWE25 { };
class chest : public NSWE25 { };
class ender_chest : public NSWE25 { };
class wall_sign : public NSWE25 { };
class wall_banner : public NSWE25 { };
class hopper : public NSWE25 { };
class dropper : public NSWE25 { };
class piston : public NSWE25 { };
class trapdoor : public NSWE25 { };

class iron_trapdoor : public NSWEMOD4 { };
class tripwire_hook : public NSWEMOD4 { };

class lever : public EWSN471215 { };

class stone_button : public EWSN251013 { };
class wooden_button : public EWSN251013 { };

class torch : public EWSN14 { };
class unlit_redstone_torch : public EWSN14 { };
class redstone_torch : public EWSN14 { };

class stone_stairs : public EWSNMOD4 { };
class quartz_stairs : public EWSNMOD4 { };
class oak_stairs : public EWSNMOD4 { };
class brick_stairs : public EWSNMOD4 { };
class nether_brick_stairs : public EWSNMOD4 { };
class sandstone_stairs : public EWSNMOD4 { };
class spruce_stairs : public EWSNMOD4 { };
class birch_stairs : public EWSNMOD4 { };
class jungle_stairs : public EWSNMOD4 { };
class acacia_stairs : public EWSNMOD4 { };
class dark_oak_stairs : public EWSNMOD4 { };
class red_sandstone_stairs : public EWSNMOD4 { };

class bed : public SWNEMOD4 { };
class pumpkin : public SWNEMOD4 { };
class lit_pumpkin : public SWNEMOD4 { };
class unpowered_repeater : public SWNEMOD4 { };
class fence_gate : public SWNEMOD4 { };
class end_portal_frame : public SWNEMOD4 { };
class cocoa : public SWNEMOD4 { };
class anvil : public SWNEMOD4 { };
class pumpkin_stem : public SWNEMOD4 { };
class melon_stem : public SWNEMOD4 { };

class iron_door : public WNESMOD4 { };
class wooden_door : public WNESMOD4 { };
class spruce_door : public WNESMOD4 { };
class birch_door : public WNESMOD4 { };
class jungle_door : public WNESMOD4 { };
class acacia_door : public WNESMOD4 { };
class dark_oak_door : public WNESMOD4 { };

class standing_banner : public FACING225 { };
class standing_sign : public FACING225 { };
class skull : public FACING225 { };


void RegisterBlocks();



#ifdef __cplusplus
extern "C" {
#endif

void GetVariantValues(std::string variantKey, MCKeyValuePair &variantPairs);

#ifdef __cplusplus
}
#endif

#endif
