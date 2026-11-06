//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//

#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Core/CraftMasterTypes.h"
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/Assets/CraftMasterImageLoader.h"
#include "CraftMaster/FormatSupport/minecraft/MCWorld.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBTReader.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBTWriter.h"
#include "CraftMaster/FormatSupport/minecraft/MCBlock.h"
#include "CraftMaster/FormatSupport/minecraft/MCSchematic.h"
#include "CraftMaster/Assets/CraftMasterZip.h"
#include "CraftMaster/FormatSupport/cnbt/nbt.h"

#include <vector>
#include <algorithm>   // std::sort, std::replace

#include <iostream>
#include <sstream>

MCSchematic::MCSchematic()
{
    sceneX=0;
    sceneY=0;
    sceneZ=0;
    numBlocks=0;
    biomes=NULL;
    dataArray=NULL;
    blockArray.clear();
    secondPoint = NULL;
    firstPoint = NULL;
    numEntities = 0;
    numTileEntities = 0;
    
    entities = new MCListNode;
	entities->SetName((char*)"Entities");
	entities->SetListType(TAG_COMPOUND);
    
	tileEntities = new MCListNode;
	tileEntities->SetName((char*)"TileEntities");
	tileEntities->SetListType(TAG_COMPOUND);
}

MCSchematic::~MCSchematic()
{
    FreeSchematicMemory();
        
}

void    MCSchematic::FreeSchematicMemory()
{
	
    if(dataArray)
        delete []dataArray;
    dataArray = NULL;
    
    blockArray.clear();
    
    if(biomes)
        delete []biomes;
    biomes = NULL;
    if(secondPoint)
        delete secondPoint;
    secondPoint = NULL;
    if(firstPoint)
        delete firstPoint;
    firstPoint = NULL;

//Leak?
    if(entities)
		delete entities;
	entities = NULL;
	
    if(tileEntities)
		delete tileEntities;
	tileEntities = NULL;
	
	entityMap.clear();
    entities = new MCListNode;
	entities->SetName((char*)"Entities");
	entities->SetListType(TAG_COMPOUND);
    
	tileEntityMap.clear();
	tileEntities = new MCListNode;
	tileEntities->SetName((char*)"TileEntities");
	tileEntities->SetListType(TAG_COMPOUND);
	
	sceneX=0;
    sceneY=0;
    sceneZ=0;
    numBlocks=0;
}



void GetVariantValues(std::string variantKey, MCKeyValuePair &variantPairs)
{
    std::vector<std::string> params;
    params = MCSplitStringSTD(variantKey, ',');
    
    for(size_t i=0;i<params.size();i++)
    {
        std::vector<std::string> values;
        values = MCSplitStringSTD(params[i], '=');
        if(values.size() > 1)
            variantPairs[values[0]] = values[1];
    }
}

void MCSchematic::GetVairantPairsFromMultipart(std::string multipartString, MCKeyValuePair & variantPairs)
{
    rapidjson::StringStream is(multipartString.c_str());
    rapidjson::Document jsonDocument;
    jsonDocument.ParseStream<0>(is);
    if(jsonDocument.HasMember("multipart"))
    {
        const rapidjson::Value& multiparts = jsonDocument["multipart"];	// Using a reference for consecutive access is handy and faster.
        
        
        for (rapidjson::SizeType i = 0; i < multiparts.Size(); i++)
        {
            const rapidjson::Value& onePart = multiparts[i];	// Using a reference for consecutive access is handy and faster.
            
            if(onePart.HasMember("when"))
            {
                const rapidjson::Value& whenValue = onePart["when"];
                
                if(whenValue.HasMember("OR"))
                {
                    const rapidjson::Value& orValue = whenValue["OR"];
                    for(int j=0;j<(int)orValue.Size();j++)
                    {
                        MCKeyValuePair tempKeyValues;
                        for (rapidjson::Value::ConstMemberIterator itr = whenValue.MemberBegin(); itr != whenValue.MemberEnd(); ++itr)
                        {
                            if(variantPairs.find(itr->name.GetString()) == variantPairs.end())
                            {
                                tempKeyValues[itr->name.GetString()] = itr->value.GetType();
                            }
                        }
                    }
                }
                else
                {
                    for (rapidjson::Value::ConstMemberIterator itr = whenValue.MemberBegin(); itr != whenValue.MemberEnd(); ++itr)
                    {
                        if(variantPairs.find(itr->name.GetString()) == variantPairs.end())
                        {
                            variantPairs[itr->name.GetString()] = itr->value.GetType();
                        }
                    }
                }
            }
            
            if(!onePart.HasMember("apply"))
                continue;
            
            //Not sure there's anything to do...?
            
            
        }
    }
}

std::string MCSchematic::GetVariantPairs(std::string blockID, int dataValue, MCKeyValuePair & variantPairs)
{
    std::string dataValueString = std::to_string(dataValue);
    std::string lookUpstring = blockID;
	
    std::string variantKey = GetCraftMasterBlocks()->GetVariantKey(lookUpstring);
    
    size_t equalsLocation = variantKey.find_first_of("=");
    if(equalsLocation != -1)
    {
        std::string firstKey = variantKey.substr(0,equalsLocation);
        if(firstKey == "multipart")
        {
            
            std::string fullString = variantKey.substr(equalsLocation+1);
            size_t colonLocation = fullString.find_first_of(":");
            std::string multipartString = urlDecode(fullString.substr(0,colonLocation));
            
            //Fill in the pairs from the when statements
            //GetVairantPairsFromMultipart(multipartString,variantPairs);
            
            return multipartString;
        }
    }
    
    
    if(variantKey == "Unknown Block")
    {
        dataValueString = std::to_string(0);
        variantKey = GetCraftMasterBlocks()->GetVariantKey(lookUpstring);
    }
    
    if(variantKey == "Unknown Block")
        variantKey = "normal";
        
    GetVariantValues(variantKey, variantPairs);
    
    return variantKey;
}

std::string MCSchematic::ConstructVariantKey(MCKeyValuePair &variantPairs)
{
    
    std::string variantKey;
    
    bool firstEntry = true;
    typedef MCKeyValuePair::iterator it_type;
    
    for(it_type iterator = variantPairs.begin(); iterator != variantPairs.end(); iterator++)
    {
        if(!firstEntry)
            variantKey += ",";
        
        variantKey += iterator->first;
        variantKey += "=";
        variantKey += iterator->second;
        firstEntry = false;
    }
    return variantKey;
    
}

void MCSchematic::AdjustVariantsForStairNeighbors(std::string JSONFile,
                                            std::string blockID,
                                            int ,//dataValue,
                                            std::vector<std::string> blockArrayi,
                                            unsigned char *dataArrayi,
                                            int outerIndexToCheck,
                                            int innerIndexToCheck,
                                            std::string directionCheckRight,
                                            std::string directionCheckLeft,
                                            MCKeyValuePair &variantPairs)
{
    MCKeyValuePair variantPairs2;
    //if(outerIndexToCheck < sizeof(dataArray))
    {
        int dataValueOuter = dataArrayi[outerIndexToCheck];
        if(blockID == blockArrayi[outerIndexToCheck])
        {
            GetVariantPairs(blockID, dataValueOuter, variantPairs2);
            if(variantPairs2["facing"].find(directionCheckRight) != std::string::npos)
            {
                variantPairs["shape"] = "outer_right";
            }
            if(variantPairs2["facing"].find(directionCheckLeft) != std::string::npos)
            {
                variantPairs["shape"] = "outer_left";
            }
        }
    }
    //if(innerIndexToCheck < sizeof(dataArray))
    {
        int dataValueInner = dataArrayi[innerIndexToCheck];
        if(blockID == blockArrayi[innerIndexToCheck])
        {
            GetVariantPairs(blockID, dataValueInner, variantPairs2);
            if(variantPairs2["facing"].find(directionCheckRight) != std::string::npos)
            {
                variantPairs["shape"] = "inner_right";
            }
            if(variantPairs2["facing"].find(directionCheckLeft) != std::string::npos)
            {
                variantPairs["shape"] = "inner_left";
            }
        }
    }
}

std::string     MCSchematic::GetDimensionsString()
{
    std::string dimensionsString;
    char dimensions[256];
    sprintf(dimensions,",%d,%d,%d",sceneX,sceneY,sceneZ);
    dimensionsString = dimensions;
    return dimensionsString;
}

void    MCSchematic::GetDimensions(int &X,int &Y,int &Z)
{
    X = sceneX;
    Y = sceneY;
    Z = sceneZ;
    
}

void    MCSchematic::SetBlockAndDataValue(int blockIndex,std::string blockName,unsigned char dataValue)
{
    dataArray[blockIndex] = dataValue;
    blockArray[blockIndex] = blockName;
}

void    MCSchematic::GetBlockAndDataValue(int blockIndex,std::string &blockName,unsigned char &dataValue)
{
    dataValue = dataArray[blockIndex];
    blockName = blockArray[blockIndex];
}
void    MCSchematic::AllocateSchematic(int x,int y,int z)
{
    FreeSchematicMemory();
    sceneX = x;
    sceneY = y;
    sceneZ = z;
    numBlocks = sceneX*sceneY*sceneZ;
    
    blockArray.clear();
    dataArray = new unsigned char[numBlocks];
    biomes = new char[sceneX*sceneZ];
    
    memset(dataArray, 0 , numBlocks);
    memset(biomes, 2 , sceneX*sceneZ);
    
}
class MCBlockInstance{
public:
	MCBlockInstance(MCBlock*block,MC3DIntPoint location) {fBlockPtr = block; fLocation = location;}
	~MCBlockInstance() {}
    MCBlock     *fBlockPtr;
    MC3DIntPoint fLocation;
};

void    MCSchematic::CreateFromCPC(std::string cpcPath)
{
#if 0
    if(cpcPath[0] == '.')
    {
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
        wwwPath += cpcPath.substr(2);
        cpcPath = wwwPath;
    }
    
    FILE *regionFile = fopen(cpcPath.c_str(), "rb");
	if(!regionFile)
        return;
	
	fseek(regionFile,0,SEEK_END);
	size_t			fileSize = ftell(regionFile);
	fseek(regionFile,0,SEEK_SET);

	char			*fileData = (char*)malloc(fileSize);
	if(!fileData)
		return;

	fread(fileData,fileSize,1,regionFile);
	fclose(regionFile);
    

    std::istringstream ss(fileData);
    std::string line;
    
    std::vector<MCBlockInstance> schematicBlockList;
    MC3DIntBBox bbox;
    bbox.min.x=99990;
    bbox.min.y=99990;
    bbox.min.z=99990;
    
    bbox.max.x=-99990;
    bbox.max.y=-99990;
    bbox.max.z=-99990;
	
	//CraftMasterPaletteList	&palette =
	GetCraftMaster3D()->GetPaletteListFromCurrent3DAsset();
	
    while(std::getline(ss, line, '\n')) {
        MC3DIntPoint location;
        float r,g,b,a;
        if(strlen(line.c_str()) == 0 || line.c_str()[0] == '#')
            continue;
        //v 20 44 -20 0.31 0.8 0.239 1
        sscanf(line.c_str(),"v %d %d %d %f %f %f %f",&location.x,&location.y,&location.z,&r,&g,&b,&a);
        MCColor24 blockColor;
        blockColor.red=(int)lround(r*255.0f);
        blockColor.green=(int)lround(g*255.0f);
        blockColor.blue=(int)lround(b*255.0f);
		
		//blockColor;
		std::string colorString;
		GetColorString(blockColor, colorString);
        MCBlock *nearestBlock = GetCraftMasterBlocks()->FindBlockByColor(colorString);
        MCBlockInstance blockInstance(nearestBlock,location);
        schematicBlockList.push_back(blockInstance);
        
        if(location.x < bbox.min.x) bbox.min.x = location.x;
        if(location.y < bbox.min.y) bbox.min.y = location.y;
        if(location.z < bbox.min.z) bbox.min.z = location.z;
        
        if(location.x > bbox.max.x) bbox.max.x = location.x;
        if(location.y > bbox.max.y) bbox.max.y = location.y;
        if(location.z > bbox.max.z) bbox.max.z = location.z;
    }
    
    
    short height = bbox.max.y - bbox.min.y + 1;
    short length = bbox.max.z - bbox.min.z + 1;
    short width = bbox.max.x - bbox.min.x + 1;
    
    sceneX = width;
    sceneY = height;
    sceneZ = length;
    numBlocks = length*width*height;
    numData = length*width*height;
    numEntities = 0;
    numTileEntities = 0;
    
    AllocateSchematic(width,height,length);
    
    
	for(int i=0; i< (int)schematicBlockList.size();i++)
    {
        int blockIndex = (schematicBlockList[i].fLocation.x-bbox.min.x) + (schematicBlockList[i].fLocation.z-bbox.min.z) * sceneX + (schematicBlockList[i].fLocation.y-bbox.min.y)*sceneX*sceneZ;
        if(schematicBlockList[i].fBlockPtr)
        {
            blockArray[blockIndex] = schematicBlockList[i].fBlockPtr->GetBlockID();
            dataArray[blockIndex] = schematicBlockList[i].fBlockPtr->GetBlockData();
        }
    }
#endif
}

int     MCSchematic::LoadStructure(std::string path)
{
	if(path[0] == '.')
    {
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
        wwwPath += path.substr(2);
        path = wwwPath;
    }
	
	std::string testPath=path.substr(0,path.size()-4) + " (0,0,0).nbt";
	if(FileExists(testPath))
    {
		return 0;
	}

    
    FILE *schematicFile = fopen(path.c_str(), "rb");
	if(!schematicFile)
        return 0;
	
	fseek(schematicFile,0,SEEK_END);
	size_t			fileSize = ftell(schematicFile);
	fseek(schematicFile,0,SEEK_SET);

	char			*fileData = (char*)malloc(fileSize);
	if(!fileData)
		return 0;

	fread(fileData,fileSize,1,schematicFile);
	fclose(schematicFile);

    fStructureNodeMap.clear();
	fStructureNodeList.clear();
	
    LoadNBTFromMemory(fileData, fileSize, fStructureNodeMap, fStructureNodeList);
	
	MCNodeList &sizeNode = ((MCListNode*)fStructureNodeMap["size"])->GetValue();
    int width = ((MCIntNode*)sizeNode[0])->GetValue();
    int height = ((MCIntNode*)sizeNode[1])->GetValue();
    int length = ((MCIntNode*)sizeNode[2])->GetValue();
	
	AllocateSchematic(width,height,length);
	
    sceneX = width;
    sceneY = height;
    sceneZ = length;
    numBlocks = length*width*height;
	
	MCNodeList &blockList = ((MCListNode*)fStructureNodeMap["blocks"])->GetValue();
	MCNodeList &paletteList = ((MCListNode*)fStructureNodeMap["palette"])->GetValue();
//	MCNodeList &entitiesList = ((MCListNode*)nodeMap["entities"])->GetValue();


	for(int i=0;i<blockList.size();i++)
	{
		MCNodeMap &block = ((MCListNode*)blockList[i])->GetNodeMap();
		int paletteIndex = ((MCIntNode*)block["state"])->GetValue();
		
		MCNodeMap &palette = ((MCListNode*)paletteList[paletteIndex])->GetNodeMap();
		std::string minecraftID = ((MCStringNode*)palette["Name"])->GetValue();
		int dataValue=0;

		MCBlock *blockPtr = NULL;
		
		//determine data value from palette properties
		if(palette.find("Properties") != palette.end())
		{
			MCNodeMap &properties = ((MCListNode*)palette["Properties"])->GetNodeMap();
			
			blockPtr = GetCraftMasterBlocks()->FindBlockWithProperties(properties, minecraftID,dataValue);

		
		}
		else
		{
			std::string key = minecraftID + std::to_string(dataValue);
			blockPtr = GetCraftMasterBlocks()->FindBlockWithKey(key);
//			dataValue = blockPtr->GetBlockData();
            
		}
		
		MCNodeList &pos = ((MCListNode*)block["pos"])->GetValue();
		int x = ((MCIntNode*)pos[0])->GetValue();
		int y = ((MCIntNode*)pos[1])->GetValue();
		int z = ((MCIntNode*)pos[2])->GetValue();
		int blockIndex = x + z*sceneX + y*sceneX*sceneZ;
		blockArray[blockIndex] = blockPtr->GetBlockName();
		dataArray[blockIndex] = dataValue;
		
		if(block.find("nbt") != block.end())
		{
			MCCompoundNode *tileEntity = (MCCompoundNode*)block["nbt"]->Copy();
			
			MCIntNode *xNode = new MCIntNode;
			xNode->SetName("x");
			xNode->SetValue(x);
			tileEntity->GetValue().push_back(xNode);
			tileEntity->GetNodeMap()["x"] = xNode;
			
			MCIntNode *yNode = new MCIntNode;
			yNode->SetName("y");
			yNode->SetValue(y);
			tileEntity->GetValue().push_back(yNode);
			tileEntity->GetNodeMap()["y"] = yNode;
			
			
			MCIntNode *zNode = new MCIntNode;
			zNode->SetName("z");
			zNode->SetValue(z);
			tileEntity->GetValue().push_back(zNode);
			tileEntity->GetNodeMap()["z"] = zNode;
			
			AddTileEntity((MCCompoundNode*)tileEntity);
			
		}
	}
	
	
    numData = numBlocks;

	return 1;
}

