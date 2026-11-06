//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//

#include "MCBlock.h"



template <class T> MCBlock * BlockConstructor() { return (MCBlock *)new T(); }

struct BlockFactory
{
   typedef MCBlock *(*constructor_t)();
   typedef std::map<std::string, constructor_t> map_type;
   map_type m_classes;

   template <class T>
   void RegisterBlockWithFactory(std::string n)
   { m_classes.insert(std::make_pair(n, &BlockConstructor<T>)); }

   MCBlock * ConstructBlock(std::string & n)
   {
        map_type::iterator i = m_classes.find(n);
        if (i == m_classes.end())
            return new MCBlock(); // or throw or whatever you want
        return i->second();
   }
};


#define RegisterBlock(n) gBlockFactory.RegisterBlockWithFactory<n>(#n)

BlockFactory gBlockFactory;

void RegisterBlocks()
{
    RegisterBlock(furnace);
    RegisterBlock(lit_furnace);
    RegisterBlock(dispenser);
    RegisterBlock(ladder);
    RegisterBlock(chest);
    RegisterBlock(ender_chest);
    RegisterBlock(wall_sign);
    RegisterBlock(wall_banner);
    RegisterBlock(hopper);
    RegisterBlock(dropper);
    RegisterBlock(piston);
    RegisterBlock(trapdoor);
    RegisterBlock(iron_trapdoor);
    RegisterBlock(tripwire_hook);
    
    RegisterBlock(lever);

    RegisterBlock(stone_button);
    RegisterBlock(wooden_button);

    RegisterBlock(torch);
    RegisterBlock(unlit_redstone_torch);
    RegisterBlock(redstone_torch);

    RegisterBlock(stone_stairs);
    RegisterBlock(quartz_stairs);
    RegisterBlock(oak_stairs);
    RegisterBlock(brick_stairs);
    RegisterBlock(nether_brick_stairs);
    RegisterBlock(sandstone_stairs);
    RegisterBlock(spruce_stairs);
    RegisterBlock(birch_stairs);
    RegisterBlock(jungle_stairs);
    RegisterBlock(acacia_stairs);
    RegisterBlock(dark_oak_stairs);
    RegisterBlock(red_sandstone_stairs);

    RegisterBlock(bed);
    RegisterBlock(pumpkin);
    RegisterBlock(lit_pumpkin);
    RegisterBlock(unpowered_repeater);
    RegisterBlock(fence_gate);
    RegisterBlock(end_portal_frame);
    RegisterBlock(cocoa);
    RegisterBlock(anvil);

    RegisterBlock(pumpkin_stem);
    RegisterBlock(melon_stem);

    RegisterBlock(iron_door);
    RegisterBlock(wooden_door);
    RegisterBlock(spruce_door);
    RegisterBlock(birch_door);
    RegisterBlock(jungle_door);
    RegisterBlock(acacia_door);
    RegisterBlock(dark_oak_door);

    RegisterBlock(standing_banner);
    RegisterBlock(standing_sign);
    RegisterBlock(skull);
	
}

MCBlock *MCBlock::CreateBlock(std::string brickName, MCColor24 blockColor, std::string blockPath, int isGround, std::string blockTemplate,std::string blockState,std::map<std::string,std::string> blockStateProperties, std::string minecraftID, int blockIndex)
{
    std::string block_name = minecraftID.substr(minecraftID.find_last_of(":")+1);

    MCBlock *newBlock = gBlockFactory.ConstructBlock(block_name);
    newBlock->SetBlockProperties(brickName, blockColor, blockPath,isGround,blockTemplate,blockState,blockStateProperties, minecraftID, blockIndex);
    return newBlock;
}


MCBlock::MCBlock(const MCBlock &other)
{
    fBlockColor = other.fBlockColor;
    fBlockIsGround = other.fBlockIsGround;
    fBlockName = other.fBlockName;
    fBlockPath = other.fBlockPath;
    fBlockTemplate = other.fBlockTemplate;
    fBlockState = other.fBlockState;
    fBlockStateProperties = other.fBlockStateProperties;
    fMinecraftID = other.fMinecraftID;
	fRotationBase = other.fRotationBase;
    fBlockID = other.fBlockID;
}

MCBlock::MCBlock()
{
    
}

MCBlock::~MCBlock()
{
}

void MCBlock::SetBlockProperties(std::string brickName, MCColor24 blockColor, std::string blockPath, int isGround, std::string blockTemplate,std::string blockState,std::map<std::string,std::string> blockStateProperties, std::string minecraftID, int blockIndex)
{
    fBlockColor = blockColor;
    fBlockIsGround = (isGround==1);
    fBlockName = brickName;
    fBlockPath = blockPath;
    fBlockTemplate = blockTemplate;
    fBlockState = blockState;
    fBlockStateProperties = blockStateProperties;
    fMinecraftID = minecraftID;
    fBedrockID = minecraftID;
    fBedrockStateProperties.clear();
    fRotationBase = 0;
    fBlockID = blockIndex;
}

int    MCBlock::Rotate(int rotation,int blockData_i)
{
    int blockData = blockData_i;
    for(int i = 90; i <= rotation;i+=90)
        blockData = RotateBlock90Y(blockData);
    return blockData;
    
}

