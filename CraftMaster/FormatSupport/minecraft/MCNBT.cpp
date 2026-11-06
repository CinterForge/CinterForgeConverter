/* * -----------------------------------------------------------------------------
 * "THE BEER-WARE LICENSE" (Revision 42):
 * Lukas Niederbremer <webmaster@flippeh.de> and Clark Gaebel <cg.wowus.cg@gmail.com>
 * wrote this file. As long as you retain this notice you can do whatever you
 * want with this stuff. If we meet some day, and you think this stuff is worth
 * it, you can buy us a beer in return.
 * -----------------------------------------------------------------------------
 */


//#include "nbt.h"
#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Core/CraftMasterTypes.h"
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/Assets/CraftMasterImageLoader.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBTTypes.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBT.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBTWriter.h"
#include "CraftMaster/Assets/CraftMasterZip.h"

#include <stdio.h>
#include <stdlib.h>
#include <map>
#include <string>
#include <vector>

MCTileEntity::MCTileEntity(MCNodeMap &entityNodeMap)
{
	MCIntNode *xNode=(MCIntNode*)entityNodeMap["x"];
	MCIntNode *yNode=(MCIntNode*)entityNodeMap["y"];
	MCIntNode *zNode=(MCIntNode*)entityNodeMap["z"];
	
	x = xNode->GetValue();
	y = yNode->GetValue();
	z = zNode->GetValue();
	
	
	MCStringNode *idNode=(MCStringNode*)entityNodeMap["id"];
	entityID = idNode->GetValue();

}


MCSign::MCSign(MCSign &other) {
    
    villageName = "None";
    x = other.x;
    y = other.y;
    z = other.z;
    entityID = other.entityID;

    text[0] = other.text[0];
    text[1] = other.text[1];
    text[2] = other.text[2];
    text[3] = other.text[3];
    
}

MCSign::MCSign(MCNodeMap &entityNodeMap) : MCTileEntity(entityNodeMap)
{
    villageName = "None";
    for (int i = 0; i < 4; i++)
        text[i] = "";

    // Old format
    MCStringNode *text1Node = (MCStringNode*)entityNodeMap["Text1"];
    MCStringNode *text2Node = (MCStringNode*)entityNodeMap["Text2"];
    MCStringNode *text3Node = (MCStringNode*)entityNodeMap["Text3"];
    MCStringNode *text4Node = (MCStringNode*)entityNodeMap["Text4"];

    if (text1Node || text2Node || text3Node || text4Node)
    {
        text[0] = text1Node ? text1Node->GetValue() : "";
        text[1] = text2Node ? text2Node->GetValue() : "";
        text[2] = text3Node ? text3Node->GetValue() : "";
        text[3] = text4Node ? text4Node->GetValue() : "";
        return;
    }

    // New format: front_text.messages
    MCCompoundNode *frontTextNode = (MCCompoundNode*)entityNodeMap["front_text"];
    if (frontTextNode)
    {
        MCNodeMap &frontMap = frontTextNode->GetNodeMap();
        MCListNode *messagesNode = (MCListNode*)frontMap["messages"];
        if (messagesNode)
        {
            std::vector<MCNode*> &msgs = messagesNode->GetValue();
            for (size_t i = 0; i < msgs.size() && i < 4; i++)
            {
                MCStringNode *msgNode = (MCStringNode*)msgs[i];
                if (msgNode)
                    text[i] = msgNode->GetValue();
            }
        }
    }
}



MCChest::MCChest(MCChest &other) {

    x = other.x;
    y = other.y;
    z = other.z;
    entityID = other.entityID;

    contents = other.contents;
    villageName = "None";
    
}