bool BlockSorter (MCNode* i,MCNode* j)
{
	MCNodeMap &list1=((MCCompoundNode*)i)->GetNodeMap();
	MCIntNode *valueNode1=(MCIntNode*)list1["state"];
	int value1 = valueNode1->GetValue();
	
	MCNodeMap &list2=((MCCompoundNode*)j)->GetNodeMap();
	MCIntNode *valueNode2=(MCIntNode*)list2["state"];
	int value2 = valueNode2->GetValue();
	
	if(value1 < value2)
		return true;
	if(value2 < value1)
		return false;
	
	MCListNode *pos1Node=(MCListNode*)list1["pos"];
	MCIntNode *x1Node=(MCIntNode*)pos1Node->GetValue()[0];
	int x1 = x1Node->GetValue();
	MCIntNode *y1Node=(MCIntNode*)pos1Node->GetValue()[1];
	int y1 = y1Node->GetValue();
	MCIntNode *z1Node=(MCIntNode*)pos1Node->GetValue()[2];
	int z1 = z1Node->GetValue();
	
	MCListNode *pos2Node=(MCListNode*)list2["pos"];
	MCIntNode *x2Node=(MCIntNode*)pos2Node->GetValue()[0];
	int x2 = x2Node->GetValue();
	MCIntNode *y2Node=(MCIntNode*)pos2Node->GetValue()[1];
	int y2 = y2Node->GetValue();
	MCIntNode *z2Node=(MCIntNode*)pos2Node->GetValue()[2];
	int z2 = z2Node->GetValue();
	
	if(z1<z2)
		return true;
	if(z2<z1)
		return false;
	
	if(y1<y2)
		return true;
	if(y2<y1)
		return false;

	if(x1<x2)
		return true;
	if(x2<x1)
		return false;
	
	return false;
}
bool BlockSorterMCBlock (MCBlock *i,MCBlock *j)
{
	if(i->GetBlockName() < j->GetBlockName())
		return true;
	
	return false;
}

int		MCSchematic::SaveStructure(std::string path, std::string &commandString, int rotation)
{
	GetCraftMaster3D()->Read3DJSON();
	if(rotation == -1)
		rotation = GetCraftMaster3D()->GetCurrentModelRotation();
//		rotation = (360-GetCraftMaster3D()->GetCurrentModelRotation())%360;
	
	int chunkSize = 30;
	
	MC3DIntPoint size = {0,0,0};
	MC3DIntPoint offset = {0,0,0};
	
	int extensionDotIndex = (int)path.find_last_of(".");
	int lastSlashIndex = (int)path.find_last_of("\\/")+1;
	std::string fileName = path.substr(lastSlashIndex,extensionDotIndex - lastSlashIndex);
	std::string structureName = fileName;
	commandString = fileName;
	
	if(sceneX <= chunkSize && sceneY <= chunkSize && sceneZ < chunkSize && rotation == 0)
	{
		size.x = sceneX;
		size.y = sceneY;
		size.z = sceneZ;
		std::shared_ptr<MCStructure> ***structureGridEmpty=NULL;
		return SaveStructureChunk(path,offset,size,structureGridEmpty,"");
	}
	
	fLastOffset.x=-1;
	fLastOffset.y=0;
	fLastOffset.z=0;
	
	int numX = sceneX/chunkSize;
	if(sceneX%chunkSize) numX++;
	int numY = sceneY/chunkSize;
	if(sceneY%chunkSize) numY++;
	int numZ = sceneZ/chunkSize;
	if(sceneZ%chunkSize) numZ++;
	
	std::vector< std::shared_ptr<MCStructure> > structures;
	int cx,cy,cz;
	std::shared_ptr<MCStructure> ***structureGrid=NULL;
	
	structureGrid = new std::shared_ptr<MCStructure> **[numX];
	for(cx=0;cx<numX;cx++)
	{
		structureGrid[cx] = new std::shared_ptr<MCStructure> *[numY];
		for(cy=0;cy<numY;cy++)
		{
			structureGrid[cx][cy] = new std::shared_ptr<MCStructure>[numZ];
		}
	}
	
	extensionDotIndex = (int)path.find_last_of(".");
	std::string structureBasePath = path.substr(0,extensionDotIndex);
	
	
	//First pass - define all structure blocks for placing chunks
	for(cy=0;cy<numY;cy++)
	{
		for(cz=0;cz<numZ;cz++)
		{
			for(cx=0;cx<numX;cx++)
			{
				std::string structurePath = structureBasePath;
				structurePath += " (" + std::to_string(cx);
				structurePath += "," + std::to_string(cy);
				structurePath += "," + std::to_string(cz) + ").nbt";
				
				int sizeX = sceneX-cx*chunkSize;
				if(sizeX > chunkSize) sizeX = chunkSize;
				int sizeY = sceneY-cy*chunkSize;
				if(sizeY > chunkSize) sizeY = chunkSize;
				int sizeZ = sceneZ-cz*chunkSize;
				if(sizeZ > chunkSize) sizeZ = chunkSize;
				
				extensionDotIndex = (int)structurePath.find_last_of(".");
				lastSlashIndex = (int)structurePath.find_last_of("\\/")+1;
				fileName = structurePath.substr(lastSlashIndex,extensionDotIndex-lastSlashIndex);
				
				std::shared_ptr<MCStructure> structure(new MCStructure(fileName, cx*chunkSize, cy*chunkSize, cz*chunkSize,sizeX,sizeY,sizeZ,rotation));
				
				structures.push_back(structure);
				structureGrid[cx][cy][cz] = structure;
			}
		}
	}
	
	//Second pass - save each chunk
	//Add placemnet blocks for next chunk to current chunk
	int chunkIndex = 0;
	for(chunkIndex = 0;chunkIndex < (int)structures.size();chunkIndex++)
	{
		cx = structures[chunkIndex]->x/chunkSize;
		cy = structures[chunkIndex]->y/chunkSize;
		cz = structures[chunkIndex]->z/chunkSize;
				
		std::string structurePath = structureBasePath;
		structurePath += " (" + std::to_string(cx);
		structurePath += "," + std::to_string(cy);
		structurePath += "," + std::to_string(cz) + ").nbt";

		size.x = structures[chunkIndex]->sizeX;
		size.y = structures[chunkIndex]->sizeY;
		size.z = structures[chunkIndex]->sizeZ;
		
		
		offset.x = structures[chunkIndex]->x;
		offset.y = structures[chunkIndex]->y;
		offset.z = structures[chunkIndex]->z;
				
		if(!SaveStructureChunk(structurePath, offset, size, structureGrid,""))
			return 0;
		
	}

	fLastOffset.x=-1;
	fLastOffset.y=0;
	fLastOffset.z=0;
	offset.x = 0;
	offset.y = 0;
	offset.z = 0;
	size.x = 0;
	size.y = 0;
	size.z = 0;
	
	std::string structureRotatedPath = structureBasePath + " Rotated.nbt";
	SaveStructureChunk(structureRotatedPath, offset, size, structureGrid,"");
	

	//Create one more structure with an auto-firing command block in it to fire the command:
	const char* const rotationStrings[] = {"NONE", "CLOCKWISE_90", "CLOCKWISE_180", "COUNTERCLOCKWISE_90"};
	int rotationIndex = rotation/90;
	
	std::string command = "/setblock ~ ~ ~ structure_block 1 replace {rotation:\"";
	command += rotationStrings[rotationIndex];
	command += "\",showboundingbox:1b,mode:\"LOAD\",name:\"";
	command += structureName + " Rotated";
	command += "\"}";


	//TODO Make structure proper size to indicate direction placement will go
	fLastOffset.x=-1;
	fLastOffset.y=0;
	fLastOffset.z=0;
	size.x = 1;
	size.y = 1;
	size.z = 1;
	
	//Signal SaveStructureChunk that it needs to generate a block at 0,0,0 with the above command by passsing in command
	SaveStructureChunk(path, offset, size, structureGrid,command);

	for(cx=0;cx<numX;cx++)
	{
		for(cy=0;cy<numY;cy++)
		{
			delete []structureGrid[cx][cy];
		}
		delete []structureGrid[cx];
		
	}
	delete []structureGrid;
	
	return 1;
}

int     MCSchematic::SaveStructureChunk(std::string path, MC3DIntPoint offset,MC3DIntPoint size, std::shared_ptr<MCStructure> ***structureGrid, std::string command)
{
    if(path[0] == '.')
    {
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
        wwwPath += path.substr(2);
        path = wwwPath;
    }

	
	int chunkSize = 30;

	MC3DIntPoint currentChunk;
	currentChunk.x = offset.x/chunkSize;
	currentChunk.y = offset.y/chunkSize;
	currentChunk.z = offset.z/chunkSize;
	
	MC3DIntPoint numChunks;
	numChunks.x = sceneX/chunkSize;
	if(sceneX%chunkSize) numChunks.x++;
	numChunks.y = sceneY/chunkSize;
	if(sceneY%chunkSize) numChunks.y++;
	numChunks.z = sceneZ/chunkSize;
	if(sceneZ%chunkSize) numChunks.z++;
	
	int sizeX = size.x;
	int sizeY = size.y;
	int sizeZ = size.z;
	
	std::shared_ptr<MCStructure> neighbors[3];
	
	if(structureGrid)
	{

		//Add row for the structure block to place the neighbor
		if(currentChunk.z+1 < numChunks.z && sizeZ && currentChunk.x == 0)
		{
			neighbors[2] = structureGrid[currentChunk.x][currentChunk.y][currentChunk.z+1];
			sizeZ++;
		}
		
		if(currentChunk.y+1 < numChunks.y && sizeY)
		{
			neighbors[1] = structureGrid[currentChunk.x][currentChunk.y+1][currentChunk.z];
			sizeY++;
		}
		
		if(currentChunk.x+1 < numChunks.x && sizeX)
		{
			neighbors[0] = structureGrid[currentChunk.x+1][currentChunk.y][currentChunk.z];
			sizeX++;
		}
		
		if(!sizeX && !sizeY && !sizeZ)
		{
			neighbors[0] = structureGrid[currentChunk.x][currentChunk.y][currentChunk.z];
		}
		
		//Make sure we have enough room for the structure blocks
		if(sizeX < 2) sizeX = 2;
		if(command == "")
		{
			if(sizeY < 2) sizeY = 2;
			if(sizeZ < 2) sizeZ = 2;
		}
	}
	
	std::string tempPath = path + ".temp.nbt";
    FILE *file = fopen(tempPath.c_str(), "wb");
	if(!file)
        return 0;
	
	//Size node
	MCListNode *sizeNode = new MCListNode;
	sizeNode->SetName("size");
	sizeNode->SetListType(TAG_INT);
	std::vector<MCNode*>  sceneSizeArray;
	MCIntNode *xNode=new MCIntNode();
	xNode->SetValue(sizeX);
	sceneSizeArray.push_back(xNode);
	MCIntNode *yNode=new MCIntNode();
	yNode->SetValue(sizeY);
	sceneSizeArray.push_back(yNode);
	MCIntNode *zNode=new MCIntNode();
	zNode->SetValue(sizeZ);
	sceneSizeArray.push_back(zNode);
	sizeNode->SetValue(sceneSizeArray);
	
	MCListNode *palettesNode = new MCListNode;
	palettesNode->SetName("palette");
	palettesNode->SetListType(TAG_COMPOUND);
	std::vector<MCNode*>  palettesNodeArray;
	
	
	MCListNode *blocksNode = new MCListNode;
	blocksNode->SetName("blocks");
	blocksNode->SetListType(TAG_COMPOUND);
	std::vector<MCNode*>  blocksNodeArray;
	std::map<std::string,MCNode*> paletteMap;
	std::map<std::string,int> paletteIndexMap;
	//First pass = gather up the materials (palette)
	
	
	short height = sizeY;
	short length = sizeZ;
	short width = sizeX;
	int x,y,z;
	std::shared_ptr<MCStructure> placementStructure;
	for(z=offset.z;z<offset.z+length;z++)
	{
		for(y=offset.y;y<offset.y+height;y++)
		{
			for(x=offset.x;x<offset.x+width;x++)
			{
				placementStructure.reset();
				std::string JSONFile("NOTFOUND.json");
				std::string minecraftID("");
				std::string variantKey;
				
				std::string blockID;
				int dataValue = 0;
				
				MCBlock *blockPtr = NULL;
				
				bool placingNextChunk = false;
				if(command != "" && (x == 0 || x== 1) && y == 0 && z == 0)
				{
					//Command block
					dataValue = 0;
					//blockID = 210;
					variantKey = "conditional=false,facing=north";
					
					blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,dataValue);
					if(blockPtr)
					{
						JSONFile = blockPtr->GetBlockTemplate();
						minecraftID = blockPtr->GetMinecraftID();
					}
					placingNextChunk = true;
				}
				else
				{
					//Check for neighbors
					for(int n=0;n<3;n++)
					{
						MC3DIntPoint redstoneOffset = {0,0,0};
						if(n == 0) redstoneOffset.z=1;
						if(n == 1) redstoneOffset.z=1;
						if(n == 2) redstoneOffset.x=1;
						
						if(neighbors[n].get() && (
							(n==0 && x == neighbors[n]->x) ||
							(n==1 && y == neighbors[n]->y) ||
							(n==2 && z == neighbors[n]->z)
							) )
						{
					
							placingNextChunk = true;
							
							if(x == neighbors[n]->x &&
								y == neighbors[n]->y &&
								z == neighbors[n]->z)
							{
								//Structure block
								dataValue = 1;//LOAD
								//blockID = 255;
								variantKey = "mode=load";
								placementStructure = neighbors[n];
								
							}
							else if(x == neighbors[n]->x+redstoneOffset.x &&
								y == neighbors[n]->y+redstoneOffset.y &&
								z == neighbors[n]->z+redstoneOffset.z)
							{
								//Command block
								dataValue = 0;
								//blockID = 210;
								if(n == 2)
									variantKey = "conditional=false,facing=west";
								else
									variantKey = "conditional=false,facing=north";
								
							}

							blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,dataValue);
							if(blockPtr)
							{
								JSONFile = blockPtr->GetBlockTemplate();
								minecraftID = blockPtr->GetMinecraftID();
							}
						}
					}
				}
				
				if(!placingNextChunk)
				{
					int blockIndex = x + z*sceneX + y*sceneX*sceneZ;

					blockID = blockArray[blockIndex];
					dataValue = dataArray[blockIndex];
					blockPtr = GetJSONAndVariant(x,y,z,blockIndex,blockID,dataValue, JSONFile, variantKey, minecraftID);
				
				}
				

				if(blockPtr)
				{
					std::string paletteKey = blockPtr->GetMinecraftID()+variantKey+std::to_string(dataValue);
					if(paletteMap.find(paletteKey) == paletteMap.end())
					{
					
						MCCompoundNode *paletteNode = new MCCompoundNode;
						
						std::vector<MCNode*>  paletteNodeEntries;
						
						//Name
						MCStringNode *nameNode=new MCStringNode();
						nameNode->SetName("Name");
						
						std::string blockName = blockPtr->GetMinecraftID();
						nameNode->SetValue(blockName);
						paletteNodeEntries.push_back(nameNode);
						
						//Properties
						MCKeyValuePair variantPairs;
						GetVariantValues(variantKey, variantPairs);
						
						if(variantPairs.size())
						{
							MCCompoundNode *propertiesNode=new MCCompoundNode();
							propertiesNode->SetName("Properties");
							std::vector<MCNode*>  propertiesNodeEntries;
						
							typedef std::map<std::string, std::string>::iterator it_variantPairs;
//							int i=0;
							for(it_variantPairs iterator = variantPairs.begin(); iterator != variantPairs.end(); iterator++)
							{
								
								MCStringNode *oneVariant=new MCStringNode();
								oneVariant->SetName((char*)iterator->first.c_str());
								oneVariant->SetValue((char*)iterator->second.c_str());
								
								propertiesNodeEntries.push_back(oneVariant);
							}
							
							
							propertiesNode->SetValue(propertiesNodeEntries);
							paletteNodeEntries.push_back(propertiesNode);
						}
						
						paletteNode->SetValue(paletteNodeEntries);
						
						paletteMap[paletteKey] = paletteNode;
					}
				}
			}
		}
	}
	
	//Fill in index map and set the palette node's contents
	int blockCount;
	blockCount = 0;
	typedef std::map<std::string, MCNode*>::iterator it_palettes;
