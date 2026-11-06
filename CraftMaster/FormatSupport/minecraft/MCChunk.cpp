//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//

#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/FormatSupport/minecraft/MCChunk.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBT.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBTWriter.h"



#include <stdio.h>
#include <stdlib.h>


MCChunk::MCChunk() 
{
}

MCChunk::~MCChunk() 
{
    delete ((MCCompoundNode*)chunkNodeList[0]);
}
    
MCChunk *MCChunk::Make(int chunkX,int chunkZ)
{
    MCChunk *tempChunk=new MCChunk;
    tempChunk->InitializeChunk(chunkX,chunkZ);
    return tempChunk;
}

void MCChunk::ReadJavaPaletteStates(MCCompoundNode* palEntryNode,
                                  std::map<std::string, std::string>& outStates)
{
    outStates.clear();
    if (!palEntryNode)
        return;

    MCNodeMap& palMap = palEntryNode->GetNodeMap();
    MCCompoundNode* propsNode = (MCCompoundNode*)FindNodeAny(palMap, "Properties", "properties");
    if (!propsNode)
        return;

    MCNodeMap& propsMap = propsNode->GetNodeMap();
    for (MCNodeMap::iterator it = propsMap.begin(); it != propsMap.end(); ++it)
    {
        const std::string key = it->first;
        MCNode* node = it->second;
        if (!node)
            continue;

        switch (node->GetType())
        {
            case TAG_STRING:
                outStates[key] = ((MCStringNode*)node)->GetValue();
                break;

            case TAG_BYTE:
                outStates[key] = (((MCByteNode*)node)->GetValue() != 0) ? "true" : "false";
                break;

            case TAG_SHORT:
                outStates[key] = std::to_string((int)((MCShortNode*)node)->GetValue());
                break;

            case TAG_INT:
                outStates[key] = std::to_string(((MCIntNode*)node)->GetValue());
                break;

            case TAG_LONG:
                outStates[key] = std::to_string((long long)((MCLongNode*)node)->GetValue());
                break;

            default:
                break;
        }
    }
}


void MCChunk::SetNodes(MCNodeMap &nodeMap, MCNodeList &nodeListi)
{
    chunkNodeMap = nodeMap;
    chunkNodeList = nodeListi;

    MCListNode *tileList = nullptr;

    auto it = chunkNodeMap.find("TileEntities");
    if (it != chunkNodeMap.end())
        tileList = (MCListNode*)it->second;

    if (!tileList)
    {
        auto it2 = chunkNodeMap.find("block_entities");
        if (it2 != chunkNodeMap.end())
            tileList = (MCListNode*)it2->second;
    }

    if (!tileList)
        return;

    std::vector<MCNode*> &nodeList2 = tileList->GetValue();
    if (nodeList2.empty())
        return;

    for (size_t i = 0; i < nodeList2.size(); i++)
    {
        MCCompoundNode *entityNodes = (MCCompoundNode*)nodeList2[i];
        if (!entityNodes)
            continue;

        MCNodeMap &entityNodeMap = entityNodes->GetNodeMap();
        MCStringNode *idNode = (MCStringNode*)entityNodeMap["id"];
        if (!idNode)
            continue;

        const std::string id = idNode->GetValue();
        MCTileEntity *entityNode = nullptr;

        // Signs
        if (id == "Sign" ||
            id == "minecraft:sign" ||
            id == "minecraft:sign_standing" ||
            id == "minecraft:sign_wall" ||
            id == "minecraft:hanging_sign" ||
            id == "minecraft:wall_hanging_sign")
        {
            entityNode = new MCSign(entityNodeMap);
        }
        // Structure blocks
        else if (id == "Structure" ||
                 id == "minecraft:structure_block")
        {
            entityNode = new MCStructure(entityNodeMap);
        }
        // Storage we want counted like chests
        else if (id == "Chest" ||
                 id == "minecraft:chest" ||
                 id == "minecraft:trapped_chest" ||
                 id == "minecraft:barrel")
        {
            entityNode = new MCChest(entityNodeMap);
        }
        // Village bells
        else if (id == "minecraft:bell" || id == "Bell")
        {
            entityNode = new MCVillageInfo(entityNodeMap);
        }
        else
        {
            entityNode = new MCTileEntity(entityNodeMap);
        }

        tileEntityList.push_back(entityNode);
    }
}
void MCChunk::GetSignsList(std::vector<MCSign *> &signs)
{
    for (size_t i = 0; i < tileEntityList.size(); i++)
    {
        if (!tileEntityList[i])
            continue;

        const std::string &id = tileEntityList[i]->entityID;

        if (id == "Sign" ||
            id == "minecraft:sign" ||
            id == "minecraft:sign_standing" ||
            id == "minecraft:sign_wall" ||
            id == "minecraft:hanging_sign" ||
            id == "minecraft:wall_hanging_sign")
        {
            MCSign *newSign = new MCSign(*(MCSign*)tileEntityList[i]);
            signs.push_back(newSign);
        }
    }
}
void MCChunk::GetChestList(std::vector<MCChest *> &chests)
{
    for (size_t i = 0; i < tileEntityList.size(); i++)
    {
        if (!tileEntityList[i])
            continue;

        const std::string &id = tileEntityList[i]->entityID;

        if (id == "Chest" ||
            id == "minecraft:chest" ||
            id == "minecraft:trapped_chest" ||
            id == "minecraft:barrel")
        {
            MCChest *newChest = new MCChest(*(MCChest*)tileEntityList[i]);
            chests.push_back(newChest);
        }
    }
}

void MCChunk::GetStructureList(std::vector<MCStructure *> &structures)
{
    for(size_t i=0;i<tileEntityList.size();i++)
    {
        if(tileEntityList[i]->entityID == "Structure" || tileEntityList[i]->entityID == "minecraft:structure_block")
        {
            MCStructure *newStructure = new MCStructure(*(MCStructure*)tileEntityList[i]);
            structures.push_back(newStructure);
        }
    }
}

void MCChunk:: GetVillageList(std::vector<MCVillageInfo *> &villages)
{
    for (size_t i = 0; i < tileEntityList.size(); i++)
    {
        MCTileEntity *entity = tileEntityList[i];
        if (!entity)
            continue;

        if (entity->entityID == "minecraft:bell" || entity->entityID == "Bell")
        {
            MCVillageInfo *village = new MCVillageInfo();
            village->bellX = entity->x;
            village->bellY = entity->y;
            village->bellZ = entity->z;

            // Seed bounds from the bell. Region/world passes refine these.
            village->minX = entity->x - 32;
            village->maxX = entity->x + 32;
            village->minZ = entity->z - 32;
            village->maxZ = entity->z + 32;

            village->bellCount = 1;

            // IMPORTANT: world-level POI assignment depends on this.
            village->nameForSorting =
                "Village_" + std::to_string(village->bellX) + "_" + std::to_string(village->bellZ);

            MCLog("Village emitted bell=(" +
                  std::to_string(village->bellX) + "," +
                  std::to_string(village->bellY) + "," +
                  std::to_string(village->bellZ) + ")" +
                  " bounds=(" +
                  std::to_string(village->minX) + "," +
                  std::to_string(village->minZ) + ")-(" +
                  std::to_string(village->maxX) + "," +
                  std::to_string(village->maxZ) + ")" +
                  " villagers=" + std::to_string(village->villagerCount) +
                  " golems=" + std::to_string(village->ironGolemCount));

            villages.push_back(village);
        }
    }
}
void MCChunk::MergeEntityDataFrom(MCChunk *entityChunk)
{
    if (!entityChunk)
        return;

    MCNodeMap &entityMap = entityChunk->chunkNodeMap;

    auto it2 = entityMap.find("entities");
    if (it2 != entityMap.end())
        chunkNodeMap["entities"] = it2->second;
    
    auto it = entityMap.find("Entities");
    if (it != entityMap.end())
        chunkNodeMap["Entities"] = it->second;

}