//Base rotations
int    MCBlock::Rotate90YEWSN(int blockData_i)
{
    int rotationValues[4] = {2,3,1,0};
    return rotationValues[blockData_i - fRotationBase] + fRotationBase;
}

int    MCBlock::Rotate90YNSWE(int blockData_i)
{
    int rotationValues[4] = {3,2,0,1};
    return rotationValues[blockData_i - fRotationBase] + fRotationBase;
}
int    MCBlock::Rotate90YSWNE(int blockData_i)
{
    int rotationValues[4] = {1,2,3,0};
    return rotationValues[blockData_i - fRotationBase] + fRotationBase;
}
int    MCBlock::Rotate90YWNES(int blockData_i)
{
    int rotationValues[4] = {1,2,3,0};
    return rotationValues[blockData_i - fRotationBase] + fRotationBase;
}
int    MCBlock::Rotate90YESWN(int blockData_i)
{
    int rotationValues[4] = {1,2,3,0};
    return rotationValues[blockData_i - fRotationBase] + fRotationBase;
}

//Rotation Types

int    NSWE25::RotateBlock90Y(int blockData)
{
/*
    furnace (2-5:NSWE)
    lit_furnace (2-5:NSWE)
    dispenser (2-5:NSWE)
    ladder (2-5:NSWE)
    chest (2-5:NSWE)
    ender_chest (2-5:NSWE)
    sign_wall (2-5:NSWE)
    banner_wall (2-5:NSWE)
    hopper (2-5:NSWE)
    dropper (2-5:NSWE)
    piston (2-5,10-13:NSWE)
*/
    
    if(blockData < 2 || blockData > 13)
        return blockData;
    if(blockData < 10 && blockData > 5)
        return blockData;
    
    if(blockData < 6)
        fRotationBase = 2;
    else
        fRotationBase = 10;
    
    return Rotate90YNSWE(blockData);
}

int    NSWEMOD4::RotateBlock90Y(int blockData)
{
/*
    trapdoor (value % 4:NSWE)
    iron_trapdoor (value % 4:NSWE)
    tripwire_hook (value % 4:NSWE)
*/
    fRotationBase = blockData - blockData % 4;
    
    return Rotate90YNSWE(blockData);
}

int    EWSN471215::RotateBlock90Y(int blockData)
{
/*
    lever (4-7,12-15:EWSN)
*/
    if(blockData < 4 || blockData > 15)
        return blockData;
    if(blockData < 12 && blockData > 7)
        return blockData;
    
    if(blockData < 8)
        fRotationBase = 4;
    else
        fRotationBase = 12;
    
    return Rotate90YEWSN(blockData);
}

int    EWSN251013::RotateBlock90Y(int blockData)
{
/*
    stone_button (2-5,10-13:EWSN)
    wooden_button (2-5,10-13:EWSN)
*/
    
    if(blockData < 2 || blockData > 13)
        return blockData;
    if(blockData < 10 && blockData > 5)
        return blockData;
    
    if(blockData < 6)
        fRotationBase = 2;
    else
        fRotationBase = 10;
    
    return Rotate90YEWSN(blockData);
    
}

int    EWSNMOD4::RotateBlock90Y(int blockData)
{
/*
    all_stairs (value % 4: EWSN)
*/
    fRotationBase = blockData - blockData % 4;
    
    return Rotate90YEWSN(blockData);
}

int    EWSN14::RotateBlock90Y(int blockData)
{
/*
    torch (1-4:EWSN)
    unlit_redstone_torch (1-4:EWSN)
    redstone_torch (1-4:EWSN)
*/
    if(blockData < 1 || blockData > 4)
        return blockData;
    
    fRotationBase = 1;
    return Rotate90YEWSN(blockData);
}

int    SWNEMOD4::RotateBlock90Y(int blockData)
{
 /*
    bed (value % 4:SWNE)
    pumpkin (value % 4:SWNE)
    lit_pumpkin (value % 4:SWNE)
    unpowered_repeater (value % 4:SWNE)
    fence_gate (value % 4:SWNE)
    end_portal_frame (value % 4:SWNE)
    cocoa (value % 4:SWNE)
    anvil (value % 4:SWNE)
    pumpkin_stem (value % 4:SWNE)
    melon_stem (value % 4:SWNE)
 */
    fRotationBase = blockData - blockData % 4;
    
    return Rotate90YSWNE(blockData);
}



int    WNESMOD4::RotateBlock90Y(int blockData)
{
/*
    all_door (value % 4:ESWN)
*/
    //Top halfs don't have rotation in them
    if(blockData & 0x08)
        return blockData;
    
    fRotationBase = blockData - blockData % 4;
    return Rotate90YWNES(blockData);
}

int    FACING225::RotateBlock90Y(int blockData)
{
/*
    banner_standing
    sign_standing
    skull
*/
    return (blockData + 4)%16;
}


/*  
    Not sure if I need these
 
    "east=false,north=false,south=false,up=false,west=false"
    glass_pane
    all_glass_pane
    fence
    all_fence
    iron_bars
    all_wall
    vine
    
    redstone_wire
    tripwire
    rail
*/