//	int i=0;
	for(it_palettes iterator = paletteMap.begin(); iterator != paletteMap.end(); iterator++)
	{
		palettesNodeArray.push_back(iterator->second);
		paletteIndexMap[iterator->first] = blockCount++;
	}
	palettesNode->SetValue(palettesNodeArray);
	
	//Generate blocks list using palette index map
	MCCommand tempCommand("/setblock ~ ~ ~ minecraft:redstone_block 0 replace");
	MCCommand passedCommand(command);
	
	for(z=offset.z;z<offset.z+length;z++)
	{
		for(y=offset.y;y<offset.y+height;y++)
		{
			for(x=offset.x;x<offset.x+width;x++)
			{
				placementStructure.reset();
				std::string JSONFile("NOTFOUND.json");
				std::string minecraftID("");
				std::string variantKey;
				
				std::string blockID;
				int dataValue = 0;
				
				MCBlock *blockPtr = NULL;
				
				bool placingNextChunk = false;
				
				if(command != "" && (x == 0 || x== 1) && y == 0 && z == 0)
				{
					
					//Command block
					dataValue = 0;
					blockID = "minecraft:repeating_command_block";
					variantKey = "conditional=false,facing=north";
					
					
					blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,dataValue);
					if(blockPtr)
					{
						JSONFile = blockPtr->GetBlockTemplate();
						minecraftID = blockPtr->GetMinecraftID();
					}
					placingNextChunk = true;
					
				}
				else
				{
					//Check for neighbors
					for(int n=0;n<3;n++)
					{
						MC3DIntPoint redstoneOffset = {0,0,0};
						if(n == 0) redstoneOffset.z=1;
						if(n == 1) redstoneOffset.z=1;
						if(n == 2) redstoneOffset.x=1;
						
						if(neighbors[n].get() && (
							(n==0 && x == neighbors[n]->x) ||
							(n==1 && y == neighbors[n]->y) ||
							(n==2 && z == neighbors[n]->z)
							) )
						{
					
							placingNextChunk = true;
							
							if(x == neighbors[n]->x &&
								y == neighbors[n]->y &&
								z == neighbors[n]->z)
							{
								//Structure block
								dataValue = 1;//LOAD
								//blockID = 255;
								variantKey = "mode=load";
								placementStructure = neighbors[n];
								
							}
							else if(x == neighbors[n]->x+redstoneOffset.x &&
								y == neighbors[n]->y+redstoneOffset.y &&
								z == neighbors[n]->z+redstoneOffset.z)
							{
								//Command block
								dataValue = 0;
								//blockID = 210;
								if(n == 2)
									variantKey = "conditional=false,facing=west";
								else
									variantKey = "conditional=false,facing=north";
							}

							blockPtr = GetCraftMasterBlocks()->FindBlockWithKey(blockID);
							if(blockPtr)
							{
								JSONFile = blockPtr->GetBlockTemplate();
								minecraftID = blockPtr->GetMinecraftID();
							}
						}
					}
				}
				
				if(!placingNextChunk)
				{
					int blockIndex = x + z*sceneX + y*sceneX*sceneZ;

					blockID = blockArray[blockIndex];
					dataValue = dataArray[blockIndex];
					blockPtr = GetJSONAndVariant(x,y,z,blockIndex,blockID,dataValue, JSONFile, variantKey, minecraftID);
				
				}
				
				
				if(blockPtr)
				{
					std::string paletteKey = blockPtr->GetMinecraftID()+variantKey+std::to_string(dataValue);
					MCCompoundNode *blockNode = new MCCompoundNode;
					
					std::vector<MCNode*>  blockNodeEntries;
					
					//state
					MCIntNode *stateNode=new MCIntNode();
					stateNode->SetName("state");
					stateNode->SetValue(paletteIndexMap[paletteKey]);
					blockNodeEntries.push_back(stateNode);
					
					//pos node
					int relativeX = x-offset.x;
					int relativeY = y-offset.y;
					int relativeZ = z-offset.z;
					
					
					MCListNode *posNode = new MCListNode;
					posNode->SetName("pos");
					posNode->SetListType(TAG_INT);
					std::vector<MCNode*>  posNodeSizeArray;
					MCIntNode *xPosNode=new MCIntNode();
					xPosNode->SetValue(relativeX);
					posNodeSizeArray.push_back(xPosNode);
					MCIntNode *yPosNode=new MCIntNode();
					yPosNode->SetValue(relativeY);
					posNodeSizeArray.push_back(yPosNode);
					MCIntNode *zPosNode=new MCIntNode();
					zPosNode->SetValue(relativeZ);
					posNodeSizeArray.push_back(zPosNode);
					posNode->SetValue(posNodeSizeArray);
					blockNodeEntries.push_back(posNode);
					
					std::string mapKey = std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z);
                    if(blockPtr->GetMinecraftID().find("command_block")  != std::string::npos || placementStructure.get() || tileEntityMap.find(mapKey) != tileEntityMap.end())
					{
						//Add nbt = tile entities (Need to remove x,y,z)
						MCCompoundNode *nbtNode = new MCCompoundNode;
						MCNodeList nbtNodes;
						
						nbtNode->SetName("nbt");
						nbtNode->SetListType(TAG_COMPOUND);
						
						MCNodeList entityNodes;
						
						if(placementStructure.get())
						{
							entityNodes = placementStructure->GetNodeList();
						}
						else if(blockPtr->GetMinecraftID().find("command_block") != std::string::npos)//repeating command block
						{
							if(command == "" || x != 0)
								entityNodes = tempCommand.GetNodeList(); //redstone
							else
								entityNodes = passedCommand.GetNodeList(); //rotate structure command
							
						}
						else
						{
							MCCompoundNode *entitiesFromMap = (MCCompoundNode*)tileEntityMap[mapKey];
							entityNodes = entitiesFromMap->GetValue();
						}
						
						//Loop through tile entities
						for(size_t i=0;i<entityNodes.size();i++)
						{
							if(entityNodes[i]->GetName() != "x" &&
								entityNodes[i]->GetName() != "y" &&
								entityNodes[i]->GetName() != "z")
							{
								nbtNodes.push_back(entityNodes[i]->Copy());
							}
						}
						
						nbtNode->SetValue(nbtNodes);
						
						blockNodeEntries.push_back(nbtNode);
					}
					
					blockNode->SetValue(blockNodeEntries);
					blocksNodeArray.push_back(blockNode);
					
				}
			}
		}
	}
	
	std::sort (blocksNodeArray.begin(), blocksNodeArray.end(), BlockSorter);
	
	blocksNode->SetValue(blocksNodeArray);
	
    WriteNBTCompoundBegin(file, "");
		sizeNode->WriteNode(file);
	
		WriteNBTBeginList(file, "entities",TAG_COMPOUND,0);
		WriteNBTEndList(file);
	
		blocksNode->WriteNode(file);
//	
//		WriteNBTString(file, "author", GetCraftMasterServers()->GetCurrentUserDisplayName().c_str());
//	
		palettesNode->WriteNode(file);
	
		WriteNBTInt(file, "version", 1);
	
	
    WriteNBTCompoundEnd(file);
	fclose(file);

	//delete blocksNode;
	//delete palettesNode;
	
	if(!file)
        return 0;
	
	
	FILE *destFile = fopen(path.c_str(), "wb");
	GZIPFile(tempPath.c_str(),destFile,STRAT_GZIP);
	fflush(destFile);
	fclose(destFile);
	
	remove(tempPath.c_str());

	return 1;
}

int     MCSchematic::SaveOBJ(std::string path)
{
	
	ResolvePath(path);
	
	std::string inputFileNameWExt = path.substr(path.find_last_of("\\/") + 1);
	std::string inputFileName = inputFileNameWExt.substr(0,inputFileNameWExt.find_last_of("."));
	std::string extension = path.substr(path.find_last_of(".")+1);
	
	
	FILE *f = fopen(path.c_str(),"wb");
	if(!f)
		return 0;
	
	fprintf(f,"#Created By CraftMaster\r\nmtllib %s.mtl\n",inputFileNameWExt.c_str());
	int x,y,z;
    
    short height = sceneY;
    short length = sceneZ;
    short width = sceneX;
    
    //Collapse Y
	std::vector<std::string> materialNames;
	std::vector<MCColor24> materialColors;
	std::vector<MCBlock*>  blocksArray;
	
	int blockCount=0;
    for(z=0;z<length;z++)
    {
		for(y=0;y<height;y++)
		{
			for(x=0;x<width;x++)
			{
				MC3DIntPoint blockLocation;
				blockLocation.x=x;
                blockLocation.y=y;
                blockLocation.z=z;
				
				int blockIndex = x + z*sceneX + y*sceneX*sceneZ;

                std::string blockID = blockArray[blockIndex];
                int dataValue = dataArray[blockIndex];
				
				std::string JSONFile("NOTFOUND.json");
                std::string minecraftID("");
                std::string variantKey;
                
                 MCBlock *blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,dataValue);
    
				//Special case logs
//				if(blockID == 17 || blockID == 162)
//					blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,dataValue%4);
					
				if(!blockPtr)
					blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,0);
				
                if(blockPtr && blockPtr->GetBlockName().find("minecraft:air") != std::string::npos)
                {
					MCBlock *newBlock = MCBlock::CreateBlock(blockPtr->GetBlockName(),
																blockPtr->GetBlockColor(),
																blockPtr->GetBlockPath(),
																blockPtr->GetBlockIsGround(),
																blockPtr->GetBlockTemplate(),
																blockPtr->GetBlockState(),
                                                                blockPtr->GetBlockStateProperties(),
																blockPtr->GetMinecraftID(),
                                                             blockPtr->GetBlockID());
					
					blocksArray.push_back(newBlock);
					blocksArray[blocksArray.size()-1]->blockLocation = blockLocation;
					blockCount++;
				}
			}
		}
	}
	
	std::sort (blocksArray.begin(), blocksArray.end(), BlockSorterMCBlock);
	
	for(blockCount=0;blockCount<blocksArray.size();blockCount++)
	{
		//MCBlock *blockPtr = blocksArray[blockCount];
	   
		//if(blockPtr && blockPtr->GetBlockID() != 0)
		{
			
			MC3DIntPoint farPoint,blockLocation;
			blockLocation = blocksArray[blockCount]->blockLocation;
			
			farPoint.x = blockLocation.x+1;
			farPoint.y = blockLocation.y+1;
			farPoint.z = blockLocation.z+1;
			
			fprintf(f,"v  %d  %d  %d\r\n", blockLocation.x,	blockLocation.y,	blockLocation.z);
			fprintf(f,"v  %d  %d  %d\r\n", blockLocation.x,	blockLocation.y,	farPoint.z);
			fprintf(f,"v  %d  %d  %d\r\n", blockLocation.x,	farPoint.y,			blockLocation.z);
			fprintf(f,"v  %d  %d  %d\r\n", blockLocation.x,	farPoint.y,			farPoint.z);
			fprintf(f,"v  %d  %d  %d\r\n", farPoint.x,		blockLocation.y,	blockLocation.z);
			fprintf(f,"v  %d  %d  %d\r\n", farPoint.x,		blockLocation.y,	farPoint.z);
			fprintf(f,"v  %d  %d  %d\r\n", farPoint.x,		farPoint.y,			blockLocation.z);
			fprintf(f,"v  %d  %d  %d\r\n", farPoint.x,		farPoint.y,			farPoint.z);

		}
	}
	
	
	for(blockCount=0;blockCount<blocksArray.size();blockCount++)
	{
		//MCBlock *blockPtr = blocksArray[blockCount];
	   
		//if(blockPtr && blockPtr->GetBlockID() != 0)
		{
			std::string materialName = blocksArray[blockCount]->GetBlockName();
			static std::string lastMaterialName = "";
			
			if(lastMaterialName != materialName)
			{
				MCColor24 materialColor = blocksArray[blockCount]->GetBlockColor();
				fprintf(f,"usemtl %s\r\n",materialName.c_str());
				materialNames.push_back(materialName);
				materialColors.push_back(materialColor);
			}
			int faceOffset = blockCount*8;
			fprintf(f,"f  %d  %d  %d\r\n", 1+faceOffset,  7+faceOffset,  5+faceOffset);
			fprintf(f,"f  %d  %d  %d\r\n", 1+faceOffset,  3+faceOffset,  7+faceOffset);
			fprintf(f,"f  %d  %d  %d\r\n", 1+faceOffset,  4+faceOffset,  3+faceOffset);
			fprintf(f,"f  %d  %d  %d\r\n", 1+faceOffset,  2+faceOffset,  4+faceOffset);
			fprintf(f,"f  %d  %d  %d\r\n", 3+faceOffset,  8+faceOffset,  7+faceOffset);
			fprintf(f,"f  %d  %d  %d\r\n", 3+faceOffset,  4+faceOffset,  8+faceOffset);
			fprintf(f,"f  %d  %d  %d\r\n", 5+faceOffset,  7+faceOffset,  8+faceOffset);
			fprintf(f,"f  %d  %d  %d\r\n", 5+faceOffset,  8+faceOffset,  6+faceOffset);
			fprintf(f,"f  %d  %d  %d\r\n", 1+faceOffset,  5+faceOffset,  6+faceOffset);
			fprintf(f,"f  %d  %d  %d\r\n", 1+faceOffset,  6+faceOffset,  2+faceOffset);
			fprintf(f,"f  %d  %d  %d\r\n", 2+faceOffset,  6+faceOffset,  8+faceOffset);
			fprintf(f,"f  %d  %d  %d\r\n", 2+faceOffset,  8+faceOffset,  4+faceOffset);
			
			lastMaterialName = materialName;
		}
	}
	
	fflush(f);
	fclose(f);
	
	for(size_t b=0;b<blocksArray.size();b++)
	{
		delete blocksArray[b];
	}
	//Write out mtl
	std::string mtlPath = path.substr(0,path.find_last_of("."));
	mtlPath = mtlPath + ".obj.mtl";
	f = fopen(mtlPath.c_str(),"wb");
	if(!f)
		return 0;
	
	for(int i=0;i<materialNames.size();i++)
	{
		fprintf(f,"newmtl %s\r\n",materialNames[i].c_str());
		fprintf(f,"Kd %f %f %f\r\n",((float)materialColors[i].red)/255.0f,((float)materialColors[i].green)/255.0f,((float)materialColors[i].blue)/255.0f);
	}
	
	fflush(f);
	fclose(f);
	return 0;
}

MCSchematic::MCSchematic(int sx,int sy,int sz,std::string blockName)
{
	sceneX=0;
    sceneY=0;
    sceneZ=0;
    numBlocks=0;
    biomes=NULL;
    dataArray=NULL;
    blockArray.clear();
    secondPoint = NULL;
    firstPoint = NULL;
    numEntities = 0;
    numTileEntities = 0;
	entities = NULL;
	tileEntities = NULL;
	
	AllocateSchematic(sx,sy,sz);
    blockArray.push_back(blockName);
	
}
int     MCSchematic::Load(std::string path)
{
    if(path[0] == '.')
    {
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
        wwwPath += path.substr(2);
        path = wwwPath;
    }
    
    
    
    FILE *schematicFile = fopen(path.c_str(), "rb");
	if(!schematicFile)
        return 0;
	
	fseek(schematicFile,0,SEEK_END);
	size_t			fileSize = ftell(schematicFile);
	fseek(schematicFile,0,SEEK_SET);

	char			*fileData = (char*)malloc(fileSize);
	if(!fileData)
		return NULL;

	fread(fileData,fileSize,1,schematicFile);
	fclose(schematicFile);
    
    MCNodeMap nodeMap;
    MCNodeList nodeList;
    
    LoadNBTFromMemory(fileData, fileSize, nodeMap, nodeList);
    if(!nodeMap.size())
		return NULL;
    
    short height = ((MCShortNode*)nodeMap["Height"])->GetValue();
    short length = ((MCShortNode*)nodeMap["Length"])->GetValue();
    short width = ((MCShortNode*)nodeMap["Width"])->GetValue();
    
    sceneX = width;
    sceneY = height;
    sceneZ = length;
    numBlocks = length*width*height;
    
    blockArray.clear();
    dataArray = new unsigned char[numBlocks];
    
//DEPRECATED/TODO: Need to load the id, convert to name
//	memcpy(blockArray,((MCByteArrayNode*)nodeMap["Blocks"])->GetValue(),numBlocks);
	
    memcpy(dataArray,((MCByteArrayNode*)nodeMap["Data"])->GetValue(),numBlocks);
	
    biomes = new char[sceneX*sceneZ];
    memset(biomes, 2 , sceneX*sceneZ);
    
    numBlocks = (int32)((MCByteArrayNode*)nodeMap["Blocks"])->GetDataSize();
    numData = ((MCByteArrayNode*)nodeMap["Data"])->GetDataSize();
    //long numBiomes = ((MCByteArrayNode*)nodeMap["Biomes"])->GetDataSize();

    numEntities = 0;
    if(nodeMap.find("Entities") != nodeMap.end())
    {
        numEntities = (long)((MCCompoundNode*)nodeMap["Entities"])->GetNodeCount();
        MCNodeList &nodeList2=((MCListNode*)nodeMap["Entities"])->GetValue();
        //TODO: The caller had better not delete any of this stuff!
        for(int i=0;i<numEntities;i++)
            AddEntity((MCCompoundNode*)nodeList2[i]->Copy());
    }
    numTileEntities = 0;
    if(nodeMap.find("TileEntities") != nodeMap.end())
    {
        numTileEntities = (long)((MCCompoundNode*)nodeMap["TileEntities"])->GetNodeCount();
        MCNodeList &nodeList3=((MCListNode*)nodeMap["TileEntities"])->GetValue();
        //TODO: The caller had better not delete any of this stuff!
        for(int i=0;i<numTileEntities;i++)
            AddTileEntity((MCCompoundNode*)nodeList3[i]->Copy());
    }
	return 1;
}

