//
//  MapCraft
//
//  Copyright (c) 2015 falco. All rights reserved.
//
#include "MCRegion.h"
#include <stdio.h>
#include <stdlib.h>
#include "MCNBT.h"
#include "MCNBTWriter.h"
#include "MCNBTReader.h"


MCRegion::MCRegion()
{
    fEntityRegion = NULL;

    for(int i=0; i< 1024;i++)
    {
        header.timestamps[i]=0;
        header.locations[i].offset[0]=0;
        header.locations[i].offset[1]=0;
        header.locations[i].offset[2]=0;
        header.locations[i].sectorCount=0;
    }
    for(int z=0; z< Z_CHUNKS_PER_REGION;z++)
    {
        for(int x=0; x< X_CHUNKS_PER_REGION;x++)
        {
            chunks[z][x]=NULL;
        }
    }
}
MCRegion::~MCRegion()
{
    if(fEntityRegion)
    {
        delete fEntityRegion;
        fEntityRegion = NULL;
    }

    for(int z=0; z< Z_CHUNKS_PER_REGION;z++)
    {
        for(int x=0; x< X_CHUNKS_PER_REGION;x++)
        {
            if(chunks[z][x])
                delete chunks[z][x];
        }
    }
}

int MCRegion::CreateRegion(int regionX_i,int regionZ_i)
{
//Create chunk list
	regionX = regionX_i;
	regionZ = regionZ_i;
	
	for(int z=0; z< Z_CHUNKS_PER_REGION;z++)
	{
		for(int x=0; x< X_CHUNKS_PER_REGION;x++)
		{
			chunks[z][x] = MCChunk::Make(regionX*X_CHUNKS_PER_REGION + x,regionZ*Z_CHUNKS_PER_REGION + z);
		}
	}

	return 0;
}

void MCRegion::SetChunkList(	std::vector<MCChunk*> &chunkList ) 
{ 
	
	for(int i=0;i<chunkList.size();i++)
	{
		if(!chunkList[i])
			continue;

		int x,z;
		GetXZFromXZPos( ((MCChunk*)chunkList[i])->xPos,  ((MCChunk*)chunkList[i])->zPos, x, z);
				
		chunks[z][x] = chunkList[i];
	
	}
	
	//originalOrderList = chunkList;
}

int MCRegion::Write(char *regionCopyPath)
{
	FILE *regionFile = fopen(regionCopyPath, "wb");
	
//Write out some empty space for the region header
	char tempBuffer[8192];
	fwrite(tempBuffer, 8192, 1, regionFile);
	
//Create header from chunkList
	MCRegionFileData localHeader;
	memset(&localHeader, 0, sizeof(MCRegionFileData));
	 
//Write each chunk
	unsigned long chunkOffset = 8192;	
	
	for(int headerIndex=0; headerIndex< 1024;headerIndex++)
	{
#if 0
		if(!originalOrderList[headerIndex])
			continue;
			
		unsigned long chunkSize = ((MCChunk*)originalOrderList[headerIndex])->WritePaddedChunk(regionFile);

#else
		int xPos,zPos;
		int x,z;
		GetXZPosFromIndex(headerIndex, regionX, regionZ, xPos, zPos);
	
		GetXZFromXZPos( xPos,  zPos, x, z);

		if(!chunks[z][x])
			continue;
		
		unsigned long chunkSize;
		//header.GetChunkInformation(headerIndex, chunkOffset, chunkSize);
		//fseek(regionFile, chunkOffset, SEEK_SET);
		chunkSize = ((MCChunk*)chunks[z][x])->WritePaddedChunk(regionFile);

#endif			
		
		if(chunkSize)
		{
			chunkSize = (chunkSize/4096 + 1) * 4096;
			localHeader.SetChunkInformation(headerIndex,chunkOffset,chunkSize);
			chunkOffset += chunkSize;
			
		}
		localHeader.timestamps[headerIndex] = 10000;
	}
	fflush(regionFile);
	
//Go back and write out the header with the proper sizes in it
	fseek(regionFile, 0,SEEK_SET);
	fwrite(localHeader.locations,1024*4,1,regionFile);
	fwrite(localHeader.timestamps,1024*4,1,regionFile);
	
	fflush(regionFile);
	fclose(regionFile);
	return 0;
}

