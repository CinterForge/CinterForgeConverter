//
//  MapCraft
//
//  Copyright (c) 2015 falco. All rights reserved.
//

#ifdef WIN32
#include "stdafx.h"
#endif
#include "CraftMaster/Core/CraftMasterTypes.h"
#include "CraftMaster/Core/CraftMasterConvertUTF.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBTWriter.h"
#include "CraftMaster/FormatSupport/cnbt/nbt.h"

#include <iostream>
#include <vector>
#include <stdio.h>
#include <errno.h>
#ifdef WIN32
#include <Windows.h>
#endif
void dump_nbt(const char *filename)
{
    //assert(errno == NBT_OK);

    FILE* f = fopen(filename, "rb");
	if(!f)
	{
        fprintf(stderr, "File %s does not exist\n", filename);
        return;
    }
    nbt_node* root = nbt_parse_file(f);
    fclose(f);

    if(errno != NBT_OK)
    {
        fprintf(stderr, "Parsing error!\n");
        return;
    }

    char* str = nbt_dump_ascii(root);
    nbt_free((nbt_node*)root);

    if(str == NULL)
        fprintf(stderr, "Printing error!");

    printf("%s", str);

    free(str);
}


int SaveNBT(FILE *destFile, MCNodeList &levelNodeList, nbt_compression_strategy compressionStrategy)
{
	char tempPath [L_tmpnam];
#if WIN32
	TCHAR winAppPath[MAX_PATH];
	winAppPath[0] = 0;
	GetTempPath(L_tmpnam, winAppPath);

	MCUtf16ToUtf8((UTF16*)winAppPath, (UTF8*)tempPath, L_tmpnam);

#else
	mkstemp (tempPath);
#endif
	remove(tempPath);
	
	FILE *uncompressedFile = fopen(tempPath, "wb");
	levelNodeList[0]->WriteNode(uncompressedFile);
	fflush(uncompressedFile);
	fclose(uncompressedFile);
	
	int compressedSize = GZIPFile(tempPath,destFile,compressionStrategy);
	remove(tempPath);
	return compressedSize;
}

int GZIPFile(std::string srcPath, FILE *file, nbt_compression_strategy compressionStrategy)
{

	//dump_nbt(tempPath);
	FILE *uncompressedFile = fopen(srcPath.c_str(), "rb");
	fseek(uncompressedFile,0,SEEK_END);
	size_t			fileSize = ftell(uncompressedFile);
	fseek(uncompressedFile,0,SEEK_SET);

	char			*fileData = (char*)malloc(fileSize);
	if(!fileData)
		return 0;

	fread(fileData,fileSize,1,uncompressedFile);
	fclose(uncompressedFile);
	struct buffer compressed = __compress(fileData, fileSize, compressionStrategy);
	free(fileData);

    if(compressed.data == NULL)
        return 0;
	
	//Dump compressed data to file
	 const char* cdata = (const char*)compressed.data;
    size_t bytes_left = compressed.len;

    size_t bytes_written;

    do {
        bytes_written = fwrite(cdata, 1, bytes_left, file);
        if(ferror(file)) return NBT_EIO;

        bytes_left -= bytes_written;
        cdata      += bytes_written;

    } while(bytes_left > 0);


	int chunkSize = (int)compressed.len;
    buffer_free(&compressed);
	
    return chunkSize;
}

void WriteNBTCompoundBegin(FILE *file, const char *stringToWrite)
{
	unsigned short length=0;
	if(stringToWrite)
		length = (unsigned short)strlen(stringToWrite);
		
	unsigned char NBTType=10;
	fwrite(&NBTType, 1, 1, file);
	
	MCSwap2((void*)&length);
	fwrite(&length, 2, 1, file);
	if(length)
	{
		if(stringToWrite)
			fwrite(stringToWrite, 1, strlen(stringToWrite), file);
	}
}
void WriteNBTByte(FILE *file, const char *tagName, unsigned char value)
{
	unsigned short	shortToWrite;
	char			stringToWrite[256];
	unsigned char	NBTType=TAG_BYTE;
	fwrite(&NBTType, 1, 1, file);
	
	strncpy(stringToWrite, tagName, 255);
	shortToWrite=(unsigned short)strlen(stringToWrite);
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
	if(shortToWrite)
		fwrite(stringToWrite, 1, strlen(stringToWrite), file);
	
	fwrite(&value, 1, 1, file);
}
void WriteNBTShort(FILE *file, const char *tagName, unsigned short value)
{
	unsigned short	shortToWrite;
	char			stringToWrite[256];
	unsigned char	NBTType=2;
	fwrite(&NBTType, 1, 1, file);
	
	strncpy(stringToWrite, tagName, 255);
	shortToWrite=(unsigned short)strlen(stringToWrite);
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
	if(shortToWrite)
		fwrite(stringToWrite, 1, strlen(stringToWrite), file);
	
	shortToWrite=value;
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
}

void WriteNBTInt(FILE *file, const char *tagName, unsigned int value)
{
	unsigned short	shortToWrite;
	unsigned int	intToWrite;
	char			stringToWrite[256];
	unsigned char	NBTType=3;
	fwrite(&NBTType, 1, 1, file);
	
	strncpy(stringToWrite, tagName, 255);
	shortToWrite=(unsigned short)strlen(stringToWrite);
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
	if(shortToWrite)
		fwrite(stringToWrite, 1, strlen(stringToWrite), file);
	
	intToWrite=value;
	MCSwap4(&intToWrite);
	fwrite(&intToWrite, 4, 1, file);
}