void    MCSchematic::AddTileEntity(MCCompoundNode *tileEntityNode)
{
    //Copy the tile entities
    if(tileEntityNode)
    {
//        std::vector<MCNode*> &nodeList = tileEntityNode->GetValue();

        MCNodeMap &entityNodeMap = tileEntityNode->GetNodeMap();
        
        
        MCIntNode *xNode=(MCIntNode*)entityNodeMap["x"];
        MCIntNode *yNode=(MCIntNode*)entityNodeMap["y"];
        MCIntNode *zNode=(MCIntNode*)entityNodeMap["z"];
        if(xNode)
        {
            int x = xNode->GetValue();
            int y = yNode->GetValue();
            int z = zNode->GetValue();
			
			MCNode *tempNode = tileEntityNode->Copy();
            tileEntities->GetValue().push_back(tempNode);
            
            std::string mapKey = std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z);
            tileEntityMap[mapKey] = tempNode;
        }
		else
		{
			return;
		}
        
    }
}

void    MCSchematic::AddEntity(MCCompoundNode *entityNode)
{
    //Copy the entities
    
    
    if(entityNode)
    {
//        std::vector<MCNode*> &nodeList = entityNode->GetValue();

        MCNodeMap &entityNodeMap = entityNode->GetNodeMap();
        
        
        MCIntNode *xNode=(MCIntNode*)entityNodeMap["x"];
        MCIntNode *yNode=(MCIntNode*)entityNodeMap["y"];
        MCIntNode *zNode=(MCIntNode*)entityNodeMap["z"];
        if(xNode)
        {
            int x = xNode->GetValue();
            int y = yNode->GetValue();
            int z = zNode->GetValue();
            
            entities->GetValue().push_back(entityNode);
            
            std::string mapKey = std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z);
            entityMap[mapKey] = entityNode;
        }
		else
		{
			return;
		}
        
    }
}


MCBlock *MCSchematic::GetJSONAndVariant(int x,int y,int z,int blockIndex,std::string blockID,int dataValue, std::string &JSONFile, std::string &variantKey, std::string &minecraftID)
{

    short height = sceneY;
    short length = sceneZ;
    short width = sceneX;
    std::string blockName("Unknown");

    MCBlock *blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,dataValue);
    
//    //Special case logs
//    if(blockID == 17 || blockID == 162)
//        blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,dataValue%4);
        
    if(!blockPtr)
        blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,0);
    
    if(blockPtr)
    {
        blockName = blockPtr->GetBlockName();
        JSONFile = blockPtr->GetBlockTemplate();
        minecraftID  = blockPtr->GetMinecraftID();
    }
    
    MCKeyValuePair variantPairs;
    variantKey = GetVariantPairs(minecraftID, dataValue, variantPairs);
    
    int blockIndexNorth = blockIndex - width;
    int blockIndexSouth = blockIndex + width;
    int blockIndexWest  = blockIndex - 1;
    int blockIndexEast  = blockIndex + 1;
    int blockIndexUp    = blockIndex + width*length;
    int blockIndexDown  = blockIndex - width*length;
    
    int blockIndexNorthUp = blockIndex - width + width*length;
    int blockIndexSouthUp = blockIndex + width + width*length;
    int blockIndexWestUp  = blockIndex - 1 + width*length;
    int blockIndexEastUp  = blockIndex + 1 + width*length;
    
    int blockIndexNorthDown = blockIndex - width - width*length;
    int blockIndexSouthDown = blockIndex + width - width*length;
    int blockIndexWestDown  = blockIndex - 1 - width*length;
    int blockIndexEastDown  = blockIndex + 1 - width*length;
    
    bool updateVariantString = false;
    
    int redstonePos = (int)JSONFile.find("redstone_wire");
    if(redstonePos != std::string::npos)
    {
        variantPairs.clear();
        //if(variantPairs.find("north") != variantPairs.end())
        {
            if((z > 0 && blockID == blockArray[blockIndexNorth]) ||
                (z > 0 && y > 0 && blockID == blockArray[blockIndexNorthDown])
                )
                variantPairs["north"] = "side";
            else if(z > 0 && y < height - 1 && blockID == blockArray[blockIndexNorthUp])
                variantPairs["north"] = "up";
            else
                variantPairs["north"] = "none";
            
            updateVariantString = true;
        }
        //if(variantPairs.find("south") != variantPairs.end())
        {
            if((z < length - 1 && blockID == blockArray[blockIndexSouth]) ||
                (z < length - 1 && y > 0 && blockID == blockArray[blockIndexSouthDown])
                )
                variantPairs["south"] = "side";
            else if(z < length - 1 && y < height - 1 && blockID == blockArray[blockIndexSouthUp])
                variantPairs["south"] = "up";
            else
                variantPairs["south"] = "none";
            updateVariantString = true;
        }
        //if(variantPairs.find("west") != variantPairs.end())
        {
            if((x > 0 && blockID == blockArray[blockIndexWest]) ||
                (x > 0 && y > 0 && blockID == blockArray[blockIndexWestDown])
                )
                variantPairs["west"] = "side";
            else if(x > 0 && y < height - 1 && blockID == blockArray[blockIndexWestUp])
                variantPairs["west"] = "up";
            else
                variantPairs["west"] = "none";
            updateVariantString = true;
        }
        //if(variantPairs.find("east") != variantPairs.end())
        {
            if((x < width - 1 && blockID == blockArray[blockIndexEast]) ||
                (x < width - 1 && y > 0 && blockID == blockArray[blockIndexEastDown])
                )
                variantPairs["east"] = "side";
            else if(x < width - 1 && y < height - 1 && blockID == blockArray[blockIndexEastUp])
                variantPairs["east"] = "up";
            else
                variantPairs["east"] = "none";
            updateVariantString = true;
        }
    }
    
    /*
    Panes, walls and fences change their shape based on their neighbors
    
    */
    size_t wallPos = JSONFile.find("cobblestone_wall");
	bool isWall = false;
	if(wallPos != std::string::npos)
		isWall = true;
	size_t fencePos = JSONFile.find("fence.");
	size_t panePos = JSONFile.find("glass_pane");
	size_t barsPos = JSONFile.find("iron_bars");
	size_t tripwirePos = JSONFile.find("tripwire.");
	size_t firePos = JSONFile.find("fire.");
    
    if(wallPos != std::string::npos ||
        fencePos != std::string::npos ||
        panePos != std::string::npos ||
        barsPos != std::string::npos ||
        tripwirePos != std::string::npos ||
        firePos != std::string::npos)
    {
        variantPairs.clear();
        
        //if(variantPairs.find("north") != variantPairs.end())
        {
            if(z > 0 && blockID == blockArray[blockIndexNorth])
                variantPairs["north"] = "true";
            else
                variantPairs["north"] = "false";
            
            updateVariantString = true;
        }
        //if(variantPairs.find("south") != variantPairs.end())
        {
            if(z < length - 1 && blockID == blockArray[blockIndexSouth])
                variantPairs["south"] = "true";
            else
                variantPairs["south"] = "false";
            updateVariantString = true;
        }
        //if(variantPairs.find("west") != variantPairs.end())
        {
            if(x > 0 && blockID == blockArray[blockIndexWest])
                variantPairs["west"] = "true";
            else
                variantPairs["west"] = "false";
            updateVariantString = true;
        }
        //if(variantPairs.find("east") != variantPairs.end())
        {
            if(x < width - 1 && blockID == blockArray[blockIndexEast])
                variantPairs["east"] = "true";
            else
                variantPairs["east"] = "false";
            updateVariantString = true;
        }
        //if(variantPairs.find("down") != variantPairs.end())
        {
            if(y > 0 && blockID == blockArray[blockIndexDown])
                variantPairs["down"] = "true";
            else
                variantPairs["down"] = "false";
            updateVariantString = true;
        }
        //if(variantPairs.find("up") != variantPairs.end())
        {
            if(y < height - 1 && blockID == blockArray[blockIndexUp])
                variantPairs["up"] = "true";
            else
                variantPairs["up"] = "false";
            updateVariantString = true;
        }
    }
    /*

    Stairs will change their shape to join with adjacent stairs (of any material):

    When a stairs' full-block side is adjacent to the side of another stairs, the stairs' 
    full-block side will shorten to join only the other stairs' full-block side (it creates an "outer corner").
    outer_right += 16
    outer_left += 32

    When a stairs' half-block side is adjacent to the side of another stairs, the stairs' 
    full-block side will wrap into an "L" shape to join the other stairs (it creates an "inner corner").
    inner_right+= 48
    inner_left += 64
    */
    size_t stairsPos = JSONFile.find("stairs");
    if(stairsPos != std::string::npos)
    {
        
        int outerIndexToCheck = -1;
        int innerIndexToCheck = -1;
        
        if(variantPairs["facing"].find("north") != std::string::npos)
        {
            outerIndexToCheck = blockIndexNorth;
            innerIndexToCheck = blockIndexSouth;
            std::string directionCheckRight("east");
            std::string directionCheckLeft("west");
            
            AdjustVariantsForStairNeighbors(JSONFile,
                                            blockID,
                                            dataValue,
                                            blockArray,
                                            dataArray,
                                            outerIndexToCheck,
                                            innerIndexToCheck,
                                            directionCheckRight,
                                            directionCheckLeft,
                                            variantPairs);
            updateVariantString = true;
            
        }
        else if(variantPairs["facing"].find("south") != std::string::npos)
        {
            outerIndexToCheck = blockIndexSouth;
            innerIndexToCheck = blockIndexNorth;
            std::string directionCheckRight("west");
            std::string directionCheckLeft("east");
            
            AdjustVariantsForStairNeighbors(JSONFile,
                                            blockID,
                                            dataValue,
                                            blockArray,
                                            dataArray,
                                            outerIndexToCheck,
                                            innerIndexToCheck,
                                            directionCheckRight,
                                            directionCheckLeft,
                                            variantPairs);
            updateVariantString = true;
        }
        else if(variantPairs["facing"].find("east") != std::string::npos)
        {
            outerIndexToCheck = blockIndexEast;
            innerIndexToCheck = blockIndexWest;
            std::string directionCheckRight("south");
            std::string directionCheckLeft("north");
            
            AdjustVariantsForStairNeighbors(JSONFile,
                                            blockID,
                                            dataValue,
                                            blockArray,
                                            dataArray,
                                            outerIndexToCheck,
                                            innerIndexToCheck,
                                            directionCheckRight,
                                            directionCheckLeft,
                                            variantPairs);
            updateVariantString = true;
        }
        else if(variantPairs["facing"].find("west") != std::string::npos)
        {
            outerIndexToCheck = blockIndexWest;
            innerIndexToCheck = blockIndexEast;
            std::string directionCheckRight("north");
            std::string directionCheckLeft("south");
            
            AdjustVariantsForStairNeighbors(JSONFile,
                                            blockID,
                                            dataValue,
                                            blockArray,
                                            dataArray,
                                            outerIndexToCheck,
                                            innerIndexToCheck,
                                            directionCheckRight,
                                            directionCheckLeft,
                                            variantPairs);
            updateVariantString = true;
        }
        
        
    }
    
	size_t doorsPos = JSONFile.find("_door.");
    MCKeyValuePair variantPairsDoor;
    if(doorsPos != std::string::npos)
    {
        
        if(variantPairs["half"].find("upper")!= std::string::npos)
        {
            
            //Pull facing and open from lower
            std::string variantKeyDoor = GetVariantPairs(blockID, dataArray[blockIndexDown], variantPairsDoor);
            variantPairs["facing"] = variantPairsDoor["facing"];
            variantPairs["open"] = variantPairsDoor["open"];
            updateVariantString = true;
        
            
        }
        else if(variantPairs["half"].find("lower")!= std::string::npos)
        {
            //Pull hinge from lower
            std::string variantKeyDoor = GetVariantPairs(blockID, dataArray[blockIndexUp], variantPairsDoor);
            variantPairs["hinge"] = variantPairsDoor["hinge"];
            updateVariantString = true;
        
        }
    }

    if(updateVariantString)
        variantKey  = ConstructVariantKey(variantPairs);

    return blockPtr;
}
std::string GetRotationStringFromRotationValue(int rotation)
{
    std::string rotationString = "facing=";
    switch(rotation)
    {
        case 0:
            rotationString += "south";
            break;
        case 1:
            rotationString += "south-southwest";
            break;
        case 2:
            rotationString += "southwest";
            break;
        case 3:
            rotationString += "west-southwest";
            break;
        case 4:
            rotationString += "west";
            break;
        case 5:
            rotationString += "west-northwest";
            break;
        case 6:
            rotationString += "northwest";
            break;
        case 7:
            rotationString += "north-northwest";
            break;
        case 8:
            rotationString += "north";
            break;
        case 9:
            rotationString += "north-northeast";
            break;
        case 10:
            rotationString += "northeast";
            break;
        case 11:
            rotationString += "east-northeast";
            break;
        case 12:
            rotationString += "east";
            break;
        case 13:
            rotationString += "east-southeast";
            break;
        case 14:
            rotationString += "southeast";
            break;
        case 15:
            rotationString += "south-southeast";
            break;
    }
    

    
    return rotationString;
}
void ReplaceStringInPlace(std::string& subject, const std::string& search,
                          const std::string& replace) {
    size_t pos = 0;
    while ((pos = subject.find(search, pos)) != std::string::npos) {
         subject.replace(pos, search.length(), replace);
         pos += replace.length();
    }
}
std::string     MCSchematic::GetTagString(int x, int y, int z,std::string &variantKey)
{
    //http://minecraft.gamepedia.com/Tutorials/Command_NBT_tags
    //These can be used in /give and /replaceitem commands as well as /clear.
    //For such commands as /summon and /setblock, place them inside of a tag tag, like so:
    //{id:"stone",Count:3 ... tag:{Name:"your name" ...}}
    //These tags can be used on any item
    
    //Tile entity data list with keys fouund here:
    //http://minecraft.gamepedia.com/Chunk_format#Block_entity_format
    
    std::string tagString = "";
	std::string tempString="";
	
    std::string mapKey = std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z);
    if(tileEntityMap.find(mapKey) != tileEntityMap.end())
    {
        
        MCNodeMap &entityNodeMap = ((MCCompoundNode*)tileEntityMap[mapKey])->GetNodeMap();
		if(entityNodeMap.find("id") == entityNodeMap.end())
			return tagString;
		
		MCStringNode *idNode=(MCStringNode*)entityNodeMap["id"];
		if(!idNode)
			return tagString;
		
        std::string idString = idNode->GetValue();
        if(idString == "Airportal")
        {
        }
        else if(idString == "Banner")
        {
            //Base
            //Patterns
        }
        else if(idString == "Beacon")
        {
            //Lock
            //Levels
            //Primary
            //Secondary
        }
        else if(idString == "Cauldron")
        {
            //CustomName
            //Lock
            //Items
            //BrewTime
        }
        else if(idString == "Chest" || idString == "minecraft:chest")
        {
            //CustomName
            //Lock
            //Items
			//tag
			MCListNode *commandNode=NULL;
			if(entityNodeMap.find("Items") != entityNodeMap.end())
				commandNode=(MCListNode*)entityNodeMap["Items"];
            
            tagString = "{Items:[";
            bool hasText = false;
			
			if(commandNode && commandNode->GetNodeCount())
            {
				size_t numItems = commandNode->GetNodeCount();
                hasText = true;
				MCNodeList nodeList;
				if(numItems)
					nodeList = commandNode->GetValue();
				
				for(int i=0;i<numItems;i++)
				{
					MCCompoundNode *itemNode = (MCCompoundNode *)nodeList[i];
					if(!itemNode)
						return "";
					MCNodeMap itemMap = itemNode->GetNodeMap();
					
					//MCStringNode *idNode=NULL;
//					std::string idString;
					MCByteNode *countNode=NULL;
					int count = 0;
					MCByteNode *slotNode=NULL;
					int slot = 0;
					MCShortNode *dataNode=NULL;
					int data = 0;
					
					if(itemMap.find("id") != itemMap.end())
					{
						MCNode *tempNode=itemMap["id"];
						if(tempNode->GetType() == TAG_STRING)
							idString = ((MCStringNode *)tempNode)->GetValue();
						else if(tempNode->GetType() == TAG_BYTE)
							idString = std::to_string(((MCByteNode *)tempNode)->GetValue());
						else if(tempNode->GetType() == TAG_SHORT)
							idString = std::to_string(((MCShortNode *)tempNode)->GetValue());
						
					}
					
					if(itemMap.find("Count") != itemMap.end())
					{
						countNode=(MCByteNode*)itemMap["Count"];
						count = countNode->GetValue();
					}
					
					if(itemMap.find("Slot") != itemMap.end())
					{
						slotNode=(MCByteNode*)itemMap["Slot"];
						slot = slotNode->GetValue();
					}
					
					if(itemMap.find("Damage") != itemMap.end())
					{
						dataNode=(MCShortNode*)itemMap["Damage"];
						
						if(dataNode)
							data = dataNode->GetValue();
					}
					
					//MCStringNode *tagNode=(MCStringNode*)itemNode->GetNodeMap()["tag"];
					//int slot = slotNode->GetValue();
					
					//ReplaceStringInPlace(tempString,"\"","\\\\\\\\\\\\\\\"");
					//tagString += "Command:\\\\\\\"" + tempString + "\\\\\\\"";
					
					tagString = tagString + "{";
					tagString = tagString + "id:\\\\\\\"" + idString + "\\\\\\\",";
					tagString = tagString + "Count:" + std::to_string(count) + ",";
					if(dataNode)
						tagString = tagString + "Damage:" + std::to_string(data) + ",";
					tagString = tagString + "Slot:" + std::to_string(slot);
					tagString = tagString + "}";
					
					if(i < numItems-1)
						tagString = tagString + ",";
				}
            }
			///setblock ~1 ~ ~ minecraft:chest 0 destroy {Items:[{id:"minecraft:dirt",Count:10,Slot:2}]}
			
			
            if(hasText)
                tagString = urlEncode(tagString + "]}" );
            else
                tagString = "";
        }
        else if(idString == "Comparator")
        {
        }
        else if(idString == "Control" || idString == "minecraft:command_block" || idString == "minecraft:repeating_command_block" || idString == "minecraft:chain_command_block")
        {
			 MCStringNode *commandNode=NULL;
			if(entityNodeMap.find("Command") != entityNodeMap.end())
				commandNode=(MCStringNode*)entityNodeMap["Command"];
            
            tagString = "{";
            bool hasText = false;
            
            if(commandNode && commandNode->GetValue() != "\"\"")
            {
                hasText = true;
				tempString = commandNode->GetValue();
				ReplaceStringInPlace(tempString,"\"","\\\\\\\\\\\\\\\"");
                tagString += "Command:\\\\\\\"" + tempString + "\\\\\\\"";
            }
            
            if(hasText)
                tagString = urlEncode(tagString + "}" );
            else
                tagString = "";
        }
        else if(idString == "DLDetector")
        {
        }
        else if(idString == "Dropper")
        {
            //CustomName
            //Lock
            //Items
        }
        else if(idString == "EnchantTable")
        {
            //CustomName
        }
        else if(idString == "EnderChest")
        {
        }
        else if(idString == "EndGateway")
        {
        }
        else if(idString == "FlowerPot")
        {
            //Item
            //Data
        }
        else if(idString == "Furnace")
        {
            //CustomName
            //Lock
            //Items
            //BurnTime
            //CookTime
            //CookTimeTotal
        }
        else if(idString == "Hopper")
        {
            //CustomName
            //Lock
            //Items
            //TransferCooldown
        }
        else if(idString == "MobSpawner")
        {
            //SpawnPotentials
            //SpawnData
            //SpawnCount
            //more...
            
        }
        else if(idString == "Music")
        {
            //note
            //powered - 1.9
        }
        else if(idString == "Piston")
        {
            //blockId
            //blockData
            //facing
            //progress
            //extending
        }
        else if(idString == "RecordPlayer")
        {
            //Record
            //RecordItem
        }
        else if(idString == "Sign" || idString == "minecraft:sign" || idString == "minecraft:sign_standing" || idString == "minecraft:sign_wall")
        {
            MCStringNode *text1Node=NULL;
			if(entityNodeMap.find("Text1") != entityNodeMap.end())
				text1Node=(MCStringNode*)entityNodeMap["Text1"];
			
            MCStringNode *text2Node=NULL;
			if(entityNodeMap.find("Text2") != entityNodeMap.end())
				text2Node=(MCStringNode*)entityNodeMap["Text2"];
			
            MCStringNode *text3Node=NULL;
			if(entityNodeMap.find("Text3") != entityNodeMap.end())
				text3Node=(MCStringNode*)entityNodeMap["Text3"];
			
            MCStringNode *text4Node=NULL;
			if(entityNodeMap.find("Text4") != entityNodeMap.end())
				text4Node=(MCStringNode*)entityNodeMap["Text4"];
			
        
            tagString = "{";
            bool hasText = false;
            if(text1Node && text1Node->GetValue() != "\"\"")
            {
                hasText = true;
				if(text1Node->GetValue().rfind("\"text\"") != -1)
					tempString = text1Node->GetValue();
				else
					tempString = "{\"text\":\"" + text1Node->GetValue() + "\"}";
				
                ReplaceStringInPlace(tempString,"\"","\\\\\\\\\\\\\\\"");
                tagString += " Text1:\\\\\\\"" + tempString + "\\\\\\\"";
            }
            if(text2Node && text2Node->GetValue() != "\"\"")
            {
                hasText = true;
				if(text2Node->GetValue().rfind("\"text\"") != -1)
					tempString = text2Node->GetValue();
				else
					tempString = "{\"text\":\"" + text2Node->GetValue() + "\"}";
                ReplaceStringInPlace(tempString,"\"","\\\\\\\\\\\\\\\"");
                tagString += ",Text2:\\\\\\\"" + tempString + "\\\\\\\"";
            }
            if(text3Node && text3Node->GetValue() != "\"\"")
            {
                hasText = true;
				if(text3Node->GetValue().rfind("\"text\"") != -1)
					tempString = text3Node->GetValue();
				else
					tempString = "{\"text\":\"" + text3Node->GetValue() + "\"}";
                ReplaceStringInPlace(tempString,"\"","\\\\\\\\\\\\\\\"");
                tagString += ",Text3:\\\\\\\"" + tempString + "\\\\\\\"";
            }
            if(text4Node && text4Node->GetValue() != "\"\"")
            {
                hasText = true;
				if(text4Node->GetValue().rfind("\"text\"") != -1)
					tempString = text4Node->GetValue();
				else
					tempString = "{\"text\":\"" + text4Node->GetValue() + "\"}";
                ReplaceStringInPlace(tempString,"\"","\\\\\\\\\\\\\\\"");
                tagString += ",Text4:\\\\\\\"" + tempString + "\\\\\\\"";
            }
            if(hasText)
                tagString = urlEncode(tagString + " }" );
            else
                tagString = "";
            //fill -467 4 -267 -467 4 -267 minecraft:standing_sign 7 replace { Text1:"{\"text\":\"16 Signs\"}",Text2:"{\"text\":\"\"}",Text3:"{\"text\":\"\"}",Text4:"{\"text\":\"\"}" }
            
        }
        else if(idString == "Skull" || idString == "minecraft:skull")
        {
			
			if(entityNodeMap.find("SkullType") == entityNodeMap.end())
				return tagString;
            tagString = "{";
            bool hasText = false;
            //SkullType
            MCByteNode *typeNode=(MCByteNode*)entityNodeMap["SkullType"];
            if(typeNode)
            {
                hasText = true;
                tagString += "SkullType:" + std::to_string(typeNode->GetValue());
            }
            
            //Rot
            MCByteNode *rotationNode=(MCByteNode*)entityNodeMap["Rot"];
            if(rotationNode)
            {
                char rotation = rotationNode->GetValue();
                if(hasText)
                    tagString += ",";
                
                hasText = true;
                tagString += "Rot:" + std::to_string(rotation);
                
                
                
                //For now, we will overwrite the variant key - which had the skull type
                variantKey = GetRotationStringFromRotationValue(rotation);
            }
            
            //ExtraType
            //Owner
            
            if(hasText)
                tagString = urlEncode(tagString + " }" );
            else
                tagString = "";
        }
        else if(idString == "Structure" || idString == "minecraft:structure_block")
        {
			MCStructure structure(entityNodeMap);
			tempString = "{" + structure.GetVariantKey() + "}";
			ReplaceStringInPlace(tempString,"\"","\\\\\\\"");
			tagString = urlEncode(tempString);
        }
        else if(idString == "Trap")
        {
            //CustomName
            //Lock
            //Items
            
        }
    }
    
    //Don't forget to include return value in output
    
    return tagString;
}