MCChest::MCChest(MCNodeMap &entityNodeMap) : MCTileEntity(entityNodeMap)
{
    villageName = "None";
    // Direct stored items
    if (MCNode *itemsBase = entityNodeMap["Items"])
    {
        if (itemsBase->GetType() == TAG_LIST)
        {
            MCListNode *itemsNode = (MCListNode*)itemsBase;
            int numItems = (int)itemsNode->GetNodeCount();

            for (int i = 0; i < numItems; i++)
            {
                MCCompoundNode *itemNode = (MCCompoundNode*)itemsNode->GetValue()[i];
                if (!itemNode)
                    continue;

                MCNodeMap &itemMap = itemNode->GetNodeMap();

                MCStringNode *idNode = (MCStringNode*)itemMap["id"];
                if (!idNode || idNode->GetType() != TAG_STRING)
                    continue;

                std::string idString = idNode->GetValue();

                int count = 0;
                if (MCByteNode *countNode = (MCByteNode*)itemMap["Count"])
                    count = countNode->GetValue();

                int slot = 0;
                if (MCByteNode *slotNode = (MCByteNode*)itemMap["Slot"])
                    slot = slotNode->GetValue();
//                printf("slot=%d id=%s count=%d\n", slot, idString.c_str(), count);
                
                MCSlot slotInfo(idString, slot, count);
                contents.push_back(slotInfo);
            }


            return;
        }
    }

    // Loot-table chest
    if (MCStringNode *lootTableNode = (MCStringNode*)entityNodeMap["LootTable"])
    {
        if (lootTableNode->GetType() == TAG_STRING)
        {
            std::string lootTable = lootTableNode->GetValue();
//            printf("Chest has loot table: %s\n", lootTable.c_str());

            if (MCLongNode *seedNode = (MCLongNode*)entityNodeMap["LootTableSeed"])
            {
//                printf("LootTableSeed: %lld\n", (long long)seedNode->GetValue());
            }

            return;
        }
    }
    
    printf("Chest has neither Items nor LootTable.\n");
}

MCStructure::MCStructure(std::string structureName,int x_i, int y_i, int z_i,int width, int height, int length, int rotation_i)
{

    x = x_i;
    y = y_i;
    z = z_i;
	
    entityID = "";
	
    name = structureName;
    author = "";
    metadata = "";
    posX = 0;
    posY = 0;
    posZ = 0;
    sizeX = width;
    sizeY = height;
    sizeZ = length;
	
	if(rotation_i == 90)
		rotation = "CLOCKWISE_90";
	else  if(rotation_i == 180)
		rotation = "CLOCKWISE_180";
	else  if(rotation_i == 270)
		rotation = "COUNTERCLOCKWISE_90";
	else
		rotation = "NONE";
		
    mirror = "NONE";
    mode = "LOAD";
    ignoreEntities = 1;
	
	
    integrity = 1.0f;
    powered = 0;
    showair = 1;
    showboundingbox = 1;
    seed = 0;
}


MCStructure::MCStructure(MCStructure &other) {

    x = other.x;
    y = other.y;
    z = other.z;
    entityID = other.entityID;
	
    name = other.name;
    author = other.author;
    metadata = other.metadata;
    posX = other.posX;
    posY = other.posY;
    posZ = other.posZ;
    sizeX = other.sizeX;
    sizeY = other.sizeY;
    sizeZ = other.sizeZ;
    rotation = other.rotation;
    mirror = other.mirror;
    mode = other.mode;
    ignoreEntities = other.ignoreEntities;
	
	
    integrity = other.integrity;
    powered = other.powered;
    showair = other.showair;
    showboundingbox = other.showboundingbox;
    seed = other.seed;
}

MCStructure::MCStructure(MCNodeMap &entityNodeMap) : MCTileEntity(entityNodeMap)
{
	name=((MCStringNode*)entityNodeMap["name"])->GetValue();
	author=((MCStringNode*)entityNodeMap["author"])->GetValue();
	metadata=((MCStringNode*)entityNodeMap["metadata"])->GetValue();
	posX=((MCIntNode*)entityNodeMap["posX"])->GetValue();
	posY=((MCIntNode*)entityNodeMap["posY"])->GetValue();
	posZ=((MCIntNode*)entityNodeMap["posZ"])->GetValue();
	sizeX=((MCIntNode*)entityNodeMap["sizeX"])->GetValue();
	sizeY=((MCIntNode*)entityNodeMap["sizeY"])->GetValue();
	sizeZ=((MCIntNode*)entityNodeMap["sizeZ"])->GetValue();
	rotation=((MCStringNode*)entityNodeMap["rotation"])->GetValue();
	mirror=((MCStringNode*)entityNodeMap["mirror"])->GetValue();
	mode=((MCStringNode*)entityNodeMap["mode"])->GetValue();
	ignoreEntities=((MCByteNode*)entityNodeMap["ignoreEntities"])->GetValue();
	
	powered=((MCByteNode*)entityNodeMap["powered"])->GetValue();
	showair=((MCByteNode*)entityNodeMap["showair"])->GetValue();
	showboundingbox=((MCByteNode*)entityNodeMap["showboundingbox"])->GetValue();
	
	
	integrity=((MCFloatNode*)entityNodeMap["integrity"])->GetValue();
	seed=(long)((MCLongNode*)entityNodeMap["seed"])->GetValue();

}