void MCRegionFileData::GetChunkInformation(int index, unsigned long &offset, unsigned long &size)
{
	unsigned long sectorOffset = locations[index].offset[2];
	sectorOffset += locations[index].offset[1]*256;
	sectorOffset += locations[index].offset[0]*256*256;
	
	offset = 4096*sectorOffset;
	size = 4096*locations[index].sectorCount;
}

void MCRegionFileData::SetChunkInformation(int index, unsigned long &offset, unsigned long &size)
{
	locations[index].sectorCount = (unsigned char)(size/4096);
	unsigned long sectorOffset = offset/4096;
	unsigned char *tempOffset=(unsigned char *)&sectorOffset;
	
	locations[index].offset[2] = tempOffset[0];
	locations[index].offset[1] = tempOffset[1];
	locations[index].offset[0] = tempOffset[2];
#if 1//DEBUG_ME	
	unsigned long offset2;
	unsigned long size2;
	GetChunkInformation(index, offset2, size2);
	if(offset != offset2)
	{
		offset = offset2;
		return;
	}
#endif
}


void MCRegion::MakeItAllGold()
{
	for(int z=0; z< Z_CHUNKS_PER_REGION;z++)
	{
		for(int x=0; x< X_CHUNKS_PER_REGION;x++)
		{
			if(chunks[z][x])
				chunks[z][x]->MakeItAllGold();
		}
	}

}

void MCRegion::SetHeader(	MCRegionFileData &header_i) 
{ 
	for(int i=0;i<1024;i++)
	{
		header.locations[i] = header_i.locations[i]; 
		header.timestamps[i] = header_i.timestamps[i]; 
	}
}


