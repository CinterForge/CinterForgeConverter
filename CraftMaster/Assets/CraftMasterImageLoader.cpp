//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//

#ifdef WIN32
#define NOMINMAX
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#include "zipint.h"
#include "zipwin32.h"
#endif
#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Assets/CraftMasterImageLoader.h"
#include "CraftMaster/FormatSupport/libpng/png.h"
#include <iostream>
#include <sstream>
#include <algorithm>
#include <cmath>
#include <new>
#include <climits>

#include "CraftMaster/Core/CraftMasterConvertUTF.h"

#pragma warning(disable:4611)

bool MCBoundsEqual(const MCRect& a, const MCRect& b)
{
    return a.left == b.left &&
           a.top == b.top &&
           a.right == b.right &&
           a.bottom == b.bottom;
}

bool MCReadPNGSizeQuick(const std::string& pngPath, long& width, long& height)
{
    width = 0;
    height = 0;

    FILE* fp = fopen(pngPath.c_str(), "rb");
    if (!fp)
        return false;

    unsigned char header[24];
    size_t bytesRead = fread(header, 1, sizeof(header), fp);
    fclose(fp);

    if (bytesRead < 24)
        return false;

    if (memcmp(header, "\x89PNG\r\n\x1a\n", 8) != 0)
        return false;

    width  = ((long)header[16] << 24) | ((long)header[17] << 16) | ((long)header[18] << 8) | (long)header[19];
    height = ((long)header[20] << 24) | ((long)header[21] << 16) | ((long)header[22] << 8) | (long)header[23];
    return width > 0 && height > 0;
}

void    DetermineOpaqueBounds(MCImageBuffer &blockIDImage)
{
    blockIDImage.opaqueBounds.top=blockIDImage.imageSize.v;
    blockIDImage.opaqueBounds.left=blockIDImage.imageSize.h;
    blockIDImage.opaqueBounds.bottom=0;
    blockIDImage.opaqueBounds.right=0;
	if(!blockIDImage.imageSize.h || !blockIDImage.pixels)
		return;
		
    long pixelBytes = blockIDImage.rowBytes/blockIDImage.imageSize.h;
    
    for(long y=0;y<blockIDImage.imageSize.v;y++)
    {
        
        for(long x=0;x<blockIDImage.imageSize.h;x++)
        {
            long index = y * blockIDImage.rowBytes + pixelBytes * x;
            unsigned char alpha = blockIDImage.pixels[index+pixelBytes-1];
            
            if(alpha != 0)
            {
                if(x > blockIDImage.opaqueBounds.right)
                    blockIDImage.opaqueBounds.right = x;
                if(x < blockIDImage.opaqueBounds.left)
                    blockIDImage.opaqueBounds.left = x;
                
                if(y > blockIDImage.opaqueBounds.bottom)
                    blockIDImage.opaqueBounds.bottom = y;
                if(y < blockIDImage.opaqueBounds.top)
                    blockIDImage.opaqueBounds.top = y;
                
            }
        }
    }
}
long ReadPNG( FILE *pFile, unsigned char **buffer,  long &width,  long &height, long &channels )
{
	if(!pFile || !buffer)
	  return 1;

	png_byte header[8]; 

	//confirm png header
	fread(header, 1, 8, pFile);
#ifndef WIN32
	if (!png_check_sig(header, 8))
	{
		fclose(pFile);
		return 1;
	}
#endif
	//create pPng and info_png
	png_structp pPng = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
	if (!pPng)
	{
		fclose(pFile);
		return 1;
	}

	png_infop pPngInfo = png_create_info_struct(pPng);
	if (!pPngInfo)
	{
		fclose(pFile);
		png_destroy_read_struct(&pPng,NULL, NULL); 
		return 1;
	}

	// it's a goto (in case png lib hits the bucket)

	if(setjmp(png_jmpbuf(pPng))) 
	{  
		fclose(pFile);
		png_destroy_read_struct(&pPng, &pPngInfo, NULL);
		return 1;
	}

	png_init_io(pPng, pFile);
	png_set_sig_bytes(pPng, 8);  // we already read the 8 signature bytes 
	png_read_info(pPng, pPngInfo);  // read all PNG info up to image data 

	int bitDepth, colorType;
	png_get_IHDR(pPng, pPngInfo, (png_uint_32 *)&width, (png_uint_32 *)&height, &bitDepth, &colorType,NULL, NULL, NULL);


	// apply filters to image so we can get proper image data format
	if (colorType == PNG_COLOR_TYPE_PALETTE)
	  png_set_palette_to_rgb(pPng);
	if ((colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_GRAY_ALPHA) && bitDepth < 8)
#if 0//WIN32
		png_set_expand_gray_1_2_4_to_8(pPng);
#else
		png_set_gray_1_2_4_to_8(pPng);
#endif
	if (png_get_valid(pPng, pPngInfo, PNG_INFO_tRNS))
	  png_set_tRNS_to_alpha(pPng);

	bool m_bForce8BitDepth=true;
	if(bitDepth == 16)
	{
		if(m_bForce8BitDepth)
			png_set_strip_16(pPng); //make 8-bit
		else
			png_set_swap(pPng); //swap endian order (PNG is Big Endian)
	}

	if(m_bForce8BitDepth) // force8bit depth per channel
		bitDepth = 8;

	//long byteDepth = bitDepth/8;

	png_read_update_info(pPng, pPngInfo);

	unsigned long rowbytes = (unsigned long)png_get_rowbytes(pPng, pPngInfo);
	//bitmap->rowBytes = rowbytes;

	*buffer = (unsigned char*)malloc(rowbytes * height);
    channels = rowbytes/width;
    
	unsigned char**pRowPointers = (unsigned char**)malloc(sizeof(unsigned char*)*height);

	for (long i = 0;  i < height;  ++i)
		pRowPointers[i] = *buffer + i*rowbytes;

	png_read_image(pPng, pRowPointers);

	png_read_end(pPng, NULL);

	png_destroy_read_struct(&pPng, &pPngInfo, NULL);

	fclose(pFile);
	
	free( pRowPointers );

	return 0;
	
}