void		MCStructure::FreeNodeList()
{
	for(size_t i=0;i<fNodeList.size();i++)
	{
		//delete fNodeList[i];
	}
	fNodeList.clear();
}

void		MCStructure::SetRotation(int rotation_i)
{
	switch(rotation_i)
	{
		case 90:
			rotation="CLOCKWISE_90";
			break;
		case 270:
			rotation="COUNTERCLOCKWISE_90";
			break;
		case 180:
			rotation="CLOCKWISE_180";
			break;
		default:
			rotation="NONE";
			break;
	}
}

MCNodeList	&MCStructure::GetNodeList()
{
	FreeNodeList();
	
	MCStringNode *nameNode=new MCStringNode();
	nameNode->SetName("name");
	nameNode->SetValue(name);
	fNodeList.push_back(nameNode);
	
	
	MCStringNode *authorNode=new MCStringNode();
	authorNode->SetName("author");
	authorNode->SetValue(author);
	fNodeList.push_back(authorNode);
	
	
	MCStringNode *metadataNode=new MCStringNode();
	metadataNode->SetName("metadata");
	metadataNode->SetValue(metadata);
	fNodeList.push_back(metadataNode);
	
	
	MCIntNode *xNode=new MCIntNode();
	xNode->SetName("sizeX");
	xNode->SetValue(sizeX);
	fNodeList.push_back(xNode);
	
	MCIntNode *yNode=new MCIntNode();
	xNode->SetName("sizeY");
	yNode->SetValue(sizeY);
	fNodeList.push_back(yNode);
	
	MCIntNode *zNode=new MCIntNode();
	xNode->SetName("sizeZ");
	zNode->SetValue(sizeZ);
	fNodeList.push_back(zNode);
	
	
	MCIntNode *xpNode=new MCIntNode();
	xpNode->SetName("posX");
	xpNode->SetValue(posX);
	fNodeList.push_back(xpNode);
	
	MCIntNode *ypNode=new MCIntNode();
	ypNode->SetName("posY");
	ypNode->SetValue(posY);
	fNodeList.push_back(ypNode);
	
	MCIntNode *zpNode=new MCIntNode();
	zpNode->SetName("posZ");
	zpNode->SetValue(posZ);
	fNodeList.push_back(zpNode);
	
	
	MCStringNode *rotationNode=new MCStringNode();
	rotationNode->SetName("rotation");
	rotationNode->SetValue(rotation);
	fNodeList.push_back(rotationNode);
	
	
	MCStringNode *mirrorNode=new MCStringNode();
	mirrorNode->SetName("mirror");
	mirrorNode->SetValue(mirror);
	fNodeList.push_back(mirrorNode);
	
	
	MCStringNode *modeNode=new MCStringNode();
	modeNode->SetName("mode");
	modeNode->SetValue(mode);
	fNodeList.push_back(modeNode);
	
	
	MCByteNode *ignoreEntitiesNode=new MCByteNode();
	ignoreEntitiesNode->SetName("ignoreEntities");
	ignoreEntitiesNode->SetValue(ignoreEntities);
	fNodeList.push_back(ignoreEntitiesNode);
	
	
	MCByteNode *poweredNode=new MCByteNode();
	poweredNode->SetName("powered");
	poweredNode->SetValue(powered);
	fNodeList.push_back(poweredNode);
	
	
	MCByteNode *showboundingboxNode=new MCByteNode();
	showboundingboxNode->SetName("showboundingbox");
	showboundingboxNode->SetValue(showboundingbox);
	fNodeList.push_back(showboundingboxNode);
	
	MCByteNode *showairNode=new MCByteNode();
	showairNode->SetName("showair");
	showairNode->SetValue(showair);
	fNodeList.push_back(showairNode);
	
	
	MCFloatNode *integrityNode=new MCFloatNode();
	integrityNode->SetName("integrity");
	integrityNode->SetValue(integrity);
	fNodeList.push_back(integrityNode);
	
	
	MCLongNode *seedNode=new MCLongNode();
	seedNode->SetName("seed");
	seedNode->SetValue(seed);
	fNodeList.push_back(seedNode);
	
	return fNodeList;
}