void MCChunk::GetVillageEntityPoints(std::vector<MCVillageEntityPoint> &villagers,
                                     std::vector<MCVillageEntityPoint> &ironGolems)
{
    MCListNode *entityList = NULL;

    auto it = chunkNodeMap.find("Entities");
    if (it != chunkNodeMap.end())
        entityList = (MCListNode*)it->second;

    if (!entityList)
    {
        auto it2 = chunkNodeMap.find("entities");
        if (it2 != chunkNodeMap.end())
            entityList = (MCListNode*)it2->second;
    }

    if (!entityList)
        return;

    std::vector<MCNode*> &nodeList = entityList->GetValue();
    for (size_t i = 0; i < nodeList.size(); i++)
    {
        MCCompoundNode *entityNodes = (MCCompoundNode*)nodeList[i];
        if (!entityNodes)
            continue;

        MCNodeMap &entityNodeMap = entityNodes->GetNodeMap();

        MCStringNode *idNode = (MCStringNode*)entityNodeMap["id"];
        if (!idNode)
            continue;

        std::string id = idNode->GetValue();
        bool isVillager = (id == "Villager" || id == "minecraft:villager");
        bool isIronGolem = (id == "VillagerGolem" || id == "minecraft:iron_golem");

        if (!isVillager && !isIronGolem)
            continue;

        MCListNode *posNode = (MCListNode*)entityNodeMap["Pos"];
        if (!posNode)
            continue;

        MCNodeList &posList = posNode->GetValue();
        if (posList.size() < 3)
            continue;

        auto ReadCoord = [](MCNode *node) -> double
        {
            if (!node)
                return 0.0;

            switch (node->GetType())
            {
                case TAG_DOUBLE: return ((MCDoubleNode*)node)->GetValue();
                case TAG_FLOAT:  return ((MCFloatNode*)node)->GetValue();
                case TAG_INT:    return ((MCIntNode*)node)->GetValue();
                case TAG_LONG:   return (double)((MCLongNode*)node)->GetValue();
                case TAG_SHORT:  return ((MCShortNode*)node)->GetValue();
                case TAG_BYTE:   return ((MCByteNode*)node)->GetValue();
                default:         return 0.0;
            }
        };

        MCVillageEntityPoint point;
        point.x = (int)ReadCoord(posList[0]);
        point.z = (int)ReadCoord(posList[2]);
        point.extra = "";

        if (isVillager)
        {
            MCCompoundNode *villagerDataNode = NULL;

            auto vdIt = entityNodeMap.find("VillagerData");
            if (vdIt != entityNodeMap.end())
                villagerDataNode = (MCCompoundNode*)vdIt->second;

            if (!villagerDataNode)
            {
                auto vdIt2 = entityNodeMap.find("villagerdata");
                if (vdIt2 != entityNodeMap.end())
                    villagerDataNode = (MCCompoundNode*)vdIt2->second;
            }

            std::string profession = "none";
            std::string biome = "plains";
            int level = 1;

            if (villagerDataNode)
            {
                MCNodeMap &villagerDataMap = villagerDataNode->GetNodeMap();

                // profession
                auto profIt = villagerDataMap.find("profession");
                if (profIt != villagerDataMap.end())
                {
                    MCStringNode *professionNode = (MCStringNode*)profIt->second;
                    if (professionNode)
                        profession = professionNode->GetValue();
                }

                // biome type
                auto typeIt = villagerDataMap.find("type");
                if (typeIt != villagerDataMap.end())
                {
                    MCStringNode *typeNode = (MCStringNode*)typeIt->second;
                    if (typeNode)
                        biome = typeNode->GetValue();
                }

                // level
                auto levelIt = villagerDataMap.find("level");
                if (levelIt != villagerDataMap.end())
                {
                    MCIntNode *levelNode = (MCIntNode*)levelIt->second;
                    if (levelNode)
                        level = levelNode->GetValue();
                }
            }

            // Store all villager info in extra string
            point.extra = biome + "|" + profession + "|" + std::to_string(level);

            villagers.push_back(point);
        }
        else if (isIronGolem)
        {
            ironGolems.push_back(point);
        }
    }
}


int MCChunk::InitializeChunk(int chunkX,int chunkZ)
{
/*
TAG_Compound("")
{
    TAG_Compound("Level")
    {
        TAG_Byte("LightPopulated"): 1
        TAG_Byte_Array("Biomes"): [ 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 4 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 4 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 4 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 4 4 2 2 2 2 2 2 2 2 2 2 2 2 2 2 4 4 2 2 2 2 2 2 2 2 2 2 2 2 2 2 4 4 4 2 2 2 4 4 2 2 2 2 2 2 2 2 4 4 4 4 4 4 4 4 2 2 2 2 2 2 2 2 4 4 4 4 4 4 4 4 2 2 2 2 2 2 2 2 ]
        TAG_List("Entities") [TAG_END]
        {
        }
        TAG_List("TileEntities") [TAG_END]
        {
        }
        
        TAG_Int("xPos"): 0
        TAG_Int("zPos"): 0
        
        Tag_Int_Array("HeightMap"): [ 70 70 70 70 70 70 71 71 71 71 71 71 71 71 71 71 70 70 70 70 70 70 71 71 71 71 71 71 71 71 71 71 70 70 70 70 70 70 70 71 71 71 71 71 71 71 71 71 70 70 70 70 70 70 70 71 71 71 71 71 71 71 71 71 70 70 70 70 70 70 70 71 71 71 71 71 71 71 71 71 70 70 70 70 70 70 71 71 71 71 71 71 71 71 71 71 70 70 70 70 70 71 71 71 71 71 71 71 71 71 71 71 70 70 70 71 71 71 71 71 71 71 71 71 71 71 71 71 70 70 71 71 71 71 71 71 71 71 71 71 71 71 71 71 70 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 70 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 71 72 72 72 72 77 77 77 71 71 71 71 71 71 71 71 71 72 72 72 72 77 79 77 77 71 71 71 71 71 71 71 71 72 72 72 72 ]
        
        TAG_List("Sections") [TAG_COMPOUND]
        {
            TAG_Compound("<null>")
            {
                TAG_Byte_Array("Data"): []
                TAG_Byte_Array("SkyLight"): []
                TAG_Byte_Array("BlockLight"): []
                TAG_Byte("Y"): 0
                TAG_Byte_Array("Blocks"): []
            }
            
        }
        TAG_Byte("V"): 1
        TAG_Long("LastUpdate"): 19
        TAG_Byte("TerrainPopulated"): 1
        TAG_Long("InhabitedTime"): 0
    }
}*/

    xPos = chunkX;
    zPos = chunkZ;
    
//Chunks are 16x16x16 - and there can be up to 16 of them stacked in y
    
    int sceneX=16;
    int sceneY=16;
    int sceneZ=16;
    
    int chunkSize = sceneX*sceneY*sceneZ;
    
    char *blocks=NULL;
    char *data=NULL;
    char *biomes = NULL;
    int *heights = NULL;
    
    

//Create default chunk nodes
    MCCompoundNode *rootNode = new MCCompoundNode;
    chunkNodeList.push_back(rootNode);
    
    MCNodeList rootNodeList;
    MCCompoundNode *levelNode = new MCCompoundNode;
    levelNode->SetName((char*)"Level");
    rootNodeList.push_back(levelNode);
    rootNode->SetValue(rootNodeList);
    
    MCNodeList levelNodeList;
    
    MCListNode *entities = new MCListNode;
    entities->SetName((char*)"Entities");
    //entities->SetListType(TAG_BYTE);
    
    MCListNode *tileEntities = new MCListNode;
    tileEntities->SetName((char*)"TileEntities");
    //tileEntities->SetListType(TAG_BYTE);
    
    MCListNode *sections = new MCListNode;
    sections->SetName((char*)"Sections");
    sections->SetListType(TAG_COMPOUND);
    
    
    //Default biomes
    biomes = new char[sceneX * sceneZ];
    for(int i = 0; i < sceneX * sceneZ; i++)
        biomes[i]=1;

    //Default heights
    heights = new int[sceneX * sceneZ];
    
    for(int i = 0; i < sceneX * sceneZ; i++)
        heights[i]=4;//Assume it's flat for now

    std::vector<MCNode*>    nbtChunks;
    for(int chunk=0;chunk < 2; chunk++)
    {
        blocks = (char*) new char[chunkSize];
        data = (char*) new char[chunkSize];
        
        if(!blocks || !data)
            {
            return 0;
            }
        for(int y = 0; y < sceneY; y++)
            {
            for(int xz = 0; xz < sceneX * sceneZ; xz++)
                blocks[xz + y*sceneX * sceneZ] = (y%5)+1;
            }
        //else
        //    memset(blocks,0,chunkSize);
            
        memset(data,0,chunkSize);
    
        MCCompoundNode *chunkNBT = new MCCompoundNode;
        chunkNBT->SetName((char*)"<null>");
        
        MCNodeList chunkNodeList2;
        chunkNodeList2.push_back(MCByteNode::Make((char*)"Y", chunk));
        chunkNodeList2.push_back(MCByteArrayNode::Make((char*)"Data", (unsigned char*)data, chunkSize/2));
        chunkNodeList2.push_back(MCByteArrayNode::Make((char*)"Blocks", (unsigned char*)blocks, chunkSize));
        chunkNodeList2.push_back(MCByteArrayNode::Make((char*)"SkyLight", (unsigned char*)data, chunkSize/2));
        chunkNodeList2.push_back(MCByteArrayNode::Make((char*)"BlockLight", (unsigned char*)data, chunkSize/2));
        
        chunkNBT->SetValue(chunkNodeList2);
        nbtChunks.push_back(chunkNBT);
        delete []blocks;
        delete []data;
    }
    
    sections->SetValue(nbtChunks);
    
    levelNodeList.push_back(MCByteNode::Make((char*)"V", 1));
    levelNodeList.push_back(MCByteNode::Make((char*)"LightPopulated", 0));
    levelNodeList.push_back(MCByteNode::Make((char*)"TerrainPopulated", 1));
    levelNodeList.push_back(MCByteArrayNode::Make((char*)"Biomes", (unsigned char*)biomes, sceneX * sceneZ));
    levelNodeList.push_back(MCIntArrayNode::Make((char*)"HeightMap", heights, sceneX * sceneZ));
    levelNodeList.push_back(entities);
    levelNodeList.push_back(tileEntities);
    levelNodeList.push_back(MCIntNode::Make((char*)"xPos", xPos));
    levelNodeList.push_back(MCIntNode::Make((char*)"zPos", zPos));
    levelNodeList.push_back(MCLongNode::Make((char*)"LastUpdate", 240));
    levelNodeList.push_back(MCLongNode::Make((char*)"InhabitedTime", 0));
    levelNodeList.push_back(sections);
    
    
    levelNode->SetValue(levelNodeList);
    delete []biomes;
    delete []heights;
        
    return 0;
}
int MCChunk::Write(char *chunkPath)
{
    FILE *chunkFile = fopen(chunkPath, "wb");
    SaveNBT(chunkFile, chunkNodeList, STRAT_INFLATE);
    fflush(chunkFile);
    fclose(chunkFile);
    return 0;
}


