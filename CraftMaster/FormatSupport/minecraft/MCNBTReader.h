//
//  MapCraft
//
//  Copyright (c) 2015 falco. All rights reserved.
//

#ifndef __MCNBTReader__
#define __MCNBTReader__

#include "MCNBT.h"


#ifdef __cplusplus
extern "C" {
#endif


int LoadNBT(FILE *file, MCNodeMap &nodeMap, MCNodeList &nodeList);
int LoadNBTFromMemory(char *memory, size_t size, MCNodeMap &nodeMap, MCNodeList &nodeList);
int AddNBTNodeToMap(MCNode* tempNode, MCNodeMap &nodeMap, MCNodeList &nodeList);


#ifdef __cplusplus
}
#endif

#endif

