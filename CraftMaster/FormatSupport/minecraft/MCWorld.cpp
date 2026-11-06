//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//

#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Core/CraftMasterTypes.h"
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/Assets/CraftMasterImageLoader.h"
#include "CraftMaster/FormatSupport/minecraft/MCLevel.h"
#include "CraftMaster/FormatSupport/minecraft/MCContourMap.h"
#include "CraftMaster/FormatSupport/minecraft/MCSchematic.h"
#include "CraftMaster/FormatSupport/minecraft/MCWorld.h"
#include "CraftMaster/FormatSupport/minecraft/MCPlayers.h"
#include "CraftMaster/Assets/CraftMasterZip.h"


#include <stdio.h>
#include <stdlib.h>

#include <vector>
#include <algorithm>

std::string JSONEscape(const std::string& s)
{
    std::string out;
    out.reserve(s.size() + 16);

    for (size_t i = 0; i < s.size(); ++i)
    {
        unsigned char c = (unsigned char)s[i];
        switch (c)
        {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20)
                {
                    char buf[8];
                    sprintf(buf, "\\u%04x", (unsigned int)c);
                    out += buf;
                }
                else
                {
                    out += (char)c;
                }
                break;
        }
    }

    return out;
}

static std::string ExtractTextComponentString(const std::string& raw)
{
    // Handles both plain strings and old JSON text-component strings like {"text":"Hello"}.
    // Keeps this lightweight and backward-compatible with your current data.

    if (raw.empty() || raw == "null")
        return "";

    std::vector<std::string> parts = MCSplitStringSTD(raw, '\"');
    if (parts.size() >= 2)
    {
        // Old code assumed second-to-last quoted token was the visible text.
        // Keep that behavior for now.
        return parts[parts.size() - 2];
    }

    return raw;
}

static std::string GetSignLine(MCSign* signObject, int index)
{
    if (!signObject || index < 0 || index > 3)
        return "";

    return ExtractTextComponentString(signObject->text[index]);
}

static std::string MakeSignString(MCSign *signObject)
{
    std::string signString;

    for (int i = 0; i < 4; ++i)
    {
        std::string line = GetSignLine(signObject, i);
        if (line.empty())
            continue;

        if (!signString.empty())
            signString += " ";

        signString += line;
    }

    return signString;
}

MCWorld::MCWorld()
{
	fLevel = NULL;
    fOverworldImage.pixels = NULL;
    fNetherImage.pixels = NULL;
    fEndImage.pixels = NULL;
    fOverworldDepth.pixels = NULL;
    fNetherDepth.pixels = NULL;
    fEndDepth.pixels = NULL;
    fOverworldBlockIDs.pixels = NULL;
    fEndBlockIDs.pixels = NULL;
    fOverworldContour.pixels = NULL;
    fNetherContour.pixels = NULL;
    fEndContour.pixels = NULL;
    fOverworldContourColor.pixels = NULL;
    fNetherContourColor.pixels = NULL;
    fEndContourColor.pixels = NULL;
    fFormat = kMCFormatJava;
    
    memset(&fOverworldImage, 0, sizeof(MCImageBuffer));
    memset(&fNetherImage, 0, sizeof(MCImageBuffer));
    memset(&fEndImage, 0, sizeof(MCImageBuffer));
    memset(&fOverworldDepth, 0, sizeof(MCImageBuffer));
    memset(&fNetherDepth, 0, sizeof(MCImageBuffer));
    memset(&fEndDepth, 0, sizeof(MCImageBuffer));
    memset(&fOverworldBlockIDs, 0, sizeof(MCImageBuffer));
    memset(&fNetherBlockIDs, 0, sizeof(MCImageBuffer));
    memset(&fEndBlockIDs, 0, sizeof(MCImageBuffer));
    //memset(&fOverworldGrid, 0, sizeof(MCImageBuffer));
    //memset(&fNetherGrid, 0, sizeof(MCImageBuffer));
    //memset(&fEndGrid, 0, sizeof(MCImageBuffer));
    memset(&fOverworldContour, 0, sizeof(MCImageBuffer));
    memset(&fNetherContour, 0, sizeof(MCImageBuffer));
    memset(&fEndContour, 0, sizeof(MCImageBuffer));
    memset(&fOverworldContourColor, 0, sizeof(MCImageBuffer));
    memset(&fNetherContourColor, 0, sizeof(MCImageBuffer));
    memset(&fEndContourColor, 0, sizeof(MCImageBuffer));
    memset(&fOverworldMapBounds, 0, sizeof(MCRect));
    memset(&fNetherMapBounds, 0, sizeof(MCRect));
    memset(&fEndMapBounds, 0, sizeof(MCRect));

    UnloadMap();
    
    
}

MCWorld::~MCWorld() 
{
	UnloadRegions();
    UnloadMap();
    
	if(fLevel)
		delete fLevel;
    fLevel = NULL;
	
	for(size_t i=0;i<fSigns.size();i++)
        delete fSigns[i];
    fSigns.clear();
	
	
	for(size_t i=0;i<fChests.size();i++)
        delete fChests[i];
    fChests.clear();
	
	
	for(size_t i=0;i<fStructures.size();i++)
        delete fStructures[i];
    fStructures.clear();
}

void	MCWorld::UnloadRegions()
{
    for(size_t i=0; i< fRegionList.size(); i++)
		delete fRegionList[i];
    
	fRegionList.clear();
    
	
}

void	MCWorld::CreateDefaultWorld(std::string worldName)
{
	std::string minecraftSavesPath;
	GetMinecraftSavesPath(minecraftSavesPath);
	
	fWorldFolderPath = minecraftSavesPath + worldName;
	fName = worldName;
	
	fLevel = new MCLevel();
	if(fLevel)
		fLevel->CreateDefaultLevel((char*)worldName.c_str());
	
	for(int i=-1;i<1;i++)
	{
		for(int j=-1;j<1;j++)
		{
			MCRegion *region = new MCRegion();
			if(region)
			{
				region->CreateRegion(i,j);
				fRegionList.push_back(region);
			}
		}
	}
}

int		MCWorld::Write()
{
    MCCreateDirectory(fWorldFolderPath);
	
	std::string regionPathSegment("/region");
	
	std::string regionDirectoryPath = fWorldFolderPath + regionPathSegment;
    MCCreateDirectory(regionDirectoryPath);

	std::string levelFileName("/level.dat");
	std::string levelPath = fWorldFolderPath + levelFileName;
	
	if(fLevel)
		fLevel->Write((char*)levelPath.c_str());
	
	for(size_t r=0;r<fRegionList.size();r++)
	{
		std::string separator("/");
		std::string fileName;
		fRegionList[r]->GetFileName(fileName);
		std::string regionFilePath = regionDirectoryPath + separator + fileName;
		fRegionList[r]->Write((char*)regionFilePath.c_str());
	}
	return 0;
}

int	MCWorld::LoadLevel(char *path, std::string folderName, MCDimension )
{
	if(!path)
		return 1;
		
	std::string tempString(path);
	fWorldFolderPath = tempString;
	
	//Load fLevel
	std::string levelFileName("/level.dat");
	std::string levelPath = fWorldFolderPath + levelFileName;
	
    if(fLevel)
        delete fLevel;
    
	fLevel = new MCLevel();
	if(fLevel->Read((char*)levelPath.c_str()))
	{
		delete fLevel;
		fLevel = NULL;
		return 1;
	}
	fLevel->GetWorldName(fName);
	fFolderName = folderName;
	
	UnloadRegions();
	return 0;
}

int	MCWorld::LoadWorld(char *path, std::string folderName, MCDimension dim)
{
	if(!path)
		return 1;
		
	LoadLevel(path, folderName, dim);
	
	std::string regionPartialPath;
	GetJavaRegionPath(dim, regionPartialPath);
	
	//std::string regionPartialPath("/DIM-1/region/");
	
	std::string separator("/");
	fRegionFolderPath = fWorldFolderPath + separator + regionPartialPath;
	
	std::vector<std::string>	regionPathList;
	GetDirectoryListing(fRegionFolderPath, regionPathList);
	if(!regionPathList.size())
	{
		delete fLevel;
		fLevel = NULL;
		return 1;
	}
		
	for(size_t r=0;r<regionPathList.size();r++)
	{
        std::string mapPathPartial, mapNamePart;
        GetMapPNGPath(folderName, dim, mapPathPartial, mapNamePart);
        std::string statePath = mapPathPartial + " Map State.txt";
        std::string progress_message = std::string("Loading Region ") + regionPathList[r];
        MCLog(progress_message, statePath);
        
		std::string filePath = fRegionFolderPath + separator + regionPathList[r];
		MCRegion *region = MCRegion::LoadRegion(filePath, regionPathList[r]);
		
		
		if(region)
			fRegionList.push_back(region);
	}
	
	if(!fRegionList.size())
	{
		delete fLevel;
		fLevel = NULL;
		return 1;
	}
		
	return 0;
}


static std::string MCGetParentPath(const std::string& path)
{
    size_t pos = path.find_last_of("/\\");
    if (pos == std::string::npos)
        return "";
    return path.substr(0, pos);
}

static std::string MCJoinLocalPath(const std::string& a, const std::string& b)
{
    if (a.empty())
        return b;

    char last = a[a.size() - 1];
    if (last == '/' || last == '\\')
        return a + b;

#if WIN32
    return a + "\\" + b;
#else
    return a + "/" + b;
#endif
}