long MCIsSpace(char c)
{
	if (c < 0)
		return false;
	return isspace(c);
}

/* Trim whitespace */
void MCTrimLeft(char *str)
{
	long		i, copyFrom;
	long		len = (long)strlen(str);

	copyFrom = len;
	for (i = 0; i < len; i++)
	{
		if (!MCIsSpace(str[i]))
		{
			copyFrom = i;
			break;
		}
	}

	if (copyFrom < len)
	{
		i = 0;
		while (copyFrom < len)
		{
			str[i] = str[copyFrom];
			i++;
			copyFrom++;
		}
		str[i] = '\0';
	}
	else
		str[0] = '\0';
}

void MCTrimRight(char *str)
{
	long		i;
	long		len = (long)strlen(str);

	i = len;
	while (i)
	{
		if (!MCIsSpace(str[i - 1]))
		{
			str[i] = '\0';
			len = i;
			break;
		}
		i--;
	}
	if (i == 0)
		str[0] = '\0';
}


size_t ReadLine(char *fileData, long n, char *str,size_t currentByte, size_t totalBytes)
{
	size_t	i, j;
	char	tempC;

	i = 0;
	j = 0;
	tempC = fileData[currentByte+i];//fgetc(f);


	bool ignoreLineBreak = false;
	while ((tempC != '\r' && tempC != '\n') || ignoreLineBreak)
	{

		if ((currentByte + i)>= totalBytes)
			break;

		if (tempC == '\\' && (currentByte + i + 1) < totalBytes && ( fileData[currentByte+i+1] == '\r' || fileData[currentByte+i+1] == '\n'))
			{
			ignoreLineBreak = true;
			tempC = ' ';
			}

		if (ignoreLineBreak)
			{
			if (MCIsSpace(tempC))
				{
				tempC = ' ';
				}	
			else
				{
				ignoreLineBreak = false;
				}
			}

		str[j++] = tempC;
		if (j >= (size_t) (n - 1))
		{
			str[n - 1] = '\0';
			return j+1;
		}
		i++;
		tempC = fileData[currentByte+i];
	}
	str[j] = '\0';
	MCTrimLeft(str);
	MCTrimRight(str);
	return j+1;
}

std::vector<std::string> MCSplitStringSTD(const std::string &s, char delim)
{
    std::stringstream ss(s);
    std::string item;
    std::vector<std::string> tokens;
    while (getline(ss, item, delim)) {
        tokens.push_back(item);
    }
    return tokens;
}
/* string splitter */
bool MCSplitString(char *leftStr, char *srcStr, bool splitOnWhitespace, char splitChar, bool lowerCase)
{ // returns true if a split occurred
	long	i;
	long	leftI = 0;
	long	srcI = 0;

	leftStr[leftI] = '\0';
	while (true)
	{
		if (srcStr[srcI] == '\0')
		{
			srcStr[0] = '\0';
			break;
		}
		if (srcStr[srcI] == splitChar || (splitOnWhitespace && MCIsSpace(srcStr[srcI])))
		{
			while (srcStr[srcI] == splitChar || (splitOnWhitespace && MCIsSpace(srcStr[srcI])))
				srcI++;
			i = 0;
			while (srcStr[i + srcI] != '\0')
			{
				srcStr[i] = srcStr[i + srcI];
				i++;
			}
			srcStr[i] = '\0';
			break;
		}
		if (lowerCase)
			leftStr[leftI++] = tolower(srcStr[srcI++]);
		else
			leftStr[leftI++] = srcStr[srcI++];
	}
	leftStr[leftI] = '\0';
	if (leftStr[0] == '\0')
		return false;
	else
		return true;
}