class LegoPart{
public:
	LegoPart(std::string namei, int xi,int yi,int sx, int sy) { name = namei; x=xi;y=yi; sizeX=sx; sizeY=sy;}
	~LegoPart() {}
	
	std::string name;
	int x;
	int y;
	int sizeX;
	int sizeY;
};

void FindLegoParts(MCImageBuffer &/*image*/, std::vector<LegoPart> &parts)
{
	parts.clear();
	
	//Loop through image - Collapse X
	//Loop through image - Collapse Z
	
}

void MCSchematic::Scale(MC3DIntPoint &schematicSize)
{
	if(schematicSize.x == sceneX &&
		schematicSize.y == sceneY &&
		schematicSize.z == sceneZ)
		{
		return;
		}
	
    int newBlockCount = schematicSize.x*schematicSize.y*schematicSize.z;
    
    std::vector<std::string> newBlockArray;
    unsigned char *newDataArray = new unsigned char[newBlockCount];
    char *newBiomes = new char[schematicSize.x*schematicSize.z];
    
    memset(newDataArray, 0 , newBlockCount);
    memset(newBiomes, 2 , schematicSize.x*schematicSize.z);
	
	int x,y,z;
    int newBlockIndex=0;
    int oldBlockIndex=0;
	
	
	
    MCNodeMap	oldEntityMap=entityMap;
    MCNodeMap	oldTileEntityMap=tileEntityMap;
	
	
    MCListNode	*oldEntities = entities;
    MCListNode	*oldTileEntities = tileEntities;
	
    entities = new MCListNode;
	entities->SetName((char*)"Entities");
	entities->SetListType(TAG_COMPOUND);
	
	tileEntities = new MCListNode;
	tileEntities->SetName((char*)"TileEntities");
	tileEntities->SetListType(TAG_COMPOUND);
	
	entityMap.clear();
	tileEntityMap.clear();
	
	for(z=0;z<schematicSize.z;z++)
    {
        for(x=0;x<schematicSize.x;x++)
        {
            for(y=0;y<schematicSize.y;y++)
            {
                newBlockIndex = x + z*schematicSize.x + y*schematicSize.x*schematicSize.z;
				
				float scaleX = ((float)sceneX)/((float)schematicSize.x);
				float scaleY = ((float)sceneY)/((float)schematicSize.y);
				float scaleZ = ((float)sceneZ)/((float)schematicSize.z);
				
				int oldX, oldY, oldZ;
				oldX = (int)round(((float)x * scaleX));
				oldY = (int)round(((float)y * scaleY));
				oldZ = (int)round(((float)z * scaleZ));
				
				oldBlockIndex = oldX + oldZ*sceneX + oldY*sceneX*sceneZ;
				
				newBlockArray = blockArray;
				newDataArray[newBlockIndex] = dataArray[oldBlockIndex];
				
                std::string mapKey = std::to_string(oldX) + "," + std::to_string(oldY) + "," + std::to_string(oldZ);
				
                std::string newMapKey = std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z);
				if(oldTileEntityMap.find(mapKey) != oldTileEntityMap.end())
				{
					//make a copy of the old Entity and set it's xyz
					MCCompoundNode *oldTileEntity = (MCCompoundNode*)oldTileEntityMap[mapKey]->Copy();
					((MCIntNode*)oldTileEntity->GetNodeMap()["x"])->SetValue(x);
					((MCIntNode*)oldTileEntity->GetNodeMap()["y"])->SetValue(y);
					((MCIntNode*)oldTileEntity->GetNodeMap()["z"])->SetValue(z);
					AddTileEntity(oldTileEntity);
					
				}
				
				if(oldEntityMap.find(mapKey) != oldEntityMap.end())
				{
					//make a copy of the old Entity and set it's xyz
					MCCompoundNode *oldEntity = (MCCompoundNode*)oldEntityMap[mapKey]->Copy();
					((MCIntNode*)oldEntity->GetNodeMap()["x"])->SetValue(x);
					((MCIntNode*)oldEntity->GetNodeMap()["y"])->SetValue(y);
					((MCIntNode*)oldEntity->GetNodeMap()["z"])->SetValue(z);
					AddTileEntity(oldEntity);
				}
            }
        }
    }
	
	if(dataArray)
        delete []dataArray;
    dataArray = NULL;
    
    if(biomes)
        delete []biomes;
    biomes = NULL;
	
	if(oldEntities)
		delete oldEntities;
	oldEntities = NULL;
	
    if(oldTileEntities)
		delete oldTileEntities;
	oldTileEntities = NULL;
	
	blockArray = newBlockArray;
	dataArray = newDataArray;
	biomes = newBiomes;
	sceneX = schematicSize.x;
	sceneY = schematicSize.y;
	sceneZ = schematicSize.z;
	numBlocks = newBlockCount;
	
}

void MCSchematic::MapBlocks(CraftMasterPaletteList		&schematicBlockList)
{
	
	//Make a map of the block list using schematic block colors
//	CraftMasterPaletteMap paletteMap;
//	std::string colorString;
//	for(size_t b=0;b<schematicBlockList.size();b++)
//	{
//		GetColorString(schematicBlockList[b].fModelColor, colorString);
//		paletteMap[colorString] = schematicBlockList[b];
//	}
//	//Loop through all of the blocks
//		//look up their block Map entry,
//		//Get the new Color/Name
//		//Find the new block and set data/array values
//	int x,y,z;
//    int blockIndex=0;
//    
//    short height = sceneY;
//    short length = sceneZ;
//    short width = sceneX;
//	
//	
//    for(z=0;z<length;z++)
//    {
//        for(x=0;x<width;x++)
//        {
//            for(y=0;y<height;y++)
//            {
//                blockIndex = x + z*sceneX + y*sceneX*sceneZ;
//				
//                std::string blockID = blockArray[blockIndex];
//                if(blockID == "")
//                {
//                    continue;
//                }
//                int dataValue = dataArray[blockIndex];
//                
//                std::string JSONFile("NOTFOUND.json");
//                std::string minecraftID("");
//                std::string variantKey;
//
//                MCBlock *blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,dataValue);
//                
//                if(!blockPtr)
//                    blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,0);
//				
//				
//				GetColorString( blockPtr->GetBlockColor(), colorString);
//				CraftMasterPaletteEntry &paletteEntry = paletteMap[colorString];
//				
//				MCBlock *newBlockPtr = GetCraftMasterBlocks()->FindBlockByName(paletteEntry.fBlockName);
//                if(newBlockPtr && newBlockPtr != blockPtr)
//                {
//					blockArray[blockIndex] = newBlockPtr->GetBlockID();
//					dataArray[blockIndex] = newBlockPtr->GetBlockData();
//                }
//                
//            }
//        }
//    }
}