std::string MCStructure::GetVariantKey()
{
	std::string tempString = "{";
			
	tempString += "metadata:\""+this->metadata+"\",";
	tempString += "mirror:\""+this->mirror+"\",";
	tempString += "author:\""+this->author+"\",";
	tempString += "rotation:\""+this->rotation+"\",";
	tempString += "id:\"Structure\",";
	tempString += "name:\""+this->name+"\",";
	tempString += "mode:\""+this->mode+"\",";
	
	tempString += "ignoreEntities:"+std::to_string(this->ignoreEntities)+"b,";
	tempString += "powered:"+std::to_string(this->powered)+"b,";
	tempString += "seed:"+std::to_string(this->seed)+"L,";
	tempString += "integrity:"+std::to_string(this->integrity)+"f,";
	tempString += "showair:"+std::to_string(this->showair)+"b,";
	tempString += "showboundingbox:"+std::to_string(this->showboundingbox)+"b,";
	tempString += "posX:"+std::to_string(this->posX)+",";
	tempString += "posY:"+std::to_string(this->posY)+",";
	tempString += "posZ:"+std::to_string(this->posZ)+",";
	tempString += "sizeX:"+std::to_string(this->sizeX)+",";
	tempString += "sizeY:"+std::to_string(this->sizeY)+",";
	tempString += "sizeZ:"+std::to_string(this->sizeZ);
	
	
	tempString = tempString + " }";
	
	return tempString;
}


MCCommand::MCCommand(std::string command_i)
{
	command = command_i;
	trackOutput = true;
	mode = "SEQUENCE";
	conditional = false;
	automatic = true;
}

MCCommand::~MCCommand()
{
	FreeNodeList();
}
void		MCCommand::FreeNodeList()
{
	for(size_t i=0;i<fNodeList.size();i++)
	{
		//delete fNodeList[i];
	}
	fNodeList.clear();
}

MCVillageInfo::MCVillageInfo(MCVillageInfo &other)
{
    x = other.x;
    y = other.y;
    z = other.z;
    entityID = other.entityID;
    nameForSorting = other.nameForSorting;

    bellX = other.bellX;
    bellY = other.bellY;
    bellZ = other.bellZ;

    minX = other.minX;
    minZ = other.minZ;
    maxX = other.maxX;
    maxZ = other.maxZ;

    villagerCount = other.villagerCount;
    ironGolemCount = other.ironGolemCount;
    bellCount = other.bellCount;

    chestCount = other.chestCount;
    signCount = other.signCount;
    totalChestItems = other.totalChestItems;

    villagersByProfession = other.villagersByProfession;
}