unsigned char FindClosestColorIndex(unsigned char red,unsigned char green,unsigned char blue, MCColor24 *clut, long numClutColors)
{
	unsigned char colorIndex = 0;
	long minDistance = 999999;
	
	for(long index = 0; index < numClutColors; index ++)
	{
		//Find closest color in palette
		long distance = abs((int)clut[index].red - (int)red);
		distance += abs((int)clut[index].green - (int)green);
		distance += abs((int)clut[index].blue - (int)blue);
		
		if(distance < minDistance)
		{
			minDistance = distance;
			colorIndex = (int)index;
		}
	}
	return colorIndex;
}

void ConvertToIndexedColor(MCImageBuffer &pngBuffer,MCImageBuffer &sliceBuffer)
{
	long x,y;
	sliceBuffer.imageSize = pngBuffer.imageSize;
	sliceBuffer.rowBytes = pngBuffer.rowBytes/3;
	sliceBuffer.bitsPerPixel = 8;
	sliceBuffer.transparentIndex = -1;
	sliceBuffer.pixels = (unsigned char *)malloc(sliceBuffer.rowBytes * sliceBuffer.imageSize.v);
	
	for(y=0;y<pngBuffer.imageSize.v;y++)
	{
		for(x=0;x<pngBuffer.imageSize.h;x++)
		{
			unsigned long index = pngBuffer.imageSize.h * y + x;
			sliceBuffer.pixels[index] = FindClosestColorIndex(pngBuffer.pixels[3*index + RED_INDEX],
															pngBuffer.pixels[3*index + GREEN_INDEX],
															pngBuffer.pixels[3*index + BLUE_INDEX],
															sliceBuffer.clut,
															sliceBuffer.numClutColors);
		}
	}
}
long LoadBaseColors(char *baseColorsPath,MCColor24 *baseColors)
{
	char *fileData;
	FILE *clutFile = fopen(baseColorsPath, "rb");
	fseek(clutFile,0,SEEK_END);
	size_t fileSize = ftell(clutFile);
	fseek(clutFile,0,SEEK_SET);

	fileData = (char*)malloc(fileSize);
	if(!fileData)
		return 0;

	fread(fileData,fileSize,1,clutFile);
	fclose(clutFile);
	
	char			line[MAX_LINE];
	size_t			bytesRead=0,currentByte=0;
	char			dataValue[MAX_LINE];
	long numColors = 0;
	while (currentByte < fileSize)
	{
		bytesRead = ReadLine(fileData, MAX_LINE, line, currentByte, fileSize);
		currentByte += bytesRead;
		
		if(bytesRead)
		{
			//R
			if (!MCSplitString(dataValue, line, false, ',', false))
				continue;
			baseColors[numColors].red = (int) atoi( dataValue );
			
			//G
			if (!MCSplitString(dataValue, line, false, ',', false))
				continue;
			baseColors[numColors].green = (int) atoi( dataValue );
			
			//B
			if (!MCSplitString(dataValue, line, false, ',', false))
				continue;
			baseColors[numColors].blue = (int) atoi( dataValue );
			
			//A
			if (!MCSplitString(dataValue, line, false, ',', false))
				continue;
			baseColors[numColors].alpha = (int) atoi( dataValue );
			
			numColors++;
		}
		
		
	}
	free(fileData);
	
	return 1;
}
static std::string MCMakeAtomicTempPNGPath(const char* destPath)
{
    std::string tempRoot;
    GetCraftMasterTempPath(tempRoot);
    MCCreateDirectory(tempRoot);

    std::string fileName(destPath);
    size_t slash = fileName.find_last_of("\\/");
    if (slash != std::string::npos)
        fileName = fileName.substr(slash + 1);

#ifdef WIN32
    return tempRoot + "\\" + fileName + ".tmp";
#else
    return tempRoot + "/" + fileName + ".tmp";
#endif
}