static bool MCStringEndsWithLocal(const std::string& value, const std::string& suffix)
{
    if (suffix.size() > value.size())
        return false;
    return value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

static std::string MCDeriveMapThumbnailPath(const std::string& worldMapPath)
{
    const std::string suffix = " World Map.png";
    if (MCStringEndsWithLocal(worldMapPath, suffix))
        return worldMapPath.substr(0, worldMapPath.size() - suffix.size()) + " Thumbnail.png";

    std::string folder = MCGetParentPath(worldMapPath);
    if (folder.empty())
        return "";

    return MCJoinLocalPath(folder, "Thumbnail.png");
}

static std::string MCDeriveMapColorContoursPath(const std::string& worldMapPath)
{
    const std::string suffix = " World Map.png";
    if (MCStringEndsWithLocal(worldMapPath, suffix))
        return worldMapPath.substr(0, worldMapPath.size() - suffix.size()) + " Color Contours.png";

    std::string folder = MCGetParentPath(worldMapPath);
    if (folder.empty())
        return "";

    return MCJoinLocalPath(folder, "Color Contours.png");
}

static bool MCAllocateRGBAImage(MCImageBuffer& image, int width, int height)
{
    memset(&image, 0, sizeof(MCImageBuffer));

    if (width <= 0 || height <= 0)
        return false;

    image.imageSize.h = width;
    image.imageSize.v = height;
    image.channels = 4;
    image.bitsPerPixel = 8;
    image.rowBytes = width * 4;

    const long bytesToAllocate = (long)image.rowBytes * (long)image.imageSize.v;
    image.pixels = new unsigned char[bytesToAllocate];
    if (!image.pixels)
        return false;

    memset(image.pixels, 0, bytesToAllocate);
    image.opaqueBounds.left = 0;
    image.opaqueBounds.top = 0;
    image.opaqueBounds.right = width;
    image.opaqueBounds.bottom = height;
    return true;
}

static void MCFreeImageBufferLocal(MCImageBuffer& image)
{
    if (image.pixels)
        delete[] image.pixels;
    memset(&image, 0, sizeof(MCImageBuffer));
}

static bool MCLoadPNGImageLocal(const std::string& path, MCImageBuffer& image)
{
    memset(&image, 0, sizeof(MCImageBuffer));

    if (path.empty() || !FileExists(path))
        return false;

    FILE* pngFile = fopen(path.c_str(), "rb");
    if (!pngFile)
        return false;

    long fileWidth = 0;
    long fileHeight = 0;
    long channels = 0;
    ReadPNG(pngFile, &image.pixels, fileWidth, fileHeight, channels);
    fclose(pngFile);

    if (!image.pixels || fileWidth <= 0 || fileHeight <= 0 || channels <= 0)
    {
        MCFreeImageBufferLocal(image);
        return false;
    }

    image.imageSize.h = (int)fileWidth;
    image.imageSize.v = (int)fileHeight;
    image.channels = (int)channels;
    image.bitsPerPixel = 8;
    image.rowBytes = image.imageSize.h * image.channels;
    image.opaqueBounds.left = 0;
    image.opaqueBounds.top = 0;
    image.opaqueBounds.right = image.imageSize.h;
    image.opaqueBounds.bottom = image.imageSize.v;
    return true;
}

static bool MCFindWorldIconPNGLocal(const std::string& worldFolderPath,
                                    const std::string& worldMapPath,
                                    std::string& outIconPath)
{
    outIconPath.clear();

    std::string dimensionFolder = MCGetParentPath(worldMapPath);
    std::string mapWorldFolder = MCGetParentPath(dimensionFolder);

    std::vector<std::string> candidates;
    if (!mapWorldFolder.empty())
    {
        candidates.push_back(MCJoinLocalPath(mapWorldFolder, "World Icon.png"));
        candidates.push_back(MCJoinLocalPath(mapWorldFolder, "icon.png"));
        candidates.push_back(MCJoinLocalPath(mapWorldFolder, "world_icon.png"));
        candidates.push_back(MCJoinLocalPath(mapWorldFolder, "World Icon.jpeg"));
        candidates.push_back(MCJoinLocalPath(mapWorldFolder, "world_icon.jpeg"));
    }

    if (!worldFolderPath.empty())
    {
        candidates.push_back(MCJoinLocalPath(worldFolderPath, "icon.png"));
        candidates.push_back(MCJoinLocalPath(worldFolderPath, "World Icon.png"));
        candidates.push_back(MCJoinLocalPath(worldFolderPath, "world_icon.png"));
        candidates.push_back(MCJoinLocalPath(worldFolderPath, "World Icon.jpeg"));
        candidates.push_back(MCJoinLocalPath(worldFolderPath, "world_icon.jpeg"));
    }

    for (size_t i = 0; i < candidates.size(); ++i)
    {
        if (FileExists(candidates[i]))
        {
            outIconPath = candidates[i];
            return true;
        }
    }

    return false;
}

static bool MCFindMapFallbackHelpImageLocal(std::string& outHelpPath)
{
    outHelpPath.clear();

    std::string wwwPath;
    GetCurrentWWWPath(wwwPath);

    std::vector<std::string> candidates;
    if (!wwwPath.empty())
    {
        candidates.push_back(MCJoinLocalPath(wwwPath, "Assets/Images/Help.png"));
        candidates.push_back(MCJoinLocalPath(wwwPath, "static/Assets/Images/Help.png"));
    }

    candidates.push_back("./Assets/Images/Help.png");
    candidates.push_back("Assets/Images/Help.png");
    candidates.push_back("CinterForge/CinterForgeWebApp/static/Assets/Images/Help.png");

    for (size_t i = 0; i < candidates.size(); ++i)
    {
        std::string path = candidates[i];
        ResolvePath(path);
        if (FileExists(path))
        {
            outHelpPath = path;
            return true;
        }
    }

    return false;
}

static void MCGetDimensionPlaceholderStyle(MCDimension dim,
                                           unsigned char& borderR,
                                           unsigned char& borderG,
                                           unsigned char& borderB,
                                           unsigned char& tintR,
                                           unsigned char& tintG,
                                           unsigned char& tintB,
                                           int& tintAlpha)
{
    borderR = 64;
    borderG = 128;
    borderB = 255;
    tintR = 0;
    tintG = 0;
    tintB = 0;
    tintAlpha = 0;

    if (dim == kDimensionNether)
    {
        borderR = 220;
        borderG = 48;
        borderB = 36;
        tintR = 150;
        tintG = 24;
        tintB = 20;
        tintAlpha = 82;
    }
    else if (dim == kDimensionEnd)
    {
        borderR = 165;
        borderG = 82;
        borderB = 230;
        tintR = 92;
        tintG = 36;
        tintB = 140;
        tintAlpha = 82;
    }
}

static void MCPutPixelRGBA(MCImageBuffer& image, int x, int y,
                           unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    if (!image.pixels || x < 0 || y < 0 || x >= image.imageSize.h || y >= image.imageSize.v)
        return;

    unsigned char* p = image.pixels + y * image.rowBytes + x * image.channels;
    p[0] = r;
    if (image.channels > 1) p[1] = g;
    if (image.channels > 2) p[2] = b;
    if (image.channels > 3) p[3] = a;
}

static void MCBlendPixelRGBA(MCImageBuffer& image, int x, int y,
                             unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    if (!image.pixels || x < 0 || y < 0 || x >= image.imageSize.h || y >= image.imageSize.v)
        return;

    unsigned char* p = image.pixels + y * image.rowBytes + x * image.channels;
    int invA = 255 - (int)a;

    p[0] = (unsigned char)(((int)p[0] * invA + (int)r * (int)a) / 255);
    if (image.channels > 1) p[1] = (unsigned char)(((int)p[1] * invA + (int)g * (int)a) / 255);
    if (image.channels > 2) p[2] = (unsigned char)(((int)p[2] * invA + (int)b * (int)a) / 255);
    if (image.channels > 3) p[3] = 255;
}

static void MCFillPlaceholderBackground(MCImageBuffer& image, MCDimension dim)
{
    unsigned char borderR, borderG, borderB, tintR, tintG, tintB;
    int tintAlpha = 0;
    MCGetDimensionPlaceholderStyle(dim, borderR, borderG, borderB, tintR, tintG, tintB, tintAlpha);

    for (int y = 0; y < image.imageSize.v; ++y)
    {
        for (int x = 0; x < image.imageSize.h; ++x)
        {
            int checker = ((x / 32) + (y / 32)) & 1;
            unsigned char base = checker ? 46 : 34;
            MCPutPixelRGBA(image, x, y, base, base, base, 255);

            if (tintAlpha > 0)
                MCBlendPixelRGBA(image, x, y, tintR, tintG, tintB, (unsigned char)tintAlpha);
        }
    }
}

static void MCDrawPlaceholderBorder(MCImageBuffer& image, MCDimension dim, int thickness)
{
    unsigned char borderR, borderG, borderB, tintR, tintG, tintB;
    int tintAlpha = 0;
    MCGetDimensionPlaceholderStyle(dim, borderR, borderG, borderB, tintR, tintG, tintB, tintAlpha);

    if (thickness < 2)
        thickness = 2;

    for (int y = 0; y < image.imageSize.v; ++y)
    {
        for (int x = 0; x < image.imageSize.h; ++x)
        {
            if (x < thickness || y < thickness || x >= image.imageSize.h - thickness || y >= image.imageSize.v - thickness)
                MCPutPixelRGBA(image, x, y, borderR, borderG, borderB, 255);
        }
    }
}

static void MCDrawScaledIconCentered(MCImageBuffer& dest, const MCImageBuffer& icon)
{
    if (!dest.pixels || !icon.pixels || icon.imageSize.h <= 0 || icon.imageSize.v <= 0)
        return;

    int shorter = dest.imageSize.h < dest.imageSize.v ? dest.imageSize.h : dest.imageSize.v;
    int target = (int)((double)shorter * 0.46);
    if (target < 96 && shorter >= 128)
        target = 96;
    if (target > 1024)
        target = 1024;
    if (target > shorter - 24)
        target = shorter - 24;
    if (target <= 0)
        return;

    int targetW = target;
    int targetH = (int)((double)targetW * (double)icon.imageSize.v / (double)icon.imageSize.h);
    if (targetH > target)
    {
        targetH = target;
        targetW = (int)((double)targetH * (double)icon.imageSize.h / (double)icon.imageSize.v);
    }

    if (targetW <= 0 || targetH <= 0)
        return;

    int left = (dest.imageSize.h - targetW) / 2;
    int top = (dest.imageSize.v - targetH) / 2;

    for (int y = 0; y < targetH; ++y)
    {
        int srcY = (int)((long long)y * icon.imageSize.v / targetH);
        if (srcY < 0) srcY = 0;
        if (srcY >= icon.imageSize.v) srcY = icon.imageSize.v - 1;

        for (int x = 0; x < targetW; ++x)
        {
            int srcX = (int)((long long)x * icon.imageSize.h / targetW);
            if (srcX < 0) srcX = 0;
            if (srcX >= icon.imageSize.h) srcX = icon.imageSize.h - 1;

            unsigned char* src = icon.pixels + srcY * icon.rowBytes + srcX * icon.channels;
            unsigned char r = src[0];
            unsigned char g = icon.channels > 1 ? src[1] : src[0];
            unsigned char b = icon.channels > 2 ? src[2] : src[0];
            unsigned char a = icon.channels > 3 ? src[3] : 255;

            MCBlendPixelRGBA(dest, left + x, top + y, r, g, b, a);
        }
    }
}

static bool MCWriteMapThumbnailFromImage(const std::string& thumbnailPath, const MCImageBuffer& source)
{
    if (thumbnailPath.empty() || !source.pixels || source.imageSize.h <= 0 || source.imageSize.v <= 0)
        return false;

    int maxDim = source.imageSize.h > source.imageSize.v ? source.imageSize.h : source.imageSize.v;
    int thumbW = source.imageSize.h;
    int thumbH = source.imageSize.v;

    if (maxDim > 512)
    {
        thumbW = (int)((long long)source.imageSize.h * 512 / maxDim);
        thumbH = (int)((long long)source.imageSize.v * 512 / maxDim);
    }

    if (thumbW <= 0) thumbW = 1;
    if (thumbH <= 0) thumbH = 1;

    MCImageBuffer thumb;
    if (!MCAllocateRGBAImage(thumb, thumbW, thumbH))
        return false;

    for (int y = 0; y < thumbH; ++y)
    {
        int srcY = (int)((long long)y * source.imageSize.v / thumbH);
        if (srcY >= source.imageSize.v) srcY = source.imageSize.v - 1;

        for (int x = 0; x < thumbW; ++x)
        {
            int srcX = (int)((long long)x * source.imageSize.h / thumbW);
            if (srcX >= source.imageSize.h) srcX = source.imageSize.h - 1;

            unsigned char* src = source.pixels + srcY * source.rowBytes + srcX * source.channels;
            unsigned char r = src[0];
            unsigned char g = source.channels > 1 ? src[1] : src[0];
            unsigned char b = source.channels > 2 ? src[2] : src[0];
            unsigned char a = source.channels > 3 ? src[3] : 255;
            MCPutPixelRGBA(thumb, x, y, r, g, b, a);
        }
    }

    long err = WritePNG((char*)thumbnailPath.c_str(), thumb);
    MCFreeImageBufferLocal(thumb);
    return err == 0;
}

bool MCWorld::WriteEmptyWorldMapPNG(std::string filePath, MCDimension dim)
{
    MCRect worldBounds(0,0,0,0);
    GetMapBounds(worldBounds, dim, fFolderName);

    const int width = (int)(worldBounds.right - worldBounds.left);
    const int height = (int)(worldBounds.bottom - worldBounds.top);

    if (width <= 0 || height <= 0)
        return false;

    MCImageBuffer placeholderImage;
    if (!MCAllocateRGBAImage(placeholderImage, width, height))
        return false;

    MCFillPlaceholderBackground(placeholderImage, dim);

    std::string iconPath;
    MCImageBuffer iconImage;
    bool didDrawIcon = false;

    if (MCFindWorldIconPNGLocal(fWorldFolderPath, filePath, iconPath) && MCLoadPNGImageLocal(iconPath, iconImage))
    {
        MCDrawScaledIconCentered(placeholderImage, iconImage);
        MCFreeImageBufferLocal(iconImage);
        didDrawIcon = true;
    }

    if (!didDrawIcon)
    {
        std::string helpImagePath;
        if (MCFindMapFallbackHelpImageLocal(helpImagePath) && MCLoadPNGImageLocal(helpImagePath, iconImage))
        {
            MCDrawScaledIconCentered(placeholderImage, iconImage);
            MCFreeImageBufferLocal(iconImage);
            didDrawIcon = true;
        }
    }

    int borderThickness = width < height ? width : height;
    borderThickness = borderThickness / 96;
    if (borderThickness < 3) borderThickness = 3;
    if (borderThickness > 18) borderThickness = 18;
    MCDrawPlaceholderBorder(placeholderImage, dim, borderThickness);

    long err = WritePNG((char*)filePath.c_str(), placeholderImage);

    if (err == 0)
    {
        // The Forge/card runtime reads the same normal map artifact names for
        // placeholders and completed renders. Keep these files present so the
        // front end never needs special missing-image branches.
        std::string colorContoursPath = MCDeriveMapColorContoursPath(filePath);
        if (!colorContoursPath.empty())
            WritePNG((char*)colorContoursPath.c_str(), placeholderImage);

        std::string thumbnailPath = MCDeriveMapThumbnailPath(filePath);
        if (!thumbnailPath.empty())
            MCWriteMapThumbnailFromImage(thumbnailPath, placeholderImage);
    }

    MCFreeImageBufferLocal(placeholderImage);
    return err == 0;
}

void MCWorld::CalculateWorldBounds(MCRect &worldBounds, MCDimension dim, std::string levelName)
{
    worldBounds.left = 0;
    worldBounds.top = 0;
    worldBounds.right = 0;
    worldBounds.bottom = 0;

    int minX = 99999999;
    int maxX = -99999999;
    int minZ = 99999999;
    int maxZ = -99999999;
    bool foundOne = false;

    int x = 0;
    int z = 0;

    if (levelName == "")
        levelName = fFolderName;

    std::string worldFolderPathString = fWorldFolderPath;

    if (worldFolderPathString == "")
    {
        std::string minecraftSavesPath;
        GetMinecraftSavesPath(minecraftSavesPath);
        worldFolderPathString = minecraftSavesPath + levelName;
    }

    std::string regionPartialPath;
    GetJavaRegionPath(dim, regionPartialPath);

    std::string separator("/");
#if WIN32
    separator = "\\";
#endif

    std::string regionFolderPath = worldFolderPathString + separator + regionPartialPath;

    std::vector<std::string> regionPathList;
    GetDirectoryListing(regionFolderPath, regionPathList);
    if (!regionPathList.size())
        return;

    for (size_t r = 0; r < regionPathList.size(); r++)
    {
        std::string regionPath = regionFolderPath + separator + regionPathList[r];

        if (!ScanPathForRegionXZ(regionPath, x, z))
            continue;

        if (x < minX) minX = x;
        if (x > maxX) maxX = x;
        if (z < minZ) minZ = z;
        if (z > maxZ) maxZ = z;
        foundOne = true;
    }

    if (!foundOne)
        return;

    worldBounds.left   = (minX * 32) * 16;
    worldBounds.right  = ((maxX + 1) * 32) * 16;
    worldBounds.top    = (minZ * 32) * 16;
    worldBounds.bottom = ((maxZ + 1) * 32) * 16;
}


bool		MCWorld::GenerateGrid(MCDimension )
{
    /*GetCraftMasterContours()->ReadGridJSON();
    
    MCRect worldBounds(0,0,0,0);
	CalculateWorldBounds(worldBounds, dim, fFolderName);
	if(worldBounds.right-worldBounds.left == 0 ||
		worldBounds.bottom-worldBounds.top == 0)
		return;
    
    MCImageBuffer blockIDImage;
    GetBlockIDImage(dim, blockIDImage);
    
     //Grid Image
    MCImageBuffer gridImage;
    gridImage.opaqueBounds = blockIDImage.opaqueBounds;
	gridImage.imageSize.h = worldBounds.right-worldBounds.left;
	gridImage.imageSize.v = worldBounds.bottom-worldBounds.top;
	
	gridImage.rowBytes = gridImage.imageSize.h*4;
	gridImage.bitsPerPixel = 8;
	
	int bytesToAllocate = gridImage.rowBytes * gridImage.imageSize.v;
		
	gridImage.pixels = new unsigned char[bytesToAllocate];
	
	memset(gridImage.pixels, 0, bytesToAllocate);
    
    unsigned char *pixelPtr = gridImage.pixels;
    for(int y = 0; y < gridImage.imageSize.v; y++)
    {
        pixelPtr = gridImage.pixels + y*gridImage.rowBytes;
        for(int x = 0; x < gridImage.imageSize.h; x++)
        {
            if((worldBounds.left + x)%GetCraftMasterContours()->GetGridSpacing() == 0 ||
                (worldBounds.top + y)%GetCraftMasterContours()->GetGridSpacing() == 0)
            {
                pixelPtr[0]=GetCraftMasterContours()->GetGridColor().red;
                pixelPtr[1]=GetCraftMasterContours()->GetGridColor().green;
                pixelPtr[2]=GetCraftMasterContours()->GetGridColor().blue;
                pixelPtr[3]=GetCraftMasterContours()->GetGridColor().alpha;
            }
            
            if(abs(worldBounds.left + x)<GetCraftMasterContours()->GetOriginSize()/2 ||
                abs(worldBounds.top + y)<GetCraftMasterContours()->GetOriginSize()/2)
            {
                pixelPtr[0]=GetCraftMasterContours()->GetOriginColor().red;
                pixelPtr[1]=GetCraftMasterContours()->GetOriginColor().green;
                pixelPtr[2]=GetCraftMasterContours()->GetOriginColor().blue;
                pixelPtr[3]=GetCraftMasterContours()->GetOriginColor().alpha;
            }
           
            pixelPtr+=4;
        }
    }
    
    switch(dim)
    {
        case kDimensionOverworld:
            fOverworldGrid = gridImage;
            break;
        case kDimensionNether:
            fNetherGrid = gridImage;
            break;
        case kDimensionEnd:
            fEndGrid = gridImage;
            break;
    }
*/
    return false;
}

bool MCWorld::GenerateDepthAndBlockIDs(MCDimension dim)
{
    MCRect worldBounds(0,0,0,0);
    CalculateWorldBounds(worldBounds,dim, fFolderName);
    if(worldBounds.right-worldBounds.left == 0 ||
        worldBounds.bottom-worldBounds.top == 0)
        return false;

    MCImageBuffer depthImage;
    MCImageBuffer blockIDImage;

    depthImage.imageSize.h = worldBounds.right-worldBounds.left;
    depthImage.imageSize.v = worldBounds.bottom-worldBounds.top;
    depthImage.channels = 2;
    depthImage.rowBytes = 2 * depthImage.imageSize.h;
    depthImage.bitsPerPixel = 8;

    int32 bytesToAllocate = (int32)(depthImage.rowBytes * depthImage.imageSize.v);
    depthImage.pixels = new unsigned char[bytesToAllocate];
    if(!depthImage.pixels)
        return false;
    memset(depthImage.pixels, 0, bytesToAllocate);

    blockIDImage.imageSize.h = worldBounds.right-worldBounds.left;
    blockIDImage.imageSize.v = worldBounds.bottom-worldBounds.top;
    blockIDImage.channels = 4;
    blockIDImage.rowBytes = 4 * blockIDImage.imageSize.h;
    blockIDImage.bitsPerPixel = 8;

    bytesToAllocate = (int32)(blockIDImage.rowBytes * blockIDImage.imageSize.v);
    blockIDImage.pixels = new unsigned char[bytesToAllocate];
    if(!blockIDImage.pixels)
    {
        delete []depthImage.pixels;
        depthImage.pixels = NULL;
        return false;
    }
    memset(blockIDImage.pixels, 0, bytesToAllocate);

    for(size_t i=0;i<fSigns.size();i++)
        delete fSigns[i];
    fSigns.clear();

    for(size_t i=0;i<fChests.size();i++)
        delete fChests[i];
    fChests.clear();

    for(size_t i=0;i<fStructures.size();i++)
        delete fStructures[i];
    fStructures.clear();

    for(size_t i = 0; i < fVillages.size(); i++)
        delete fVillages[i];
    fVillages.clear();

    std::vector<MCVillageEntityPoint> allVillagerPoints;
    std::vector<MCVillageEntityPoint> allIronGolemPoints;

    for(size_t i = 0; i < fRegionList.size(); i++)
    {
        std::string fileName;
        fRegionList[i]->GetFileName(fileName);
        MCLog("Rendering Region " + fileName);

        fRegionList[i]->FillBlockIDs(blockIDImage, depthImage, worldBounds, dim);
        fRegionList[i]->GetSignsList(fSigns);
        fRegionList[i]->GetChestList(fChests);
        fRegionList[i]->GetStructureList(fStructures);
        fRegionList[i]->GetVillageList(fVillages);
        fRegionList[i]->GetVillageEntityPoints(allVillagerPoints, allIronGolemPoints);
    }

    AssignVillageEntitiesToVillages(fVillages, allVillagerPoints, allIronGolemPoints);
    AssignPOIsToVillages(fVillages, fSigns, fChests);

    DetermineOpaqueBounds(blockIDImage);
    depthImage.opaqueBounds = blockIDImage.opaqueBounds;

    MCRect mapBounds = worldBounds;

    switch(dim)
    {
        case kDimensionOverworld:
            fOverworldDepth = depthImage;
            fOverworldBlockIDs = blockIDImage;
            fOverworldMapBounds = mapBounds;
            break;
        case kDimensionNether:
            fNetherDepth = depthImage;
            fNetherBlockIDs = blockIDImage;
            fNetherMapBounds = mapBounds;
            break;
        case kDimensionEnd:
            fEndDepth = depthImage;
            fEndBlockIDs = blockIDImage;
            fEndMapBounds = mapBounds;
            break;
    }

//    GetCraftMasterWorlds()->c();
    return true;
}

void MCWorld::AssignVillageEntitiesToVillages(std::vector<MCVillageInfo*> &villages,
                                              std::vector<MCVillageEntityPoint> &villagerPoints,
                                              std::vector<MCVillageEntityPoint> &ironGolemPoints)
{
    const int villageAttachDistance = 96;
    const int villageAttachDistanceSq = villageAttachDistance * villageAttachDistance;

    // Reset all cached counts/bounds before rebuilding.
    for (size_t i = 0; i < villages.size(); i++)
    {
        MCVillageInfo *v = villages[i];
        if (!v)
            continue;

        v->villagerCount = 0;
        v->ironGolemCount = 0;
        v->chestCount = 0;
        v->signCount = 0;
        v->totalChestItems = 0;
        v->villagersByProfession.clear();

        // Re-seed the bounds from the bell.
        v->minX = v->bellX - 32;
        v->maxX = v->bellX + 32;
        v->minZ = v->bellZ - 32;
        v->maxZ = v->bellZ + 32;

        if (v->nameForSorting.empty())
        {
            v->nameForSorting =
                "Village_" + std::to_string(v->bellX) + "_" + std::to_string(v->bellZ);
        }
    }

    for (size_t i = 0; i < villagerPoints.size(); i++)
    {
        int bestIndex = -1;
        int bestDistSq = villageAttachDistanceSq + 1;

        for (size_t j = 0; j < villages.size(); j++)
        {
            int dx = villages[j]->bellX - villagerPoints[i].x;
            int dz = villages[j]->bellZ - villagerPoints[i].z;
            int distSq = dx * dx + dz * dz;

            if (distSq < bestDistSq)
            {
                bestDistSq = distSq;
                bestIndex = (int)j;
            }
        }

        if (bestIndex >= 0 && bestDistSq <= villageAttachDistanceSq)
        {
            MCVillageInfo *v = villages[bestIndex];
            v->AddVillager(villagerPoints[i].extra);

            if (villagerPoints[i].x < v->minX) v->minX = villagerPoints[i].x;
            if (villagerPoints[i].z < v->minZ) v->minZ = villagerPoints[i].z;
            if (villagerPoints[i].x > v->maxX) v->maxX = villagerPoints[i].x;
            if (villagerPoints[i].z > v->maxZ) v->maxZ = villagerPoints[i].z;
        }
    }

    for (size_t i = 0; i < ironGolemPoints.size(); i++)
    {
        int bestIndex = -1;
        int bestDistSq = villageAttachDistanceSq + 1;

        for (size_t j = 0; j < villages.size(); j++)
        {
            int dx = villages[j]->bellX - ironGolemPoints[i].x;
            int dz = villages[j]->bellZ - ironGolemPoints[i].z;
            int distSq = dx * dx + dz * dz;

            if (distSq < bestDistSq)
            {
                bestDistSq = distSq;
                bestIndex = (int)j;
            }
        }

        if (bestIndex >= 0 && bestDistSq <= villageAttachDistanceSq)
        {
            MCVillageInfo *v = villages[bestIndex];
            v->ironGolemCount++;

            if (ironGolemPoints[i].x < v->minX) v->minX = ironGolemPoints[i].x;
            if (ironGolemPoints[i].z < v->minZ) v->minZ = ironGolemPoints[i].z;
            if (ironGolemPoints[i].x > v->maxX) v->maxX = ironGolemPoints[i].x;
            if (ironGolemPoints[i].z > v->maxZ) v->maxZ = ironGolemPoints[i].z;
        }
    }

    // Final padding for POI assignment.
    for (size_t i = 0; i < villages.size(); i++)
    {
        MCVillageInfo *v = villages[i];
        if (!v)
            continue;

        const int finalPOIPadding = 24;
        v->minX -= finalPOIPadding;
        v->minZ -= finalPOIPadding;
        v->maxX += finalPOIPadding;
        v->maxZ += finalPOIPadding;
    }
}

void MCWorld::AssignPOIsToVillages(std::vector<MCVillageInfo*> &villages,
                                   std::vector<MCSign*> &signs,
                                   std::vector<MCChest*> &chests)
{
    // Reset only POI-derived counts before recounting.
    for (size_t i = 0; i < villages.size(); i++)
    {
        MCVillageInfo *v = villages[i];
        if (!v)
            continue;

        v->signCount = 0;
        v->chestCount = 0;
        v->totalChestItems = 0;

        if (v->nameForSorting.empty())
        {
            v->nameForSorting =
                "Village_" + std::to_string(v->bellX) + "_" + std::to_string(v->bellZ);
        }
    }

    for (size_t i = 0; i < signs.size(); i++)
    {
        MCSign *s = signs[i];
        if (!s)
            continue;

        s->villageName = "None";

        int bestIndex = -1;
        int bestDistSq = 0;

        for (size_t v = 0; v < villages.size(); v++)
        {
            MCVillageInfo *village = villages[v];
            if (!village)
                continue;

            if (!village->Contains2D(s->x, s->z))
                continue;

            int dx = village->bellX - s->x;
            int dz = village->bellZ - s->z;
            int distSq = dx * dx + dz * dz;

            if (bestIndex < 0 || distSq < bestDistSq)
            {
                bestIndex = (int)v;
                bestDistSq = distSq;
            }
        }

        if (bestIndex >= 0)
        {
            MCVillageInfo *village = villages[bestIndex];
            s->villageName = village->nameForSorting;
            village->AddSign();
        }
    }

    for (size_t i = 0; i < chests.size(); i++)
    {
        MCChest *c = chests[i];
        if (!c)
            continue;

        c->villageName = "None";

        int bestIndex = -1;
        int bestDistSq = 0;

        for (size_t v = 0; v < villages.size(); v++)
        {
            MCVillageInfo *village = villages[v];
            if (!village)
                continue;

            if (!village->Contains2D(c->x, c->z))
                continue;

            int dx = village->bellX - c->x;
            int dz = village->bellZ - c->z;
            int distSq = dx * dx + dz * dz;

            if (bestIndex < 0 || distSq < bestDistSq)
            {
                bestIndex = (int)v;
                bestDistSq = distSq;
            }
        }

        if (bestIndex >= 0)
        {
            MCVillageInfo *village = villages[bestIndex];
            c->villageName = village->nameForSorting;
            village->AddChest((int)c->contents.size());
        }
    }
}

bool		MCWorld::GenerateContours(MCDimension dim)
{
    MCImageBuffer depthImage;
    switch(dim)
    {
        case kDimensionOverworld:
            depthImage = fOverworldDepth;
            break;
        case kDimensionNether:
            depthImage = fNetherDepth;
            break;
        case kDimensionEnd:
            depthImage = fEndDepth;
            break;
    }
    
	MCRect worldBounds(0,0,0,0);
	CalculateWorldBounds(worldBounds,dim, fFolderName);
	if(worldBounds.right-worldBounds.left == 0 ||
		worldBounds.bottom-worldBounds.top == 0)
		return false;

	MCImageBuffer contourImage;
    
    //Contours
    //We'll operate on a smaller image - at least for now
	contourImage.imageSize.h = worldBounds.right-worldBounds.left;
	contourImage.imageSize.v = worldBounds.bottom-worldBounds.top;
    contourImage.rowBytes = contourImage.imageSize.h*((int)2);
    contourImage.channels = 2;
    
    int bytesToAllocate = (int32)(contourImage.rowBytes * contourImage.imageSize.v);
    contourImage.pixels = new unsigned char[bytesToAllocate];
    if(!contourImage.pixels) {
        return false;
    }
    contourImage.bitsPerPixel = 8;
    memset(contourImage.pixels, 0, bytesToAllocate);
	MCRect destRect;
	destRect.top=0;
	destRect.left=0;
	destRect.right=contourImage.imageSize.h;
	destRect.bottom=contourImage.imageSize.v;
    
    MCRect sourceRect(0,0,0,0);
    
    sourceRect.right = depthImage.imageSize.h;
    sourceRect.bottom = depthImage.imageSize.v;

//Box blur
    MCCopyImage(&depthImage, &sourceRect, &contourImage, &destRect);
    if(!MCBlurImage16(&contourImage,8))
    {
    //If Blur fails, this means the image is too dark - probably superflat.
    //Posterize & Level
        //Num levels
        MCPosterizeImage16(&contourImage, GetCraftMasterContours()->GetMinContour(),GetCraftMasterContours()->GetMaxContour(),GetCraftMasterContours()->GetNumContourLevels());

    //Find edges and highlight/darken boundaries
        int brightnessIncrease=64;
        MCHighlightContours16(&contourImage,1,brightnessIncrease);
    }
    contourImage.opaqueBounds = depthImage.opaqueBounds;
    
    
    switch(dim)
    {
        case kDimensionOverworld:
            fOverworldContour = contourImage;
            break;
        case kDimensionNether:
            fNetherContour = contourImage;
            break;
        case kDimensionEnd:
            fEndContour = contourImage;
            break;
    }
    return true;
}

void		MCWorld::GetBlockIDImage(MCDimension dim, MCImageBuffer &blockIDImage)
{
    FILE *pngFile;
    
    std::string blockIDAddition = "Block IDs";
    std::string mapPath;
    GetMapPNGPath(GetCraftMasterWorlds()->GetCurrentWorldName(), dim, mapPath, blockIDAddition);
    
    long channels=0;
    switch(dim)
    {
        case kDimensionOverworld:
            if(!fOverworldBlockIDs.pixels)
            {
                pngFile = fopen(mapPath.c_str(),"rb");
                if(pngFile)
                {
                    ReadPNG(pngFile,&fOverworldBlockIDs.pixels,fOverworldBlockIDs.imageSize.h,fOverworldBlockIDs.imageSize.v,channels);
                    fOverworldBlockIDs.rowBytes = fOverworldBlockIDs.imageSize.h*4;
                    fOverworldBlockIDs.channels=4;
                    fclose(pngFile);
                    DetermineOpaqueBounds(fOverworldBlockIDs);
                }
            }
            blockIDImage = fOverworldBlockIDs;
            break;
        case kDimensionNether:
            if(!fNetherBlockIDs.pixels)
            {
                pngFile = fopen(mapPath.c_str(),"rb");
                if(pngFile)
                {
                    ReadPNG(pngFile,&fNetherBlockIDs.pixels,fNetherBlockIDs.imageSize.h,fNetherBlockIDs.imageSize.v,channels);
                    fNetherBlockIDs.rowBytes = fNetherBlockIDs.imageSize.h*4;
                    fNetherBlockIDs.channels=4;
                    fclose(pngFile);
                    DetermineOpaqueBounds(fNetherBlockIDs);
                }
            }
            blockIDImage = fNetherBlockIDs;
            break;
        case kDimensionEnd:
            if(!fEndBlockIDs.pixels)
            {
                pngFile = fopen(mapPath.c_str(),"rb");
                if(pngFile)
                {
                    ReadPNG(pngFile,&fEndBlockIDs.pixels,fEndBlockIDs.imageSize.h,fEndBlockIDs.imageSize.v,channels);
                    fEndBlockIDs.rowBytes = fEndBlockIDs.imageSize.h*4;
                    fEndBlockIDs.channels=4;
                    fclose(pngFile);
                    DetermineOpaqueBounds(fEndBlockIDs);
                }
            }
            blockIDImage = fEndBlockIDs;
            break;
    }
}

void		MCWorld::ExtractSchematic(MCRect &extractBounds, int minY_i, int maxY_i, MCDimension dim, std::string fileName,  MCSchematic &schematic,std::string &schematicPath)
{
    // Send a message back to the render process with the list of file paths.
		//std::string intputPath = file_paths[0];
		
        //Get the file name
        //std::string inputFileName = intputPath.substr(intputPath.find_last_of("\\/") + 1);
        
        std::string folderName = fileName.substr(0,fileName.find_last_of("."));
        
        //Get minecraft saves dir
        std::string modelFolderPath("./Data/3D/");
        MCCreateDirectory(modelFolderPath);
        
        //Construct dest path
        std::string modelDestFolderPath = modelFolderPath + folderName;
        
        MCCreateDirectory(modelDestFolderPath);
    
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
    
        std::string modelDestPath = wwwPath + modelDestFolderPath.substr(2) + "/" + fileName;
    
    
        int sceneX = (int32)extractBounds.right - (int32)extractBounds.left;
        int sceneZ = (int32)extractBounds.bottom - (int32)extractBounds.top;
    
        GetCraftMasterWorlds()->LoadCurrentMap();
    
        //Scan through the regions and fill in the pixels
        int minY=0;
        int maxY=0;
        /*
        bool doTest=false;
    
        if(!doTest)
        {
            maxY=0;
            minY = 255;
            for(size_t i=0;i<fRegionList.size();i++)
            {
                fRegionList[i]->FindMinMaxY(extractBounds, minY,maxY);

            }
            maxY++;
            minY++;
        }
    
        if(minY > maxY)
        {
            minY=0;
            maxY=0;
            doTest=true;
        }*/
    
        minY = minY_i;
        maxY = maxY_i;
        int sceneY = maxY-minY+1;
    
        //int numBlocks = sceneX*sceneY*sceneZ;
        schematic.AllocateSchematic(sceneX,sceneY,sceneZ);
    
        MCRect worldBounds;
        GetMapBounds(worldBounds, dim,fFolderName);
    
        for(size_t i=0;i<fRegionList.size();i++)
        {
            fRegionList[i]->FillSchematic(extractBounds, worldBounds, minY, maxY, schematic);
        }

    
        schematic.SaveSchematic(modelDestPath);
		schematicPath = modelDestPath;
	
        UnloadRegions();
}


bool MCWorld::GenerateMapFromBlockIDBuffer(MCDimension dim)
{
    GetCraftMasterBlocks()->ReadBlocksJSON();

    MCImageBuffer blockIDImage;
    switch(dim)
    {
        case kDimensionOverworld:
            blockIDImage = fOverworldBlockIDs;
            break;
        case kDimensionNether:
            blockIDImage = fNetherBlockIDs;
            break;
        case kDimensionEnd:
            blockIDImage = fEndBlockIDs;
            break;
    }

    if (!blockIDImage.pixels)
        return false;

    MCRect worldBounds(0,0,0,0);
    CalculateWorldBounds(worldBounds, dim, fFolderName);
    if(worldBounds.right - worldBounds.left == 0 ||
       worldBounds.bottom - worldBounds.top == 0)
        return false;

    MCImageBuffer worldImage;
    worldImage.opaqueBounds = blockIDImage.opaqueBounds;
    worldImage.imageSize.h = worldBounds.right - worldBounds.left;
    worldImage.imageSize.v = worldBounds.bottom - worldBounds.top;
    worldImage.channels = 4;
    worldImage.rowBytes = worldImage.imageSize.h * 4;
    worldImage.bitsPerPixel = 8;

    long bytesToAllocate = worldImage.rowBytes * worldImage.imageSize.v;

    worldImage.pixels = new unsigned char[bytesToAllocate];
    if(!worldImage.pixels)
        return false;
    memset(worldImage.pixels, 0, bytesToAllocate);

    for(int y = 0; y < worldImage.imageSize.v; y++)
    {
        unsigned char* pixelPtr = worldImage.pixels + y * worldImage.rowBytes;
        unsigned char* blockPtr = blockIDImage.pixels + y * blockIDImage.rowBytes;

        for(int x = 0; x < worldImage.imageSize.h; x++)
        {
            if (blockPtr[3])
            {
                int cmIndex = blockPtr[0] | (blockPtr[1] << 8);
                MCBlock* blockNode = GetCraftMasterBlocks()->GetBlockByIndex(cmIndex);

                if (blockNode)
                {
                    MCColor24 pixelColor = blockNode->GetBlockColor();
                    pixelPtr[0] = pixelColor.red;
                    pixelPtr[1] = pixelColor.green;
                    pixelPtr[2] = pixelColor.blue;
                    pixelPtr[3] = 255;
                }
            }

            pixelPtr += 4;
            blockPtr += 4;
        }
    }

    DetermineOpaqueBounds(worldImage);

    switch(dim)
    {
        case kDimensionOverworld:
            if(fOverworldImage.pixels)
                delete []fOverworldImage.pixels;
            fOverworldImage = worldImage;
            break;

        case kDimensionNether:
            if(fNetherImage.pixels)
                delete []fNetherImage.pixels;
            fNetherImage = worldImage;
            break;

        case kDimensionEnd:
            if(fEndImage.pixels)
                delete []fEndImage.pixels;
            fEndImage = worldImage;
            break;
    }

    return true;
}
bool		MCWorld::GenerateMap(MCDimension dim)
{
    if(!GenerateDepthAndBlockIDs(dim))
		return false;
    return GenerateContours(dim);
}


void  MCWorld::GetMap(MCImageBuffer &map, MCImageBuffer &depth, MCDimension dim)
{
    switch(dim)
    {
        case kDimensionOverworld:
            map = fOverworldImage;
            depth = fOverworldDepth;
            break;
        case kDimensionNether:
            map = fNetherImage;
            depth = fNetherDepth;
            break;
        case kDimensionEnd:
            map = fEndImage;
            depth = fEndDepth;
            break;
    }
    return;

}

void	MCWorld::UnloadMap()
{
    if(fOverworldImage.pixels)
        delete []fOverworldImage.pixels;
    memset(&fOverworldImage, 0, sizeof(MCImageBuffer));
    fOverworldImage.pixels = NULL;
    
    if(fNetherImage.pixels)
        delete []fNetherImage.pixels;
    memset(&fNetherImage, 0, sizeof(MCImageBuffer));
    fNetherImage.pixels = NULL;
    
    if(fEndImage.pixels)
        delete []fEndImage.pixels;
    memset(&fEndImage, 0, sizeof(MCImageBuffer));
    fEndImage.pixels = NULL;
    
    if(fOverworldDepth.pixels)
        delete []fOverworldDepth.pixels;
    memset(&fOverworldDepth, 0, sizeof(MCImageBuffer));
    fOverworldDepth.pixels = NULL;
    
    if(fNetherDepth.pixels)
        delete []fNetherDepth.pixels;
    memset(&fNetherDepth, 0, sizeof(MCImageBuffer));
    fNetherDepth.pixels = NULL;
    
    if(fEndDepth.pixels)
        delete []fEndDepth.pixels;
    memset(&fEndDepth, 0, sizeof(MCImageBuffer));
    fEndDepth.pixels = NULL;
    
    if(fOverworldBlockIDs.pixels)
        delete []fOverworldBlockIDs.pixels;
    memset(&fOverworldBlockIDs, 0, sizeof(MCImageBuffer));
    fOverworldBlockIDs.pixels = NULL;
    
    if(fNetherBlockIDs.pixels)
        delete []fNetherBlockIDs.pixels;
    memset(&fNetherBlockIDs, 0, sizeof(MCImageBuffer));
    fNetherBlockIDs.pixels = NULL;
    
    if(fEndBlockIDs.pixels)
        delete []fEndBlockIDs.pixels;
    memset(&fEndBlockIDs, 0, sizeof(MCImageBuffer));
    fEndBlockIDs.pixels = NULL;
    
    /*
    if(fOverworldGrid.pixels)
        delete []fOverworldGrid.pixels;
    memset(&fOverworldGrid, 0, sizeof(MCImageBuffer));
    
    if(fNetherGrid.pixels)
        delete []fNetherGrid.pixels;
    memset(&fNetherGrid, 0, sizeof(MCImageBuffer));
    
    if(fEndGrid.pixels)
        delete []fEndGrid.pixels;
    memset(&fEndGrid, 0, sizeof(MCImageBuffer));
    */
    if(fOverworldContour.pixels)
        delete []fOverworldContour.pixels;
    memset(&fOverworldContour, 0, sizeof(MCImageBuffer));
    fOverworldContour.pixels = NULL;
    
    if(fNetherContour.pixels)
        delete []fNetherContour.pixels;
    memset(&fNetherContour, 0, sizeof(MCImageBuffer));
    fNetherContour.pixels = NULL;
    
    if(fEndContour.pixels)
        delete []fEndContour.pixels;
    memset(&fEndContour, 0, sizeof(MCImageBuffer));
    fEndContour.pixels = NULL;
    
    if(fOverworldContourColor.pixels)
        delete []fOverworldContourColor.pixels;
    memset(&fOverworldContourColor, 0, sizeof(MCImageBuffer));
    fOverworldContourColor.pixels = NULL;
    
    if(fNetherContourColor.pixels)
        delete []fNetherContourColor.pixels;
    memset(&fNetherContourColor, 0, sizeof(MCImageBuffer));
    fNetherContourColor.pixels = NULL;
    
    if(fEndContourColor.pixels)
        delete []fEndContourColor.pixels;
    memset(&fEndContourColor, 0, sizeof(MCImageBuffer));
    fEndContourColor.pixels = NULL;

}


void		MCWorld::GetContourImage(MCDimension dim, MCImageBuffer &contourImage)
{
    FILE *pngFile;
    
    std::string blockIDAddition = "Contour";
    std::string mapPath;
    GetMapPNGPath(GetCraftMasterWorlds()->GetCurrentWorldName(), dim, mapPath, blockIDAddition);
    
    long channels=0;
    switch(dim)
    {
        case kDimensionOverworld:
            if(!fOverworldContour.pixels)
            {
                pngFile = fopen(mapPath.c_str(),"rb");
                if(pngFile)
                {
                    ReadPNG(pngFile,&fOverworldContour.pixels,fOverworldContour.imageSize.h,fOverworldContour.imageSize.v,channels);
                    fOverworldContour.rowBytes = fOverworldContour.imageSize.h*2;
                    
                    fOverworldContour.channels=2;
                    fclose(pngFile);
                    DetermineOpaqueBounds(fOverworldContour);
                }
            }
            contourImage = fOverworldContour;
            break;
        case kDimensionNether:
            if(!fNetherContour.pixels)
            {
                pngFile = fopen(mapPath.c_str(),"rb");
                if(pngFile)
                {
                    ReadPNG(pngFile,&fNetherContour.pixels,fNetherContour.imageSize.h,fNetherContour.imageSize.v,channels);
                    fNetherContour.rowBytes = fNetherContour.imageSize.h*2;
                    fNetherContour.channels=2;
                    fclose(pngFile);
                    DetermineOpaqueBounds(fNetherContour);
                }
            }
            contourImage = fNetherContour;
            break;
        case kDimensionEnd:
            if(!fEndContour.pixels)
            {
                pngFile = fopen(mapPath.c_str(),"rb");
                if(pngFile)
                {
                    ReadPNG(pngFile,&fEndContour.pixels,fEndContour.imageSize.h,fEndContour.imageSize.v,channels);
                    fEndContour.rowBytes = fEndContour.imageSize.h*2;
                    fEndContour.channels=2;
                    fclose(pngFile);
                    DetermineOpaqueBounds(fEndContour);
                }
            }
            contourImage = fEndContour;
            break;
    }
}

void        MCWorld::GetColorContourImage(MCDimension dim, MCImageBuffer &contourImage)
{
    FILE *pngFile;
    
    std::string blockIDAddition = "Color Contours";
    std::string mapPath;
    GetMapPNGPath(GetCraftMasterWorlds()->GetCurrentWorldName(), dim, mapPath, blockIDAddition);
    
    long channels=0;
    switch(dim)
    {
        case kDimensionOverworld:
            if(!fOverworldContour.pixels)
            {
                pngFile = fopen(mapPath.c_str(),"rb");
                if(pngFile)
                {
                    ReadPNG(pngFile,&fOverworldContour.pixels,fOverworldContour.imageSize.h,fOverworldContour.imageSize.v,channels);
                    fOverworldContour.rowBytes = fOverworldContour.imageSize.h*4;
                    
                    fOverworldContour.channels=4;
                    fclose(pngFile);
                    DetermineOpaqueBounds(fOverworldContour);
                }
            }
            contourImage = fOverworldContour;
            break;
        case kDimensionNether:
            if(!fNetherContour.pixels)
            {
                pngFile = fopen(mapPath.c_str(),"rb");
                if(pngFile)
                {
                    ReadPNG(pngFile,&fNetherContour.pixels,fNetherContour.imageSize.h,fNetherContour.imageSize.v,channels);
                    fNetherContour.rowBytes = fNetherContour.imageSize.h*4;
                    fNetherContour.channels=4;
                    fclose(pngFile);
                    DetermineOpaqueBounds(fNetherContour);
                }
            }
            contourImage = fNetherContour;
            break;
        case kDimensionEnd:
            if(!fEndContour.pixels)
            {
                pngFile = fopen(mapPath.c_str(),"rb");
                if(pngFile)
                {
                    ReadPNG(pngFile,&fEndContour.pixels,fEndContour.imageSize.h,fEndContour.imageSize.v,channels);
                    fEndContour.rowBytes = fEndContour.imageSize.h*4;
                    fEndContour.channels=4;
                    fclose(pngFile);
                    DetermineOpaqueBounds(fEndContour);
                }
            }
            contourImage = fEndContour;
            break;
    }
}
bool	MCWorld::GenerateColorContoursFromGrayContours(MCDimension dim)
{
    GetCraftMasterContours()->ReadContoursJSON();
    
    MCImageBuffer contourImage;
    GetContourImage(dim, contourImage);
    
    MCImageBuffer map;
    MCImageBuffer depth;
    GetMap(map,depth, dim);
    
    unsigned char* currentPixel = depth.pixels;

    long long imageAverage=0;
    long numPixels = 0;//depth.imageSize.h * depth.imageSize.v;
    for (int y=0; y<depth.imageSize.v; y++)
    {
        for (int x=0; x<depth.imageSize.h; x++)
        {
            currentPixel=depth.pixels+y*depth.rowBytes + x*2;
            if(currentPixel[1])
            {
                imageAverage += *currentPixel;
                numPixels++;
            }
        }
	}
    if(numPixels)
        imageAverage/=numPixels;
    

    MCRect sourceRect(0,0,0,0);
    MCPoint destSize;
    
    destSize.h = contourImage.imageSize.h;
    sourceRect.right = contourImage.imageSize.h;
    
    destSize.v = contourImage.imageSize.v;
    sourceRect.bottom = contourImage.imageSize.v;
    
	int bytesToAllocate = 0;
	//static
    MCImageBuffer destImage;
    
    memset(&destImage, 0, sizeof(MCImageBuffer));
    
	destImage.imageSize=destSize;
	destImage.rowBytes = destImage.imageSize.h*((int)4);
	destImage.bitsPerPixel = 8;
    destImage.channels = 4;
    
    bytesToAllocate = (int32)(destImage.rowBytes * destImage.imageSize.v);
    destImage.pixels = new unsigned char[bytesToAllocate];
    if(!destImage.pixels) {
        return false;
    }
    memset(destImage.pixels, 0, bytesToAllocate);
    
	MCRect destRect;
	destRect.top=0;
	destRect.left=0;
	destRect.right=destSize.h;
	destRect.bottom=destSize.v;

    //Contour
    MCCopyImage(&map,&destRect,&destImage,&destRect);
    
    long sourceRowBytes=contourImage.rowBytes;
	
    long destRowBytes=destImage.rowBytes;
	unsigned char* destBaseAddr=destImage.pixels;

    long destWidth=destImage.imageSize.h;
    long destHeight=destImage.imageSize.v;
	
//    int pixelBytesDest = (int)(destRowBytes/destWidth);
    long pixelBytesSource = sourceRowBytes/contourImage.imageSize.h;
    
    long srcWidth=sourceRect.right-sourceRect.left;
    long srcHeight=sourceRect.bottom-sourceRect.top;
	
	if(destWidth==0 || destHeight==0 || srcWidth==0 || srcHeight==0)
		return false;
    
	float hStep,vStep;
	float hIndex=0,vIndex=0;
    int i;
    int j;
	
	hStep=((float)(srcWidth))/(float)destWidth;
	vStep=((float)(srcHeight))/(float)destHeight;
	
	for (i=0; i<destHeight; i++) {
		
        unsigned char* destPixel32=(unsigned char*)destBaseAddr;
		hIndex=0;
		
		for (j=0; j<destWidth; j++ )
		{
            unsigned short* sourcePixel16;
            //int endHIndexInt=(hIndex+hStep);
            //int endVIndexInt=(vIndex+vStep);
            int vIndexInt = (int)vIndex;
            int hIndexInt = (int)hIndex;
            if(vIndexInt < 0) vIndexInt = 0;
            if(hIndexInt < 0) hIndexInt = 0;
            
            unsigned int gray=0,alpha=0;

            sourcePixel16=(unsigned short*)(contourImage.pixels + (sourceRect.top + (int)vIndexInt)*sourceRowBytes + (sourceRect.left + (int)hIndexInt)*pixelBytesSource);
            
            gray=(*sourcePixel16&0x00ff);
            alpha=(*sourcePixel16&0xff00)>>8;
            
            if(imageAverage < 10 || dim == kDimensionNether)
                gray = 255;
            else
                gray = std::min(gray + 128, 255u);
            
            int channelValue = (destPixel32[0]*gray)/255;
            
            if(channelValue > 255)
                channelValue = 255;
            destPixel32[0] = channelValue;
            
            channelValue = (destPixel32[1]*gray)/255;
            
            if(channelValue > 255)
                channelValue = 255;
            destPixel32[1] = channelValue;
            
            channelValue = (destPixel32[2]*gray)/255;
            
            if(channelValue > 255)
                channelValue = 255;
            destPixel32[2] = channelValue;
            
            destPixel32[3] = 255;
			

			destPixel32+=4;
			hIndex+=hStep;
			
		}
		vIndex+=vStep;
        destBaseAddr+=destRowBytes;
	}

    destImage.opaqueBounds = contourImage.opaqueBounds;
    
    switch(dim)
    {
        case kDimensionOverworld:
            fOverworldContourColor = destImage;
            break;
        case kDimensionNether:
            fNetherContourColor = destImage;
            break;
        case kDimensionEnd:
            fEndContourColor = destImage;
            break;
    }
    return true;
}

void	MCWorld::SetMapBounds(MCRect &mapBounds,MCDimension dim)
{
    if( dim == kDimensionOverworld)
    {
        fOverworldMapBounds = mapBounds;
    }
    else if( dim == kDimensionNether)
    {
        fNetherMapBounds = mapBounds;
    }
    else if( dim == kDimensionEnd)
    {
        fEndMapBounds = mapBounds;
    }
}

void	MCWorld::GetMapBounds(MCRect &mapBounds,MCDimension dim, std::string levelName)
{
	
	
	if( dim == kDimensionOverworld)
    {
        mapBounds = fOverworldMapBounds;
    }
    else if( dim == kDimensionNether)
    {
        mapBounds = fNetherMapBounds;
    }
    else if( dim == kDimensionEnd)
    {
        mapBounds = fEndMapBounds;
    }
	
	if(mapBounds.right == mapBounds.left)
		CalculateWorldBounds(mapBounds, dim, levelName);
}

bool	MCWorld::DumpMaps(std::string filePath,MCDimension dim)
{
    MCImageBuffer worldImage;
    MCImageBuffer depthImage;
    MCImageBuffer blockIDImage;
   // MCImageBuffer gridImage;
    MCImageBuffer contourImage;
    MCImageBuffer contourColorImage;
    switch(dim)
    {
        case kDimensionOverworld:
            worldImage = fOverworldImage;
            depthImage = fOverworldDepth;
            blockIDImage = fOverworldBlockIDs;
            //gridImage = fOverworldGrid;
            contourImage = fOverworldContour;
            contourColorImage = fOverworldContourColor;
            break;
        case kDimensionNether:
            worldImage = fNetherImage;
            depthImage = fNetherDepth;
            blockIDImage = fNetherBlockIDs;
            //gridImage = fNetherGrid;
            contourImage = fNetherContour;
            contourColorImage = fNetherContourColor;
            break;
        case kDimensionEnd:
            worldImage = fEndImage;
            depthImage = fEndDepth;
            blockIDImage = fEndBlockIDs;
            //gridImage = fEndGrid;
            contourImage = fEndContour;
            contourColorImage = fEndContourColor;
            break;
    }
    if(!blockIDImage.pixels || !blockIDImage.imageSize.h)
    {
        GetBlockIDImage(dim, blockIDImage);
    }
    
    DetermineOpaqueBounds(blockIDImage);
    
    MCPoint destSize;
    MCRect sourceRect(0,0,0,0);
    
    destSize.h = blockIDImage.imageSize.h;
    sourceRect.right = destSize.h;
    
    destSize.v = blockIDImage.imageSize.v;
    sourceRect.bottom = destSize.v;
//    
//    sourceRect.left += blockIDImage.opaqueBounds.left;
//    sourceRect.top += blockIDImage.opaqueBounds.top;
//    sourceRect.right += blockIDImage.opaqueBounds.left;
//    sourceRect.bottom += blockIDImage.opaqueBounds.top;
    
	long bytesToAllocate = 0;
	//static
    MCImageBuffer destImage;
    
    bool resizeImage = false;
    MCRect destRect;
    destRect.top=0;
    destRect.left=0;
    destRect.right=destSize.h;
    destRect.bottom=destSize.v;
    if(destRect.left != sourceRect.left ||
       destRect.right != sourceRect.right ||
       destRect.top != sourceRect.top ||
       destRect.bottom != sourceRect.bottom
       ) {
        resizeImage = true;
        destImage.imageSize=destSize;
        destImage.rowBytes = destImage.imageSize.h*((int)4);
        destImage.bitsPerPixel = 8;
        destImage.channels = 4;
        bytesToAllocate = destImage.rowBytes * destImage.imageSize.v;
        destImage.pixels = new unsigned char[bytesToAllocate];
        if(!destImage.pixels) {
            return false;
        }
        memset(destImage.pixels, 0, bytesToAllocate);
    } else {
        destImage = worldImage;
    }
    
    
    
    std::string partialPath = filePath;
    
    //Color Map
    if(worldImage.pixels && worldImage.imageSize.h)
    {
        if(resizeImage) {
            MCScaleImageBilinear(&worldImage, &sourceRect, &destImage, &destRect, false);
        } else {
            destImage = worldImage;
        }
    
        std::string worldMapAddition = " World Map.png";
        filePath = partialPath + worldMapAddition;
        WritePNGClamped((char*)filePath.c_str(), destImage, 2048);
	}
    
    //Block IDs
    if(blockIDImage.pixels && blockIDImage.imageSize.h)
    {
        destImage.channels = 4;
        destImage.rowBytes = destImage.imageSize.h*((int)4);
        memset(destImage.pixels, 0, bytesToAllocate);
        
        if(resizeImage) {
            MCScaleImageBilinear(&blockIDImage, &sourceRect, &destImage, &destRect, false);
        } else {
            destImage = blockIDImage;
        }
        std::string blockIDAddition = " Block IDs.png";
        filePath = partialPath + blockIDAddition;
        WritePNGClamped((char*)filePath.c_str(), destImage, 2048);
    }
    
    //Depth
    if(depthImage.pixels && depthImage.imageSize.h)
    {
        destImage.channels = 2;
        destImage.rowBytes = destImage.imageSize.h*((int)2);
        memset(destImage.pixels, 0, bytesToAllocate);
        
        if(resizeImage) {
            MCScaleImageBilinear16(&depthImage, &sourceRect, &destImage, &destRect, false);
        } else {
            destImage = depthImage;
        }
        
        std::string depthAddition = " Depth.png";
        filePath = partialPath + depthAddition;
        WritePNGClamped((char*)filePath.c_str(), destImage, 2048);
    }
    /*
    //Grid
    if(gridImage.pixels && gridImage.imageSize.h)
    {
        destImage.rowBytes = destImage.imageSize.h*((int)4);
        memset(destImage.pixels, 0, bytesToAllocate);
        MCScaleImageBilinear(&gridImage, &sourceRect, &destImage, &destRect, false);
        
        std::string gridAddition = " Grid.png";
        filePath = partialPath + gridAddition;
        WritePNGClamped((char*)filePath.c_str(), destImage, 2048);
    }
    */
    //Color Contour
    if(contourColorImage.pixels && contourColorImage.imageSize.h)
    {
        destImage.channels = 4;
        destImage.rowBytes = destImage.imageSize.h*((int)4);
        memset(destImage.pixels, 0, bytesToAllocate);
        
        if(resizeImage) {
            MCScaleImageBilinear(&contourColorImage, &sourceRect, &destImage, &destRect, false);
        } else {
            destImage = contourColorImage;
        }

        std::string contourAddition = " Color Contours.png";
        filePath = partialPath + contourAddition;
        WritePNGClamped((char*)filePath.c_str(), destImage, 2048);
    } else {
        GetColorContourImage(dim, contourColorImage);
        destImage = contourColorImage;
        sourceRect.right = contourColorImage.imageSize.h;
        sourceRect.bottom = contourColorImage.imageSize.v;
    }
    
    //Contours
    if(contourImage.pixels && contourImage.imageSize.h)
    {
        
        //Contours
        destImage.rowBytes = destImage.imageSize.h*((int)2);
        memset(destImage.pixels, 0, bytesToAllocate);
        
        if(resizeImage) {
            MCScaleImageBilinear16(&contourImage, &sourceRect, &destImage, &destRect, false);
        } else {
            destImage = contourImage;
        }

        std::string contourAddition1 = " Contour.png";
        filePath = partialPath + contourAddition1;
        WritePNGClamped((char*)filePath.c_str(), destImage, 2048);
    }
	//Thumbnail
    if(contourColorImage.pixels && contourColorImage.imageSize.h)
    {
		//float aspect = ((float)sourceRect.right-sourceRect.left)/((float)sourceRect.bottom-sourceRect.top);
		float scale = 1;
        long width = sourceRect.right-sourceRect.left;
        destRect = sourceRect;
		while(width > 512)
		{
			scale *= 2;
			width/=2;
		}
        
        destImage.imageSize.h = (int)(((float)destImage.imageSize.h)/scale);
        destImage.imageSize.v = (int)(((float)destImage.imageSize.v)/scale);
        
        destRect.left = (int)(((float)destRect.left)/scale);
        destRect.right = (int)(((float)destRect.right)/scale);
        destRect.top = (int)(((float)destRect.top)/scale);
        destRect.bottom = (int)(((float)destRect.bottom)/scale);
        bytesToAllocate = (destImage.imageSize.h * destImage.imageSize.v)*destImage.channels;
        if(!destImage.pixels) {
            destImage.pixels = new unsigned char[bytesToAllocate];
        }
        
        //Contour1
        destImage.channels = 4;
        destImage.bitsPerPixel = 8;
        destImage.rowBytes = destImage.imageSize.h*((int)destImage.channels);
        memset(destImage.pixels, 0, bytesToAllocate);
        MCScaleImageBilinear(&contourColorImage, &sourceRect, &destImage, &destRect, false);
		
        std::string contourAddition1 = " Thumbnail.png";
        filePath = partialPath + contourAddition1;
        WritePNGClamped((char*)filePath.c_str(), destImage, 2048);
    }
    
    if(destImage.pixels && resizeImage)
        delete []destImage.pixels;

    
    WritePOIsJSON(partialPath);
	return true;
}

bool MCWorld::WritePOIsOnly(std::string partialPath, MCDimension dim)
{
    GatherPOIsFromAllRegionsOnDisk(dim);
    WritePOIsJSON(partialPath);
    return true;
} 
std::string  MCWorld::GetChestString(int x,int y,int z,std::vector<MCChest *> &chests, std::string chestName)
{
	//We are looking for chests at this location
	std::string chestContentsString = "[";
	for(int i=0;i<(int)chests.size();i++)
	{
		if(chests[i]->x == x &&
			chests[i]->y == y &&
			chests[i]->z == z)
		{
			for(int slot =0;slot<chests[i]->contents.size();slot++)
			{
				MCBlock *block = GetCraftMasterBlocks()->FindBlockWithKey(chests[i]->contents[slot].fBlockName);
				if(!block)
					continue;
					
				char blockColorString[256];
				
				sprintf(blockColorString,"#%02x%02x%02x",
						block->GetBlockColor().red,
						block->GetBlockColor().green,
						block->GetBlockColor().blue);
			
				chestContentsString += "{";
				chestContentsString += "\"name\":\"" + block->GetBlockName() + "\",";
				chestContentsString += "\"block\":\"" + chests[i]->contents[slot].fBlockName + "\",";
				chestContentsString += "\"slot\":" + std::to_string(chests[i]->contents[slot].fSlot) + ",";
				chestContentsString += "\"count\":" + std::to_string(chests[i]->contents[slot].fCount);
				chestContentsString += "}";
				if(slot < chests[i]->contents.size()-1)
					chestContentsString += ",";
				
			}
			
			
			SaveChestAsPalette(chestName, *chests[i]);
			break;
		}
	}
	chestContentsString += "]";
	return chestContentsString;
}

void	MCWorld::SaveChestAsPalette(std::string chestName, MCChest &chest)
{
	std::string palettesPath;
	GetCraftMasterDataPath(palettesPath);
#if WIN32
	palettesPath += "Palettes\\Chests\\";
#else
	palettesPath += "Palettes/Chests/";
#endif
	MCCreateDirectory(palettesPath);
	
	
	std::string worldChestPath =	palettesPath +
									GetCraftMasterWorlds()->GetCurrentWorldName() + "/";
	
    MCCreateDirectory(worldChestPath);
	
	std::string chestFolderPath =	worldChestPath +
									chestName + "/";
	
	RemoveFileOrDirectory(chestFolderPath);
    MCCreateDirectory(chestFolderPath);
//	
//	for(size_t i=0;i<chest.contents.size();i++)
//	{
//		std::string srcPath = "./CraftMaster/Minecraft/thumbs/" + chest.contents[i].fName + ".png";
//		std::string destPath = chestFolderPath + chest.contents[i].fName + ".png";
//		
//		CopyFileOrDirectory(srcPath,destPath,false);
//	}
}
bool EntitySorter (MCTileEntity* i,MCTileEntity* j)
{
	if(!i)
		return false;
	if(!j)
		return false;
	
	if(i->nameForSorting < j->nameForSorting)
		return true;
	if(j->nameForSorting < i->nameForSorting)
		return false;

	if(i->z<j->z)
		return true;
	if(j->z<i->z)
		return false;
	
	if(i->y<j->y)
		return true;
	if(j->y<i->y)
		return false;

	if(i->x<j->x)
		return true;
	if(j->x<i->x)
		return false;
	
	return false;
}

void	MCWorld::SortSigns()
{
	for(int i=0;i<(int)fSigns.size();i++)
		fSigns[i]->nameForSorting = fSigns[i]->text[0]+fSigns[i]->text[2]+fSigns[i]->text[3];
		
	
	if(fSigns.size())
		std::sort (fSigns.begin(), fSigns.end(), EntitySorter);
}

void	MCWorld::SortStructures()
{
	for(int i=0;i<(int)fStructures.size();i++)
		fStructures[i]->nameForSorting = fStructures[i]->name;
	
	if(fStructures.size())
		std::sort (fStructures.begin(), fStructures.end(), EntitySorter);
}

void MCWorld::GetVillageList(std::vector<MCVillageInfo*> &villages, MCDimension)
{
    for (size_t i = 0; i < fRegionList.size(); i++)
    {
        MCRegion *region = fRegionList[i];
        if (region)
            region->GetVillageList(villages);
    }
}

void MCWorld::WritePOIsJSON(std::string partialPath)
{
    SortSigns();
    SortStructures();

    std::string filePath = partialPath + " POIs.json";
    MCLog("WritePOIsJSON begin " + filePath);

    FILE *f = fopen(filePath.c_str(), "wb");
    if (!f)
    {
        MCLog("WritePOIsJSON failed fopen " + filePath);
        return;
    }

    fprintf(f, "{\n");

    /****************************************
     * VILLAGES
     ****************************************/
    fprintf(f, "  \"villages\": [\n");
    bool firstVillage = true;
    for (int i = 0; i < (int)fVillages.size(); i++)
    {
        MCVillageInfo *village = fVillages[i];
        if (!village)
            continue;

        if (!firstVillage)
            fprintf(f, ",\n");
        firstVillage = false;

        std::string villageName = village->nameForSorting;
        if (villageName == "")
            villageName = "Village_" + std::to_string(village->bellX) + "_" + std::to_string(village->bellZ);

        fprintf(f,
            "    {\"name\": \"%s\", "
            "\"bellX\": %d, \"bellY\": %d, \"bellZ\": %d, "
            "\"minX\": %d, \"minZ\": %d, \"maxX\": %d, \"maxZ\": %d, "
            "\"villagerCount\": %d, \"ironGolemCount\": %d, \"bellCount\": %d, "
            "\"chestCount\": %d, \"signCount\": %d, \"totalChestItems\": %d, "
            "\"villagersByProfession\": {",
            JSONEscape(villageName).c_str(),
            village->bellX,
            village->bellY,
            village->bellZ,
            village->minX,
            village->minZ,
            village->maxX,
            village->maxZ,
            village->villagerCount,
            village->ironGolemCount,
            village->bellCount,
            village->chestCount,
            village->signCount,
            village->totalChestItems
        );

        bool firstProfession = true;
        for (std::map<std::string, int>::iterator it = village->villagersByProfession.begin();
             it != village->villagersByProfession.end();
             ++it)
        {
            if (!firstProfession)
                fprintf(f, ",");
            firstProfession = false;

            fprintf(f, "\"%s\": %d",
                    JSONEscape(it->first).c_str(),
                    it->second);
        }

        fprintf(f, "}}");
    }
    fprintf(f, "\n  ]");

    /****************************************
     * SIGNS
     ****************************************/
    fprintf(f, ",\n  \"signs\": [\n");
    bool firstSign = true;
    for (int i = 0; i < (int)fSigns.size(); i++)
    {
        MCSign* sign = fSigns[i];
        if (!sign)
            continue;

        std::string text1 = GetSignLine(sign, 0);
        std::string text2 = GetSignLine(sign, 1);
        std::string text3 = GetSignLine(sign, 2);
        std::string text4 = GetSignLine(sign, 3);
        if (text1.empty() && text2.empty() && text3.empty() && text4.empty())
            continue;

        if (!firstSign)
            fprintf(f, ",\n");
        firstSign = false;

        std::string signText = MakeSignString(sign);
        std::string villageName = sign->villageName;
        if (villageName == "")
            villageName = "None";

        fprintf(f,
            "    {\"x\": %d, \"y\": %d, \"z\": %d, \"text\": \"%s\", \"village\": \"%s\"}",
            sign->x,
            sign->y,
            sign->z,
            JSONEscape(signText).c_str(),
            JSONEscape(villageName).c_str()
        );
    }
    fprintf(f, "\n  ]");

    /****************************************
     * CHESTS
     ****************************************/
    fprintf(f, ",\n  \"chests\": [\n");
    bool firstChest = true;
    for (int i = 0; i < (int)fChests.size(); i++)
    {
        MCChest* chest = fChests[i];
        if (!chest)
            continue;

        if (!chest->contents.size())
            continue;

        if (!firstChest)
            fprintf(f, ",\n");
        firstChest = false;

        std::string villageName = chest->villageName;
        if (villageName == "")
            villageName = "None";

        fprintf(f,
            "    {\"x\": %d, \"y\": %d, \"z\": %d, \"village\": \"%s\", \"contents\": [",
            chest->x,
            chest->y,
            chest->z,
            JSONEscape(villageName).c_str()
        );

        for (int j = 0; j < (int)chest->contents.size(); j++)
        {
            if (j != 0)
                fprintf(f, ",");

            const MCSlot& slot = chest->contents[j];

            fprintf(f,
                "{\"slot\": %d, \"count\": %d, \"item\": \"%s\"}",
                slot.fSlot,
                slot.fCount,
                JSONEscape(slot.fBlockName).c_str()
            );
        }

        fprintf(f, "]}");
    }
    fprintf(f, "\n  ]");

    /****************************************
     * STRUCTURES
     ****************************************/
    fprintf(f, ",\n  \"structures\": [\n");
    for (int i = 0; i < (int)fStructures.size(); i++)
    {
        if (i != 0)
            fprintf(f, ",\n");

        fprintf(f,
            "    {\"x\": %d, \"y\": %d, \"z\": %d, "
            "\"name\": \"%s\", \"author\": \"%s\", \"metadata\": \"%s\", "
            "\"posX\": %d, \"posY\": %d, \"posZ\": %d, "
            "\"sizeX\": %d, \"sizeY\": %d, \"sizeZ\": %d, "
            "\"rotation\": \"%s\", \"mirror\": \"%s\", \"mode\": \"%s\", "
            "\"ignoreEntities\": %d, \"integrity\": %f, \"powered\": %d, "
            "\"showair\": %d, \"showboundingbox\": %d, \"seed\": %ld}",
            fStructures[i]->x,
            fStructures[i]->y,
            fStructures[i]->z,
            JSONEscape(fStructures[i]->name).c_str(),
            JSONEscape(fStructures[i]->author).c_str(),
            JSONEscape(fStructures[i]->metadata).c_str(),
            fStructures[i]->posX,
            fStructures[i]->posY,
            fStructures[i]->posZ,
            fStructures[i]->sizeX,
            fStructures[i]->sizeY,
            fStructures[i]->sizeZ,
            JSONEscape(fStructures[i]->rotation).c_str(),
            JSONEscape(fStructures[i]->mirror).c_str(),
            JSONEscape(fStructures[i]->mode).c_str(),
            fStructures[i]->ignoreEntities,
            fStructures[i]->integrity,
            fStructures[i]->powered,
            fStructures[i]->showair,
            fStructures[i]->showboundingbox,
            fStructures[i]->seed
        );
    }
    fprintf(f, "\n  ]");

    /****************************************
     * VOLUMES
     ****************************************/
    std::map<std::string, MC3DIntBBox> volumes;
    FindSignVolumes(volumes);

    fprintf(f, ",\n  \"volumes\": [\n");
    bool firstVolume = true;
    typedef std::map<std::string, MC3DIntBBox>::iterator iterator_bboxes;
    for (iterator_bboxes it = volumes.begin(); it != volumes.end(); ++it)
    {
        if (!firstVolume)
            fprintf(f, ",\n");
        firstVolume = false;

        MC3DIntBBox volumeBBox = it->second;
        std::string volumeName = it->first;

        fprintf(f,
            "    {\"x\": %d, \"y\": %d, \"z\": %d, "
            "\"sizeX\": %d, \"sizeY\": %d, \"sizeZ\": %d, "
            "\"name\": \"%s\"}",
            volumeBBox.min.x,
            volumeBBox.min.y,
            volumeBBox.min.z,
            volumeBBox.max.x - volumeBBox.min.x,
            volumeBBox.max.y - volumeBBox.min.y,
            volumeBBox.max.z - volumeBBox.min.z,
            JSONEscape(volumeName).c_str()
        );
    }
    fprintf(f, "\n  ]\n");

    fprintf(f, "}\n");
    fflush(f);
    fclose(f);

    MCLog("WritePOIsJSON wrote " + filePath);
}

bool ExtractSignText(MCSign *signObject, int key, std::string &signText)
{
	std::string delimiter = " ";
	bool foundNonNULL = false;
	std::string jsonString="";
	//var jsonObject=new Object();
	
	if(signObject->text[key] != std::string("null"))
	{
		if(foundNonNULL)
			signText += delimiter;
		foundNonNULL = true;
		
		jsonString = signObject->text[key];
		
		std::vector<std::string> signsStrings = MCSplitStringSTD(jsonString,'\"');
		std::string textString;
		if(signsStrings.size() >= 2)
			textString = signsStrings[signsStrings.size()-2];
		else
			textString = jsonString;
		
		MCTrimLeft((char*)(textString.c_str()));
		MCTrimRight((char*)(textString.c_str()));
		
		signText += textString;

	}
	
	return foundNonNULL;
}


void MCWorld::GetWorkingBuffers(MCDimension dim, MCImageBuffer*& worldImage, MCImageBuffer*& depthImage, MCImageBuffer*& blockIDImage)
{
    worldImage = NULL;
    depthImage = NULL;
    blockIDImage = NULL;

    switch (dim)
    {
        case kDimensionOverworld:
            worldImage = &fOverworldImage;
            depthImage = &fOverworldDepth;
            blockIDImage = &fOverworldBlockIDs;
            break;
        case kDimensionNether:
            worldImage = &fNetherImage;
            depthImage = &fNetherDepth;
            blockIDImage = &fNetherBlockIDs;
            break;
        case kDimensionEnd:
            worldImage = &fEndImage;
            depthImage = &fEndDepth;
            blockIDImage = &fEndBlockIDs;
            break;
    }
}
void	MCWorld::FindSignVolumes(std::map<std::string, MC3DIntBBox> &volumes)
{
	
	//Gather Up The Chests and Volumes
	std::vector<std::string> chestNames;
	std::vector<MC3DIntPoint> chestLocations;
	
	std::map<std::string, MC3DIntBBox> signsMap;
	
	
	MC3DIntPoint location;
	
	for(size_t i=0; i < fSigns.size();i++)
	{
		MCSign	*signObject = fSigns[i];
		
		
		std::string signString = MakeSignString(signObject);
		if(signString != "")
		{
			location.x = signObject->x;
			location.y = signObject->y;
			location.z = signObject->z;
			
			//Check for matching sign name
			if(signsMap.find(signString) == signsMap.end())
			{
				MC3DIntBBox volume;
				volume.min.x = location.x+1;
				volume.min.y = location.y+1;
				volume.min.z = location.z+1;
				volume.max = volume.min;
				
				signsMap[signString] = volume;
			}
			else
			{
				if(location.x+1 < signsMap[signString].min.x)
					signsMap[signString].min.x = location.x+1;
				if(location.y+1 < signsMap[signString].min.y)
					signsMap[signString].min.y = location.y+1;
				if(location.z+1 < signsMap[signString].min.z)
					signsMap[signString].min.z = location.z+1;
					
				if(location.x > signsMap[signString].max.x)
					signsMap[signString].max.x = location.x;
				if(location.y > signsMap[signString].max.y)
					signsMap[signString].max.y = location.y;
				if(location.z > signsMap[signString].max.z)
					signsMap[signString].max.z = location.z;
			}
			
		}
		
	}

	
	//Iterate over the signs map and add any signs whose "MineCraft Volume" is >= 1
	typedef std::map<std::string, MC3DIntBBox>::iterator iterator_bboxes;

	for(iterator_bboxes it_signs = signsMap.begin(); it_signs != signsMap.end(); it_signs++)
	{
		MC3DIntBBox signBBox = it_signs->second;
		if(signBBox.MinecraftVolume() >= 1)
		{
			volumes[it_signs->first] = signBBox;
		}
	}
}

void MCWorld::UpdateVisualizations(MCDimension dim, MCImageType whichImage)
{
    std::string mapPathPartial, mapNamePart;
    GetMapPNGPath(fFolderName, dim, mapPathPartial, mapNamePart);
    std::string statePath = mapPathPartial + " Map State.txt";

    if(whichImage == kImageTypeAll)
    {
        // This is the critical step that populates:
        // fSigns, fChests, fStructures, fVillages
        if(!GenerateDepthAndBlockIDs(dim))
        {
            MCLog("GenerateDepthAndBlockIDs failed", statePath);
            return;
        }

        if(!GenerateMapFromBlockIDBuffer(dim))
        {
            MCLog("GenerateMapFromBlockIDBuffer failed", statePath);
            return;
        }

        MCLog("Unloading Regions.", statePath);
        UnloadRegions();

        MCLog("Generating Contours.", statePath);
        if(!GenerateContours(dim))
        {
            MCLog("GenerateContours failed", statePath);
            return;
        }

        if(!GenerateColorContoursFromGrayContours(dim))
        {
            MCLog("GenerateColorContoursFromGrayContours failed", statePath);
            return;
        }

        MCLog("Contours Generated", statePath);
    }
    else if(whichImage == kImageTypeMap)
    {
        if(!GenerateDepthAndBlockIDs(dim))
        {
            MCLog("GenerateDepthAndBlockIDs failed", statePath);
            return;
        }

        if(!GenerateMapFromBlockIDBuffer(dim))
        {
            MCLog("GenerateMapFromBlockIDBuffer failed", statePath);
            return;
        }
    }
    else if(whichImage == kImageTypeContour)
    {
        if(!GenerateContours(dim))
        {
            MCLog("GenerateContours failed", statePath);
            return;
        }

        if(!GenerateColorContoursFromGrayContours(dim))
        {
            MCLog("GenerateColorContoursFromGrayContours failed", statePath);
            return;
        }
    }
    else if(whichImage == kImageTypeGrid)
    {
        GenerateGrid(dim);
    }
}

void	MCWorld::SaveMapRectToPNG(std::string filePath, MCRect &sourceRect, MCPoint &destSize, MCPoint &, MCDimension dim, std::string whichMap)
{

    MCImageBuffer worldImage;
    MCImageBuffer depthImage;
    MCImageBuffer blockIDImage;
    //MCImageBuffer gridImage;
    MCImageBuffer contourImage;
    MCImageBuffer contourColorImage;
    switch(dim)
    {
        case kDimensionOverworld:
            worldImage = fOverworldImage;
            depthImage = fOverworldDepth;
            blockIDImage = fOverworldBlockIDs;
            //gridImage = fOverworldGrid;
            contourImage = fOverworldContour;
            contourColorImage = fOverworldContourColor;
            break;
        case kDimensionNether:
            worldImage = fNetherImage;
            depthImage = fNetherDepth;
            blockIDImage = fNetherBlockIDs;
            //gridImage = fNetherGrid;
            contourImage = fNetherContour;
            contourColorImage = fNetherContourColor;
            break;
        case kDimensionEnd:
            worldImage = fEndImage;
            depthImage = fEndDepth;
            blockIDImage = fEndBlockIDs;
           // gridImage = fEndGrid;
            contourImage = fEndContour;
            contourColorImage = fEndContourColor;
            break;
    }
    
    if(!strncmp(whichMap.c_str(),"Map",8))
        worldImage = worldImage;
    else if(!strncmp(whichMap.c_str(),"Contour",8))
        worldImage = contourColorImage;
    //else if(!strncmp(whichMap.c_str(),"Grid",8))
    //    worldImage = gridImage;
    
    
    sourceRect.left += worldImage.opaqueBounds.left;
    sourceRect.top += worldImage.opaqueBounds.top;
    sourceRect.right += worldImage.opaqueBounds.left;
    sourceRect.bottom += worldImage.opaqueBounds.top;
    
	int bytesToAllocate = 0;
	//static
    MCImageBuffer destImage;
    if(bytesToAllocate == 0)
        memset(&destImage, 0, sizeof(MCImageBuffer));
    
	destImage.imageSize=destSize;
	destImage.rowBytes = destImage.imageSize.h*((int)4);
	destImage.bitsPerPixel = 8;
    
    bytesToAllocate = (int32)destImage.rowBytes * (int32)destImage.imageSize.v;
    destImage.pixels = new unsigned char[bytesToAllocate];
    memset(destImage.pixels, 0, bytesToAllocate);
    
	MCRect destRect;
	destRect.top=0;
	destRect.left=0;
	destRect.right=destSize.h;
	destRect.bottom=destSize.v;
    
	if(sourceRect.right > worldImage.imageSize.h-1)
       sourceRect.right = worldImage.imageSize.h-1;
	if(sourceRect.bottom > worldImage.imageSize.v-1)
       sourceRect.bottom = worldImage.imageSize.v-1;
    
    MCScaleImageBilinear(&worldImage, &sourceRect, &destImage, &destRect, false);
    
    WritePNG((char*)filePath.c_str(), destImage);
	
    if(destImage.pixels)
        delete []destImage.pixels;
}

int SetWorldSpawnPoint(std::string worldName, MC3DPoint spawnPoint)
{
	std::string minecraftSavesPath;
	GetMinecraftSavesPath(minecraftSavesPath);
	
	std::string levelFileName("/level.dat");
	std::string levelFileName2("/level.dat spawn_changed");
	std::string levelPath = minecraftSavesPath + worldName + levelFileName;
	std::string levelPath2 = minecraftSavesPath + worldName + levelFileName2;
	
	return SetSpawnPoint((char*)levelPath.c_str(), (char*)levelPath2.c_str(), false, spawnPoint);

}

MCImageType GetImageTypeFromImageTypeString(std::string whichImageString)
{
    MCImageType whichImage=kImageTypeAll;
    if(!strncmp(whichImageString.c_str(), "Contours", 256))
       whichImage = kImageTypeContour;
    else if(!strncmp(whichImageString.c_str(), "Grid", 256))
       whichImage = kImageTypeGrid;
    else if(!strncmp(whichImageString.c_str(), "Map", 256))
       whichImage = kImageTypeMap;
    
    return whichImage;
}

bool MCWorld::PrepareEmptyMapBuffers(MCDimension dim, MCRect& worldBounds)
{
    const int width = (int)(worldBounds.right - worldBounds.left);
    const int height = (int)(worldBounds.bottom - worldBounds.top);

    if (width <= 0 || height <= 0)
        return false;

    auto FreeImage = [](MCImageBuffer& image)
    {
        if (image.pixels)
            delete[] image.pixels;
        memset(&image, 0, sizeof(MCImageBuffer));
    };

    auto AllocImage = [](MCImageBuffer& image, int w, int h, int channels) -> bool
    {
        memset(&image, 0, sizeof(MCImageBuffer));
        image.imageSize.h = w;
        image.imageSize.v = h;
        image.channels = channels;
        image.bitsPerPixel = 8;
        image.rowBytes = w * channels;

        const long bytesToAllocate = (long)image.rowBytes * (long)image.imageSize.v;
        image.pixels = new unsigned char[bytesToAllocate];
        if (!image.pixels)
            return false;

        memset(image.pixels, 0, bytesToAllocate);
        image.opaqueBounds.left = 0;
        image.opaqueBounds.top = 0;
        image.opaqueBounds.right = 0;
        image.opaqueBounds.bottom = 0;
        return true;
    };

    MCImageBuffer worldImage;
    MCImageBuffer depthImage;
    MCImageBuffer blockIDImage;

    if (!AllocImage(worldImage, width, height, 4))
        return false;

    if (!AllocImage(depthImage, width, height, 2))
    {
        delete[] worldImage.pixels;
        return false;
    }

    if (!AllocImage(blockIDImage, width, height, 4))
    {
        delete[] worldImage.pixels;
        delete[] depthImage.pixels;
        return false;
    }

    switch (dim)
    {
        case kDimensionOverworld:
            FreeImage(fOverworldImage);
            FreeImage(fOverworldDepth);
            FreeImage(fOverworldBlockIDs);
            fOverworldImage = worldImage;
            fOverworldDepth = depthImage;
            fOverworldBlockIDs = blockIDImage;
            break;

        case kDimensionNether:
            FreeImage(fNetherImage);
            FreeImage(fNetherDepth);
            FreeImage(fNetherBlockIDs);
            fNetherImage = worldImage;
            fNetherDepth = depthImage;
            fNetherBlockIDs = blockIDImage;
            break;

        case kDimensionEnd:
            FreeImage(fEndImage);
            FreeImage(fEndDepth);
            FreeImage(fEndBlockIDs);
            fEndImage = worldImage;
            fEndDepth = depthImage;
            fEndBlockIDs = blockIDImage;
            break;
    }

    SetMapBounds(worldBounds, dim);
    return true;
}

bool MCWorld::DumpCurrentWorldMapOnly(std::string filePath, MCDimension dim)
{
    MCImageBuffer worldImage;

    switch(dim)
    {
        case kDimensionOverworld:
            worldImage = fOverworldImage;
            break;
        case kDimensionNether:
            worldImage = fNetherImage;
            break;
        case kDimensionEnd:
            worldImage = fEndImage;
            break;
    }

    if (!worldImage.pixels || !worldImage.imageSize.h || !worldImage.imageSize.v)
        return false;

    std::string folderPath(filePath);
    std::string separator("/");
#if WIN32
    separator = "\\";
#endif
    folderPath = folderPath.substr(0, folderPath.find_last_of(separator));
    MCCreateDirectory(folderPath);

    return WritePNGClamped((char*)filePath.c_str(), worldImage, 2048) == 0;
}
bool MCWorld::GenerateMapFromBlockIDBufferRect(MCDimension dim, const MCRect& pixelRect)
{
    if(!GetCraftMasterBlocks()->HasBlockList())
        GetCraftMasterBlocks()->ReadBlocksJSON();
    
    MCImageBuffer* worldImage = NULL;
    MCImageBuffer* depthImage = NULL;
    MCImageBuffer* blockIDImage = NULL;
    GetWorkingBuffers(dim, worldImage, depthImage, blockIDImage);

    if (!worldImage || !blockIDImage || !worldImage->pixels || !blockIDImage->pixels)
        return false;

    const int width = (const int)worldImage->imageSize.h;
    const int height = (const int)worldImage->imageSize.v;

    const int left   = std::max(0, (int)pixelRect.left);
    const int top    = std::max(0, (int)pixelRect.top);
    const int right  = std::min(width, (int)pixelRect.right);
    const int bottom = std::min(height, (int)pixelRect.bottom);

    if (left >= right || top >= bottom)
        return false;

    for (int y = top; y < bottom; ++y)
    {
        unsigned char* pixelPtr = worldImage->pixels + y * worldImage->rowBytes + left * 4;
        unsigned char* blockPtr = blockIDImage->pixels + y * blockIDImage->rowBytes + left * 4;

        for (int x = left; x < right; ++x)
        {
            pixelPtr[0] = 0;
            pixelPtr[1] = 0;
            pixelPtr[2] = 0;
            pixelPtr[3] = 0;

            if (blockPtr[3])
            {
                const int idx = blockPtr[0] | (blockPtr[1] << 8);
                MCBlock* blockNode = GetCraftMasterBlocks()->GetBlockByIndex(idx);

                if (blockNode)
                {
                    MCColor24 pixelColor = blockNode->GetBlockColor();
                    pixelPtr[0] = pixelColor.red;
                    pixelPtr[1] = pixelColor.green;
                    pixelPtr[2] = pixelColor.blue;
                    pixelPtr[3] = 255;
                }
            }

            pixelPtr += 4;
            blockPtr += 4;
        }
    }

    return true;
}

void MCWorld::GatherPOIsFromAllRegionsOnDisk(MCDimension dim)
{
    for(size_t i=0;i<fSigns.size();i++)
        delete fSigns[i];
    fSigns.clear();

    for(size_t i=0;i<fChests.size();i++)
        delete fChests[i];
    fChests.clear();

    for(size_t i=0;i<fStructures.size();i++)
        delete fStructures[i];
    fStructures.clear();

    for(size_t i=0;i<fVillages.size();i++)
        delete fVillages[i];
    fVillages.clear();

    std::vector<MCVillageEntityPoint> allVillagerPoints;
    std::vector<MCVillageEntityPoint> allIronGolemPoints;

    std::string regionPartialPath;
    GetJavaRegionPath(dim, regionPartialPath);

    std::string separator("/");
#if WIN32
    separator = "\\";
#endif

    fRegionFolderPath = fWorldFolderPath + separator + regionPartialPath;

    std::vector<std::string> regionPathList;
    GetDirectoryListing(fRegionFolderPath, regionPathList);
    if(!regionPathList.size())
        return;

    for(size_t r = 0; r < regionPathList.size(); r++)
    {
        std::string filePath = fRegionFolderPath + separator + regionPathList[r];
        MCRegion *region = MCRegion::LoadRegion(filePath, regionPathList[r]);
        if(!region)
            continue;

        region->GetSignsList(fSigns);
        region->GetChestList(fChests);
        region->GetStructureList(fStructures);
        region->GetVillageList(fVillages);
        region->GetVillageEntityPoints(allVillagerPoints, allIronGolemPoints);

        delete region;
    }

    AssignVillageEntitiesToVillages(fVillages, allVillagerPoints, allIronGolemPoints);
    AssignPOIsToVillages(fVillages, fSigns, fChests);
}
// -----------------------------------------------------------------------------
// Java-first implementation: enumerate chunks from loaded regions.
// Bedrock world can override later and feed chunk tasks directly.
// -----------------------------------------------------------------------------
void MCWorld::CollectRenderableChunks(MCDimension /*dim*/, std::vector<MCChunkRenderTask>& outTasks)
{
    outTasks.clear();

    // fRegionList is already the loaded-world traversal source used by the current
    // synchronous generation path.
    for (size_t i = 0; i < fRegionList.size(); ++i)
    {
        MCRegion* region = fRegionList[i];
        if (!region)
            continue;

        for (int z = 0; z < Z_CHUNKS_PER_REGION; ++z)
        {
            for (int x = 0; x < X_CHUNKS_PER_REGION; ++x)
            {
                // This assumes MCRegion keeps the same 32x32 chunk storage it uses
                // today in FillBlockIDs / FillSchematic traversal.
                MCChunk* chunk = region->chunks[z][x];
                if (!chunk)
                    continue;

                outTasks.push_back(MCChunkRenderTask(chunk, chunk->xPos, chunk->zPos));
            }
        }
    }

    std::sort(outTasks.begin(), outTasks.end(),
              [](const MCChunkRenderTask& a, const MCChunkRenderTask& b)
              {
                  if (a.chunkZ != b.chunkZ)
                      return a.chunkZ < b.chunkZ;
                  return a.chunkX < b.chunkX;
              });
}

bool MCWorld::RegenerateWorldImageFromBlockIDs(MCDimension dim)
{
    GetCraftMasterBlocks()->ReadBlocksJSON();

    MCImageBuffer* worldImage = NULL;
    MCImageBuffer* blockIDImage = NULL;

    switch (dim)
    {
        case kDimensionOverworld:
            worldImage = &fOverworldImage;
            blockIDImage = &fOverworldBlockIDs;
            break;
        case kDimensionNether:
            worldImage = &fNetherImage;
            blockIDImage = &fNetherBlockIDs;
            break;
        case kDimensionEnd:
            worldImage = &fEndImage;
            blockIDImage = &fEndBlockIDs;
            break;
    }

    if (!worldImage || !blockIDImage || !worldImage->pixels || !blockIDImage->pixels)
        return false;

    const int width = (int)worldImage->imageSize.h;
    const int height = (int)worldImage->imageSize.v;

    if (width <= 0 || height <= 0)
        return false;

    for (int y = 0; y < height; ++y)
    {
        unsigned char* pixelPtr = worldImage->pixels + y * worldImage->rowBytes;
        unsigned char* blockPtr = blockIDImage->pixels + y * blockIDImage->rowBytes;

        for (int x = 0; x < width; ++x)
        {
            pixelPtr[0] = 0;
            pixelPtr[1] = 0;
            pixelPtr[2] = 0;
            pixelPtr[3] = 0;

            if (blockPtr[3])
            {
                int cmIndex = blockPtr[0] | (blockPtr[1] << 8);
                MCBlock* blockNode = GetCraftMasterBlocks()->GetBlockByIndex(cmIndex);

                if (blockNode)
                {
                    MCColor24 pixelColor = blockNode->GetBlockColor();
                    pixelPtr[0] = pixelColor.red;
                    pixelPtr[1] = pixelColor.green;
                    pixelPtr[2] = pixelColor.blue;
                    pixelPtr[3] = 255;
                }
            }

            pixelPtr += 4;
            blockPtr += 4;
        }
    }

    DetermineOpaqueBounds(*worldImage);
    return true;
}

void MCWorld::ResetPOICollections()
{
    for(size_t i=0;i<fSigns.size();i++)
        delete fSigns[i];
    fSigns.clear();

    for(size_t i=0;i<fChests.size();i++)
        delete fChests[i];
    fChests.clear();

    for(size_t i=0;i<fStructures.size();i++)
        delete fStructures[i];
    fStructures.clear();

    for(size_t i=0;i<fVillages.size();i++)
        delete fVillages[i];
    fVillages.clear();
}

void MCWorld::AccumulatePOIsFromChunk(
    MCChunk* chunk,
    std::vector<MCVillageEntityPoint>& villagerPoints,
    std::vector<MCVillageEntityPoint>& ironGolemPoints)
{
    if (!chunk)
        return;

    chunk->GetSignsList(fSigns);
    chunk->GetChestList(fChests);
    chunk->GetStructureList(fStructures);
    chunk->GetVillageList(fVillages);
    chunk->GetVillageEntityPoints(villagerPoints, ironGolemPoints);
}

void MCWorld::FinalizePOICollections(
    std::vector<MCVillageEntityPoint>& villagerPoints,
    std::vector<MCVillageEntityPoint>& ironGolemPoints)
{
    AssignVillageEntitiesToVillages(fVillages, villagerPoints, ironGolemPoints);
    AssignPOIsToVillages(fVillages, fSigns, fChests);
}