void WriteNBTFloat(FILE *file, const char *tagName, float value)
{
	unsigned short	shortToWrite;
	float			floatToWrite;
	char			stringToWrite[256];
	unsigned char	NBTType=TAG_FLOAT;
	fwrite(&NBTType, 1, 1, file);
	
	strncpy(stringToWrite, tagName, 255);
	shortToWrite=(unsigned short)strlen(stringToWrite);
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
	if(shortToWrite)
		fwrite(stringToWrite, 1, strlen(stringToWrite), file);
	
	floatToWrite=value;
	MCSwap4(&floatToWrite);
	fwrite(&floatToWrite, 4, 1, file);
}

void WriteNBTDouble(FILE *file, const char *tagName, double value)
{
	unsigned short	shortToWrite;
	double			doubleToWrite;
	char			stringToWrite[256];
	unsigned char	NBTType=TAG_DOUBLE;
	fwrite(&NBTType, 1, 1, file);
	
	strncpy(stringToWrite, tagName, 255);
	shortToWrite=(unsigned short)strlen(stringToWrite);
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
	if(stringToWrite)
		fwrite(stringToWrite, 1, strlen(stringToWrite), file);
	
	doubleToWrite=value;
	MCSwap8(&doubleToWrite);
	fwrite(&doubleToWrite, 8, 1, file);
}
void WriteNBTFloat(FILE *file, const char *tagName, float value);
void WriteNBTDouble(FILE *file, const char *tagName, double value);

void WriteNBTLong(FILE *file, const char *tagName, unsigned long value)
{
	unsigned short	shortToWrite;
	unsigned long	longToWrite;
	char			stringToWrite[256];
	unsigned char	NBTType=4;
	fwrite(&NBTType, 1, 1, file);
	
	strncpy(stringToWrite, tagName, 255);
	shortToWrite=(unsigned short)strlen(stringToWrite);
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
	if(shortToWrite)
		fwrite(stringToWrite, 1, strlen(stringToWrite), file);
	
	longToWrite=value;
	MCSwap8(&longToWrite);
	fwrite(&longToWrite, 8, 1, file);
}

void WriteNBTBeginList(FILE *file, const char *tagName, unsigned char	NBTListType, unsigned int listLength)
{
	unsigned short	shortToWrite;
	char			stringToWrite[256];
	
	unsigned char	NBTType=9;
	fwrite(&NBTType, 1, 1, file);
	
	strncpy(stringToWrite, tagName, 255);
	shortToWrite=(unsigned short)strlen(stringToWrite);
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
	if(shortToWrite)
		fwrite(stringToWrite, 1, strlen(stringToWrite), file);
	
	//Type = Byte
	fwrite(&NBTListType, 1, 1, file);
	
	MCSwap4(&listLength);
	fwrite(&listLength, 4, 1, file);
	MCSwap4(&listLength);
}
void WriteNBTString(FILE *file, const char *tagName, const char *stringValue)
{
	unsigned short	shortToWrite;
	char			stringToWrite[256];
	
	unsigned char	NBTType=8;
	fwrite(&NBTType, 1, 1, file);

	strncpy(stringToWrite, tagName, 255);
	shortToWrite=(unsigned short)strlen(stringToWrite);
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
	if(shortToWrite)
		fwrite(stringToWrite, 1, strlen(stringToWrite), file);

	strncpy(stringToWrite, stringValue, 255);
	shortToWrite=(unsigned short)strlen(stringToWrite);
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
	if(shortToWrite)
		fwrite(stringToWrite, 1, strlen(stringToWrite), file);
}
void WriteNBTByteArray(FILE *file, const char *tagName, char *data, size_t dataLen)
{
	unsigned short	shortToWrite;
	char			stringToWrite[256];
	
	unsigned char	NBTType=7;
	fwrite(&NBTType, 1, 1, file);
	
	
	strncpy(stringToWrite, tagName, 255);
	shortToWrite=(unsigned short)strlen(stringToWrite);
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
	if(shortToWrite)
		fwrite(stringToWrite, 1, strlen(stringToWrite), file);
	
	unsigned int intToWrite=(unsigned int )dataLen;
	MCSwap4(&intToWrite);
	fwrite(&intToWrite, 4, 1, file);
	if(dataLen)
		fwrite(data, 1, dataLen, file);
}

void WriteNBTIntArray(FILE *file, const char *tagName, int *data, size_t dataLen)
{
	unsigned short	shortToWrite;
	char			stringToWrite[256];
	int				i;
	unsigned char	NBTType=11;
	fwrite(&NBTType, 1, 1, file);
	
	
	strncpy(stringToWrite, tagName, 255);
	shortToWrite=(unsigned short)strlen(stringToWrite);
	MCSwap2((void*)&shortToWrite);
	fwrite(&shortToWrite, 2, 1, file);
	if(shortToWrite)
		fwrite(stringToWrite, 1, strlen(stringToWrite), file);
	
	unsigned int intToWrite=(unsigned int )dataLen/4;
	MCSwap4(&intToWrite);
	fwrite(&intToWrite, 4, 1, file);
	MCSwap4(&intToWrite);
	
	for(i=0;i<(int)intToWrite;i++)
		MCSwap4(&data[i]);
	if(intToWrite)
		fwrite(data, 1, dataLen, file);
	
	for(i=0;i<(int)intToWrite;i++)
		MCSwap4(&data[i]);
	
}


void WriteNBTEndList(FILE *)//file)
{
	//unsigned int  intToWrite=0;
	//fwrite(&intToWrite, 4, 1, file);
	//unsigned char charToWrite=0;
	//fwrite(&charToWrite, 1, 1, file);
}


void WriteNBTCompoundEnd(FILE *file)
{	
	unsigned char charToWrite=0;
	fwrite(&charToWrite, 1, 1, file);
	//unsigned int  intToWrite=0;
	//fwrite(&intToWrite, 4, 1, file);
}