void MCChunk::MakeItAllGold()
{
    MCListNode *sectionList = (MCListNode*)chunkNodeMap[(const char*)"Sections"];
    if(sectionList)
    {
        std::vector<MCNode*> &nodeList = sectionList->GetValue();
        for(int i=0;i<(int)nodeList.size();i++)
        {
            MCCompoundNode *sectionNodes = (MCCompoundNode*)nodeList[i];
            if(sectionNodes)
            {
                MCNodeMap &sectionNodeMap = sectionNodes->GetNodeMap();
                MCByteArrayNode *blockNode=(MCByteArrayNode*)sectionNodeMap["Blocks"];
                if(blockNode)
                {
                    unsigned char *blockArray = blockNode->GetValue();
                    if(blockArray)
                    {
                        long numBlocks = blockNode->GetDataSize();
                        for(int j=0; j<numBlocks;j++)
                        {
                            if(blockArray[j])
                            {
                                blockArray[j] = 41;
                            }
                        }
                    }
                }
            }
            
        }
    }
}

void GetXZPosFromIndex(int headerIndex, int regionX, int regionZ, int &x, int &z)
{
    int z1 = headerIndex / 32;
    int x1 = headerIndex - z1*32;
    
    int chunkX0 = regionX*X_CHUNKS_PER_REGION;
    int chunkZ0 = regionZ*Z_CHUNKS_PER_REGION;
    
    x = chunkX0 + x1;
    z = chunkZ0 + z1;
}

void GetXZFromXZPos(int xPos, int zPos, int &x1, int &z1)
{
    x1 = xPos;
    z1 = zPos;
    
    x1 = x1%32;
    z1 = z1%32;
    
    if(x1 < 0)
        x1 += 32;
    if(z1 < 0)
        z1 += 32;

}

void GetXZPosFromXZ(int x1, int z1, int regionX, int regionZ, int &xPos, int &zPos)
{
    xPos = regionX*32+x1;
    zPos = regionZ*32+z1;

}
int GetHeaderIndexFromXZPos(int xPos, int zPos)
{
    int x,z;
    
    GetXZFromXZPos( xPos, zPos, x, z);
    
    int headerIndex = x + z * 32;
    
    return headerIndex;
}
int MCChunk::GetHeaderIndex()
{
    return GetHeaderIndexFromXZPos(xPos, zPos);
}

int MCChunk::WritePaddedChunk(FILE *chunkFile)
{
    size_t startLocation = ftell(chunkFile);
    
    int32 chunkLength=0;
    fwrite(&chunkLength, 4, 1, chunkFile);
    
    unsigned char compressionType = STRAT_INFLATE;
    fwrite(&compressionType, 1, 1, chunkFile);
    
    
    int bytesWritten = SaveNBT(chunkFile, chunkNodeList, (nbt_compression_strategy)compressionType);
    
    int paddingSize = kChunkBoundary - (bytesWritten % kChunkBoundary) - 5;
    char paddingBuffer[kChunkBoundary];
    memset(paddingBuffer,0,kChunkBoundary);
    fwrite(paddingBuffer, paddingSize, 1, chunkFile);
    
    chunkLength = bytesWritten;// + 1;//5 + paddingSize;
    
    size_t endLocation = ftell(chunkFile);
    fseek(chunkFile,(long)startLocation,SEEK_SET);
    MCSwap4(&chunkLength);
    fwrite(&chunkLength, 4, 1, chunkFile);
    MCSwap4(&chunkLength);
    fseek(chunkFile,(long)endLocation,SEEK_SET);
    
    return chunkLength;
}