MCVillageInfo::MCVillageInfo(MCNodeMap &entityNodeMap) : MCTileEntity(entityNodeMap)
{
    bellX = x;
    bellY = y;
    bellZ = z;

    minX = x;
    minZ = z;
    maxX = x;
    maxZ = z;

    villagerCount = 0;
    ironGolemCount = 0;
    bellCount = 1;

    nameForSorting = "Village_" + std::to_string(bellX) + "_" + std::to_string(bellZ);
}
MCNodeList	&MCCommand::GetNodeList()
{
	FreeNodeList();
	
	
	MCStringNode *commandNode=new MCStringNode();
	commandNode->SetName("Command");
	commandNode->SetValue(command);
	fNodeList.push_back(commandNode);
	
	
	MCStringNode *modeNode=new MCStringNode();
	modeNode->SetName("mode");
	modeNode->SetValue(mode);
	fNodeList.push_back(modeNode);
	
	
	MCStringNode *customNameNode=new MCStringNode();
	customNameNode->SetName("CustomName");
	customNameNode->SetValue("@");
	fNodeList.push_back(customNameNode);
	
	
	MCStringNode *idNode=new MCStringNode();
	idNode->SetName("id");
	idNode->SetValue("Control");
	fNodeList.push_back(idNode);
	
	MCByteNode *trackOutputNode=new MCByteNode();
	trackOutputNode->SetName("TrackOutput");
	trackOutputNode->SetValue(trackOutput);
	fNodeList.push_back(trackOutputNode);
	
	MCIntNode *successNode=new MCIntNode();
	successNode->SetName("successCount");
	successNode->SetValue(1);
	fNodeList.push_back(successNode);
	
	
	MCByteNode *conditionMetNode=new MCByteNode();
	conditionMetNode->SetName("conditionMet");
	conditionMetNode->SetValue(1);
	fNodeList.push_back(conditionMetNode);
	
	MCByteNode *autoNode=new MCByteNode();
	autoNode->SetName("auto");
	autoNode->SetValue(automatic);
	fNodeList.push_back(autoNode);
	
	
	MCByteNode *poweredNode=new MCByteNode();
	poweredNode->SetName("powered");
	poweredNode->SetValue(0);
	fNodeList.push_back(poweredNode);
	
	return fNodeList;
}

// short
void MCSwap2(void *v)
{
    char    in[2], out[2];
    memcpy(in, v, 2);
    out[0] = in[1];
    out[1] = in[0];
    memcpy(v, out, 2);
}
// int and float
void MCSwap4(void *v)
{
    char    in[4], out[4];
    memcpy(in, v, 4);
    out[0] = in[3];
    out[1] = in[2];
    out[2] = in[1];
    out[3] = in[0];
    memcpy(v, out, 4);
}
// long double
void MCSwap8(void *v)
{
    char    in[8], out[8];
    memcpy(in, v, 8);
    out[0] = in[7];
    out[1] = in[6];
    out[2] = in[5];
    out[3] = in[4];
    out[4] = in[3];
    out[5] = in[2];
    out[6] = in[1];
    out[7] = in[0];
    memcpy(v, out, 8);
}

MCNode::MCNode() 
{
	std::string tempString((char*)"");
	nodeName = tempString;
	fParentIsList = false;
}
MCNode::~MCNode() 
{
}
	
void	MCNode::SetName(const char *name)	
{
	if(!name) 
		return; 
	std::string tempString(name);
	nodeName.reserve(strlen(name) + 1);
	nodeName = tempString;
}
	

MCEndNode	*MCEndNode::Make()
{
	MCEndNode * tempNode = new MCEndNode;
	return tempNode;
}

MCByteNode	*MCByteNode::Make(char *name,unsigned char value)
{
	MCByteNode * tempNode = new MCByteNode;
	tempNode->SetName(name);
	tempNode->SetValue(value);
	return tempNode;
}

MCShortNode	*MCShortNode::Make(char *name,short value)  
{ 
	MCShortNode * tempNode = new MCShortNode;
	tempNode->SetName(name);
	tempNode->SetValue(value);
	return tempNode;
}


MCIntNode	*MCIntNode::Make(char *name,int32 value)  
{ 
	MCIntNode * tempNode = new MCIntNode;
	tempNode->SetName(name);
	tempNode->SetValue(value);
	return tempNode;
}


MCLongNode	*MCLongNode::Make(char *name,int64_t value)  
{ 
	MCLongNode * tempNode = new MCLongNode;
	tempNode->SetName(name);
	tempNode->SetValue(value);
	return tempNode;
}


MCFloatNode	*MCFloatNode::Make(char *name,float value)  
{ 
	MCFloatNode * tempNode = new MCFloatNode;
	tempNode->SetName(name);
	tempNode->SetValue(value);
	return tempNode;
}


MCDoubleNode	*MCDoubleNode::Make(char *name,double value)  
{ 
	MCDoubleNode * tempNode = new MCDoubleNode;
	tempNode->SetName(name);
	tempNode->SetValue(value);
	return tempNode;
}