static bool MCReplaceFileAtomic(const char* tempPath, const char* destPath)
{
#ifdef WIN32
    remove(destPath);
    return MoveFileExA(tempPath,
                       destPath,
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    remove(destPath);
    return rename(tempPath, destPath) == 0;
#endif
}


long WritePNG(char* path, MCImageBuffer bitmap )
{
    std::string folderPath(path);
	ResolvePath(folderPath);
    std::string separator("/");
#if WIN32
    separator = "\\";
#endif
    folderPath = folderPath.substr(0,folderPath.find_last_of(separator));
    MCCreateDirectory(folderPath);

    std::string tempPath = MCMakeAtomicTempPNGPath(path);

    FILE *fp = fopen(tempPath.c_str(), "wb");
    if (!fp)
        return 1;

    png_structp png_ptr = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png_ptr)
    {
        fclose(fp);
        remove(tempPath.c_str());
        return 1;
    }

    png_infop info_ptr = png_create_info_struct(png_ptr);
    if (!info_ptr)
    {
        png_destroy_write_struct(&png_ptr, NULL);
        fclose(fp);
        remove(tempPath.c_str());
        return 1;
    }

    if (setjmp(png_jmpbuf(png_ptr)))
    {
        png_destroy_write_struct(&png_ptr, &info_ptr);
        fclose(fp);
        remove(tempPath.c_str());
        return 1;
    }

    png_init_io(png_ptr, fp);

    if (!bitmap.pixels || bitmap.imageSize.h <= 0 || bitmap.imageSize.v <= 0 ||
        bitmap.rowBytes <= 0 || bitmap.bitsPerPixel <= 0)
    {
        png_destroy_write_struct(&png_ptr, &info_ptr);
        fclose(fp);
        remove(tempPath.c_str());
        return 1;
    }

    const long pixelBytes = bitmap.rowBytes / bitmap.imageSize.h;
    int colorType = 0;
    switch (pixelBytes)
    {
        case 1: colorType = PNG_COLOR_TYPE_GRAY; break;
        case 2: colorType = PNG_COLOR_TYPE_GRAY_ALPHA; break;
        case 3: colorType = PNG_COLOR_TYPE_RGB; break;
        case 4: colorType = PNG_COLOR_TYPE_RGB_ALPHA; break;
        default:
            png_destroy_write_struct(&png_ptr, &info_ptr);
            fclose(fp);
            remove(tempPath.c_str());
            return 1;
    }

    png_set_IHDR(png_ptr, info_ptr, bitmap.imageSize.h, bitmap.imageSize.v,
                 bitmap.bitsPerPixel, colorType, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_BASE, PNG_FILTER_TYPE_BASE);

#ifdef WIN32
    png_set_compression_level(png_ptr, 1);
    png_set_compression_strategy(png_ptr, 2);
#else
    png_set_compression_level(png_ptr, Z_BEST_SPEED);
    png_set_compression_strategy(png_ptr, Z_HUFFMAN_ONLY);
#endif

    png_set_filter(png_ptr, PNG_NO_FILTERS, 0);
    png_write_info(png_ptr, info_ptr);

    unsigned char** row_pointers = (unsigned char**)malloc(sizeof(unsigned char*) * bitmap.imageSize.v);
    if (!row_pointers)
    {
        png_destroy_write_struct(&png_ptr, &info_ptr);
        fclose(fp);
        remove(tempPath.c_str());
        return 1;
    }

    for (long i = 0; i < bitmap.imageSize.v; ++i)
        row_pointers[i] = bitmap.pixels + i * bitmap.rowBytes;

    png_write_image(png_ptr, row_pointers);
    png_write_end(png_ptr, NULL);

    free(row_pointers);
    png_destroy_write_struct(&png_ptr, &info_ptr);

    fflush(fp);
    fclose(fp);

    if (!MCReplaceFileAtomic(tempPath.c_str(), path))
    {
        remove(tempPath.c_str());
        return 1;
    }

    return 0;
}


