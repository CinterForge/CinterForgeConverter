/*

This class manages CraftMaster's Contour and Grid Data
- Grid is currently unused

 */


#include <string>
#include <algorithm>
#ifndef WIN32
#include <unistd.h>
#endif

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


#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/rapidjson.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/document.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/filereadstream.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/reader.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/writer.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/prettywriter.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/stringbuffer.h"


/**************************************************

Constructor/Destructor

**************************************************/

CraftMasterContours::CraftMasterContours()
{
    fCraftMasterContoursInitialized=false;
	
}

CraftMasterContours::~CraftMasterContours()
{
    Terminate();
}

/**************************************************

Initialize/Terminate

**************************************************/

void CraftMasterContours::Initialize(std::string version)
{
    if(fCraftMasterContoursInitialized)
        Terminate();
	
    
    MCColor24 originColor = {255,0,255,255};
    fOriginColor = originColor;
    fOriginSize=8;
    
    MCColor24 gridColor = {255,255,0,255};
    fGridColor = gridColor;
    fGridSpacing = 100;
	
    fMinContour=80;
    fMaxContour=100;
    fNumContourLevels=4;
    
    for(int i=0; i< fNumContourLevels;i++)
    {
        MCColor24 tempColor;
        tempColor.red = i;
        tempColor.green = 0;
        tempColor.blue = 128;
        tempColor.alpha = 255;
        fContourColorMap.push_back(tempColor);
    }
	
	std::string frameworksPath;
    GetCurrentWWWPath(frameworksPath);
//Load parameters for generating contours
    fContourJSONPath = MCJoinPath(MCGetCraftMasterAssetVersionRoot(version), "Contours.json");
    
    if(!FileExists(fContourJSONPath)) {
        WriteContoursJSON();
    }
    ReadContoursJSON();
//
////Load parameters for generating a grid -  currently unused
//    std::string gridJSONFileName = "Assets/1.21.11/Grid.json";
//    fGridJSONPath = frameworksPath + gridJSONFileName;
//    WriteGridJSON();
//    ReadGridJSON();

    fCraftMasterContoursInitialized=true;
}



void CraftMasterContours::Terminate()
{
    fContourColorMap.clear();
	
}

/**************************************************

//Contour and Grid Data I/O

**************************************************/

int CraftMasterContours::ReadGridJSON()
{
    FILE* pFile = fopen(fGridJSONPath.c_str(), "rb");
	if (!pFile)
		return 0;
	char buffer[65536];
	rapidjson::FileReadStream is(pFile,buffer,65536);
	rapidjson::Document jsonDocument;
	jsonDocument.ParseStream<0>(is);

	const rapidjson::Value& grid = jsonDocument["grid"];	// Using a reference for consecutive access is handy and faster.

    ParseColorString( grid["originColor"].GetString(), fOriginColor);
    fOriginColor.alpha = grid["originAlpha"].GetInt();
    fOriginSize = grid["originSize"].GetInt();
    
    ParseColorString( grid["gridColor"].GetString(), fGridColor);
    fGridColor.alpha = grid["gridAlpha"].GetInt();
    
    fGridSpacing = grid["spacing"].GetInt();
    
	fclose(pFile);
	return 0;
}

int CraftMasterContours::WriteGridJSON()
{

	FILE *f = fopen(fGridJSONPath.c_str(),"wb");
	if(!f)
		return 0;
    std::string colorString("#000000");
    
	fprintf(f,"{  \"grid\": {\"originSize\": %d, \"originColor\": \"#%02x%02x%02x\" , \"originAlpha\": %d , \"spacing\": %d, \"gridColor\": \"#%02x%02x%02x\" , \"gridAlpha\": %d } }\r",
                fOriginSize,
                fOriginColor.red,
                fOriginColor.green,
                fOriginColor.blue,
                fOriginColor.alpha,
                fGridSpacing,
                fGridColor.red,
                fGridColor.green,
                fGridColor.blue,
                fGridColor.alpha
                );
	
	fflush(f);
	fclose(f);
	
	return 1;
}

MCColor24   CraftMasterContours::GetContourColor(unsigned int gray)
{
    MCColor24 contourColor={0,0,0,255};
    
    float contourLevel = (float)fMinContour;
    float contourStep = ((float)(fMaxContour-fMinContour))/((float)(fNumContourLevels-1));
    for(int i=0;i<fNumContourLevels;i++)
    {
        if(i >= fContourColorMap.size())
            break;
        if(gray > (unsigned int)contourLevel)
        {
            contourLevel += contourStep;
            continue;
        }
        
        return fContourColorMap[i];
    
    }
    return contourColor;
}

int CraftMasterContours::ReadContoursJSON()
{
    FILE* pFile = fopen(fContourJSONPath.c_str(), "rb");
	if (!pFile)
		return 0;
	char buffer[65536];
	rapidjson::FileReadStream is(pFile,buffer,65536);
	rapidjson::Document jsonDocument;
	jsonDocument.ParseStream<0>(is);
    
    const rapidjson::Value& params = jsonDocument["params"];	// Using a reference for consecutive access is handy and faster.


    //MCColor24 blockColor;
    fMinContour = params["min"].GetInt();
    fMaxContour = params["max"].GetInt();
    fNumContourLevels = params["levels"].GetInt();
    
    const rapidjson::Value& colors = jsonDocument["colors"];	// Using a reference for consecutive access is handy and faster.
    
    fContourColorMap.clear();
	for (rapidjson::SizeType i = 0; i < colors.Size(); i++)
	{	

		const rapidjson::Value& colorObject = colors[i];
    
        MCColor24 color;
        std::string colorString = colorObject["levelColor"].GetString();
        ParseColorString( colorString, color);
        color.alpha = colorObject["levelAlpha"].GetInt();
        
        fContourColorMap.push_back(color);

	}
		
	fclose(pFile);
	return 0;
}

int CraftMasterContours::WriteContoursJSON()
{

	FILE *f = fopen(fContourJSONPath.c_str(),"wb");
	if(!f)
		return 0;
	fprintf(f,"{  \"params\": { \"min\": %d, \"max\": %d, \"levels\": %d }, \"colors\": [ \r",
            fMinContour,
            fMaxContour,
            fNumContourLevels);
    
    float contourLevel = (float)fMinContour;
    float contourStep = ((float)(fMaxContour-fMinContour))/((float)(fNumContourLevels-1));
    
	for(int i=0;i<(int)fContourColorMap.size();i++)
	{
        if(i!=0)
            fprintf(f,",\r");
            
        fprintf(f,"{\"levelColor\": \"#%02x%02x%02x\" , \"levelAlpha\": %d , \"levelHeight\": %d} ",
            fContourColorMap[i].red,
            fContourColorMap[i].green,
            fContourColorMap[i].blue,
            fContourColorMap[i].alpha,
            (int)contourLevel
            );
        contourLevel += contourStep;
    }
	fprintf(f,"\r] } \r");
	
	fflush(f);
	fclose(f);
	
	return 1;
}