MCRegion *ReadRegionFile(char *regionPath, int regionX, int regionZ, char *chunkDumpPath, bool dumpToConsole, bool dumpChunks)
{
    FILE *regionFile = fopen(regionPath, "rb");
    if (!regionFile)
        return NULL;

    fseek(regionFile, 0, SEEK_END);
    size_t fileSize = ftell(regionFile);
    fseek(regionFile, 0, SEEK_SET);

    if (fileSize < 32767)
    {
        fclose(regionFile);
        return NULL;
    }

    char *fileData = (char*)malloc(fileSize);
    if (!fileData)
    {
        fclose(regionFile);
        return NULL;
    }

    fread(fileData, fileSize, 1, regionFile);
    fclose(regionFile);

    std::vector<MCChunk*> chunkList;
    MCRegionFileData header;
    MCRegion *regionClass = new MCRegion;
    regionClass->SetLocation(regionX, regionZ);
    MCRegionFileData regionData;

    int counter = 0;
    for (int i = 0; i < 1024; i++)
    {
        regionData.locations[i].offset[0] = fileData[counter++];
        regionData.locations[i].offset[1] = fileData[counter++];
        regionData.locations[i].offset[2] = fileData[counter++];
        regionData.locations[i].sectorCount = fileData[counter++];
    }
    memcpy(regionData.timestamps, &fileData[1024 * 4], 1024 * 4);

    auto ReadCoordNodeAsInt = [](MCNode *node) -> int
    {
        if (!node)
            return 0;

        switch (node->GetType())
        {
            case TAG_INT:    return ((MCIntNode*)node)->GetValue();
            case TAG_LONG:   return (int)((MCLongNode*)node)->GetValue();
            case TAG_SHORT:  return ((MCShortNode*)node)->GetValue();
            case TAG_BYTE:   return ((MCByteNode*)node)->GetValue();
            case TAG_FLOAT:  return (int)((MCFloatNode*)node)->GetValue();
            case TAG_DOUBLE: return (int)((MCDoubleNode*)node)->GetValue();
            default:         return 0;
        }
    };

    for (int i = 0; i < 1024; i++)
    {
        unsigned long offset = 0, size = 0;
        regionData.GetChunkInformation(i, offset, size);

        if (dumpToConsole && offset && size)
            printf("%lu,%lud", offset, size);

        header.SetChunkInformation(i, offset, size);

        MCChunk *tempChunk = NULL;
        if (offset && size)
        {
            uint32 chunkLength = *((uint32*)(&fileData[offset]));
            MCSwap4((void*)&chunkLength);

            char *chunkBuffer = &fileData[offset + 5];

            MCNodeMap nodeMap;
            MCNodeList nodeList;
            LoadNBTFromMemory(chunkBuffer, chunkLength, nodeMap, nodeList);
            if (nodeMap.size() == 0)
            {
                chunkList.push_back(NULL);
                continue;
            }

            tempChunk = new MCChunk;
            tempChunk->SetNodes(nodeMap, nodeList);

            int chunkXPos = 0;
            int chunkZPos = 0;
            bool foundCoords = false;

            // 1) Old / classic chunk format: root xPos/zPos
            {
                MCIntNode *xNode = NULL;
                MCIntNode *zNode = NULL;

                auto itX = nodeMap.find("xPos");
                if (itX != nodeMap.end())
                    xNode = (MCIntNode*)itX->second;

                auto itZ = nodeMap.find("zPos");
                if (itZ != nodeMap.end())
                    zNode = (MCIntNode*)itZ->second;

                if (xNode && zNode)
                {
                    chunkXPos = xNode->GetValue();
                    chunkZPos = zNode->GetValue();
                    foundCoords = true;
                }
            }

            // 2) Older anvil chunk format: Level compound contains xPos/zPos
            if (!foundCoords)
            {
                auto itLevel = nodeMap.find("Level");
                if (itLevel != nodeMap.end())
                {
                    MCCompoundNode *levelNode = (MCCompoundNode*)itLevel->second;
                    if (levelNode)
                    {
                        MCNodeMap &levelMap = levelNode->GetNodeMap();

                        MCIntNode *xNode = NULL;
                        MCIntNode *zNode = NULL;

                        auto itX = levelMap.find("xPos");
                        if (itX != levelMap.end())
                            xNode = (MCIntNode*)itX->second;

                        auto itZ = levelMap.find("zPos");
                        if (itZ != levelMap.end())
                            zNode = (MCIntNode*)itZ->second;

                        if (xNode && zNode)
                        {
                            chunkXPos = xNode->GetValue();
                            chunkZPos = zNode->GetValue();
                            foundCoords = true;
                        }
                    }
                }
            }

            // 3) Modern entity-region chunks: root Position = [chunkX, chunkZ]
            if (!foundCoords)
            {
                auto itPos = nodeMap.find("Position");
                if (itPos != nodeMap.end() && itPos->second)
                {
                    MCNode *posNode = itPos->second;

                    if (posNode->GetType() == TAG_LIST)
                    {
                        MCListNode *listNode = (MCListNode*)posNode;
                        MCNodeList &vals = listNode->GetValue();

                        if (vals.size() >= 2)
                        {
                            chunkXPos = ReadCoordNodeAsInt(vals[0]);
                            chunkZPos = ReadCoordNodeAsInt(vals[1]);
                            foundCoords = true;
                        }
                    }
                    else if (posNode->GetType() == TAG_INT_ARRAY)
                    {
                        MCIntArrayNode *arrNode = (MCIntArrayNode*)posNode;
                        if (arrNode->GetDataSize() >= 2)
                        {
                            int *vals = arrNode->GetValue();
                            chunkXPos = vals[0];
                            chunkZPos = vals[1];
                            foundCoords = true;
                        }
                    }
                }
            }

            // 4) Final fallback: derive from header slot
            if (!foundCoords)
            {
                GetXZPosFromIndex(i, regionX, regionZ, chunkXPos, chunkZPos);
            }

            tempChunk->xPos = chunkXPos;
            tempChunk->zPos = chunkZPos;

            if (dumpToConsole && tempChunk)
                printf(",%d,%d\n", tempChunk->xPos, tempChunk->zPos);

            if (chunkDumpPath && dumpToConsole && dumpChunks)
            {
                char outPath[4096];
                sprintf(outPath, "%s%d.dat", chunkDumpPath, i);
                FILE *chunkDump = fopen(outPath, "wb");
                fwrite(chunkBuffer, chunkLength, 1, chunkDump);
                fflush(chunkDump);
                fclose(chunkDump);
            }
        }

        chunkList.push_back(tempChunk);
    }

    regionClass->SetChunkList(chunkList);
    regionClass->SetHeader(header);

    free(fileData);
    return regionClass;
}