long WritePNGClamped(char* path, MCImageBuffer bitmap, long maxDimension)
{
    if (!bitmap.pixels || bitmap.imageSize.h <= 0 || bitmap.imageSize.v <= 0)
        return 1;

    if (maxDimension <= 0 ||
        (bitmap.imageSize.h <= maxDimension && bitmap.imageSize.v <= maxDimension))
        return WritePNG(path, bitmap);

    const double scale = std::min((double)maxDimension / (double)bitmap.imageSize.h,
                                  (double)maxDimension / (double)bitmap.imageSize.v);
    const long destWidth = std::max(1L, (long)floor((double)bitmap.imageSize.h * scale + 0.5));
    const long destHeight = std::max(1L, (long)floor((double)bitmap.imageSize.v * scale + 0.5));

    MCImageBuffer scaled;
    memset(&scaled, 0, sizeof(MCImageBuffer));
    scaled.imageSize.h = destWidth;
    scaled.imageSize.v = destHeight;
    scaled.channels = bitmap.channels;
    scaled.bitsPerPixel = bitmap.bitsPerPixel;
    scaled.rowBytes = destWidth * bitmap.channels;

    const size_t byteCount = (size_t)scaled.rowBytes * (size_t)destHeight;
    scaled.pixels = new unsigned char[byteCount];
    if (!scaled.pixels)
        return 1;
    memset(scaled.pixels, 0, byteCount);

    MCRect srcRect;
    srcRect.left = 0;
    srcRect.top = 0;
    srcRect.right = bitmap.imageSize.h;
    srcRect.bottom = bitmap.imageSize.v;

    MCRect destRect;
    destRect.left = 0;
    destRect.top = 0;
    destRect.right = destWidth;
    destRect.bottom = destHeight;
    long scaleResult = 1;
    if (bitmap.channels == 2)
        scaleResult = MCScaleImageBilinear16(&bitmap, &srcRect, &scaled, &destRect, false);
    else
        scaleResult = MCScaleImageBilinear(&bitmap, &srcRect, &scaled, &destRect, false);

    long writeResult = 1;
    if (scaleResult == 0)
        writeResult = WritePNG(path, scaled);

    delete [] scaled.pixels;
    return writeResult;
}


long MCCopyImage(MCImageBuffer* source, MCRect *srcRect, MCImageBuffer* dest, MCRect *destRect)
{
	//Bilinear - Assumes RGBA
	long sourceRowBytes=source->rowBytes;
    long srcPixelBytes = source->channels;
	unsigned char* sourceBaseAddr=source->pixels + srcRect->top * sourceRowBytes + srcRect->left * srcPixelBytes;
	
	long destRowBytes=dest->rowBytes;
    long destPixelBytes = dest->channels;
	unsigned char* destBaseAddr=dest->pixels + destRect->top * destRowBytes + destRect->left * destPixelBytes;

    long destWidth=destRect->right-destRect->left;
    long destHeight=destRect->bottom-destRect->top;
	
    long srcWidth=srcRect->right-srcRect->left;
    long srcHeight=srcRect->bottom-srcRect->top;
	
    size_t copyBytes=(size_t)((destRect->right-destRect->left)*dest->channels);
    
	if(destWidth==0 || destHeight==0 || srcWidth==0 || srcHeight==0)
		return 1;
    
	for (long i=0; i<destHeight; i++, destBaseAddr+=destRowBytes, sourceBaseAddr += sourceRowBytes)
        memcpy(destBaseAddr, sourceBaseAddr, copyBytes);
	
	return 0;

}

long MCHighlightContours16(MCImageBuffer* source,long kernalSize,long brightnessIncrease)
{
    unsigned char* currentPixel = source->pixels;
    long imageMin=255;
    long imageMax = 0;
    
    for (long y=0; y<source->imageSize.v; y++)
    {
        for (long x=0; x<source->imageSize.h; x++)
        {
            
            if(currentPixel[1])
            {
                if(*currentPixel < imageMin) imageMin = *currentPixel;
                if(*currentPixel > imageMax) imageMax = *currentPixel;
            }
            currentPixel++;
            currentPixel++;
        }
	}
    
    if(imageMax < brightnessIncrease)
        return 0;

	//long sourceRowBytes=source->rowBytes;
    
	for (long y=0; y<source->imageSize.v-kernalSize; y++)
    {
        for (long x=0; x<source->imageSize.h-kernalSize; x++)
        {
            currentPixel=source->pixels+y*source->rowBytes + x*2;
            unsigned char* kernalPixel=currentPixel+kernalSize*source->rowBytes + kernalSize*2;
            
            
            long alpha = currentPixel[1];
            long alpha2 = kernalPixel[1];
            
            if(alpha && alpha2)
            {
                long gray=*currentPixel;
                long gray2=*kernalPixel;
            
                if(gray > gray2)
                {
                    //Going down - make darker
                    
                    if(gray < brightnessIncrease)
                        gray = 0;
                    else
                        gray = gray - brightnessIncrease;
                    
                }
                else if(gray < gray2)
                {
                    //Going up - make it lighter
                    if(gray + brightnessIncrease > 255)
                        gray = 255;
                    else
                        gray = gray + brightnessIncrease;
                    
                }
                
                *currentPixel = (unsigned char)gray;
            }
        }
	}
	return 0;

}

