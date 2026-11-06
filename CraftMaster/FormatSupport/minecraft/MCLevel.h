#ifndef __MCLevel__
#define __MCLevel__

#include "CraftMaster/Core/CraftMasterTypes.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBT.h"

/*
	
*/


class MCLevel{
public:
	MCLevel();
	~MCLevel();
	void	CreateDefaultLevel(char *levelName);
	int		Write(char *path);
	int		Read(char *levelPath);
	
	void	GetWorldName(std::string &worldName);
	std::string	GetLevelType();//generatorName/level-type
	long        GetSeed();//RandomSeed/level-seed
    std::string	GetGeneratorSettings();//generatorOptions/generator-settings
	int         GetGameType();//GameType/gamemode
	int         GetDifficulty();//Difficulty/difficulty
    ;
    
private:
	
	MCNodeMap levelNodeMap;
	MCNodeList levelNodeList;
};

#ifdef __cplusplus
extern "C" {
#endif

int DoLevelTest(char *levelPath, char *levelCopyPath, bool dumpToConsole);
int SetSpawnPoint(char *levelPath, char *levelCopyPath, bool dumpToConsole, MC3DPoint spawn);

#ifdef __cplusplus
}
#endif

#endif