bool ScanPathForRegionXZ(std::string path, int &regionX, int &regionZ)
{
//r.-2.0.mca
    FILE *regionFile = fopen(path.c_str(),"rb");
    if(!regionFile)
        return false;
    
    
    fseek(regionFile,0,SEEK_END);
    size_t			fileSize = ftell(regionFile);
    
    fclose(regionFile);
    
    if(fileSize < 32767)
        return false;
    
    std::string slashMarker("/");
    int slashIndex = (int)path.find_last_of(slashMarker);
    if(slashIndex == -1)
        return false;
    
	std::string periodMarker(".");
	int firstPeriod = (int)path.find_first_of(periodMarker,slashIndex+1);
	if(firstPeriod == -1)
		return false;
		
	int secondPeriod = (int)path.find_first_of(periodMarker,firstPeriod+1);
	if(secondPeriod == -1)
		return false;
		
	int thirdPeriod = (int)path.find_first_of(periodMarker,secondPeriod+1);
	if(thirdPeriod == -1)
		return false;
	
	std::string xString = path.substr(firstPeriod+1,secondPeriod-firstPeriod-1);
	std::string zString = path.substr(secondPeriod+1,thirdPeriod-secondPeriod-firstPeriod);
	std::string extensionString = path.substr(thirdPeriod+1);
	
	regionX = atoi (xString.c_str());
	regionZ = atoi (zString.c_str());
	if(strncmp(extensionString.c_str(), "mca", 3))
        return false;
    
	return true;
}

MCRegion *MCRegion::LoadRegion(std::string &path, std::string &fileName)
{
    int regionX;
    int regionZ;

    if(!ScanPathForRegionXZ(path, regionX, regionZ))
        return NULL;

    MCRegion *region = ReadRegionFile((char*)path.c_str(), regionX, regionZ);
    if (!region)
        return NULL;

    // NEW: load entity region and merge
    region->LoadEntityRegionIfExists(path);

    return region;
}

void	MCRegion::FillBlockIDs(MCImageBuffer &blockIDImage,MCImageBuffer &depthImage, MCRect &worldBounds, MCDimension dim)
{
	
	for(int z=0; z< Z_CHUNKS_PER_REGION;z++)
	{
		for(int x=0; x< X_CHUNKS_PER_REGION;x++)
		{
			if(chunks[z][x])
			{
				chunks[z][x]->FillBlockIDs(blockIDImage,depthImage, worldBounds, dim);
			}
		}
	}
	
}

void	MCRegion::FindMinMaxY(MCRect &extractBounds, long &minY, long &maxY)
{
	
	for(int z=0; z< Z_CHUNKS_PER_REGION;z++)
	{
		for(int x=0; x< X_CHUNKS_PER_REGION;x++)
		{
			if(chunks[z][x])
			{
				chunks[z][x]->FindMinMaxY(extractBounds, minY, maxY);
			}
		}
	}
	
}

void MCRegion::FillSchematic(MCRect &extractBounds, MCRect &worldBounds, long minY, long maxY, MCSchematic &schematic)
{
    for(int z=0; z< Z_CHUNKS_PER_REGION;z++)
	{
		for(int x=0; x< X_CHUNKS_PER_REGION;x++)
		{
			if(chunks[z][x])
			{
				chunks[z][x]->FillSchematic(extractBounds, worldBounds, minY, maxY, schematic);
			}
		}
	}
}

void MCRegion::GetSignsList(std::vector<MCSign *> &signs)
{
    for (int z = 0; z < Z_CHUNKS_PER_REGION; z++)
    {
        for (int x = 0; x < X_CHUNKS_PER_REGION; x++)
        {
            if (!chunks[z][x])
                continue;

            chunks[z][x]->GetSignsList(signs);
        }
    }
}
void MCRegion::GetChestList(std::vector<MCChest *> &chests)
{
    for (int z = 0; z < Z_CHUNKS_PER_REGION; z++)
    {
        for (int x = 0; x < X_CHUNKS_PER_REGION; x++)
        {
            if (!chunks[z][x])
                continue;

            chunks[z][x]->GetChestList(chests);
        }
    }
}

void MCRegion::GetStructureList(std::vector<MCStructure *> &structures)
{
    for(int z=0; z< Z_CHUNKS_PER_REGION;z++)
	{
		for(int x=0; x< X_CHUNKS_PER_REGION;x++)
		{
			if(chunks[z][x])
			{
				chunks[z][x]->GetStructureList(structures);
			}
		}
	}
}