long MCBlurImage16(MCImageBuffer* source,long kernalSize)
{
	//Bilinear
	//long sourceRowBytes=source->rowBytes;
	unsigned char* currentPixel=source->pixels;
    
    long long imageAverage=0;
    long numPixels = 0;//source->imageSize.h * source->imageSize.v;
    for (long y=0; y<source->imageSize.v; y++)
    {
        for (long x=0; x<source->imageSize.h; x++)
        {
            currentPixel=source->pixels+y*source->rowBytes + x*2;
            if(currentPixel[1])
            {
                imageAverage += *currentPixel;
                numPixels++;
            }
            
        }
	}
    if(numPixels)
        imageAverage/=numPixels;
    
    if(imageAverage < 10)
        return 1;
    
	for (long y=0; y<source->imageSize.v-kernalSize; y++)
    {
        for (long x=0; x<source->imageSize.h-kernalSize; x++)
        {
            
            currentPixel=source->pixels+y*source->rowBytes + x*2;
            //long alpha = currentPixel[1];
            long gray=0;
            long numSamples=0;
            for(long kernalY=0;kernalY<kernalSize;kernalY++)
            {
                unsigned char* kernalPixel=currentPixel+kernalY*source->rowBytes;
                for(long kernalX=0;kernalX<kernalSize;kernalX++)
                {
                    if(kernalPixel[1])
                    {
                        gray += *kernalPixel;
                        numSamples++;
                    }
                    kernalPixel++;
                    kernalPixel++;
                }
            }
            if(numSamples)
                *currentPixel = (unsigned char)(gray/numSamples);
        }
	}
	return 0;

}

long MCPosterizeImage16(MCImageBuffer* source,long min, long max,long levels)
{
	//Bilinear
	//long sourceRowBytes=source->rowBytes;
	unsigned char* currentPixel=source->pixels;
    long band=256/levels;
    long imageMin=255;
    long imageMax = 0;
    
    for (long y=0; y<source->imageSize.v; y++)
    {
        for (long x=0; x<source->imageSize.h; x++)
        {
            
            if(currentPixel[1])
            {
                if(*currentPixel < imageMin) imageMin = *currentPixel;
                if(*currentPixel > imageMax) imageMax = *currentPixel;
            }
            currentPixel++;
            currentPixel++;
        }
	}
    
    if(imageMax < min)
        return 0;
    
    if(imageMin > max)
        return 0;
    
    if(max - min < levels)
        return 0;
    
    if(max < 62)//62 is sea level
        return 0;
    
    long range = max-min;
    
    currentPixel=source->pixels;
    
	for (long y=0; y<source->imageSize.v; y++)
    {
        for (long x=0; x<source->imageSize.h; x++)
        {
            
            if(currentPixel[1])
            {
                long posterizedValue=0;
                if(*currentPixel > max)
                {
                    posterizedValue=255;
                }
                else if(*currentPixel > min)
                {
                    posterizedValue = ((*currentPixel - min)*255)/range;
                }
                
                long finalValue=min + ((posterizedValue - min)/band) * band;
                *currentPixel = (unsigned char)finalValue;
                
            }
            currentPixel++;
            currentPixel++;
        }
	}
    
    
	return 0;

}