MCByteArrayNode	*MCByteArrayNode::Make(char *name,unsigned char *value, long dataSize)  
{ 
	MCByteArrayNode * tempNode = new MCByteArrayNode;
	tempNode->SetName(name);
	tempNode->SetValue(value, dataSize);
	return tempNode;
}

void MCByteArrayNode::SetValue(unsigned char *value, long size) 
{ 
	data = new unsigned char[size];
	memcpy(data,value, size);
	dataSize = size; 
}

void MCLongArrayNode::SetValue(int64 *value, long size)
{
    data = new int64[size];
    dataSize = size*8;
    memcpy(data,value, dataSize);
}

MCLongArrayNode    *MCLongArrayNode::Make(char *name,int64 *value, long dataSize)
{
    MCLongArrayNode * tempNode = new MCLongArrayNode;
    tempNode->SetName(name);
    tempNode->SetValue(value, dataSize);
    return tempNode;
}


void MCIntArrayNode::SetValue(int *value, long size)
{ 
	data = new int[size];
	dataSize = size*4; 
	memcpy(data,value, dataSize);
}

MCIntArrayNode	*MCIntArrayNode::Make(char *name,int *value, long dataSize)
{ 
	MCIntArrayNode * tempNode = new MCIntArrayNode;
	tempNode->SetName(name);
	tempNode->SetValue(value, dataSize);
	return tempNode;
}
MCStringNode	*MCStringNode::Make(char *name, char *value)  
{ 
	MCStringNode * tempNode = new MCStringNode;
	tempNode->SetName(name);
	tempNode->SetValue(value);
	return tempNode;
}

void MCListNode::SetValue(const std::vector<MCNode*>  &value)
{ 
	data = value; 
	for(unsigned int i=0;i<(int)data.size();i++)
	{
		nodeMap[data[i]->GetName()] = data[i];
	}
}



MCListNode::MCListNode(const MCListNode &other)
{
	nodeType = other.nodeType;
	listType= other.listType;
	nodeName=other.nodeName;
	fParentIsList=other.fParentIsList;
	
	for(unsigned int i=0;i<(int)other.data.size();i++)
	{
		data.push_back(other.data[i]->Copy());
		nodeMap[data[i]->GetName()] = data[i];
	}
}


MCCompoundNode::MCCompoundNode(const MCCompoundNode &other)
{
	nodeType = other.nodeType;
	listType= other.listType;
	nodeName=other.nodeName;
	fParentIsList=other.fParentIsList;
	
	for(unsigned int i=0;i<(int)other.data.size();i++)
	{
		data.push_back(other.data[i]->Copy());
		nodeMap[data[i]->GetName()] = data[i];
	}
}


void	MCNode::WriteHeader(FILE *file) 
{ 
	unsigned short	shortToWrite;
	
	unsigned char	NBTType=nodeType;
	fwrite(&NBTType, 1, 1, file);
	
	char			stringToWrite[256];
	strncpy(stringToWrite, nodeName.c_str(), 255);
	
	shortToWrite=(unsigned short)strlen(stringToWrite);
		
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
	MCSwap2((void*)&shortToWrite);
	
	if(shortToWrite)
		fwrite(stringToWrite, 1, shortToWrite, file);
}


//Write out your stuff
void	MCEndNode::WriteNode(FILE *) 
{ 
	//WriteNBTEndList(file);
}
void	MCByteNode::WriteNode(FILE *file) 
{
	if(!fParentIsList)
		WriteHeader(file);

	fwrite(&data, 1, 1, file);
}

void	MCShortNode::WriteNode(FILE *file)  
{ 
	
	if(!fParentIsList)
		WriteHeader(file);
	
	unsigned short	shortToWrite;	
	shortToWrite=data;
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
}


void	MCIntNode::WriteNode(FILE *file)  
{ 
	if(!fParentIsList)
		WriteHeader(file);
	
	int	dataToWrite;	
	dataToWrite=data;
	MCSwap4((void*)&dataToWrite);
	fwrite(&dataToWrite, 4, 1, file);
}


