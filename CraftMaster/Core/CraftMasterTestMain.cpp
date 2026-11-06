

#include "MCTypes.h"
#include "MCNBT.h"
#include "MCNBTReader.h"
#include "MCNBTWriter.h"
#include "MCLevel.h"
#include "MCRegion.h"
#include "MCImageLoader.h"
#include "MCSchematicWriter.h"
#include "MCDirectory.h"
#include "MCWorld.h"

#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/rapidjson.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/document.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/filestream.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/reader.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/writer.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/prettywriter.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/stringbuffer.h"

#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>





void RegionTest()
{
	bool dumpToConsole = true;
	bool dumpChunks=false;
	
	//A region test - load it in and dump the first chunk we find
	char regionPath[4096];
	char regionCopyPath[4096];
	char chunkDumpPath[4096];
	strcpy(regionPath,"/Users/falco/Library/Application Support/minecraft/saves/Hello World/region/r.-1.-1.mca1");
	strcpy(regionCopyPath,"/Users/falco/Library/Application Support/minecraft/saves/Hello World/region/r.-1.-1.mca");
	strcpy(chunkDumpPath,"/Users/falco/Desktop/chunks/chunkDump");
	
	
	MCRegion *region = ReadRegionFile(regionPath,-1,-1, chunkDumpPath, dumpToConsole, dumpChunks);
	region->MakeItAllGold();
	region->Write(regionCopyPath);
	delete region;
	
	MCRegion *region2 = ReadRegionFile(regionCopyPath,-1,-1, chunkDumpPath, dumpToConsole, dumpChunks);
	delete region2;
	
	if(dumpToConsole && dumpChunks)
	{
	//int i=1;
		for(int i=0;i<1024;i++)
		{
			char outPath[4096];
			sprintf(outPath, "%s%d.dat",chunkDumpPath,i);
			dump_nbt(outPath);
		}
	}
}	
void SchematicTest()
{
	bool dumpToConsole = true;
	//A schematic test - convert some images into a schematic
	char pngPaths[4][4096];
	char datPath[4096];
	char clutPath[4096];
	char paletteToUse[256];
	
	int numSlices = 1; //scan directory
	strcpy(pngPaths[0],"/Users/falco/Documents/Minecraft/MinecraftMapMaker/FireTest0.png");
	strcpy(pngPaths[1],"/Users/falco/Documents/Minecraft/MinecraftMapMaker/FireTest1.png");
	strcpy(pngPaths[2],"/Users/falco/Documents/Minecraft/MinecraftMapMaker/FireTest2.png");
	strcpy(pngPaths[3],"/Users/falco/Documents/Minecraft/MinecraftMapMaker/FireTest3.png");
	
	strcpy(pngPaths[0],"/Users/falco/Documents/Minecraft/MinecraftMapMaker/FireTest32x32.png");
	
	strcpy(datPath,"/Users/falco/Documents/MCEdit-schematics/FireTest.dat");
	strcpy(clutPath,"/Users/falco/Documents/Minecraft/MinecraftMapMaker/ui/colors/MinecraftColors.csv");
	strcpy(paletteToUse,"All Bricks");
	
	DoSchematicTest((char**)pngPaths, numSlices, clutPath, paletteToUse, datPath, dumpToConsole);

}	

void LevelCreateTest()
{
	char levelCopyPath[4096];
	MCLevel *level = new MCLevel();
	strcpy(levelCopyPath, "/Users/falco/Library/Application Support/minecraft/saves/Hello World2/level.dat");
	if(level)
	{
		level->CreateDefaultLevel("Hello World2");
		level->Write(levelCopyPath);
		delete level;
	}
	
	dump_nbt(levelCopyPath);
}

void RegionCreateTest()
{
	char regionCopyPath[4096];
	for(int i=-1;i<1;i++)
	{
		for(int j=-1;j<1;j++)
		{
			MCRegion *region = new MCRegion();
			sprintf(regionCopyPath, "/Users/falco/Library/Application Support/minecraft/saves/Hello World2/region/r.%d.%d.mca",i,j);
			if(region)
			{
				region->CreateRegion(i,j);
				region->Write(regionCopyPath);
				delete region;
			}
	
			/*
			bool dumpToConsole = false;
			bool dumpChunks = false;
			char chunkDumpPath[4096];
			strcpy(chunkDumpPath,"/Users/falco/Desktop/chunks/chunkDump");
			MCRegion *region2 = ReadRegionFile(regionCopyPath, i,j, chunkDumpPath, dumpToConsole, dumpChunks);
			delete region2;
			*/
		}
	}
}


void WorldCreateTest()
{
	std::string worldName("A Test World");
	MCWorld world;
	world.CreateDefaultWorld(worldName);
	world.Write();
}

static void GenerateMapPNG(std::string worldName, std::vector<std::string> &dropBoxFolderPaths)
{
	std::string minecraftSavesPath;
	GetMinecraftSavesPath(minecraftSavesPath);
	std::string worldPath = minecraftSavesPath + worldName;	
		
	MCWorld world;
	world.LoadWorld((char*)worldPath.c_str());
	world.GenerateMap(kDimensionOverworld);
}	


int main(int argc, const char * argv[])
{
#if DELAY_ACTION_FOR_DEBUGGING
	//If you want to attach your debugger to a release version of PSL
	//put this code back in and it gives you 15 seconds to get the 
	//debugger attached.
	
	double startTime = GetTimeAsDouble();
	double timeElapsed=0;
	double timeToWait = 15;
	int lastTimePrinted = (int)timeToWait;
	while(timeToWait > timeElapsed)
	{
		timeElapsed = GetTimeAsDouble() - startTime;
		int timeRemainingInt = (int)(timeToWait - timeElapsed);
		if(timeRemainingInt != lastTimePrinted)
		{
			lastTimePrinted = timeRemainingInt;
			char waitingMessage[256];
			sprintf(waitingMessage, "Waiting for debugger to attach %ds...", timeRemainingInt);
			
			//debugmsg( saf
			waitingMessage );
		}
		
			
	}
#endif	
/*
	std::vector<std::string> dropBoxFolderPaths;
	GetDropboxFolderPaths(dropBoxFolderPaths);
	
	std::string minecraftSavePath;
	GetMinecraftSavesPath(minecraftSavePath);
	
	std::vector<std::string> savedWorlds;
	GetDirectoryListing((char*)minecraftSavePath.c_str(), savedWorlds);
	
	for(size_t i=0;i<savedWorlds.size();i++)
	{
		GenerateMapPNG(savedWorlds[i], dropBoxFolderPaths);
	}	
*/
	std::string worldName("Nunu2");
	MC3DPoint spawnPoint{172,68,2683};
	SetWorldSpawnPoint(worldName, spawnPoint);
	
	//WorldCreateTest();
	
	//LevelCreateTest();
	
	//LevelIOTest();
	//RegionTest();
	//SchematicTest();
		
	//double t1 = GetTimeAsDouble();
	//while(GetTimeAsDouble() - t1 < 10);
	
    return 0;
}