void    MCChunk::FindMinMaxY(MCRect &extractBounds, long &minYArea, long &maxYArea)
{
    
    long chunkX = xPos*16;
    long chunkZ = zPos*16;
    
    long startX = extractBounds.left - chunkX;
    if(startX > 16) return;
    
    long endX = extractBounds.right - chunkX;
    if(endX < 0) return;
    
    long startZ = extractBounds.top - chunkZ;
    if(startZ > 16) return;
    
    long endZ = extractBounds.bottom - chunkZ;
    if(endZ < 0) return;

    //If we made it this far, this chunk is in the extraction bounds
    if(startX < 0 )
        startX = 0;
    
    if(startZ < 0 )
        startZ = 0;
    
    if(endX > 16 )
        endX = 16;
        
    if(endZ > 16 )
        endZ = 16;
    
    
    MCNodeMap sectionNodeMap;
    MCByteArrayNode *blockNode;
    MCByteArrayNode *dataNode;
    MCByteNode *yNode;
    unsigned char *blockArray;
    unsigned char *dataArray;
    MCCompoundNode *sectionNodes;
    long x,y,z;
    long sectionYValue;
    bool hitAir[16][16];
    long maxY[16][16];
    long sectionIndex[16][16];
    for(z=0; z< 16;z++)
    {
        for(x=0; x< 16;x++)
        {
            maxY[x][z] = 0;
            hitAir[x][z] = false;
            sectionIndex[x][z] = 0;
        }
        
    }
    
    MCListNode *sectionList = (MCListNode*)chunkNodeMap[(const char*)"Sections"];
    if(sectionList)
    {
        std::vector<MCNode*> &nodeList = sectionList->GetValue();
        if(!nodeList.size())
            return;
            
        for(int i=(int)nodeList.size()-1;i>=0;i--)
        {
            sectionNodes = (MCCompoundNode*)nodeList[nodeList.size()-i-1];
            if(sectionNodes)
            {
                sectionNodeMap = sectionNodes->GetNodeMap();
                dataNode=(MCByteArrayNode*)sectionNodeMap["Data"];
                blockNode=(MCByteArrayNode*)sectionNodeMap["Blocks"];
                yNode=(MCByteNode*)sectionNodeMap["Y"];
                sectionYValue = yNode->GetValue();
                
                if(blockNode)
                {
                    blockArray = blockNode->GetValue();
                    dataArray = dataNode->GetValue();
                    
                    if(blockArray)
                    {
                        
                        for(y=0;y<16;y++)
                        {
                            for(z=startZ;z<endZ;z++)
                            {
                                for(x=startX;x<endX;x++)
                                {
                                    long blockIndex = x + z*16 + y*16*16;
                        
                        
                                    unsigned char blockID = blockArray[blockIndex];
                                    unsigned char dataValue = dataArray[blockIndex/2];
                                    
                                    if(blockIndex % 2)
                                        dataValue = ((dataArray[blockIndex/2] & 0xf0) >> 4);
                                    else
                                        dataValue = dataArray[blockIndex/2] & 0x0f;
                                    
                                    bool isTransparent = false;
                                    
                                    //MCBlock *blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,dataValue);
                                    
                                    //if(blockPtr && blockPtr->GetBlockColor().alpha == 0)
                                    if(blockID == 0)
                                        isTransparent = true;
                                    
                                    long currentY = y + 16*sectionYValue;
                                    
                                    if(!isTransparent &&
                                        currentY > maxY[x][z])                //Y is bigger than old Y
                                    {
                                        maxY[x][z] = currentY;
                                        sectionIndex[x][z] = (int)(nodeList.size()-i-1);
                                    }
                                    else if (isTransparent)                //Y is smaller than old Y
                                    {
                                        hitAir[x][z] = true;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    
    for(z=startZ; z< endZ;z++)
    {
        for(x=startX; x< endX;x++)
        {
            if(maxY[x][z] > maxYArea)
                maxYArea = maxY[x][z];
            if(maxY[x][z] < minYArea)
                minYArea = maxY[x][z];
        }
        
    }
}

int MCChunk::ResolveCMBlockIndexForPaletteName(const std::string& shortName, MCBlock*& outBlock)
{
    outBlock = NULL;

    std::string minecraftID = "minecraft:" + shortName;
    outBlock = GetCraftMasterBlocks()->GetBlockByMinecraftID(minecraftID);

    if (!outBlock)
        return 0;

    return outBlock->GetBlockID();
}

void    MCChunk::FillSchematic(MCRect &extractBounds, MCRect &, long minY, long maxY, MCSchematic &schematic)
{
    
    long chunkX = xPos*16;
    long chunkZ = zPos*16;
    
    long startX = extractBounds.left - chunkX;
    if(startX > 16) return;
    
    long endX = extractBounds.right - chunkX;
    if(endX < 0) return;
    
    long startZ = extractBounds.top - chunkZ;
    if(startZ > 16) return;
    
    long endZ = extractBounds.bottom - chunkZ;
    if(endZ < 0) return;

    
    //If we made it this far, this chunk is in the extraction bounds
    if(startX < 0 )
        startX = 0;
    
    if(startZ < 0 )
        startZ = 0;
    
    if(endX > 16 )
        endX = 16;
        
    if(endZ > 16 )
        endZ = 16;
    
    
    MCNodeMap sectionNodeMap;
    MCCompoundNode *blockNode;
    MCByteArrayNode *dataNode;
    MCByteNode *yNode1;
    MCNodeList blockArray;
    unsigned char *dataArray;
    MCCompoundNode *sectionNodes;
    long x,y,z;
    long sectionYValue;
    if(!chunkNodeMap.size())
        return;
    
    MCListNode *sectionList = (MCListNode*)chunkNodeMap[(const char*)"Sections"];
    if(sectionList)
    {
        std::vector<MCNode*> &nodeList = sectionList->GetValue();
        if(!nodeList.size())
            return;
            
        for(int i=(int)nodeList.size()-1;i>=0;i--)
        {
            sectionNodes = (MCCompoundNode*)nodeList[nodeList.size()-i-1];
            if(sectionNodes)
            {
                sectionNodeMap = sectionNodes->GetNodeMap();
                dataNode=(MCByteArrayNode*)sectionNodeMap["Data"];
                blockNode=(MCCompoundNode*)sectionNodeMap["Blocks"];
                yNode1=(MCByteNode*)sectionNodeMap["Y"];
                sectionYValue = yNode1->GetValue();
                long currentY = 16*sectionYValue;
                long startY = minY - currentY;
                long endY = maxY - currentY+1;
                
                if(startY >= 16)
                    continue;
                if(endY < 0)
                    continue;
                if(endY > 16)
                    endY = 16;
                if(startY < 0)
                    startY = 0;
                    
                if(blockNode)
                {
                    blockArray = blockNode->GetValue();
                    dataArray = dataNode->GetValue();
                    
                    if(blockArray.size())
                    {
                        
                        for(y=startY;y<endY;y++)
                        {
                            for(z=startZ;z<endZ;z++)
                            {
                                for(x=startX;x<endX;x++)
                                {
                                    long blockIndex = x + z*16 + y*16*16;
                                    long dataIndex = blockIndex/2;
                        
                                    std::string blockName = blockArray[blockIndex]->GetName();
                                    unsigned char dataValue;
                                    
                                    if(blockIndex % 2)
                                        dataValue = ((dataArray[dataIndex] & 0xf0) >> 4);
                                    else
                                        dataValue = dataArray[dataIndex] & 0x0f;
                                    
                            
                                    long schematicY = currentY + y - minY;
                                    long schematicX = chunkX + x - extractBounds.left;
                                    long schematicZ = chunkZ + z - extractBounds.top;
                                    
                                    int sceneX,sceneY,sceneZ;
                                    schematic.GetDimensions(sceneX,sceneY,sceneZ);
                                    
                                    long numBlocks = sceneX*sceneY*sceneZ;
                                    long schematicIndex = schematicX + schematicZ*sceneX + schematicY*sceneX*sceneZ;
                                    if(schematicIndex >= numBlocks)
                                        return;
                                    if(schematicIndex < 0)
                                        return;
                                    schematic.SetBlockAndDataValue((int)schematicIndex,blockName,dataValue);


                                }
                            }
                        }
                    }
                }
            }
        }
    }
    
    MCListNode *tileList = (MCListNode*)chunkNodeMap[(const char*)"TileEntities"];
    
    if(tileList)
    {
        std::vector<MCNode*> &tileNodeList = tileList->GetValue();
        
        for(int t=0;t<(int)tileNodeList.size();t++)
        {
            MCCompoundNode *tileEntityNodes = (MCCompoundNode*)tileNodeList[t]->Copy();
            if(tileEntityNodes)
            {
                MCNodeMap &tileEntityNodeMap = tileEntityNodes->GetNodeMap();
                
                MCIntNode *tileXNode=(MCIntNode*)tileEntityNodeMap["x"];
                MCIntNode *tileYNode=(MCIntNode*)tileEntityNodeMap["y"];
                MCIntNode *tileZNode=(MCIntNode*)tileEntityNodeMap["z"];
                if(tileXNode)
                {
                    int x1 = tileXNode->GetValue();
                    int y1 = tileYNode->GetValue();
                    int z1 = tileZNode->GetValue();
                    
                    if(x1 >= extractBounds.left &&
                        x1 <= extractBounds.right &&
                        y1 >= minY &&
                        y1 <= maxY &&
                        z1 >= extractBounds.top &&
                        z1 <= extractBounds.bottom)
                    {
                        
                        long schematicY = y1 - minY;
                        long schematicX = x1 - extractBounds.left;
                        long schematicZ = z1 - extractBounds.top;
                        
                        tileXNode->SetValue((int)schematicX);
                        tileYNode->SetValue((int)schematicY);
                        tileZNode->SetValue((int)schematicZ);
                        
                        schematic.AddTileEntity((MCCompoundNode*)tileEntityNodes);
                    }
                }
            }
        }
    }
    
    MCListNode *entityList = (MCListNode*)chunkNodeMap[(const char*)"Entities"];
    
    if(entityList)
    {
        std::vector<MCNode*> &nodeList = entityList->GetValue();
            
        for(int e=0;e<(int)nodeList.size();e++)
        {
            MCCompoundNode *entityNodes = (MCCompoundNode*)nodeList[e]->Copy();
            if(entityNodes)
            {
                MCNodeMap &entityNodeMap = entityNodes->GetNodeMap();
                
                
                MCIntNode *xNode=(MCIntNode*)entityNodeMap["x"];
                MCIntNode *yNode=(MCIntNode*)entityNodeMap["y"];
                MCIntNode *zNode=(MCIntNode*)entityNodeMap["z"];
                if(xNode)
                {
                    x = xNode->GetValue();
                    y = yNode->GetValue();
                    z = zNode->GetValue();
                    
                    if(x >= extractBounds.left &&
                        x <= extractBounds.right &&
                        y >= minY &&
                        y <= maxY &&
                        z >= extractBounds.top &&
                        z <= extractBounds.bottom)
                    {
                        
                        long schematicY = y - minY;
                        long schematicX = x - extractBounds.left;
                        long schematicZ = z - extractBounds.top;
                        
                        xNode->SetValue((int)schematicX);
                        yNode->SetValue((int)schematicY);
                        zNode->SetValue((int)schematicZ);
                        
                        schematic.AddEntity((MCCompoundNode*)entityNodes);
                    }
                }
            }
        }
    }
    
}
//
//void MCChunk::FillBlockIDs(MCImageBuffer &blockIDImage, MCImageBuffer &depthImage, MCRect &worldBounds, MCDimension dim)
//{
//    bool hitAir[16][16];
//    bool hitWater[16][16];
//    int maxY[16][16];
//    int maxWaterY[16][16];
//    int sectionIndex[16][16];
//    int sectionIndexWater[16][16];
//    int x,y,z;
//    int blockIndex=0;
//    MCCompoundNode *sectionNodes;
//    MCByteArrayNode *blockNode;
//    MCByteArrayNode *dataNode;
//    MCByteNode *yNode;
//    unsigned char *blockArray;
//    unsigned char *dataArray;
//    int sectionYValue;
//    
//    for(x=0;x<16;x++)
//    {
//        for(z=0;z<16;z++)
//        {
//            maxY[x][z] = 0;
//            maxWaterY[x][z]=0;
//            hitAir[x][z] = false;
//            hitWater[x][z] = false;
//            sectionIndex[x][z] = 0;
//            sectionIndexWater[x][z] = 0;
//        }
//    }
//    
//    MCListNode *sectionList = (MCListNode*)chunkNodeMap[(const char*)"Sections"];
//    if(sectionList)
//    {
//        std::vector<MCNode*> &nodeList = sectionList->GetValue();
//        if(!nodeList.size())
//            return;
//            
//        for(int i=(int)nodeList.size()-1;i>=0;i--)
//        {
//            sectionNodes = (MCCompoundNode*)nodeList[nodeList.size()-i-1];
//            if(sectionNodes)
//            {
//                MCNodeMap &sectionNodeMap = sectionNodes->GetNodeMap();
//                dataNode=(MCByteArrayNode*)sectionNodeMap["Data"];
//                blockNode=(MCByteArrayNode*)sectionNodeMap["Blocks"];
//                yNode=(MCByteNode*)sectionNodeMap["Y"];
//                sectionYValue = yNode->GetValue();
//                
//                if(blockNode)
//                {
//                    blockArray = blockNode->GetValue();
//                    dataArray = dataNode->GetValue();
//                    blockIndex=0;
//                    if(blockArray)
//                    {
//                        
//                        for(y=0;y<16;y++)
//                        {
//                            for(z=0;z<16;z++)
//                            {
//                                for(x=0;x<16;x++)
//                                {
//                                    
//                                    int blockID = blockArray[blockIndex];
//                                    int dataValue = dataArray[blockIndex/2];
//                                    
//                                    if(blockIndex % 2)
//                                        dataValue = ((dataArray[blockIndex/2] & 0xf0) >> 4);
//                                    else
//                                        dataValue = dataArray[blockIndex/2] & 0x0f;
//                                    
//                                    bool isTransparent = false;
//                                    
//                                    MCBlock *blockPtr = GetCraftMasterBlocks()->GetBlockByIndex(blockID);
//                                    
//                                    if(blockPtr == NULL || blockPtr->GetBlockColor().alpha == 0)
//                                        isTransparent = true;
//                                    
//                                        
//                                    if(!isTransparent &&     //Not air
//                                        (dim != kDimensionNether || (!hitAir[x][z])) &&
//                                        (y + 16*sectionYValue) > maxY[x][z])                //Y is bigger than old Y
//                                    {
//                                        maxY[x][z] = y + 16*sectionYValue;
//                                        sectionIndex[x][z] = (int)(nodeList.size()-i-1);
//                                    }
//                                    else if (isTransparent)
//                                        hitAir[x][z] = true;
//                                    
//                                    if(!isTransparent && blockID != 8 && blockID != 9 &&     //Not air
//                                        (dim != kDimensionNether || (!hitWater[x][z])) &&
//                                        (y + 16*sectionYValue) > maxWaterY[x][z])                //Y is bigger than old Y
//                                    {
//                                        maxWaterY[x][z] = y + 16*sectionYValue;
//                                        sectionIndexWater[x][z] = (int)(nodeList.size()-i-1);
//                                    }
//                                    else if(isTransparent || blockID == 8 || blockID == 9)
//                                    {
//                                        hitWater[x][z] = true;
//                                    }
//                                    
//                                        
//                                    blockIndex++;
//                                }
//                            }
//                        }
//                    }
//                }
//            }
//        }
//        
//        //We're done scanning the blocks
//        //Render the map
//        int chunkX = xPos*16;
//        int chunkZ = zPos*16;
//        
//        for(x=0;x<16;x++)
//        {
//            for(z=0;z<16;z++)
//            {
//                sectionNodes = (MCCompoundNode*)nodeList[sectionIndex[x][z]];
//                if(sectionNodes)
//                {
//                    MCNodeMap &sectionNodeMap = sectionNodes->GetNodeMap();
//                    blockNode=(MCByteArrayNode*)sectionNodeMap["Blocks"];
//                    dataNode=(MCByteArrayNode*)sectionNodeMap["Data"];
//                    if(blockNode)
//                    {
//                        
//                        blockArray = blockNode->GetValue();
//                        dataArray = dataNode->GetValue();
//                        if(blockArray)
//                        {
//                            yNode=(MCByteNode*)sectionNodeMap["Y"];
//                            sectionYValue = yNode->GetValue();
//                            y = maxY[x][z] - sectionYValue*16;
//                            blockIndex = x + z*16 + y*16*16;
//    
//                            if(blockIndex < 0)
//                                blockIndex = 0;
//                                
//                            unsigned char blockID = blockArray[blockIndex];
//                            unsigned char dataValue = dataArray[blockIndex/2];
//                            
//                            if(blockIndex % 2)
//                                dataValue = ((dataArray[blockIndex/2] & 0xf0) >> 4);
//                            else
//                                dataValue = dataArray[blockIndex/2] & 0x0f;
//                            
//                            
//                           // MCBlock *blockPtr=GetCraftMasterBlocks()->GetBlock(blockID,dataValue);
//                            
//                            long worldX = chunkX + x - worldBounds.left;
//                            long worldZ = chunkZ + z - worldBounds.top;
//                            
//                            unsigned char *blockIDPtr=blockIDImage.pixels + 4*worldX + worldZ * blockIDImage.rowBytes;
//                            
//                            blockIDPtr[0]=blockID%255;
//                            blockIDPtr[1]=blockID/255;
//                            blockIDPtr[2]=dataValue;
//                            //if(blockPtr)
//                            //    blockIDPtr[3]=blockPtr->GetBlockColor().alpha;
//                            //else
//                                blockIDPtr[3]=255;
//                        }
//                    }
//                }
//            }
//        }
//        
//        for(x=0;x<16;x++)
//        {
//            for(z=0;z<16;z++)
//            {
//                sectionNodes = (MCCompoundNode*)nodeList[sectionIndexWater[x][z]];
//                if(sectionNodes)
//                {
//                    MCNodeMap &sectionNodeMap = sectionNodes->GetNodeMap();
//                    blockNode=(MCByteArrayNode*)sectionNodeMap["Blocks"];
//                    dataNode=(MCByteArrayNode*)sectionNodeMap["Data"];
//                    if(blockNode)
//                    {
//                        
//                        blockArray = blockNode->GetValue();
//                        dataArray = dataNode->GetValue();
//                        if(blockArray)
//                        {
//                            
//                            long worldX = chunkX + x - worldBounds.left;
//                            long worldZ = chunkZ + z - worldBounds.top;
//                            
//                            unsigned char *depthPtr=depthImage.pixels + 2*worldX + worldZ * depthImage.rowBytes;
//                            
//                            depthPtr[0]=maxWaterY[x][z];
//                            depthPtr[1]=255;
//                        }
//                    }
//                }
//            }
//        }
//    }
//}


static std::string StripMinecraftNamespace(const std::string& s)
{
    const std::string prefix = "minecraft:";
    if (s.rfind(prefix, 0) == 0)
        return s.substr(prefix.size());
    return s;
}

MCNode* FindNodeAny(MCNodeMap& map, const char* a, const char* b)
{
    auto it = map.find(a);
    if (it != map.end())
        return it->second;

    if (b)
    {
        it = map.find(b);
        if (it != map.end())
            return it->second;
    }

    return NULL;
}


static int CeilLog2Int(int v)
{
    int bits = 0;
    int x = v - 1;
    while (x > 0)
    {
        x >>= 1;
        bits++;
    }
    return bits;
}
#include <deque>
static std::deque<std::vector<int64_t> > gLegacySectionPackedStorage;

static void ClearLegacySectionPackedStorage()
{
    gLegacySectionPackedStorage.clear();
}

static bool GetLegacySectionBlockAndData(MCCompoundNode* sectionNode,
                                         int voxelIndex,
                                         int& outBlockID,
                                         int& outDataValue)
{
    outBlockID = 0;
    outDataValue = 0;

    if (!sectionNode)
        return false;

    MCNodeMap& sectionMap = sectionNode->GetNodeMap();
    MCByteArrayNode* blocksNode = (MCByteArrayNode*)FindNodeAny(sectionMap, "Blocks", "blocks");
    if (!blocksNode)
        return false;

    unsigned char* blockArray = blocksNode->GetValue();
    if (!blockArray)
        return false;

    const long blockCount = blocksNode->GetDataSize();
    if (voxelIndex < 0 || voxelIndex >= blockCount)
        return false;

    outBlockID = (unsigned char)blockArray[voxelIndex];

    MCByteArrayNode* dataNode = (MCByteArrayNode*)FindNodeAny(sectionMap, "Data", "data");
    if (dataNode)
    {
        unsigned char* dataArray = dataNode->GetValue();
        if (dataArray)
        {
            const long dataIndex = voxelIndex / 2;
            if (dataIndex < dataNode->GetDataSize())
            {
                const unsigned char packed = dataArray[dataIndex];
                if (voxelIndex & 1)
                    outDataValue = (packed >> 4) & 0x0f;
                else
                    outDataValue = packed & 0x0f;
            }
        }
    }

    return true;
}

static bool BuildLegacyDecodedSection(MCCompoundNode* sectionNode, MCDecodedSection& outSection)
{
    if (!sectionNode)
        return false;

    MCNodeMap& sectionMap = sectionNode->GetNodeMap();

    MCNode* yAnyNode = FindNodeAny(sectionMap, "Y", "y");
    if (!yAnyNode)
        return false;

    if (yAnyNode->GetType() == TAG_BYTE)
        outSection.sectionY = ((MCByteNode*)yAnyNode)->GetValue();
    else if (yAnyNode->GetType() == TAG_INT)
        outSection.sectionY = ((MCIntNode*)yAnyNode)->GetValue();
    else if (yAnyNode->GetType() == TAG_SHORT)
        outSection.sectionY = ((MCShortNode*)yAnyNode)->GetValue();
    else
        return false;

    std::map<std::string, int> paletteLookup;
    std::vector<int> voxelPaletteIndices(4096, 0);

    for (int voxelIndex = 0; voxelIndex < 4096; ++voxelIndex)
    {
        int blockID = 0;
        int dataValue = 0;
        if (!GetLegacySectionBlockAndData(sectionNode, voxelIndex, blockID, dataValue))
            return false;

        MCPaletteEntry entry;
        MCBlock* block = NULL;

        if (blockID == 0)
        {
            entry.fullName = "minecraft:air";
            entry.shortName = "air";
            entry.isAir = true;
            entry.isTransparent = true;
        }
        else
        {
            block = GetCraftMasterBlocks()->GetBlockByIndex(blockID);
            if (block && !block->GetMinecraftID().empty())
                entry.fullName = block->GetMinecraftID();
            else
                entry.fullName = "minecraft:air";

            entry.shortName = StripMinecraftNamespace(entry.fullName);
            entry.block = block;
            entry.cmBlockIndex = block ? block->GetBlockID() : 0;
            entry.hasCMBlockIndex = (block != NULL);
            entry.isWater = (entry.fullName == "minecraft:water");
            entry.isAir = (entry.fullName == "minecraft:air" ||
                           entry.fullName == "minecraft:cave_air" ||
                           entry.fullName == "minecraft:void_air");
            entry.isRoof = (entry.fullName == "minecraft:bedrock");

            unsigned char alpha = 0;
            if (block)
                alpha = block->GetBlockColor().alpha;

            entry.isTransparent = (!block || entry.isAir || alpha == 0);
        }

        std::string paletteKey = entry.fullName + "|" + std::to_string(dataValue);
        std::map<std::string, int>::iterator found = paletteLookup.find(paletteKey);
        int paletteIndex = 0;
        if (found == paletteLookup.end())
        {
            paletteIndex = (int)outSection.palette.size();
            outSection.palette.push_back(entry);
            paletteLookup[paletteKey] = paletteIndex;
        }
        else
        {
            paletteIndex = found->second;
        }

        voxelPaletteIndices[(size_t)voxelIndex] = paletteIndex;
    }

    if (outSection.palette.empty())
        return false;

    const int paletteSize = (int)outSection.palette.size();
    if (paletteSize == 1)
    {
        outSection.bitsPerEntry = 0;
        outSection.entriesPerLong = 0;
        outSection.packedData = NULL;
        outSection.packedCount = 0;
        outSection.valid = true;
        return true;
    }

    outSection.bitsPerEntry = CeilLog2Int(paletteSize);
    if (outSection.bitsPerEntry < 4)
        outSection.bitsPerEntry = 4;

    outSection.entriesPerLong = 64 / outSection.bitsPerEntry;
    if (outSection.entriesPerLong <= 0)
        return false;

    const int packedCount = (4096 + outSection.entriesPerLong - 1) / outSection.entriesPerLong;
    gLegacySectionPackedStorage.push_back(std::vector<int64_t>((size_t)packedCount, 0));
    std::vector<int64_t>& packed = gLegacySectionPackedStorage.back();

    const uint64_t mask = (1ULL << outSection.bitsPerEntry) - 1ULL;
    for (int voxelIndex = 0; voxelIndex < 4096; ++voxelIndex)
    {
        const int longIndex = voxelIndex / outSection.entriesPerLong;
        const int indexInLong = voxelIndex % outSection.entriesPerLong;
        const int bitOffset = indexInLong * outSection.bitsPerEntry;
        const uint64_t v = ((uint64_t)voxelPaletteIndices[(size_t)voxelIndex]) & mask;
        packed[(size_t)longIndex] |= (int64_t)(v << bitOffset);
    }

    outSection.packedData = packed.data();
    outSection.packedCount = packedCount;
    outSection.valid = true;
    return true;
}

static bool BuildSectionPalette(MCCompoundNode* blockStatesNode, std::vector<MCPaletteEntry>& outPalette)
{
    outPalette.clear();
    if (!blockStatesNode)
        return false;

    MCNodeMap& bsMap = blockStatesNode->GetNodeMap();
    MCListNode* paletteNode = (MCListNode*)FindNodeAny(bsMap, "palette", "Palette");
    if (!paletteNode)
        return false;

    std::vector<MCNode*>& rawPalette = paletteNode->GetValue();
    if (rawPalette.empty())
        return false;

    for (size_t i = 0; i < rawPalette.size(); ++i)
    {
        MCCompoundNode* palEntryNode = (MCCompoundNode*)rawPalette[i];
        if (!palEntryNode)
            continue;

        MCNodeMap& palMap = palEntryNode->GetNodeMap();
        MCStringNode* nameNode = (MCStringNode*)FindNodeAny(palMap, "Name");
        if (!nameNode)
            continue;

        MCPaletteEntry e;
        e.fullName = nameNode->GetValue();
        e.shortName = StripMinecraftNamespace(e.fullName);
        e.isWater = (e.fullName == "minecraft:water");
        e.isAir = (e.fullName == "minecraft:air" || e.fullName == "minecraft:cave_air" || e.fullName == "minecraft:void_air");
        e.isRoof = (e.fullName == "minecraft:bedrock");
        e.block = GetCraftMasterBlocks()->FindBlockByName(e.shortName);

        // Keep your existing transparency rule:
        // if block missing or alpha == 0 -> treat as transparent
        e.isTransparent = (!e.block || e.block->GetBlockColor().alpha == 0);

        outPalette.push_back(e);
    }

    return !outPalette.empty();
}

static int DecodePaletteIndex(const MCDecodedSection& section, int voxelIndex)
{
    if (!section.valid || section.palette.empty())
        return -1;

    if (section.palette.size() == 1)
        return 0;

    if (!section.packedData || section.packedCount <= 0 || section.entriesPerLong <= 0)
        return -1;

    int longIndex = voxelIndex / section.entriesPerLong;
    int indexInLong = voxelIndex % section.entriesPerLong;

    if (longIndex < 0 || longIndex >= section.packedCount)
        return -1;

    uint64_t word = (uint64_t)section.packedData[longIndex];
    int bitOffset = indexInLong * section.bitsPerEntry;

    uint64_t mask = (1ULL << section.bitsPerEntry) - 1ULL;
    int paletteIndex = (int)((word >> bitOffset) & mask);

    if (paletteIndex < 0 || paletteIndex >= (int)section.palette.size())
        return -1;

    return paletteIndex;
}

// Modern on-disk packed index decoding.
// Since 1.16, entries do not cross long boundaries; if there isn't enough room
// in the current 64-bit word, the next entry starts at bit 0 of the next word. :contentReference[oaicite:1]{index=1}
static bool DecodeBlockStateIndex(
    const int64_t* packedLongs,
    int packedLongCount,
    int paletteSize,
    int voxelIndex,
    int& outIndex)
{
    outIndex = 0;

    if (paletteSize <= 0)
        return false;

    if (paletteSize == 1)
    {
        outIndex = 0;
        return true;
    }

    int bitsPerEntry = CeilLog2Int(paletteSize);
    if (bitsPerEntry < 4)
        bitsPerEntry = 4;

    if (!packedLongs || packedLongCount <= 0)
        return false;

    int entriesPerLong = 64 / bitsPerEntry;
    if (entriesPerLong <= 0)
        return false;

    int longIndex = voxelIndex / entriesPerLong;
    int indexInLong = voxelIndex % entriesPerLong;

    if (longIndex < 0 || longIndex >= packedLongCount)
        return false;

    uint64_t word = (uint64_t)packedLongs[longIndex];
    int bitOffset = indexInLong * bitsPerEntry;

    uint64_t mask;
    if (bitsPerEntry == 64)
        mask = ~0ULL;
    else
        mask = (1ULL << bitsPerEntry) - 1ULL;

    outIndex = (int)((word >> bitOffset) & mask);

    if (outIndex < 0 || outIndex >= paletteSize)
        return false;

    return true;
}

static bool GetModernSectionBlock(
    MCCompoundNode* sectionNodes,
    int x,
    int y,
    int z,
    MCPaletteEntry& outEntry)
{
    if (!sectionNodes)
        return false;

    MCNodeMap& sectionNodeMap = sectionNodes->GetNodeMap();
    MCCompoundNode* blockStatesNode =
        (MCCompoundNode*)FindNodeAny(sectionNodeMap, "block_states", "BlockStates");
    if (!blockStatesNode)
        return false;

    std::vector<MCPaletteEntry> palette;
    if (!BuildSectionPalette(blockStatesNode, palette))
        return false;

    // 0..4095, same coordinate packing your old code used
    int voxelIndex = x + z * 16 + y * 16 * 16;

    if (palette.size() == 1)
    {
        outEntry = palette[0];
        return true;
    }

    MCNodeMap& bsMap = blockStatesNode->GetNodeMap();
    MCLongArrayNode* dataNode = (MCLongArrayNode*)FindNodeAny(bsMap, "data", "Data");

    // In the single-palette case data may be omitted; for multi-palette it should exist.
    if (!dataNode)
        return false;

    int64_t* packed = dataNode->GetValue();
    int packedCount = (int)dataNode->GetDataSize();

    int paletteIndex = 0;
    if (!DecodeBlockStateIndex(packed, packedCount, (int)palette.size(), voxelIndex, paletteIndex))
        return false;

    outEntry = palette[paletteIndex];
    return true;
}


bool MCChunk::BuildDecodedSection(MCCompoundNode* sectionNode, MCDecodedSection& outSection)
{
    outSection = MCDecodedSection();

    if (!sectionNode)
        return false;

    MCNodeMap& sectionMap = sectionNode->GetNodeMap();

    MCNode* yAnyNode = FindNodeAny(sectionMap, "Y", "y");
    if (!yAnyNode)
        return false;

    if (yAnyNode->GetType() == TAG_BYTE)
        outSection.sectionY = ((MCByteNode*)yAnyNode)->GetValue();
    else if (yAnyNode->GetType() == TAG_INT)
        outSection.sectionY = ((MCIntNode*)yAnyNode)->GetValue();
    else if (yAnyNode->GetType() == TAG_SHORT)
        outSection.sectionY = ((MCShortNode*)yAnyNode)->GetValue();
    else
        return false;

    MCCompoundNode* blockStatesNode =
        (MCCompoundNode*)FindNodeAny(sectionMap, "block_states", "BlockStates");

    // Fallback for legacy section format using Blocks/Data arrays.
    if (!blockStatesNode)
        return BuildLegacyDecodedSection(sectionNode, outSection);

    MCNodeMap& blockStatesMap = blockStatesNode->GetNodeMap();

    MCListNode* paletteNode = (MCListNode*)FindNodeAny(blockStatesMap, "palette", "Palette");
    if (!paletteNode)
        return BuildLegacyDecodedSection(sectionNode, outSection);

    std::vector<MCNode*>& paletteNodes = paletteNode->GetValue();
    if (paletteNodes.empty())
        return BuildLegacyDecodedSection(sectionNode, outSection);

    outSection.palette.reserve(paletteNodes.size());

    for (size_t i = 0; i < paletteNodes.size(); ++i)
    {
        MCCompoundNode* palEntryNode = (MCCompoundNode*)paletteNodes[i];
        if (!palEntryNode)
            continue;

        MCNodeMap& palMap = palEntryNode->GetNodeMap();
        MCStringNode* nameNode = (MCStringNode*)FindNodeAny(palMap, "Name", "name");
        if (!nameNode)
            continue;

        MCPaletteEntry entry;
        entry.fullName = nameNode->GetValue();
        entry.shortName = StripMinecraftNamespace(entry.fullName);

        entry.isWater = (entry.fullName == "minecraft:water");
        entry.isAir = (entry.fullName == "minecraft:air" ||
                       entry.fullName == "minecraft:cave_air" ||
                       entry.fullName == "minecraft:void_air");
        entry.isRoof = (entry.fullName == "minecraft:bedrock");

        entry.cmBlockIndex = ResolveCMBlockIndexForPaletteName(entry.shortName, entry.block);
        entry.hasCMBlockIndex = (entry.block != NULL);

        unsigned char alpha = 0;
        if (entry.block)
            alpha = entry.block->GetBlockColor().alpha;

        entry.isTransparent =
            (!entry.block ||
             entry.isAir ||
             alpha == 0);

        ReadJavaPaletteStates(palEntryNode, entry.javaStates);
        outSection.palette.push_back(entry);
    }

    if (outSection.palette.empty())
        return BuildLegacyDecodedSection(sectionNode, outSection);

    int paletteSize = (int)outSection.palette.size();

    if (paletteSize == 1)
    {
        outSection.bitsPerEntry = 0;
        outSection.entriesPerLong = 0;
        outSection.packedData = NULL;
        outSection.packedCount = 0;
        outSection.valid = true;
        return true;
    }

    outSection.bitsPerEntry = CeilLog2Int(paletteSize);
    if (outSection.bitsPerEntry < 4)
        outSection.bitsPerEntry = 4;

    outSection.entriesPerLong = 64 / outSection.bitsPerEntry;

    MCLongArrayNode* dataNode = (MCLongArrayNode*)FindNodeAny(blockStatesMap, "data", "Data");
    if (!dataNode)
        return BuildLegacyDecodedSection(sectionNode, outSection);

    outSection.packedData = dataNode->GetValue();
    outSection.packedCount = dataNode->GetDataSize();

    outSection.valid = true;
    return true;
}



bool MCChunk::GetDecodedSections(std::vector<MCDecodedSection>& outSections)
{
    outSections.clear();
    ClearLegacySectionPackedStorage();

    MCListNode* sectionList = (MCListNode*)FindNodeAny(chunkNodeMap, "sections", "Sections");
    if (!sectionList)
        return false;

    std::vector<MCNode*>& nodeList = sectionList->GetValue();
    if (nodeList.empty())
        return false;

    outSections.resize(nodeList.size());

    bool anyValid = false;
    for (size_t i = 0; i < nodeList.size(); ++i)
    {
        MCCompoundNode* sectionNode = (MCCompoundNode*)nodeList[i];
        if (!sectionNode)
            continue;

        if (BuildDecodedSection(sectionNode, outSections[i]))
            anyValid = true;
    }

    return anyValid;
}

void MCChunk::FillBlockIDs(MCImageBuffer &blockIDImage, MCImageBuffer &depthImage, MCRect &worldBounds, MCDimension dim)
{
    bool hitAir[16][16];
    bool hitRoof[16][16];
    bool hitWater[16][16];
    int maxY[16][16];
    int maxWaterY[16][16];
    int sectionIndex[16][16];
    int sectionIndexWater[16][16];

    for (int x = 0; x < 16; x++)
    {
        for (int z = 0; z < 16; z++)
        {
            maxY[x][z] = -999;
            maxWaterY[x][z] = -999;
            hitAir[x][z] = false;
            hitRoof[x][z] = false;
            hitWater[x][z] = false;
            sectionIndex[x][z] = -1;
            sectionIndexWater[x][z] = -1;
        }
    }

    MCListNode* sectionList = (MCListNode*)FindNodeAny(chunkNodeMap, "sections", "Sections");
    if (!sectionList)
        return;

    std::vector<MCNode*>& nodeList = sectionList->GetValue();
    if (nodeList.empty())
        return;

    // Decode all sections once
    std::vector<MCDecodedSection> decodedSections(nodeList.size());

    for (size_t i = 0; i < nodeList.size(); ++i)
    {
        MCCompoundNode* sectionNode = (MCCompoundNode*)nodeList[i];
        BuildDecodedSection(sectionNode, decodedSections[i]);
    }

    // Scan top-down for visible blocks
    for (int i = (int)decodedSections.size() - 1; i >= 0; --i)
    {
        const MCDecodedSection& section = decodedSections[i];
        if (!section.valid)
            continue;

        int sectionBaseY = section.sectionY * 16;

        for (int y = 15; y >= 0; --y)
        {
            for (int z = 0; z < 16; ++z)
            {
                for (int x = 0; x < 16; ++x)
                {
                    int voxelIndex = x + z * 16 + y * 16 * 16;
                    int paletteIndex = DecodePaletteIndex(section, voxelIndex);
                    if (paletteIndex < 0)
                        continue;

                    const MCPaletteEntry& entry = section.palette[paletteIndex];
                    int worldY = sectionBaseY + y;

                    bool isTransparent = entry.isTransparent;
                    bool isWater = entry.isWater;
//                    printf("%s\n",entry.shortName.c_str());
                    
                    if (dim == kDimensionNether)
                    {
                        
                        if(entry.isRoof) {
                            hitRoof[x][z] = true;
                            continue;
                        }
                        
                        if (!hitRoof[x][z])
                            continue;
                        
                        if(entry.isAir) {
                            hitAir[x][z] = true;
                            continue;
                        }
                        if (!hitAir[x][z])
                            continue;
                        
                        if (!entry.isAir && worldY > maxY[x][z])
                        {
                            maxY[x][z] = worldY;
                            sectionIndex[x][z] = i;
                            maxWaterY[x][z] = worldY;
                            sectionIndexWater[x][z] = i;
                        }
                        
                    } else {
                        if (!isTransparent && worldY > maxY[x][z])
                        {
                            maxY[x][z] = worldY;
                            sectionIndex[x][z] = i;
                        }
                        
                        if (!isTransparent &&
                            !isWater &&
                            !hitWater[x][z] &&
                            worldY > maxWaterY[x][z])
                        {
                            maxWaterY[x][z] = worldY;
                            sectionIndexWater[x][z] = i;
                        }
                        else if (isWater)
                        {
//                            hitWater[x][z] = true;
                        }
                    }
                }
            }
        }
    }

    int chunkX = xPos * 16;
    int chunkZ = zPos * 16;

    // Write top visible block IDs
    for (int x = 0; x < 16; ++x)
    {
        for (int z = 0; z < 16; ++z)
        {
            int secIdx = sectionIndex[x][z];
            if (secIdx < 0)
                continue;

            const MCDecodedSection& section = decodedSections[secIdx];
            if (!section.valid)
                continue;

            int localY = maxY[x][z] - section.sectionY * 16;
            if (localY < 0 || localY > 15)
                continue;

            int voxelIndex = x + z * 16 + localY * 16 * 16;
            int paletteIndex = DecodePaletteIndex(section, voxelIndex);
            if (paletteIndex < 0)
                continue;

            const MCPaletteEntry& entry = section.palette[paletteIndex];

            long worldX = chunkX + x - worldBounds.left;
            long worldZ = chunkZ + z - worldBounds.top;

            unsigned char* blockIDPtr = blockIDImage.pixels + 4 * worldX + worldZ * blockIDImage.rowBytes;

//            int blockID = 0;
//            int dataValue = 0;
//            
//            if (entry.block)
//                blockID = entry.block->GetBlockID();
//
//            blockIDPtr[0] = blockID & 0xff;
//            blockIDPtr[1] = (blockID >> 8) & 0xff;
//            blockIDPtr[2] = dataValue;
//            blockIDPtr[3] = 255;
            
            
            int blockIndex = 0;
            int dataValue = 0;

            if (entry.hasCMBlockIndex)
                blockIndex = entry.cmBlockIndex;

            blockIDPtr[0] = blockIndex & 0xff;
            blockIDPtr[1] = (blockIndex >> 8) & 0xff;
            blockIDPtr[2] = dataValue;
            blockIDPtr[3] = entry.hasCMBlockIndex ? 255 : 0;
        }
    }

    // Write depth image
    for (int x = 0; x < 16; ++x)
    {
        for (int z = 0; z < 16; ++z)
        {
//            if (sectionIndexWater[x][z] < 0)
//                continue;

            long worldX = chunkX + x - worldBounds.left;
            long worldZ = chunkZ + z - worldBounds.top;

            unsigned char* depthPtr = depthImage.pixels + 2 * worldX + worldZ * depthImage.rowBytes;
            depthPtr[0] = (unsigned char)std::max(0, std::min(255, maxWaterY[x][z]));
            depthPtr[1] = 255;
        }
    }
}