long MCScaleImageBilinear(MCImageBuffer* source, MCRect *srcRect, MCImageBuffer* dest, MCRect *destRect, bool leaveGap)
{
	//Bilinear
	long sourceRowBytes=source->rowBytes;
	//unsigned char* baseAddr1=source->baseAddress;
	long destRowBytes=dest->rowBytes;
	unsigned char* destBaseAddr=dest->pixels;
	//long destWidth=dest->imageSize.h;
	//long destHeight=dest->imageSize.v;
	
	long destWidth=destRect->right-destRect->left;
	long destHeight=destRect->bottom-destRect->top;
    
	long srcWidth=srcRect->right-srcRect->left;
	long srcHeight=srcRect->bottom-srcRect->top;

	
	if(destWidth<=0 || destHeight<=0 || srcWidth<=0 || srcHeight<=0)
		return 1;
    
    // MCCopyImage is only valid for an identical full-image copy.  A tile may
    // have the same output dimensions as its source rectangle while still
    // requiring a crop from an offset inside the source image; that must stay
    // on the scaling/cropping path.
    const bool identicalFullImage =
        source->channels == dest->channels &&
        srcRect->left == 0 && srcRect->top == 0 &&
        srcRect->right == source->imageSize.h &&
        srcRect->bottom == source->imageSize.v &&
        destRect->left == 0 && destRect->top == 0 &&
        destRect->right == dest->imageSize.h &&
        destRect->bottom == dest->imageSize.v &&
        source->imageSize.h == dest->imageSize.h &&
        source->imageSize.v == dest->imageSize.v;
    if (identicalFullImage)
        return MCCopyImage(source, srcRect, dest, destRect);

	float hStep,vStep;
	float hIndex=0,vIndex=0;
	long i,i2;
	long j,j2;
    
	hStep=((float)(srcWidth))/(float)destWidth;
	vStep=((float)(srcHeight))/(float)destHeight;
	
	for (i=0; i<destHeight; i++) {
		
		
		hIndex=0;
		
		for (j=0; j<destWidth; j++ )
		{
            unsigned char* destPixel=(destBaseAddr + (destRect->top + i)*destRowBytes + (destRect->left + j)*dest->channels);
			*destPixel = 0;
            
			if(leaveGap && (j==0 || i==0))
			{
				*destPixel=0;
			}
			else
			{
				unsigned char* sourcePixel;
				long endHIndexInt=(int)(hIndex+hStep);
				long endVIndexInt=(int)(vIndex+vStep);
				long vIndexInt = (int)vIndex;
				long hIndexInt = (int) hIndex;
			
				unsigned long r=0,g=0,b=0,a=0;
				unsigned long numPixels=0;
					
				//loop through the pixels in this section and add em up
				for(j2=vIndexInt;j2<endVIndexInt;j2++)
				{
					sourcePixel=(source->pixels + (srcRect->top + (int)j2)*sourceRowBytes + (srcRect->left + (int)hIndexInt)*source->channels);
					for(i2=hIndexInt;i2<endHIndexInt;i2++)
					{
                        
                        r+=(*sourcePixel++);
                        if(source->channels >= 3) {
                            g+=(*sourcePixel++);
                            b+=(*sourcePixel++);
                        } else {
                            g=r;
                            b=r;
                        }
                        if(source->channels == 4 || source->channels == 2) {
                            a+=(*sourcePixel++);
                        } else {
                            a+=255;
                        }
						numPixels++;
					}
				}


				if (numPixels == 0 )
				{
                    sourcePixel=(source->pixels + (srcRect->top + (int)vIndexInt)*sourceRowBytes + (srcRect->left + (int)hIndexInt)*source->channels);
                    
                    if(source->channels == 4 || source->channels == 2) {
                        a=(*sourcePixel++);
                    } else {
                        a=255;
                    }
                    r=(*sourcePixel++);
                    
                    if(source->channels >= 3) {
                        g=(*sourcePixel++);
                        b=(*sourcePixel++);
                    } else {
                        g=r;
                        b=r;
                    }
                    
				}
				else
				{
					r/=numPixels;
					g/=numPixels;
                    b/=numPixels;
                    a/=numPixels;
				}
                
				*destPixel++ = (unsigned char)r;
				*destPixel++ = (unsigned char)g;
				*destPixel++ = (unsigned char)b;
                if(dest->channels == 4) {
                    *destPixel++ = (unsigned char)a;
                }
			}

			hIndex+=hStep;
			
		}
		vIndex+=vStep;
	}
	return 0;

}


long MCScaleImageBilinear16(MCImageBuffer* source, MCRect *srcRect, MCImageBuffer* dest, MCRect *, bool leaveGap)
{
	//Bilinear
	long sourceRowBytes=source->rowBytes;
	//unsigned char* baseAddr1=source->baseAddress;
	
	long destRowBytes=dest->rowBytes;
	unsigned char* destBaseAddr=dest->pixels;

	long destWidth=dest->imageSize.h;
	long destHeight=dest->imageSize.v;
	
    long pixelBytes = destRowBytes/destWidth;
    
	long srcWidth=srcRect->right-srcRect->left;
	long srcHeight=srcRect->bottom-srcRect->top;
	
	if(destWidth==0 || destHeight==0 || srcWidth==0 || srcHeight==0)
		return 1;
    
	float hStep,vStep;
	float hIndex=0,vIndex=0;
    long i,i2;
    long j,j2;
	
	hStep=((float)(srcWidth))/(float)destWidth;
	vStep=((float)(srcHeight))/(float)destHeight;
	
	for (i=0; i<destHeight; i++, destBaseAddr+=destRowBytes) {
		
        unsigned short* destPixel16=(unsigned short*)destBaseAddr;
		
		hIndex=0;
		
		for (j=0; j<destWidth; j++ )
		{
			
			if(leaveGap && (j==0 || i==0))
			{
				*destPixel16=0;
			}
			else
			{
				unsigned short* sourcePixel16;
				long endHIndexInt=(int)(hIndex+hStep);
				long endVIndexInt=(int)(vIndex+vStep);
				long vIndexInt = (int)vIndex;
				long hIndexInt = (int)hIndex;
			
				unsigned long g = 0, b = 0;//r = 0, , a = 0;
				unsigned long numPixels=0;
					
				//loop through the pixels in this section and add em up
				for(j2=vIndexInt;j2<endVIndexInt;j2++)
				{
                    sourcePixel16=(unsigned short*)(source->pixels + (srcRect->top + (int)j2)*sourceRowBytes + (srcRect->left + (int)hIndexInt)*pixelBytes);
                    
                    for(i2=hIndexInt;i2<endHIndexInt;i2++)
					{
						b+=(*sourcePixel16&0x00ff);
						g+=(*sourcePixel16&0xff00)>>8;
                        
						sourcePixel16++;
						numPixels++;
					}
				}


				if (numPixels == 0 )
				{

					sourcePixel16=(unsigned short*)(source->pixels + (srcRect->top + (int)vIndexInt)*sourceRowBytes + (srcRect->left + (int)hIndexInt)*pixelBytes);
					b=(*sourcePixel16&0x00ff);
                    g=(*sourcePixel16&0xff00)>>8;
                    
                }
				else
				{
					g/=numPixels;
                    b/=numPixels;
				}
				*destPixel16 |= g<<8;
				*destPixel16 |= b;
			}

			destPixel16++;
			hIndex+=hStep;
			
		}
		vIndex+=vStep;
	}
	return 0;

}