void	MCSchematic::GetBlockList(CraftMasterPaletteList		&schematicBlockList)
{
//    int x,y,z;
//    int blockIndex=0;
//    
//    short height = sceneY;
//    short length = sceneZ;
//    short width = sceneX;
//	
//	CraftMasterPaletteMap paletteMap;
//	
//    for(z=0;z<length;z++)
//    {
//        for(x=0;x<width;x++)
//        {
//            for(y=0;y<height;y++)
//            {
//                blockIndex = x + z*sceneX + y*sceneX*sceneZ;
//				
//                std::string blockID = blockArray[blockIndex];
//                if(blockID == "")
//                {
//                    continue;
//                }
//                int dataValue = dataArray[blockIndex];
//                
//                std::string JSONFile("NOTFOUND.json");
//                std::string minecraftID("");
//                std::string variantKey;
//
//                MCBlock *blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,dataValue);
//                
//                if(!blockPtr)
//                    blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,0);
//                
//                if(blockPtr)
//                {
//                    
//                    JSONFile = blockPtr->GetBlockTemplate();
//                    minecraftID  = blockPtr->GetMinecraftID();
//                
//                    if(blockPtr->GetBlockID() != 0)
//                    {
//					
//						CraftMasterPaletteEntry paletteEntry;
//						
//						paletteEntry.fBlockColor = blockPtr->GetBlockColor();
//						paletteEntry.fModelColor = blockPtr->GetBlockColor();
//						paletteEntry.fBlockName = blockPtr->GetBlockName();
//						std::string colorString;
//						GetColorString(paletteEntry.fBlockColor, colorString);
//						paletteMap[colorString] = paletteEntry;
//                    }
//                    
//                }
//                
//            }
//        }
//    }
//	
//	typedef CraftMasterPaletteMap::iterator it_type;
//    schematicBlockList.clear();
//    for(it_type iterator = paletteMap.begin(); iterator != paletteMap.end(); iterator++)
//    {
//        schematicBlockList.push_back(iterator->second);
//    }

}

int     MCSchematic::SaveCOB(std::string jsonPath)
{
    if(jsonPath[0] == '.')
    {
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
        wwwPath += jsonPath.substr(2);
        jsonPath = wwwPath;
    }
    
    FILE *f = fopen(jsonPath.c_str(), "wb");
	
    fprintf(f,"#CraftMaster Schematic Format\r\n");
    int x,y,z;
    int blockIndex=0;
    
    short height = sceneY;
    short length = sceneZ;
    short width = sceneX;
    
    if(secondPoint)
        delete []secondPoint;
    secondPoint = new MC3DIntPoint[numBlocks];
    
    if(firstPoint)
        delete []firstPoint;
    firstPoint = new MC3DIntPoint[numBlocks];
    
    
    //slices = new MCImageBuffer[height];
    for(y=0;y<height;y++)
    {
        MCImageBuffer slice;
        slice.imageSize.h=width;
        slice.imageSize.v=length;
        slice.rowBytes = slice.imageSize.h * 4;
        slice.bitsPerPixel = 8;
        slice.pixels = new unsigned char[slice.rowBytes * slice.imageSize.v];
        memset(slice.pixels, 0, slice.rowBytes * slice.imageSize.v);
        slices.push_back(slice);
    }
    
    
    
    textureBuffer.imageSize.h=width;
    textureBuffer.imageSize.v=length;
    textureBuffer.rowBytes = textureBuffer.imageSize.h * 4;
    textureBuffer.bitsPerPixel = 8;
    textureBuffer.pixels = new unsigned char[textureBuffer.rowBytes * textureBuffer.imageSize.v];
    memset(textureBuffer.pixels, 0, textureBuffer.rowBytes * textureBuffer.imageSize.v);
    

	for(y=0;y<height;y++)
    {
        for(z=0;z<length;z++)
        {
            for(x=0;x<width;x++)
            {
                firstPoint[blockIndex].x=x;
                firstPoint[blockIndex].y=y;
                firstPoint[blockIndex].z=z;
                
                secondPoint[blockIndex].x=x;
                secondPoint[blockIndex].y=y;
                secondPoint[blockIndex].z=z;
                
                std::string blockID = blockArray[blockIndex];
                int dataValue = dataArray[blockIndex];
                
                
                unsigned char *currentY = textureBuffer.pixels + x*4 + z*textureBuffer.rowBytes;
                unsigned char *ySlice = slices[y].pixels + x*4 + z*slices[y].rowBytes;

                
                std::string JSONFile("NOTFOUND.json");
                std::string minecraftID("");
                std::string variantKey;
                
                MCBlock *blockPtr = GetJSONAndVariant(x,y,z,blockIndex,blockID,dataValue, JSONFile, variantKey, minecraftID);
               
                if(blockPtr && blockPtr->GetBlockName().find("minecraft:air") != std::string::npos)
                {
                    //Need to add tileEntity data
                    std::string tagString = GetTagString(firstPoint[blockIndex].x,firstPoint[blockIndex].y,firstPoint[blockIndex].z,variantKey);
                    
                    if(tagString != "")
                        tagString = ":" + tagString;
                    
                    fprintf(f,"%d:%d:%d:%s:%s:%d:%s:%s%s\r\n",
                        x,y,z,JSONFile.c_str(),blockID.c_str(), dataValue,variantKey.c_str(),minecraftID.c_str(),tagString.c_str()
                    );
                    
                    if(y+1 > currentY[3])
                    {
                        
                        currentY[0] = blockPtr->GetBlockColor().red;
                        currentY[1] = blockPtr->GetBlockColor().green;
                        currentY[2] = blockPtr->GetBlockColor().blue;
                        currentY[3] = y+1;
                        
                    }
                    
                    ySlice[0] = blockPtr->GetBlockColor().red;
                    ySlice[1] = blockPtr->GetBlockColor().green;
                    ySlice[2] = blockPtr->GetBlockColor().blue;
                    ySlice[3] = 255;
                }
                 
                blockIndex++;
                
            }
        }
    }
    for(z=0;z<length;z++)
    {
        for(x=0;x<width;x++)
        {
            unsigned char *currentAlpha = textureBuffer.pixels + x*4 + 3 + z*textureBuffer.rowBytes;
            if(*currentAlpha > 0)
                *currentAlpha = 255;
        }
    }
            
	fclose(f);

    std::string pngPath = jsonPath + ".png";
    WritePNG((char*)pngPath.c_str(), textureBuffer );
    delete []textureBuffer.pixels;
    
     
    for(y=0;y<height;y++)
    {
        std::string sliceString("_slice");
        std::string sliceNumberString = std::to_string(y);
        std::string pngPath2 = jsonPath + sliceString + sliceNumberString + ".png";
        WritePNG((char*)pngPath2.c_str(), slices[y] );
		
		std::vector<LegoPart> parts;
		FindLegoParts(slices[y], parts);
		
        delete []slices[y].pixels;
        
    }
	return 0;
}



void    MCSchematic::InitializeSecondPoint()
{
    if(firstPoint)
        delete []firstPoint;
    if(secondPoint)
        delete []secondPoint;
    
    int blockIndex=0;
    int x,y,z;
    secondPoint = new MC3DIntPoint[numBlocks];
    firstPoint = new MC3DIntPoint[numBlocks];
    
    short height = sceneY;
    short length = sceneZ;
    short width = sceneX;
    
    //Initialize
	for(y=0;y<height;y++)
    {
        for(z=0;z<length;z++)
        {
            for(x=0;x<width;x++)
            {
                firstPoint[blockIndex].x=x;
                firstPoint[blockIndex].y=y;
                firstPoint[blockIndex].z=z;
                
                secondPoint[blockIndex].x=x;
                secondPoint[blockIndex].y=y;
                secondPoint[blockIndex].z=z;
                blockIndex++;
            }
        }
    }
}


bool BlockHasEntityData(int blockID)
{
    if(blockID == 144) //Skull
        return true;
    if(blockID == 63) //Sign
        return true;
    if(blockID == 68) //Sign
        return true;
    if(blockID == 176) //Banner
        return true;
    if(blockID == 177) //Banner
        return true;
    if(blockID == 137) //Command Block
        return true;
    
    
    return false;
}
bool CanCollapseBlockID(int blockID1)
{
     if(blockID1 != 144 && //Can't collapse heads'
        blockID1 != 26 && //Can't collapse bed
        blockID1 != 53 && //Can't collapse stairs
        blockID1 != 67 && //Can't collapse stairs
        blockID1 != 108 && //Can't collapse stairs
        blockID1 != 109 && //Can't collapse stairs
        blockID1 != 114 && //Can't collapse stairs
        blockID1 != 128 && //Can't collapse stairs
        blockID1 != 134 && //Can't collapse stairs
        blockID1 != 136 && //Can't collapse stairs
        blockID1 != 156 && //Can't collapse stairs
        blockID1 != 163 && //Can't collapse stairs
        blockID1 != 164 && //Can't collapse stairs
        blockID1 != 180 && //Can't collapse stairs
        blockID1 != 54 && //Can't collapse chest
        blockID1 != 203) //Can't collapse stairs
        return true;
/*oak_stairs	53
stone_stairs	67
brick_stairs	108
stone_brick_stairs	109
nether_brick_stairs	114
sandstone_stairs	128
spruce_stairs	134
birch_stairs	135
jungle_stairs	136
quartz_stairs	156
acacia_stairs	163
dark_oak_stairs	164
red_sandstone_stairs	180
purpur_stairs	203
*/
    return false;
}
int     MCSchematic::Collapse()
{
//    if(!secondPoint)
//        InitializeSecondPoint();
//    
//    int x,y,z;
//    
//    short height = sceneY;
//    short length = sceneZ;
//    short width = sceneX;
//    
//    //Collapse Y
//    for(z=0;z<length;z++)
//    {
//        for(x=0;x<width;x++)
//        {
//            for(y=height-2;y>=0;y--)
//            {
//                int y2 = y+1;
//				int blockIndex1 = x + z*sceneX + y*sceneX*sceneZ;
//				int blockIndex2 = x + z*sceneX + y2*sceneX*sceneZ;
//                
//                std::string blockID1 = blockArray[blockIndex1];
//                int dataValue1 = dataArray[blockIndex1];
//                
//                std::string blockID2 = blockArray[blockIndex2];
//                int dataValue2 = dataArray[blockIndex2];
//                
//                
//                
//                if(blockID1 != "" && blockID2 != "" &&
//                    !BlockHasEntityData(blockID1) && !BlockHasEntityData(blockID2) &&
//                    CanCollapseBlockID(blockID1) &&
//                    blockID1 == blockID2 &&
//                    dataValue1 == dataValue2)
//                {
//                
//                   if( firstPoint[blockIndex1].x == firstPoint[blockIndex2].x &&
//                       secondPoint[blockIndex1].x == secondPoint[blockIndex2].x &&
//                       firstPoint[blockIndex1].z == firstPoint[blockIndex2].z &&
//                       secondPoint[blockIndex1].z == secondPoint[blockIndex2].z)
//                    {
//                        firstPoint[blockIndex1].y = firstPoint[blockIndex2].y;
//                        blockArray[blockIndex2] = 0;
//                    }
//                }
//                
//            }
//        }
//    }
//    
//    
//    //Collapse Z
//    for(y=0;y<height;y++)
//    {
//        for(x=0;x<width;x++)
//        {
//            for(z=1;z<length;z++)
//            {
//                int z2 = z-1;
//				int blockIndex1 = x + z*sceneX + y*sceneX*sceneZ;
//				int blockIndex2 = x + z2*sceneX + y*sceneX*sceneZ;
//                
//                std::string blockID1 = blockArray[blockIndex1];
//                int dataValue1 = dataArray[blockIndex1];
//                
//                std::string blockID2 = blockArray[blockIndex2];
//                int dataValue2 = dataArray[blockIndex2];
//                
//                
//                
//                if(blockID1 != 0 && blockID2 != 0 &&
//                    !BlockHasEntityData(blockID1) && !BlockHasEntityData(blockID2) &&
//                    CanCollapseBlockID(blockID1) &&
//                    blockID1 == blockID2 &&
//                    dataValue1 == dataValue2)
//                {
//                   if( firstPoint[blockIndex1].x == firstPoint[blockIndex2].x &&
//                       secondPoint[blockIndex1].x == secondPoint[blockIndex2].x &&
//                       firstPoint[blockIndex1].y == firstPoint[blockIndex2].y &&
//                       secondPoint[blockIndex1].y == secondPoint[blockIndex2].y)
//                    {
//                        firstPoint[blockIndex1].z = firstPoint[blockIndex2].z;
//                        blockArray[blockIndex2] = 0;
//                    }
//                }
//                
//            }
//        }
//    }
//    
//    //Collapse X
//    for(y=0;y<height;y++)
//    {
//        for(z=0;z<length;z++)
//        {
//            for(x=1;x<width;x++)
//            {
//                int x2 = x-1;
//				int blockIndex1 = x + z*sceneX + y*sceneX*sceneZ;
//				int blockIndex2 = x2 + z*sceneX + y*sceneX*sceneZ;
//                
//                std::string blockID1 = blockArray[blockIndex1];
//                int dataValue1 = dataArray[blockIndex1];
//                
//                std::string blockID2 = blockArray[blockIndex2];
//                int dataValue2 = dataArray[blockIndex2];
//                
//                
//                
//                if(blockID1 != 0 && blockID2 != 0 &&
//                    !BlockHasEntityData(blockID1) && !BlockHasEntityData(blockID2) &&
//                    CanCollapseBlockID(blockID1) &&
//                    blockID1 == blockID2 &&
//                    dataValue1 == dataValue2)
//                {
//                   if( firstPoint[blockIndex1].z == firstPoint[blockIndex2].z &&
//                       secondPoint[blockIndex1].z == secondPoint[blockIndex2].z &&
//                       firstPoint[blockIndex1].y == firstPoint[blockIndex2].y &&
//                       secondPoint[blockIndex1].y == secondPoint[blockIndex2].y)
//                    {
//                        firstPoint[blockIndex1].x = firstPoint[blockIndex2].x;
//                        blockArray[blockIndex2] = 0;
//                    }
//                }
//                
//            }
//        }
//    }
	return 0;
}

int     MCSchematic::SaveCommands(std::string /*cmdPath*/)
{
/*
    std::string commandString;
    
    Collapse();

    int x,y,z;
    int blockIndex=0;
    
    short height = sceneY;
    short length = sceneZ;
    short width = sceneX;
//    bool isTransparent = true;
	
    for(z=0;z<length;z++)
    {
        for(x=0;x<width;x++)
        {
            for(y=0;y<height;y++)
            {
                blockIndex = x + z*sceneX + y*sceneX*sceneZ;
				
                int blockID = blockArray[blockIndex];
                if(blockID == 0)
                {
                    continue;
                }
                int dataValue = dataArray[blockIndex];
                
                std::string JSONFile("NOTFOUND.json");
                std::string minecraftID("");
                std::string variantKey;

                MCBlock *blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,dataValue);
                
                if(!blockPtr)
                    blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,0);
                
                if(blockPtr)
                {
                    
                    JSONFile = blockPtr->GetBlockTemplate();
                    minecraftID  = blockPtr->GetMinecraftID();
                
                    if(blockPtr->GetBlockID() != 0)
                    {
                        //Need to add tag data
                        std::string tagString = GetTagString(firstPoint[blockIndex].x,firstPoint[blockIndex].y,firstPoint[blockIndex].z,variantKey);
                    
                        if(tagString != "")
                            tagString = "," + tagString;
                        
                        char commandBuffer[4096];
                        sprintf(commandBuffer,"%d,%d,%d,%d,%d,%d,%s,%d%s\n",
                            firstPoint[blockIndex].x,
                            firstPoint[blockIndex].y,
                            firstPoint[blockIndex].z,
                            secondPoint[blockIndex].x,
                            secondPoint[blockIndex].y,
                            secondPoint[blockIndex].z,
                            minecraftID.c_str(),
                            dataValue,
                            tagString.c_str()
                        );
                        
                        commandString += commandBuffer;
                    }
                    
                }
                
            }
        }
    }

    if(cmdPath[0] == '.')
    {
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
        wwwPath += cmdPath.substr(2);
        cmdPath = wwwPath;
    }
    
    FILE *f = fopen(cmdPath.c_str(), "wb");
	if(!f)
        return 1;
    
    fprintf(f,"%s",commandString.c_str());
    fflush(f);
    fclose(f);
*/
    return 0;
}

int     MCSchematic::RotateCommands(std::string cmdPath, std::string &commandString, int schematicRotation)
{
    //Read in commands from file
    if(cmdPath[0] == '.')
    {
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
        wwwPath += cmdPath.substr(2);
        cmdPath = wwwPath;
    }
    
    //FILE *f = fopen(cmdPath.c_str(), "rb");
	//if(!f)
    //{
        //If we don't have one, create it
    SaveCommands(cmdPath);
    FILE *f = fopen(cmdPath.c_str(), "rb");
    if(!f)
        return 1;
    //}
    
	fseek(f,0,SEEK_END);
	size_t			fileSize = ftell(f);
	fseek(f,0,SEEK_SET);

	char			*fileData = (char*)malloc(fileSize+2);
	if(!fileData)
		return 1;

	fread(fileData,fileSize,1,f);

    fflush(f);
    fclose(f);

    //Commands are loaded
    fileData[fileSize] = 0;
    commandString = fileData;
    free(fileData);
    
    if(schematicRotation==0)
    {
        //cached commandString is correct
        return 0;
    }
    
    std::vector<std::string>commandList = MCSplitStringSTD(commandString,'\n');
    
    commandString = "";
    for(size_t i=0;i<commandList.size();i++)
    {
        
        std::vector<std::string>paramList = MCSplitStringSTD(commandList[i],',');
        MCFillCommand command(paramList);
        command.Rotate(schematicRotation,*this);
        std::vector<std::string> rotatedCommands;
		
		command.GetCommandStrings(rotatedCommands, false);
		for(size_t j=0;j<rotatedCommands.size();j++)
		{
			std::string rotatedCommand = rotatedCommands[j] + "\n";
			commandString.append(rotatedCommand);
		}
	}
    

    
    return 0;
}

