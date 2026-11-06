/*

This class manages CraftMaster's Color Data
- Chests/Palettes

 */

#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Assets/CraftMasterPalettes.h"

void	CraftMasterPalettes::Initialize()
{
	std::string frameworksPath;
    GetCurrentWWWPath(frameworksPath);
    std::string palettesJSONFileName = "Code/Database/Palettes.json";
    fPalettesJSONPath = frameworksPath + palettesJSONFileName;
    //Write3DJSON();
	fCurrent = "All Blocks/Wool";
	
    ReadPalettesJSON();
	ScanPalettesFiles();
	WritePalettesJSON();
}



static unsigned int HexCharToInt(char hexChar,char hexCharLow)
{
	char startNumber = '0';
	char endNumber = '9';
	char startLetter = 'a';
	char endLetter = 'f';
	char startLetterC = 'A';
	char endLetterC = 'F';
	unsigned int returnValue=0;
	
	if(hexChar >= startNumber && hexChar <= endNumber)
		returnValue += (hexChar-startNumber)*16;
	else if(hexChar >= startLetter && hexChar <= endLetter)
		returnValue += (hexChar-startLetter+10)*16;
	else if(hexChar >= startLetterC && hexChar <= endLetterC)
		returnValue += (hexChar-startLetterC+10)*16;
		
	
	if(hexCharLow >= startNumber && hexCharLow <= endNumber)
		returnValue += (hexCharLow-startNumber);
	else if(hexCharLow >= startLetter && hexCharLow <= endLetter)
		returnValue += (hexCharLow-startLetter+10);
	else if(hexCharLow >= startLetterC && hexCharLow <= endLetterC)
		returnValue += (hexCharLow-startLetterC+10);
	
	return returnValue;
}

void ParseColorString(std::string colorString, MCColor24 &outputColor)
{
    outputColor.red = HexCharToInt(colorString[1],colorString[2]);
    outputColor.green = HexCharToInt(colorString[3],colorString[4]);
    outputColor.blue = HexCharToInt(colorString[5],colorString[6]);

}
void GetColorString( MCColor24 outputColor, std::string &colorString)
{
	char colorStringTemp[16];
	
	sprintf(colorStringTemp,"#%02x%02x%02x",outputColor.red,outputColor.green,outputColor.blue);

	colorString = colorStringTemp;
}

MCBlock	*CraftMasterPalettes::FindBlock(CraftMasterPaletteList	&palette,MCColor24 &colorToFind)
{
	for(size_t i=0;i<palette.size();i++)
	{
		int distance =	abs(colorToFind.red -	palette[i].fModelColor.red) +
						abs(colorToFind.green - palette[i].fModelColor.green) +
						abs(colorToFind.blue -	palette[i].fModelColor.blue);
		
		if( distance <=3)
		{
			return GetCraftMasterBlocks()->FindBlockByName(palette[i].fBlockName);
		}
	}
	
	return GetCraftMasterBlocks()->FindBlockByName("Stone");
}

int		CraftMasterPalettes::ReadPalettesJSON()
{
	FILE* pFile = fopen(fPalettesJSONPath.c_str(), "rb");
    if(!pFile) {
        return 0;
    }
	char buffer[65536];
	rapidjson::FileReadStream is(pFile,buffer,65536);
	rapidjson::Document jsonDocument;
	jsonDocument.ParseStream<0>(is);
	
	if(jsonDocument.HasMember("current"))
	{
		const rapidjson::Value& current = jsonDocument["current"];	// Using a reference for consecutive access is handy and faster.
	
		fCurrent = current.GetString();
	}
	/*if(jsonDocument.HasMember("palettes"))
	{
		const rapidjson::Value& palettes = jsonDocument["palettes"];	// Using a reference for consecutive access is handy and faster.
		for (rapidjson::SizeType m = 0; m < palettes.Size(); m++)
		{
			const rapidjson::Value& paletteObject = palettes[m];
			
			std::string paletteName = paletteObject["name"].GetString();
			
			CraftMasterPaletteList paletteList;
			
			
			
			std::string palettePath = "./Data/Palettes/" + paletteName;
			std::vector<std::string> blockFiles;
			if(GetDirectoryListing(palettePath, blockFiles, false) == 0)
			{
				for(int i=0;i<blockFiles.size();i++)
				{
					std::string blockName = blockFiles[i].substr(0,blockFiles[i].find_last_of("."));
					MCBlock *block = GetCraftMasterBlocks()->FindBlockByName(blockName);
					if(block)
					{
						CraftMasterPaletteEntry entry;
						entry.fBlockName = blockName;
						entry.fBlockColor = block->GetBlockColor();
						entry.fModelColor = block->GetBlockColor();
						paletteList.push_back(entry);
					}
				}
			}
			fPalettes[paletteName] = paletteList;
		}
	}
	
	
	fclose(pFile);*/
	return 0;
}