void MCRegion::GetVillageEntityPoints(std::vector<MCVillageEntityPoint> &villagers,
                                      std::vector<MCVillageEntityPoint> &ironGolems)
{
    for (int z = 0; z < Z_CHUNKS_PER_REGION; z++)
    {
        for (int x = 0; x < X_CHUNKS_PER_REGION; x++)
        {
            if (!chunks[z][x])
                continue;

            chunks[z][x]->GetVillageEntityPoints(villagers, ironGolems);
        }
    }
}

void MCRegion::GetVillageList(std::vector<MCVillageInfo *> &villages)
{
    std::vector<MCVillageInfo *> bellSeeds;

    for (int z = 0; z < Z_CHUNKS_PER_REGION; z++)
    {
        for (int x = 0; x < X_CHUNKS_PER_REGION; x++)
        {
            if (!chunks[z][x])
                continue;

            chunks[z][x]->GetVillageList(bellSeeds);
        }
    }

    const int bellMergeDistance = 64;
    const int bellMergeDistanceSq = bellMergeDistance * bellMergeDistance;

    for (size_t i = 0; i < bellSeeds.size(); i++)
    {
        MCVillageInfo *seed = bellSeeds[i];
        if (!seed)
            continue;

        MCVillageInfo *mergedVillage = NULL;

        for (size_t j = 0; j < villages.size(); j++)
        {
            MCVillageInfo *existing = villages[j];
            int dx = existing->bellX - seed->bellX;
            int dz = existing->bellZ - seed->bellZ;
            int distSq = dx * dx + dz * dz;

            if (distSq <= bellMergeDistanceSq)
            {
                mergedVillage = existing;
                break;
            }
        }

        if (!mergedVillage)
        {
            villages.push_back(seed);
        }
        else
        {
            mergedVillage->bellX = (mergedVillage->bellX * mergedVillage->bellCount + seed->bellX) / (mergedVillage->bellCount + 1);
            mergedVillage->bellY = (mergedVillage->bellY * mergedVillage->bellCount + seed->bellY) / (mergedVillage->bellCount + 1);
            mergedVillage->bellZ = (mergedVillage->bellZ * mergedVillage->bellCount + seed->bellZ) / (mergedVillage->bellCount + 1);
            mergedVillage->bellCount++;

            if (seed->minX < mergedVillage->minX) mergedVillage->minX = seed->minX;
            if (seed->minZ < mergedVillage->minZ) mergedVillage->minZ = seed->minZ;
            if (seed->maxX > mergedVillage->maxX) mergedVillage->maxX = seed->maxX;
            if (seed->maxZ > mergedVillage->maxZ) mergedVillage->maxZ = seed->maxZ;

            delete seed;
        }
    }

    for (size_t i = 0; i < villages.size(); i++)
    {
        const int padding = 16;
        villages[i]->minX -= padding;
        villages[i]->minZ -= padding;
        villages[i]->maxX += padding;
        villages[i]->maxZ += padding;
    }
}

void MCRegion::LoadEntityRegionIfExists(const std::string &regionPath)
{
    std::string entityPath = regionPath;

    size_t pos = entityPath.find("/region/");
    if (pos != std::string::npos)
        entityPath.replace(pos, 8, "/entities/");

    FILE *test = fopen(entityPath.c_str(), "rb");
    if (!test)
        return;
    fclose(test);

    if (fEntityRegion)
    {
        delete fEntityRegion;
        fEntityRegion = NULL;
    }

    fEntityRegion = ReadRegionFile((char*)entityPath.c_str(), regionX, regionZ);
    if (!fEntityRegion)
        return;

    for (int z = 0; z < Z_CHUNKS_PER_REGION; z++)
    {
        for (int x = 0; x < X_CHUNKS_PER_REGION; x++)
        {
            MCChunk *blockChunk = chunks[z][x];
            MCChunk *entityChunk = fEntityRegion->chunks[z][x];

            if (!blockChunk || !entityChunk)
                continue;

            blockChunk->MergeEntityDataFrom(entityChunk);
        }
    }
}

void MCRegion::GetFileName(std::string &fileName)
{
	char tempString[256];
	sprintf(tempString, "r.%d.%d.mca",regionX,regionZ);
	
	std::string fileName1(tempString);
	fileName = fileName1;
}

