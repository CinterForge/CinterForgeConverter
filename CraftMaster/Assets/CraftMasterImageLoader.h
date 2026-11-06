//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//

#ifndef __MCImageLoader__
#define __MCImageLoader__

#include "CraftMaster/Core/CraftMasterTypes.h"
#include <stdio.h>
#include <vector>
#include <string>

void    DetermineOpaqueBounds(MCImageBuffer &blockIDImage);
bool MCBoundsEqual(const MCRect& a, const MCRect& b);
bool MCReadPNGSizeQuick(const std::string& pngPath, long& width, long& height);

long ReadPNG( FILE *pFile, unsigned char **buffer,  long &width,  long &height, long &channels );
long WritePNG(char* path, MCImageBuffer bitmap );
long WritePNGClamped(char* path, MCImageBuffer bitmap, long maxDimension );

void ConvertToIndexedColor(MCImageBuffer &pngBuffer,MCImageBuffer &sliceBuffer);

size_t ReadLine(char *fileData, long n, char *str,size_t currentByte, size_t totalBytes);
long LoadBaseColors(char *baseColorsPath,MCColor24 *baseColors);

long MCCopyImage(MCImageBuffer* source, MCRect *srcRect, MCImageBuffer* dest, MCRect *destRect);

long MCPosterizeImage16(MCImageBuffer* source,long min, long max,long levels);
long MCBlurImage16(MCImageBuffer* source,long kernalSize);
long MCHighlightContours16(MCImageBuffer* source,long kernalSize,long brightnessIncrease);
long MCScaleImageBilinear(MCImageBuffer* source, MCRect *srcRect, MCImageBuffer* dest, MCRect *destRect, bool leaveGap);

long MCScaleImageBilinear16(MCImageBuffer* source, MCRect *srcRect, MCImageBuffer* dest, MCRect *destRect, bool leaveGap);
std::vector<std::string>    MCSplitStringSTD(const std::string &s, char delim);
bool MCSplitString(char *leftStr, char *srcStr, bool splitOnWhitespace, char splitChar, bool lowerCase);
long MCScaleImageBilinear16To32(MCImageBuffer* source, MCRect *srcRect, MCImageBuffer* dest, MCRect *destRect, bool leaveGap);


void MCTrimLeft(char *str);
void MCTrimRight(char *str);
#endif