int		CraftMasterPalettes::WritePalettesJSON()
{

	FILE *f = fopen(fPalettesJSONPath.c_str(),"wb");
	if(!f)
		return 0;


	
	fprintf(f,"{ \"palettes\": [");

	typedef std::map<std::string,CraftMasterPaletteList>::iterator it_type;
	int i=0;
	for(it_type iterator = fPalettes.begin(); iterator != fPalettes.end(); iterator++)
	{
		std::string paletteName = iterator->first;
		fprintf(f,"{\"name\": \"%s\",\r", paletteName.c_str() );
		
		CraftMasterPaletteList	&palette = iterator->second;
		fprintf(f,"\"blocks\": [");
		
		for (size_t c = 0; c < palette.size(); c++)
		{
			CraftMasterPaletteEntry &entry = palette[c];
			
			fprintf(f,"{ \"block\": \"%s\", \"block_color\": \"#%02x%02x%02x\", \"model_color\": \"#%02x%02x%02x\" }\r",
                entry.fBlockName.c_str(),
				entry.fBlockColor.red,
				entry.fBlockColor.green,
				entry.fBlockColor.blue,
				entry.fModelColor.red,
				entry.fModelColor.green,
				entry.fModelColor.blue
                );
			
			if(c < palette.size()-1)
				fprintf(f,",\r");
			
		}
		fprintf(f,"]}\r");//blocks and palette
		
		if(i < fPalettes.size()-1)
			fprintf(f,",\r");
		i++;

	}
	fprintf(f,"],\r");//palettes

	fprintf(f,"\"current\": \"%s\"\r",fCurrent.c_str());
	
	fprintf(f,"}\r");//Palettes
			
	fflush(f);
	fclose(f);
	
	return 1;
}

void	CraftMasterPalettes::ScanPalettesFiles()
{
	std::string palettesPath = "./Data/Palettes";
	size_t palettesPathLen = palettesPath.size();
	
    std::vector<std::string> filePaths;
    MCCCollectPathsFromDirectory(palettesPath, filePaths);
	
	std::string wwwPath;
	GetCurrentWWWPath(wwwPath);
	size_t wwwPathLen = wwwPath.size();

	fPalettes.clear();
	
	for(int i=0;i<filePaths.size();i++)
	{
		
		std::string extension = filePaths[i].substr(filePaths[i].find_last_of(".")+1);
		if(extension == "png")
		{
			std::string fileName = filePaths[i].substr(filePaths[i].find_last_of("\\/")+1);
			
			std::string blockName = fileName.substr(0,fileName.size()-4);
			
			std::string choppedPath = "./" + filePaths[i].substr(wwwPathLen);
			
			int lastSlash = (int)choppedPath.find_last_of("\\/");
			std::string folderPath = choppedPath.substr(0,lastSlash);
			std::string folderName = folderPath.substr(palettesPathLen+1);
			
			CraftMasterPaletteEntry entry;
			entry.fBlockName = blockName;
			
			//Look up the block and get the color
			MCBlock *block = GetCraftMasterBlocks()->FindBlockByName(blockName);
			if(block)
			{
				entry.fBlockColor = block->GetBlockColor();
			}
			
			entry.fModelColor.red=0;
			entry.fModelColor.green=0;
			entry.fModelColor.blue=0;
			
			
			if(fPalettes.find(folderName) == fPalettes.end())
			{
				//We found one that is not in the list - assume it has been moved
				CraftMasterPaletteList paletteList;
				paletteList.push_back(entry);
				fPalettes[folderName] = paletteList;
				
				//newFolders[folderName] = folderName;
			}
			else
			{
				//Already existed
				fPalettes[folderName].push_back(entry);
			}
		}
	}
	
}
