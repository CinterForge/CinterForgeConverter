//
//  MapCraft
//
//  Copyright (c) 2015 falco. All rights reserved.
//
#ifndef __MCNBTWriter__
#define __MCNBTWriter__

#include "MCNBT.h"
#include <stdio.h>


int SaveNBT(FILE *file, MCNodeList &levelNodeList, nbt_compression_strategy compressionStrategy);
int GZIPFile(std::string srcPath, FILE *destFile, nbt_compression_strategy compressionStrategy);

void dump_nbt(const char *filename);
void WriteNBTCompoundBegin(FILE *file, const char *stringToWrite);
void WriteNBTByte(FILE *file, const char *tagName, unsigned char value);
void WriteNBTShort(FILE *file, const char *tagName, unsigned short value);
void WriteNBTInt(FILE *file, const char *tagName, unsigned int value);
void WriteNBTLong(FILE *file, const char *tagName, unsigned long value);
void WriteNBTFloat(FILE *file, const char *tagName, float value);
void WriteNBTDouble(FILE *file, const char *tagName, double value);
void WriteNBTBeginList(FILE *file, const char *tagName, unsigned char	NBTListType, unsigned int listLength);
void WriteNBTEndList(FILE *file);
void WriteNBTString(FILE *file, const char *tagName, const char *stringValue);
void WriteNBTByteArray(FILE *file, const char *tagName, char *data, size_t dataLen);
void WriteNBTIntArray(FILE *file, const char *tagName, int *data, size_t dataLen);
void WriteNBTCompoundEnd(FILE *file);

#endif

