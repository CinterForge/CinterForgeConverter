//
//  MapCraft
//
//  Copyright (c) 2015 falco. All rights reserved.
//

#ifdef WIN32
#include "stdafx.h"
#endif
#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBTReader.h"
#include "CraftMaster/FormatSupport/cnbt/nbt.h"
#include "CraftMaster/FormatSupport/cnbt/buffer.h"
#include "CraftMaster/FormatSupport/cnbt/list.h" 
#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

		
int AddNBTNodeToMap(MCNode* tempNode, MCNodeMap &nodeMap, MCNodeList &nodeList)
{
	if(!tempNode)
		return 1;
	
	
	nodeList.push_back(	tempNode );
	
	if(tempNode->GetName().length())
	{
		//This is an awful hack.  The node map is not really robust....ugh
		//Some day this should be fixed - falco 8/28/16
		if((tempNode->GetName() == "Data" || tempNode->GetName() == "Blocks") &&
				tempNode->GetType() != TAG_BYTE_ARRAY)
			return 0;
		
        if(nodeMap.find(tempNode->GetName()) == nodeMap.end())
		{
			
				
            nodeMap[tempNode->GetName()] = tempNode;
		}
	}
	return 0;
}

MCNode * CreateMCNodeFromNBTNode(nbt_node *currentNode, MCNodeMap &nodeMap, MCNodeList &nodeList)
{
	if(!currentNode)
		return NULL;
		
	MCNode *tempNode =NULL;
		
	switch(currentNode->type)
	{
		case TAG_INVALID:
			tempNode = new MCEndNode();
			if(currentNode->name)
				tempNode->SetName(currentNode->name);
			AddNBTNodeToMap(tempNode, nodeMap, nodeList);
			break;
		case TAG_BYTE:
			tempNode = new MCByteNode();
			if(currentNode->name)
				tempNode->SetName(currentNode->name);
			((MCByteNode*)tempNode)->SetValue(currentNode->payload.tag_byte);
			AddNBTNodeToMap(tempNode, nodeMap, nodeList);
			break;
		case TAG_SHORT:
			tempNode = new MCShortNode();
			if(currentNode->name)
				tempNode->SetName(currentNode->name);
			((MCShortNode*)tempNode)->SetValue(currentNode->payload.tag_short);
			AddNBTNodeToMap(tempNode, nodeMap, nodeList);
			break;
		case TAG_INT:
			tempNode = new MCIntNode();
			if(currentNode->name)
				tempNode->SetName(currentNode->name);
			((MCIntNode*)tempNode)->SetValue(currentNode->payload.tag_int);
			AddNBTNodeToMap(tempNode, nodeMap, nodeList);
			break;
		case TAG_LONG:
			tempNode = new MCLongNode();
			if(currentNode->name)
				tempNode->SetName(currentNode->name);
			((MCLongNode*)tempNode)->SetValue(currentNode->payload.tag_long);
			AddNBTNodeToMap(tempNode, nodeMap, nodeList);
			break;
		case TAG_FLOAT:
			tempNode = new MCFloatNode();
			if(currentNode->name)
				tempNode->SetName(currentNode->name);
			((MCFloatNode*)tempNode)->SetValue(currentNode->payload.tag_float);
			AddNBTNodeToMap(tempNode, nodeMap, nodeList);
			break;
		case TAG_DOUBLE:
			tempNode = new MCDoubleNode();
			if(currentNode->name)
				tempNode->SetName(currentNode->name);
			((MCDoubleNode*)tempNode)->SetValue(currentNode->payload.tag_double);
			AddNBTNodeToMap(tempNode, nodeMap, nodeList);
			break;
		case TAG_BYTE_ARRAY:
			tempNode = new MCByteArrayNode();
			if(currentNode->name)
				tempNode->SetName(currentNode->name);
			AddNBTNodeToMap(tempNode, nodeMap, nodeList);
			((MCByteArrayNode*)tempNode)->SetValue(currentNode->payload.tag_byte_array.data,currentNode->payload.tag_byte_array.length);
			break;
		case TAG_INT_ARRAY:
			tempNode = new MCIntArrayNode();
			if(currentNode->name)
				tempNode->SetName(currentNode->name);
			AddNBTNodeToMap(tempNode, nodeMap, nodeList);
			((MCIntArrayNode*)tempNode)->SetValue(currentNode->payload.tag_int_array.data,currentNode->payload.tag_int_array.length);
			break;
        case TAG_LONG_ARRAY:
            tempNode = new MCLongArrayNode();
            if(currentNode->name)
                tempNode->SetName(currentNode->name);
            AddNBTNodeToMap(tempNode, nodeMap, nodeList);
            ((MCLongArrayNode*)tempNode)->SetValue(currentNode->payload.tag_long_array.data,currentNode->payload.tag_long_array.length);
            break;
		case TAG_STRING:
			tempNode = new MCStringNode();
			if(currentNode->name)
				tempNode->SetName(currentNode->name);
			AddNBTNodeToMap(tempNode, nodeMap, nodeList);
			((MCStringNode*)tempNode)->SetValue(currentNode->payload.tag_string);
			break;
		case TAG_LIST:
		case TAG_COMPOUND:
			{
				if(currentNode->type == TAG_COMPOUND)
					tempNode = new MCCompoundNode();
				else
					tempNode = new MCListNode();
				if(currentNode->name)
					tempNode->SetName(currentNode->name);
				AddNBTNodeToMap(tempNode, nodeMap, nodeList);
				std::vector<MCNode*> listNodeList;
				
				nbt_type type = TAG_INVALID;
				const struct list_head* pos;
				struct list_head* entry=&(currentNode->payload.tag_list->entry);
				if(currentNode->type == TAG_COMPOUND)
					entry=&(currentNode->payload.tag_compound->entry);
					
				list_for_each(pos, entry)
				{
					const struct nbt_list* cur = NULL;
					
					//cur  = (const nbt_list*)list_entry((const list_head*)pos, const struct nbt_list, entry);
					cur = reinterpret_cast<const nbt_list*>(
						reinterpret_cast<const char*>(pos) -
						offsetof(nbt_list, entry)
						);

					assert(cur->data);
					assert(cur->data->type != TAG_INVALID);

					if(cur->data->type == TAG_INVALID)
						return NULL;

					/* if we're the first type, just set it to our current type */
					if(type == TAG_INVALID && currentNode->type == TAG_LIST) 
						type = cur->data->type;

					if(type != cur->data->type && currentNode->type == TAG_LIST)
						return NULL;
					
					MCNode *listNode = CreateMCNodeFromNBTNode(cur->data, nodeMap, nodeList);
					listNodeList.push_back(listNode);
				}
				
				((MCListNode*)tempNode)->SetListType(type);
				((MCListNode*)tempNode)->SetValue(listNodeList);
				
			}
			break;

		default:
			break; /* Unknown node or TAG_END. Either way, we shouldn't be parsing this. */
	}
	
	tempNode->SetOriginalNode(currentNode);
	tempNode->SetType(currentNode->type);
	
	
	if(currentNode->type == TAG_COMPOUND)
	{
		
		MCEndNode *tempEndNode = new MCEndNode();
		AddNBTNodeToMap(tempEndNode, nodeMap, nodeList);
	}	
				
	return tempNode;
}

int LoadNBT(FILE *file, MCNodeMap &nodeMap, MCNodeList &nodeList)
{
	if(!file)
		return 1;
	
	nbt_node* tree = nbt_parse_file(file);

	if(tree)
	{
		CreateMCNodeFromNBTNode(tree, nodeMap, nodeList);
	}
	
	nbt_free((nbt_node*)tree);
	
	return 0;
}

int LoadNBTFromMemory(char *memory, size_t size, MCNodeMap &nodeMap, MCNodeList &nodeList)
{
	if(!memory)
		return 1;

	nbt_node* tree = nbt_parse_compressed(memory, size);
	
#if 0
	char* str = nbt_dump_ascii(tree);
    printf("%s", str);
#endif
	
	if(tree)
	{
		CreateMCNodeFromNBTNode(tree, nodeMap, nodeList);
	}
	
	nbt_free((nbt_node*)tree);
	
	return 0;
}