//int MCSchematic::SaveSchem(std::string schemPath)
//{
//    FILE* file = fopen(schemPath.c_str(), "wb");
//    if (!file) return 0;
//
//    // 1) Build palette from your scene voxels
//    std::unordered_map<std::string, int> palette;
//    std::vector<std::string> paletteList;
//    std::vector<int> blockIndexes;
//    blockIndexes.reserve(sceneX * sceneY * sceneZ);
//
//    for (int y = 0; y < sceneY; ++y)
//    for (int z = 0; z < sceneZ; ++z)
//    for (int x = 0; x < sceneX; ++x)
//    {
//        std::string state = GetBlockStateString(x, y, z); // e.g. "minecraft:stone"
//
//        auto it = palette.find(state);
//        int index;
//        if (it == palette.end())
//        {
//            index = (int)paletteList.size();
//            palette[state] = index;
//            paletteList.push_back(state);
//        }
//        else
//        {
//            index = it->second;
//        }
//
//        blockIndexes.push_back(index);
//    }
//
//    // 2) Varint-pack blockIndexes into byte array
//    std::vector<uint8_t> packedData;
//    for (int idx : blockIndexes)
//        WriteVarInt(packedData, idx);
//
//    // 3) Write root compound
//    WriteNBTCompoundBegin(file, "Schematic");
//        WriteNBTInt(file, "Version", 3);
//        WriteNBTShort(file, "Width",  sceneX);
//        WriteNBTShort(file, "Height", sceneY);
//        WriteNBTShort(file, "Length", sceneZ);
//
//        WriteNBTIntArray(file, "Offset", {0,0,0});
//
//        // Metadata compound
//        WriteNBTCompoundBegin(file, "Metadata");
//            WriteNBTString(file, "Name", "CraftMaster Export");
//        WriteNBTCompoundEnd(file);
//
//        // Blocks container
//        WriteNBTCompoundBegin(file, "Blocks");
//
//            WriteNBTPaletteCompound(file, "Palette", paletteList);
//            // each entry: key=blockstate string, value=palette index
//
//            WriteNBTByteArray(file, "Data",
//                              (char*)packedData.data(),
//                              (int)packedData.size());
//
//            WriteNBTListBegin(file, "BlockEntities", NBT_TAG_COMPOUND, blockEntityCount);
//            WriteAllBlockEntities(file);
//            WriteNBTListEnd(file);
//
//        WriteNBTCompoundEnd(file);
//
//        // Entities list if you want them
//        WriteNBTListBegin(file, "Entities", NBT_TAG_COMPOUND, entityCount);
//        WriteAllEntities(file);
//        WriteNBTListEnd(file);
//
//    WriteNBTCompoundEnd(file);
//
//    fclose(file);
//    return 1;
//}


//DEPRECATED
int     MCSchematic::SaveSchematic(std::string schematicPath)
{
    if(schematicPath[0] == '.')
    {
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
        wwwPath += schematicPath.substr(2);
        schematicPath = wwwPath;
    }
    
    FILE *file = fopen(schematicPath.c_str(), "wb");
	if(!file)
        return 0;
        
    WriteNBTCompoundBegin(file, "Schematic");
		WriteNBTShort(file, "Height", sceneY);
		WriteNBTShort(file, "Length", sceneZ);
		WriteNBTShort(file, "Width", sceneX);

    
		WriteNBTString(file, "Materials", "Alpha");
		WriteNBTByteArray(file, "Data", (char*)dataArray, numBlocks);
		WriteNBTByteArray(file, "Biomes", biomes, sceneX * sceneZ);
    
//DEPRECATED
//		WriteNBTByteArray(file, "Blocks", (char*)blockArray, numBlocks);
    
        tileEntities->WriteNode(file);
    
        entities->WriteNode(file);
    
    WriteNBTCompoundEnd(file);
	fclose(file);
	return 1;
}


int NB_MAX(int dx,int dy,int dz)
{
    int longestSide=0;
                
    if(dy > dx)
    {
        if(dy > dz)
        {
            longestSide = 1;
        }
        else
        {
            longestSide = 2;
        }
    }
    else
    {
        if(dx > dz)
        {
            longestSide = 0;
        }
        else
        {
            longestSide = 2;
        }
    }
    
    return longestSide;
}

std::string MCSchematic::StartMultiCommandBlock(MC3DIntPoint floorStartLocationi)
{
    std::string commandString = "summon FallingSand ";
    commandString += std::to_string(floorStartLocationi.x) + " ";
    commandString += std::to_string(floorStartLocationi.y+4) + " ";
    commandString += std::to_string(floorStartLocationi.z) + " {";
    return commandString;
    
    //std::string commandString = "summon FallingSand ~ ~2 ~ {";
    
    //return commandString;
}

std::string MCSchematic::StartCommandColumn(MC3DIntPoint &location)
{
//id:FallingSand, TileID:137, Time:1, TileEntityData: { auto:1b, Command:"summon FallingSand -504 5 -536  {
    std::string commandString = "id:FallingSand, TileID:137, Time:1,DropItem:0, TileEntityData: { auto:1b, Command:\"summon FallingSand ";
    commandString += std::to_string(location.x) + " ";
    commandString += std::to_string(location.y+4) + " ";
    commandString += std::to_string(location.z) + " {";
    return commandString;
}

std::string MCSchematic::AddCommandToColumn(std::string &command)
{
//id:FallingSand, TileID:137, Time:1, TileEntityData: { auto:1b, Command:\"/say one\" } , Passengers: [{
    std::string commandString = "id:FallingSand, TileID:137, Time:1,DropItem:0, TileEntityData: { auto:1b, Command:\\\"";
    commandString += command;
    commandString += "\\\" } , Passengers: [{";
    return commandString;
}

std::string MCSchematic::EndCommandColumn(int commandsAdded)//10
{
//id:FallingSand, TileID:137, Time:1, TileEntityData: { auto:1b, Command:\"/fill ~ ~ ~ ~ ~-10 ~ air 0 replace\" }} ] } ] } ] } ] } ] } ] } ] } ] } ] } ] }" } , Passengers: [{
    std::string commandString = "id:FallingSand, TileID:137, Time:1,DropItem:0, TileEntityData: { auto:1b, Command:\\\"/fill ~ ~ ~ ~ ~-";
    commandString += std::to_string((int)(commandsAdded/2));
    commandString += " ~ air 0 replace\\\" }";
    for(int i=0;i<commandsAdded;i++)
        commandString += "}]";
    commandString +="}\" },Passengers: [{";
    return commandString;
}

std::string MCSchematic::EndMultiCommandBlock(int numColumns)//3
{
//id:FallingSand, TileID:137, Time:1, TileEntityData: { auto:1b, Command:"/fill ~ ~ ~ ~ ~-3 ~ air 0 replace" } } ] } ] } ] }

    std::string commandString = "id:FallingSand, TileID:137, Time:1,DropItem:0, TileEntityData: { auto:1b, Command:\"/fill ~ ~ ~ ~ ~-";
    commandString += std::to_string((int)(numColumns/2));
    commandString += " ~ air 0 replace\" }";
    for(int i=0;i<numColumns;i++)
        commandString += "}]";
    commandString +="}";
    return commandString;
}
/*
std::string MCSchematic::ConvertCommandsToBlockString(
    std::vector<std::string> &commands,
    std::vector<std::string> &deferred_commands)
{
    
    //CraftMasterServer.gProxyTimeout = 50;
    int count = 0;
    int deferredCount = 0;
    int prepCommandCount = 0;
    std::vector<std::string> prepCommands;
    std::string startString = "All players will be de-Opped until schematic placement is complete.";
    prepCommands.push_back(startString);
    
    //Add deOp and Op commands to command stream

    for(int i=0;i<CraftMasterServer.gPlayerArray.length;i++)
    {
        if(CraftMasterServer.gPlayerArray[i] != "Craftmaster")
        {
            var deOpCommand = "/deop " + CraftMasterServer.gPlayerArray[i];
            var opCommand = "/op " + CraftMasterServer.gPlayerArray[i];
            
            prepCommands.push(deOpCommand);
            CraftMasterServer.deferred_commands.push(opCommand);
        }
    }
    
    
    std::string flushCommand = "/save-all flush";
    //TODO
    //var pauseServerCommand = "/save-off";
    deferred_commands.push_back(flushCommand);
    deferred_commands.push_back("Schematic Placement Complete!");
    
    //Loop through them all and add to command string
    
    
}
*/

void    MCSchematic::GetCommandBlockFloorBounds(MC3DIntPoint &start, MC3DIntPoint &end)
{
    start.x = floorStartLocation.x;
    start.y = floorStartLocation.y;
    start.z = floorStartLocation.z;
    end.x = floorEndLocation.x;
    end.y = floorEndLocation.y;
    end.z = floorEndLocation.z;
}