void	MCLongNode::WriteNode(FILE *file)  
{ 
	if(!fParentIsList)
		WriteHeader(file);
	
	unsigned long	dataToWrite;	
	dataToWrite=(unsigned long)data;
	MCSwap8((void*)&dataToWrite);
	fwrite(&dataToWrite, 8, 1, file);
}


void	MCFloatNode::WriteNode(FILE *file)  
{ 
	if(!fParentIsList)
		WriteHeader(file);
	
	float	dataToWrite;	
	dataToWrite=data;
	MCSwap4((void*)&dataToWrite);
	fwrite(&dataToWrite, 4, 1, file);
}


void	MCDoubleNode::WriteNode(FILE *file)  
{ 
	if(!fParentIsList)
		WriteHeader(file);
	
	double	dataToWrite;	
	dataToWrite=data;
	MCSwap8((void*)&dataToWrite);
	fwrite(&dataToWrite, 8, 1, file);
}

void	MCByteArrayNode::WriteNode(FILE *file)  
{ 
	if(!fParentIsList)
		WriteHeader(file);
	
	unsigned int intToWrite=(unsigned int )dataSize;
	MCSwap4(&intToWrite);
	fwrite(&intToWrite, 4, 1, file);
	if(dataSize)
		fwrite(data, 1, dataSize, file);

}

void	MCIntArrayNode::WriteNode(FILE *file)  
{ 
	if(!fParentIsList)
		WriteHeader(file);
	
	int intToWrite=(int )dataSize/4;
	MCSwap4(&intToWrite);
	fwrite(&intToWrite, 4, 1, file);
	MCSwap4(&intToWrite);
	
	int i;
	for(i=0;i<intToWrite;i++)
		MCSwap4(&data[i]);
		
	if(intToWrite)
		fwrite(data, 1, dataSize, file);
	
	for(i=0;i<intToWrite;i++)
		MCSwap4(&data[i]);

}

void    MCLongArrayNode::WriteNode(FILE *file)
{
    if(!fParentIsList)
        WriteHeader(file);
    
    int intToWrite=(int )dataSize/8;
    MCSwap4(&intToWrite);
    fwrite(&intToWrite, 4, 1, file);
    MCSwap4(&intToWrite);
    
    int i;
    for(i=0;i<intToWrite;i++)
        MCSwap8(&data[i]);
        
    if(intToWrite)
        fwrite(data, 1, dataSize, file);
    
    for(i=0;i<intToWrite;i++)
        MCSwap8(&data[i]);

}
void	MCStringNode::WriteNode(FILE *file)
{ 
	if(!fParentIsList)
		WriteHeader(file);
	
	unsigned short	shortToWrite;
	char			stringToWrite[256];
	
	strncpy(stringToWrite, data.c_str(), 255);
	shortToWrite=(unsigned short)strlen(stringToWrite);
		
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
	MCSwap2((void*)&shortToWrite);
	
	if(shortToWrite)
		fwrite(stringToWrite, 1, shortToWrite, file);

}

void	MCListNode::WriteNode(FILE *file)  
{ 
	if(!fParentIsList)
		WriteHeader(file);

	//List Type = Byte
	fwrite(&listType, 1, 1, file);
	
	//Number of nodes in the list
	unsigned int listLength = (unsigned int)data.size();
	MCSwap4(&listLength);
	fwrite(&listLength, 4, 1, file);
	MCSwap4(&listLength);
		
	for(unsigned int i=0;i<listLength;i++)
	{
		data[i]->SetParentIsList(true);
		data[i]->WriteNode(file);
	}
}
void	MCCompoundNode::WriteNode(FILE *file)  
{
	unsigned int listLength = (unsigned int)data.size();
	if(!fParentIsList)
		WriteHeader(file);
		
	for(unsigned int i=0;i<listLength;i++)
	{
		data[i]->WriteNode(file);
	}
	
	unsigned char charToWrite=0;
	fwrite(&charToWrite, 1, 1, file);
}



int MC3DIntBBox::MinecraftVolume()
{
	size.x = max.x-min.x;
	size.y = max.y-min.y;
	size.z = max.z-min.z;
	
	//Minecraft volumes dont include the min or max block
	if(size.x) size.x--;
	if(size.y) size.y--;
	if(size.z) size.z--;
	
    return size.x*size.y*size.z;
}

