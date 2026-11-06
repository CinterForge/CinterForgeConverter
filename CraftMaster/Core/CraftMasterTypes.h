//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//

#ifndef __MCTypes__
#define __MCTypes__



typedef struct MCPoint {
	 long		h;
	 long		v;
} MCPoint;

typedef struct MCFloatPoint {
	 float		x;
	 float		y;
} MCFloatPoint;

typedef struct MCRect {
public:
	MCRect() {}
	MCRect(int t, int b, int l, int r) {left=l;top=t;bottom=b;right=r;}
	~MCRect() {}
	
    long	Width() { return (right-left); }
    long	Height() { return (bottom-top); }
	
    long top;
    long left;
    long bottom;
    long right;
} MCRect;

typedef struct MCColor24 {
	int				red;
	int				green;
	int				blue;
	int				alpha;
} 
MCColor24;

typedef struct MCFloatColor24 {
	float				red;
	float				green;
	float				blue;
	float				alpha;
} 
MCFloatColor24;

typedef struct MC3DPoint {
	float x;
	float y;
	float z;
} MC3DPoint;

typedef struct MC3DIntPoint {
	int x;
	int y;
	int z;
} MC3DIntPoint;

typedef struct MC3DBBox {
    MC3DPoint min;
    MC3DPoint max;
} MC3DBBox;

class MC3DIntBBox {
public:
	MC3DIntBBox() {}
	~MC3DIntBBox() {}
	
	int MinecraftVolume();
	
    MC3DIntPoint	min;
    MC3DIntPoint	max;
	MC3DIntPoint	size;
};

typedef struct MCImageBuffer {
	unsigned char			*pixels;
	long				    rowBytes;
	MCPoint					imageSize;
    int                     channels;
    MCRect                  opaqueBounds;
	int						bitsPerPixel;
	int						numClutColors;
	MCColor24				clut[256];							
	int						transparentIndex;					//clut index for transparency
} MCImageBuffer;


enum {
	kDimensionOverworld = 0,
	kDimensionNether = 1,
	kDimensionEnd = 2
} ;

typedef enum MCWorldFormat {
    kMCFormatUnknown = 0,
    kMCFormatBedrock = 1,
    kMCFormatJava = 2
} ;

typedef int MCDimension;

enum {
	kImageTypeAll = -1,
	kImageTypeMap = 0,
	kImageTypeContour = 1,
	kImageTypeGrid = 2
} ;

typedef int MCImageType;


#define RED_INDEX 0
#define GREEN_INDEX 1
#define BLUE_INDEX 2

#define MAX_LINE	32768

#define uint32 unsigned int
#define int32  int
#define uint64 unsigned long long
#define int64  long long


#endif