void MCSchematic::GenerateFillCommands(MC3DIntPoint &location,std::string &cmcPath, int rotation, std::vector<MCCommandQueueEntry> &finalCommandEntries)
{
    int columnsAllowed = 15;
    int maxHeight = 120;
	
    if(cmcPath[0] == '.')
    {
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
        wwwPath += cmcPath.substr(2);
        cmcPath = wwwPath;
    }
    
    FILE *regionFile = fopen(cmcPath.c_str(), "rb");
	if(!regionFile)
        return;
	
	fseek(regionFile,0,SEEK_END);
	size_t			fileSize = ftell(regionFile);
	fseek(regionFile,0,SEEK_SET);

	char			*fileData = (char*)malloc(fileSize);
	if(!fileData)
		return;

	fread(fileData,fileSize,1,regionFile);
	fclose(regionFile);
    
    std::string fixedText = fileData;
//alert(fixedText);
    std::vector<std::string> lines = MCSplitStringSTD(fixedText,'\n' );
    
    std::vector<std::string> commandStrings;
    std::vector<std::string> deferredCommands;
    
    int i=0;
    //alert(" Lines = " + lines.length);
    for(i=0;i<lines.size();i++)
    {
        if(lines[i][0] == '#')
        {
            continue;
        }
        //alert(lines[i]);
        std::vector<std::string> items = MCSplitStringSTD(lines[i],',' );
        
        if(items.size() < 8){
            //alert("Wha?");
            continue;
        }
        
        std::vector<MCFillCommand> fillObjects;
        
        MCFillCommand temp(items);
		
        int dx = temp.x2 - temp.x;
        int dy = temp.y2 - temp.y;
        int dz = temp.z2 - temp.z;
        
        int volume = dx*dy*dz;
        
        if(volume < 4096)
        {
            fillObjects.push_back(temp);
        }
        else
        {
            //console.log("Volume too big " + volume);
            
            int numChunks = 1 + (volume / 4096);
            //console.log("Num chunks " + numChunks);
            
            int longestSide=NB_MAX(abs(dx), abs(dy), abs(dz));
            //console.log("Longest side " + longestSide);
            
            int newDX= dx;
            int newDY= dy;
            int newDZ= dz;
        
            switch (longestSide) {
                case 0:
                    newDX = (int)floor(dx/numChunks);
                    break;
                case 1:
                    newDY = (int)floor(dy/numChunks);
                    break;
                case 2:
                    newDZ = (int)floor(dz/numChunks);
                    break;
            }
            
            for(int f = 0; f < numChunks; f++ ) {
                switch (longestSide) {
                    case 0: {
                        temp.x2 = temp.x + newDX;
                        if(temp.x2-temp.x > dx)
                            temp.x2 = temp.x + dx;
                        fillObjects.push_back(temp);
                        temp.x += newDX;
                    }
                    break;
                    case 1: {
                        temp.y2 = temp.y + newDY;
                        if(temp.y2-temp.y > dx)
                            temp.y2 = temp.y + dy;
                        fillObjects.push_back(temp);
                        temp.y += newDY;
                    }
                    break;
                    case 2: {
                        temp.z2 = temp.z + newDZ;
                        if(temp.z2-temp.z > dz)
                            temp.z2 = temp.z + dz;
                        fillObjects.push_back(temp);
                        temp.z += newDZ;
                    }
                    break;
                }
            }
        }
        
        for(int f = 0; f < fillObjects.size(); f++)
        {
            int lx = location.x;
            int ly = location.y + 1;
            int lz = location.z;
            
            MCFillCommand fillCommand(items);
            fillCommand.x = fillObjects[f].x;
            fillCommand.y = fillObjects[f].y;
            fillCommand.z = fillObjects[f].z;
            fillCommand.x2 = fillObjects[f].x2;
            fillCommand.y2 = fillObjects[f].y2;
            fillCommand.z2 = fillObjects[f].z2;
            
            fillCommand.x += lx;
            fillCommand.y += ly;
            fillCommand.z += lz;
            fillCommand.x2 += lx;
            fillCommand.y2 += ly;
            fillCommand.z2 += lz;
            
            fillCommand.blockName = fillObjects[f].blockName;
            fillCommand.dataValue = fillObjects[f].dataValue;
            
            std::string command = "/fill ";
            command += std::to_string(fillCommand.x) + " ";
            command += std::to_string(fillCommand.y) + " ";
            command += std::to_string(fillCommand.z) + " ";
            command += std::to_string(fillCommand.x2) + " ";
            command += std::to_string(fillCommand.y2) + " ";
            command += std::to_string(fillCommand.z2) + " ";
            command += fillCommand.blockName + " ";
            command += std::to_string(fillCommand.dataValue) + " ";
            
            if(items.size() >= 9)
                command = command +  "replace " + urlDecode(fillObjects[f].tagString);
            
            //fillCommand.command = command;
            size_t torchPos = command.find("torch");
//TODO: add pressure plates
            if(torchPos != std::string::npos ||
                command.find("door") != std::string::npos ||
                command.find("water") != std::string::npos ||
                command.find("lava") != std::string::npos ||
                command.find("ladder") != std::string::npos ||
                command.find("button") != std::string::npos ||
                command.find("lever") != std::string::npos ||
                command.find("wire") != std::string::npos ||
                command.find("bed") != std::string::npos ||
                command.find("sign") != std::string::npos ||
                command.find("banner") != std::string::npos)
            {
                deferredCommands.push_back(command);
            }
            else
            {
                commandStrings.push_back(command);
            }
        }
    }
    
    
    std::vector<std::string> finalCommands;

    int sX=sceneX;
    int sY=sceneY;
    int sZ=sceneZ;
    
    if(rotation % 180 != 0)
    {
        sZ = sceneX;
        sX = sceneZ;
    }
//  Determine command block floor location
    floorStartLocation.x = location.x;
    floorStartLocation.y = sY + location.y+1;
    floorStartLocation.z = location.z;
    
    floorEndLocation.x = location.x + sX;
    floorEndLocation.y = sY + location.y+1;
    floorEndLocation.z = location.z + sZ;
	
    //TODO: fixme
    std::string userName = "";//GetCraftMasterServers()->GetUserName();
    
	std::string tpCommand = "/tp " + userName  + " " +
						std::to_string(floorStartLocation.x + (int)(floorEndLocation.x -floorStartLocation.x)/2) + " " +
						std::to_string(location.y+1) + " " +
						std::to_string(floorStartLocation.z-2);
	
	
	commandStrings.insert(commandStrings.begin(),tpCommand);
	
	commandStrings.insert(commandStrings.begin(),"/scoreboard objectives setdisplay sidebar percent_done");
	
	commandStrings.insert(commandStrings.begin(),"/scoreboard objectives add percent_done trigger Building schematic...");
	
	
	
    for(i=0;i<commandStrings.size();i++)
        finalCommands.push_back(commandStrings[i]);
    for(i=0;i<deferredCommands.size();i++)
        finalCommands.push_back(deferredCommands[i]);
	
	finalCommands.push_back("/scoreboard players add " + userName + " percent_done ");
	
	
	//std::vector<std::string> clearCommands;
	
	int columnHeight = columnsAllowed-3;
	
    int numCommands = (int)finalCommands.size();
    int floorWidth = (int)std::abs(floorEndLocation.x - floorStartLocation.x);
    int floorHeight = (int)std::abs(floorEndLocation.z-floorStartLocation.z);
    
    int floorArea = floorWidth*floorHeight;
    
	
    int maxColumnHeight = maxHeight - floorStartLocation.y-4;

    while(columnHeight > maxColumnHeight)
        columnHeight--;
    
    int columnVolume = floorArea * columnHeight;
    while(columnVolume < numCommands)
    {
        if(columnHeight < maxColumnHeight)
            columnHeight++;
        else
            floorWidth++;
        
        floorArea = floorWidth*floorHeight;
        
        columnVolume = floorArea * columnHeight;
    }
    
//    int numColumns = ((int)(((float)numCommands)/((float)columnHeight)))+1;
    
    std::string finalCommandString;

    
    int currentCommand = 0;
    MC3DIntPoint columnLocation;
    columnLocation.x = floorStartLocation.x+1;
    columnLocation.y = floorStartLocation.y;
    columnLocation.z = floorStartLocation.z;
	
    // Where do we put "main" - corner of command block floor
    finalCommandString = StartMultiCommandBlock(columnLocation);
	MC3DIntPoint currentLocation = columnLocation;
	
	columnLocation.x++;
	bool isFirstCommand = true;
	int columnsConsumed = 0;
	int numMultiBlocks = 1;
	
    while(currentCommand < finalCommands.size())
    {
        //Determine which command block in the floor we are replacing
        
        //Loop through commands
        finalCommandString += StartCommandColumn(columnLocation);
        //id:FallingSand, TileID:137, Time:1, TileEntityData: { auto:1b, Command:"summon FallingSand -504 5 -536  {
 
        //Pull this from the proper list
		int blocksConsumed = 0;
        for(i=0;	i<columnHeight &&
						currentCommand < finalCommands.size() &&
						(i==0 || currentCommand != commandStrings.size()) //&&
						//(i==0 || currentCommand != commandStrings.size() + clearCommands.size() )
				;i++)
        {
            finalCommandString += AddCommandToColumn(finalCommands[currentCommand++]);
			blocksConsumed++;
        }
        //id:FallingSand, TileID:137, Time:1, TileEntityData: { auto:1b, Command:\"/say one\" } , Passengers: [{
		//Actual limit is 32500
		int numSayCommands = 0;
		columnsConsumed++;
		
		if((finalCommandString.size() >= 28000 || columnsConsumed >= columnHeight-2))
		{
			if(columnLocation.x - floorStartLocation.x >= floorWidth-1)
			{
				columnLocation.x = floorStartLocation.x;
				columnLocation.z ++;
			}
			
			std::string sayCommand = "/setblock ";
			sayCommand += std::to_string(columnLocation.x) + " ";
			sayCommand += std::to_string(columnLocation.y) + " ";
			sayCommand += std::to_string(columnLocation.z) + " ";
			sayCommand += "command_block 5 replace {Command:\\\\\\\"/scoreboard players add " + userName + " percent_done \\\\\\\",auto:1b }";
			
			finalCommandString += AddCommandToColumn(sayCommand);
			numSayCommands++;
			
			finalCommandString += EndCommandColumn(numSayCommands + blocksConsumed);//10
			//id:FallingSand, TileID:137, Time:1, TileEntityData: { auto:1b, Command:\"/fill ~ ~ ~ ~ ~-10 ~ air 0 replace\" }} ] } ] } ] } ] } ] } ] } ] } ] } ] } ] }" } , Passengers: [{
			
			columnLocation.x++;
			
			finalCommandString+=EndMultiCommandBlock(columnsConsumed);
			
			MCCommandQueueEntry entry(finalCommandString, "advMode.setCommand", currentLocation);
			if(isFirstCommand)
			{
				isFirstCommand = false;
				entry.fCommandBlockType = "REDSTONE";
			}
			
			finalCommandEntries.push_back(entry);
			
			finalCommandString = StartMultiCommandBlock(columnLocation);
			currentLocation = columnLocation;
			columnsConsumed = 0;
			numMultiBlocks++;
			
			columnLocation.x++;
			if(columnLocation.x - floorStartLocation.x >= floorWidth)
			{
				columnLocation.x = floorStartLocation.x+1;
				columnLocation.z ++;
			}
		}
		else
		{
	
			columnLocation.x++;
			if(columnLocation.x - floorStartLocation.x >= floorWidth)
			{
				columnLocation.x = floorStartLocation.x+1;
				columnLocation.z ++;
			}
			
			finalCommandString += EndCommandColumn(blocksConsumed);//10
			//id:FallingSand, TileID:137, Time:1, TileEntityData: { auto:1b, Command:\"/fill ~ ~ ~ ~ ~-10 ~ air 0 replace\" }} ] } ] } ] } ] } ] } ] } ] } ] } ] } ] }" } , Passengers: [{
			
		}
    }
    
    finalCommandString+=EndMultiCommandBlock(columnsConsumed);


	MCCommandQueueEntry entry(finalCommandString, "advMode.setCommand", currentLocation);
	if(isFirstCommand)
	{
		isFirstCommand = false;
		entry.fCommandBlockType = "REDSTONE";
	}
	
	finalCommandEntries.push_back(entry);
	
	//Replace all progress commands with proper value
	std::string newString;
	for(i=0;i<(int)finalCommandEntries.size();i++)
	{
		//determine percent to go up each time and change the string
		int percentPerMultiBlock = 100/numMultiBlocks+1;
		if(percentPerMultiBlock > 100)
			percentPerMultiBlock = 100;
		
		std::string oldString = "/scoreboard players add " + userName + " percent_done ";
		newString = oldString + std::to_string(percentPerMultiBlock);
		ReplaceStringInPlace(finalCommandEntries[i].fCommand,oldString,newString);
	}
	
	//Give the floor one more column
	floorEndLocation.z = columnLocation.z + 1;
	
	//Clear all of the command blocks
	//It might take more than 1 fill.  So, we need to make a multi-block
	std::string block = "air";
	int data=0;
	std::string entityData = "";

	MC3DIntPoint endPoint = floorEndLocation;
	endPoint.y += columnHeight + 4;
	
	MCFillCommand clearCommand(floorStartLocation, endPoint, block, data, entityData);
	std::vector<std::string> clearStrings;
	clearCommand.GetCommandStrings(clearStrings, true);
	
	std::string clearString;
	MC3DIntPoint clearBlockLocation = floorEndLocation;
	clearBlockLocation.x-=1;
	
    clearString = StartMultiCommandBlock(clearBlockLocation);
	clearString += StartCommandColumn(floorEndLocation);
	std::string  scoreboardClear= "/scoreboard objectives remove percent_done";
	clearString += AddCommandToColumn(scoreboardClear);
	for(i=0;i<clearStrings.size();i++)
		clearString += AddCommandToColumn(clearStrings[i]);
	clearString += EndCommandColumn((int)clearStrings.size()+1);//10
    clearString+=EndMultiCommandBlock(1);
	
	MCCommandQueueEntry clearEntry(clearString, "advMode.setCommand", clearBlockLocation);
	finalCommandEntries.push_back(clearEntry);
	
	//Test for the progress being done.
	//This needs to be a AUTO (repeat)
	MC3DIntPoint scoreboardTestLocation = floorEndLocation;
	scoreboardTestLocation.x-=2;

	std::string scoreTestCommand = "/scoreboard players test * percent_done 100";
	MCCommandQueueEntry scoreTestEntry(scoreTestCommand, "advMode.setCommand", scoreboardTestLocation);
	scoreTestEntry.fCommandBlockType = "AUTO";
	finalCommandEntries.push_back(scoreTestEntry);
	
	
	
}

//Fill *************************
void SWAP_IF_LARGER(int &x, int &x2)
{
	int temp;
	if(x > x2)
	{
		temp=x;
		x=x2;
		x2=temp;
	}
}

MCFillCommand::MCFillCommand(std::vector<std::string> &paramList)
{
    x = stoi(paramList[0]);
    y = stoi(paramList[1]);
    z = stoi(paramList[2]);
    x2 = stoi(paramList[3]);
    y2 = stoi(paramList[4]);
    z2 = stoi(paramList[5]);
	SWAP_IF_LARGER(x,x2);
	SWAP_IF_LARGER(y,y2);
	SWAP_IF_LARGER(z,z2);
	
    blockName = paramList[6];
    dataValue = stoi(paramList[7]);
    
    if(paramList.size() >= 9)
	{
		std::string tagStringTemp="";
		for(int i=8;i<paramList.size();i++)
		{
			tagStringTemp += paramList[i];
			if(i < paramList.size()-1)
				tagStringTemp += ",";
		}
		
        tagString = urlDecode(tagStringTemp);
	}
}

MCFillCommand::MCFillCommand(MC3DIntPoint p1, MC3DIntPoint p2, std::string &block, int data, std::string &entityData)
{
	x = p1.x;
    y = p1.y;
    z = p1.z;
    x2 = p2.x;
    y2 = p2.y;
    z2 = p2.z;
	SWAP_IF_LARGER(x,x2);
	SWAP_IF_LARGER(y,y2);
	SWAP_IF_LARGER(z,z2);
	
	blockName = block;
	dataValue = data;
	
	tagString = entityData;
	
}
int	MCFillCommand::Volume()
{
    int dx = x2 - x;
	int dy = y2 - y;
	int dz = z2 - z;
        
	int volume = dx*dy*dz;
	
	return volume;
}

void     MCFillCommand::GetCommandStrings(std::vector<std::string> &commandStrings, bool fillCommand)
{
	int chunkSize = 4000;
	
	if(Volume() < chunkSize)
	{
		std::string command = "";
		
		if(fillCommand)
		{
			command = command + "/fill ";
			command = command + std::to_string(this->x) + " ";
			command = command + std::to_string(this->y) + " ";
			command = command + std::to_string(this->z) + " ";
			command = command + std::to_string(this->x2) + " ";
			command = command + std::to_string(this->y2) + " ";
			command = command + std::to_string(this->z2) + " ";
			command = command + this->blockName + " ";
			command = command + std::to_string(this->dataValue);
				
			if(this->tagString != "")
			{
				//Must add enough backslashes so that signs and command blocks work
				std::string backslashedTag = this->tagString;
                //ReplaceStringInPlace(backslashedTag,"\"","\\\\\\\"");
				command = command + " " +  backslashedTag;
			}
		}
		else
		{
			command = command + std::to_string(this->x) + ",";
			command = command + std::to_string(this->y) + ",";
			command = command + std::to_string(this->z) + ",";
			command = command + std::to_string(this->x2) + ",";
			command = command + std::to_string(this->y2) + ",";
			command = command + std::to_string(this->z2) + ",";
			command = command + this->blockName + ",";
			command = command + std::to_string(this->dataValue);
				
			if(this->tagString != "")
				command = command + "," +  urlEncode(this->tagString);
			
			
		}
		commandStrings.push_back(command);
    }
	else
	{
		fx=(float)x;
		fy= (float)y;
		fz= (float)z;
		fx2= (float)x2;
		fy2= (float)y2;
		fz2= (float)z2;
	
        std::vector<MCFillCommand> fillObjects;
		MCFillCommand temp = *this;
		
		//console.log("Volume too big " + volume);
            
		float dx = fx2 - fx;
		float dy = fy2 - fy;
		float dz = fz2 - fz;
		
		
	
		float numChunks = (float)(1 + (Volume() / chunkSize));
		
		//console.log("Num chunks " + numChunks);
		
		int longestSide=NB_MAX((int)abs(dx), (int)abs(dy), (int)abs(dz));
		//console.log("Longest side " + longestSide);
		
		float newDX= dx;
		float newDY= dy;
		float newDZ= dz;
	
		switch (longestSide) {
			case 0:
				newDX = (dx/numChunks);
				while(newDX ==0) {
					numChunks /=2;
					newDX = (dx/numChunks);
				}
				break;
			case 1:
				newDY = (dy/numChunks);
				while(newDY ==0) {
					numChunks /=2;
					newDY = (dy/numChunks);
				}
				break;
			case 2:
				newDZ = (dz/numChunks);
				while(newDZ ==0) {
					numChunks /=2;
					newDZ = (dz/numChunks);
				}
				break;
		}
		
		numChunks = ceil(numChunks);
		for(int f = 0; f < numChunks; f++ ) {
			switch (longestSide) {
				case 0: {
					temp.fx2 = temp.fx + newDX;
					if(temp.fx2-temp.fx > dx)
						temp.fx2 = temp.fx + dx;
					
					temp.x=(int)lroundf(temp.fx);
					temp.y=(int)lroundf(temp.fy);
					temp.z=(int)lroundf(temp.fz);
					temp.x2=(int)lroundf(temp.fx2);
					temp.y2=(int)lroundf(temp.fy2);
					temp.z2=(int)lroundf(temp.fz2);

					fillObjects.push_back(temp);
					temp.fx += newDX;
				}
				break;
				case 1: {
					temp.fy2 = temp.fy + newDY;
					if(temp.fy2-temp.fy > dy)
						temp.fy2 = temp.fy + dy;
					
					temp.x=(int)lroundf(temp.fx);
					temp.y=(int)lroundf(temp.fy);
					temp.z=(int)lroundf(temp.fz);
					temp.x2=(int)lroundf(temp.fx2);
					temp.y2=(int)lroundf(temp.fy2);
					temp.z2=(int)lroundf(temp.fz2);

					fillObjects.push_back(temp);
					temp.fy += newDY;
				}
				break;
				case 2: {
					temp.fz2 = temp.fz + newDZ;
					if(temp.fz2-temp.fz > dz)
						temp.fz2 = temp.fz + dz;
					
					temp.x=(int)lroundf(temp.fx);
					temp.y=(int)lroundf(temp.fy);
					temp.z=(int)lroundf(temp.fz);
					temp.x2=(int)lroundf(temp.fx2);
					temp.y2=(int)lroundf(temp.fy2);
					temp.z2=(int)lroundf(temp.fz2);
					
					fillObjects.push_back(temp);
					temp.fz += newDZ;
				}
				break;
			}		}
		
		for(int f = 0;f<fillObjects.size();f++) {
			fillObjects[f].GetCommandStrings(commandStrings, fillCommand);
		}
	}
	
}

void            MCFillCommand::Rotate(int angle, MCSchematic &schematic)
{
//    MCFillCommand temp = *this;
//    
//    //Get schematic dimensions
//    int sceneX, sceneY, sceneZ;
//    schematic.GetDimensions(sceneX, sceneY, sceneZ);
//    
//    //Need to grab this before rotating
//    //Determine block index of first block in chunk
//    int blockIndex = x + z*sceneX + y*sceneX*sceneZ;
//    
//    angle       =   angle % 360;
//    if(angle < 0)   angle += 360;
//    
//    if(angle == 270)
//    {
//        //Swap x + z
//        this->x = temp.z;
//        this->x2 = temp.z2;
//        
//        this->z = temp.x;
//        this->z2 = temp.x2;
//        
//        //Flip V (z values)
//        this->z = sceneX - this->z;
//        this->z2 = sceneX - this->z2;
//    }
//    else if(angle == 180)
//    {
//        //Flip H and V
//        this->x = sceneX - this->x;
//        this->x2 = sceneX - this->x2;
//        this->z = sceneZ - this->z;
//        this->z2 = sceneZ - this->z2;
//        
//    }
//    else if(angle == 90)
//    {
//        //Swap x + z
//        this->x = temp.z;
//        this->x2 = temp.z2;
//        
//        this->z = temp.x;
//        this->z2 = temp.x2;
//        
//        //Flip H (x values)
//        this->x = sceneZ - this->x;
//        this->x2 = sceneZ - this->x2;
//        
//    }
//    
//    //Get block id and data value of first block
//    unsigned char blockID;
//    unsigned char dataValueNew;
//    schematic.GetBlockAndDataValue(blockIndex, blockID, dataValueNew);
//    
//    MCBlock *blockPtr = GetCraftMasterBlocks()->GetBlock(blockID,dataValueNew);
//    
//    if(dataValueNew != this->dataValue)
//        printf("Expected block id %d got %d\n", this->dataValue, dataValueNew);
//    
//    int RotIndex = (int)this->tagString.rfind("Rot:");
//    if(RotIndex != -1)
//    {
//        //Rotation is in tag string - skulls
//        std::string rotString1 = this->tagString.substr(0,RotIndex+4);
//        
//        std::string rotString2 = this->tagString.substr(RotIndex+4);
//        
//        std::string::size_type rotString3Size;
//
//        int oldDataValue = std::stoi (rotString2,&rotString3Size);
//        
//        std::string rotString3 = rotString2.substr(rotString3Size);
//        
//        int newDataValue = blockPtr->Rotate(angle,oldDataValue);
//        
//        this->tagString  = rotString1 + std::to_string(newDataValue) + rotString3;
//  
//    }
//    else
//    {
//        this->dataValue = blockPtr->Rotate(angle,this->dataValue);
//    }
}