long MCScaleImageBilinear16To32(MCImageBuffer* source, MCRect *srcRect, MCImageBuffer* dest, MCRect *, bool leaveGap)
{
	//Bilinear
	long sourceRowBytes=source->rowBytes;
	//unsigned char* baseAddr1=source->baseAddress;
	
	long destRowBytes=dest->rowBytes;
	unsigned char* destBaseAddr=dest->pixels;

	long destWidth=dest->imageSize.h;
	long destHeight=dest->imageSize.v;
	
    //long pixelBytesDest = destRowBytes/destWidth;
    long pixelBytesSource = sourceRowBytes/source->imageSize.h;
    
	long srcWidth=srcRect->right-srcRect->left;
	long srcHeight=srcRect->bottom-srcRect->top;
	
	if(destWidth==0 || destHeight==0 || srcWidth==0 || srcHeight==0)
		return 1;
    
	float hStep,vStep;
	float hIndex=0,vIndex=0;
	long i,i2;
	long j,j2;
	
	hStep=((float)(srcWidth))/(float)destWidth;
	vStep=((float)(srcHeight))/(float)destHeight;
	
	for (i=0; i<destHeight; i++, destBaseAddr+=destRowBytes) {
		
		unsigned int* destPixel32=(unsigned int*)destBaseAddr;
		
		hIndex=0;
		
		for (j=0; j<destWidth; j++ )
		{
			
			if(leaveGap && (j==0 || i==0))
			{
				*destPixel32=0;
			}
			else
			{
				unsigned short* sourcePixel16;
				long endHIndexInt=(int)(hIndex+hStep);
				long endVIndexInt=(int)(vIndex+vStep);
				long vIndexInt = (int)vIndex;
				long hIndexInt = (int)hIndex;
			
				unsigned long gray=0,alpha=0;
				unsigned long numPixels=0;
					
				//loop through the pixels in this section and add em up
				for(j2=vIndexInt;j2<endVIndexInt;j2++)
				{
                    sourcePixel16=(unsigned short*)(source->pixels + (srcRect->top + (int)j2)*sourceRowBytes + (srcRect->left + (int)hIndexInt)*pixelBytesSource);
                    
                    for(i2=hIndexInt;i2<endHIndexInt;i2++)
					{
						gray+=(*sourcePixel16&0x00ff);
						alpha+=(*sourcePixel16&0xff00)>>8;
                        
						sourcePixel16++;
						numPixels++;
					}
				}


				if (numPixels == 0 )
				{

					sourcePixel16=(unsigned short*)(source->pixels + (srcRect->top + (int)vIndexInt)*sourceRowBytes + (srcRect->left + (int)hIndexInt)*pixelBytesSource);
					gray=(*sourcePixel16&0x00ff);
                    alpha=(*sourcePixel16&0xff00)>>8;
                    
                }
				else
				{
					alpha/=numPixels;
                    gray/=numPixels;
				}
				*destPixel32 |= alpha<<24;
				*destPixel32 |= gray<<16;
				*destPixel32 |= gray<<8;
				*destPixel32 |= gray;
			}

			destPixel32++;
			hIndex+=hStep;
			
		}
		vIndex+=vStep;
	}
	return 0;

}

