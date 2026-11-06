//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//

#include "MCLevel.h"
#include <stdio.h>
#include <stdlib.h>
#include <string>

#include "MCNBT.h"
#include "MCNBTWriter.h"
#include "MCNBTReader.h"

MCLevel::MCLevel()
{
}

MCLevel::~MCLevel()
{
    if(levelNodeList.size() && levelNodeList[0])
        delete levelNodeList[0];
    levelNodeMap.clear();
    levelNodeList.clear();
}

void MCLevel::CreateDefaultLevel(char *levelName)
{
/*
TAG_Compound("")
{
    TAG_Compound("Data")
    {
        TAG_Byte("thundering"): 0
        TAG_Long("DayTime"): 2
        TAG_Long("LastPlayed"): 1421524479462
        TAG_Byte("initialized"): 1
        TAG_Long("RandomSeed"): 897580560082143232
        TAG_Int("GameType"): 0
        TAG_Byte("MapFeatures"): 1
        TAG_Int("version"): 19133
        TAG_Byte("allowCommands"): 0
        TAG_Long("Time"): 2
        TAG_Byte("raining"): 0
        TAG_Int("thunderTime"): 78310
        TAG_Int("SpawnX"): -16
        TAG_Byte("hardcore"): 0
        TAG_Int("SpawnY"): 65
        TAG_String("LevelName"): 1Chunk
        TAG_Int("SpawnZ"): -16
        TAG_String("generatorOptions"):
        TAG_Compound("GameRules")
        {
            TAG_String("mobGriefing"): true
            TAG_String("doMobLoot"): true
            TAG_String("doFireTick"): true
            TAG_String("doTileDrops"): true
            TAG_String("doMobSpawning"): true
            TAG_String("keepInventory"): false
            TAG_String("commandBlockOutput"): true
        }
        TAG_String("generatorName"): default
        TAG_Long("SizeOnDisk"): 0
        TAG_Int("rainTime"): 73565
        TAG_Int("generatorVersion"): 1
    }
}
*/
    MCCompoundNode *rootNode = new MCCompoundNode;
    levelNodeList.push_back(rootNode);

    MCNodeList rootNodeList;
    MCCompoundNode *dataNode = new MCCompoundNode;
    dataNode->SetName((char*)"Data");
    rootNodeList.push_back(dataNode);
    rootNode->SetValue(rootNodeList);

    MCNodeList dataNodeList;

    dataNodeList.push_back(MCByteNode::Make((char*)"thundering", 1));
    dataNodeList.push_back(MCStringNode::Make((char*)"LevelName", levelName));
    dataNodeList.push_back(MCLongNode::Make((char*)"DayTime", 1));
    dataNodeList.push_back(MCLongNode::Make((char*)"LastPlayed", 0));
    dataNodeList.push_back(MCByteNode::Make((char*)"initialized", 1));
    dataNodeList.push_back(MCLongNode::Make((char*)"RandomSeed", (uint64_t)897580560082143232));
    dataNodeList.push_back(MCIntNode::Make((char*)"GameType", 1));
    dataNodeList.push_back(MCByteNode::Make((char*)"MapFeatures", 0));
    dataNodeList.push_back(MCIntNode::Make((char*)"version", 19133));
    dataNodeList.push_back(MCByteNode::Make((char*)"allowCommands", 1));
    dataNodeList.push_back(MCLongNode::Make((char*)"Time", 100));
    dataNodeList.push_back(MCByteNode::Make((char*)"raining", 0));
    dataNodeList.push_back(MCIntNode::Make((char*)"thunderTime", 78310));
    dataNodeList.push_back(MCIntNode::Make((char*)"rainTime", 73565));
    dataNodeList.push_back(MCIntNode::Make((char*)"SpawnX", 0));
    dataNodeList.push_back(MCIntNode::Make((char*)"SpawnY", 6));
    dataNodeList.push_back(MCIntNode::Make((char*)"SpawnZ", 0));
    dataNodeList.push_back(MCByteNode::Make((char*)"hardcore", 0));
    dataNodeList.push_back(MCStringNode::Make((char*)"generatorOptions", (char*)""));
    dataNodeList.push_back(MCStringNode::Make((char*)"generatorName", (char*)"flat"));
    dataNodeList.push_back(MCIntNode::Make((char*)"generatorVersion", 1));

    MCCompoundNode *rulesNode = new MCCompoundNode;
    rulesNode->SetName((char*)"GameRules");
    dataNodeList.push_back(rulesNode);
    dataNode->SetValue(dataNodeList);

    MCNodeList rulesNodeList;
    rulesNodeList.push_back(MCStringNode::Make((char*)"mobGriefing", (char*)"true"));
    rulesNodeList.push_back(MCStringNode::Make((char*)"doMobLoot", (char*)"true"));
    rulesNodeList.push_back(MCStringNode::Make((char*)"doFireTick", (char*)"true"));
    rulesNodeList.push_back(MCStringNode::Make((char*)"doTileDrops", (char*)"true"));
    rulesNodeList.push_back(MCStringNode::Make((char*)"doMobSpawning", (char*)"true"));
    rulesNodeList.push_back(MCStringNode::Make((char*)"keepInventory", (char*)"false"));
    rulesNodeList.push_back(MCStringNode::Make((char*)"commandBlockOutput", (char*)"true"));

    rulesNode->SetValue(rulesNodeList);
}

int MCLevel::Write(char *path)
{
    FILE *levelCopyFile = fopen(path, "wb");
    if(!levelCopyFile)
        return 1;

    SaveNBT(levelCopyFile, levelNodeList, STRAT_GZIP);
    fflush(levelCopyFile);
    fclose(levelCopyFile);
    return 0;
}

int MCLevel::Read(char *levelPath)
{
    // Clear any previous level first
    if(levelNodeList.size() && levelNodeList[0])
        delete levelNodeList[0];
    levelNodeMap.clear();
    levelNodeList.clear();

    // Load level.dat
    FILE *levelFile = fopen(levelPath, "rb");
    if(!levelFile)
        return 1;

    LoadNBT(levelFile, levelNodeMap, levelNodeList);
    fclose(levelFile);
    return 0;
}

void MCLevel::GetWorldName(std::string &worldName)
{
    worldName.clear();

    MCStringNode *nameNode = (MCStringNode*)levelNodeMap["LevelName"];
    if(nameNode)
    {
        worldName = nameNode->GetValue();
        return;
    }

    MCStringNode *nameNode2 = (MCStringNode*)levelNodeMap["level_name"];
    if(nameNode2)
    {
        worldName = nameNode2->GetValue();
        return;
    }
}

std::string MCLevel::GetLevelType() // generatorName / level-type
{
    std::string levelType;

    MCStringNode *nameNode = (MCStringNode*)levelNodeMap["generatorName"];
    if(nameNode)
    {
        levelType = nameNode->GetValue();
        if(levelType.length())
            return levelType;
    }

    MCStringNode *nameNode2 = (MCStringNode*)levelNodeMap["level-type"];
    if(nameNode2)
    {
        levelType = nameNode2->GetValue();
        if(levelType.length())
            return levelType;
    }

    MCStringNode *nameNode3 = (MCStringNode*)levelNodeMap["generator"];
    if(nameNode3)
    {
        levelType = nameNode3->GetValue();
        if(levelType.length())
            return levelType;
    }

    return levelType;
}

long MCLevel::GetSeed() // RandomSeed / level-seed
{
    long levelSeed = 0;

    MCLongNode *longNode = (MCLongNode*)levelNodeMap["RandomSeed"];
    if(longNode)
        return (long)longNode->GetValue();

    MCLongNode *longNode2 = (MCLongNode*)levelNodeMap["level-seed"];
    if(longNode2)
        return (long)longNode2->GetValue();

    MCLongNode *longNode3 = (MCLongNode*)levelNodeMap["seed"];
    if(longNode3)
        return (long)longNode3->GetValue();

    MCIntNode *intNode = (MCIntNode*)levelNodeMap["RandomSeed"];
    if(intNode)
        return (long)intNode->GetValue();

    MCIntNode *intNode2 = (MCIntNode*)levelNodeMap["level-seed"];
    if(intNode2)
        return (long)intNode2->GetValue();

    MCIntNode *intNode3 = (MCIntNode*)levelNodeMap["seed"];
    if(intNode3)
        return (long)intNode3->GetValue();

    return levelSeed;
}

std::string MCLevel::GetGeneratorSettings() // generatorOptions / generator-settings
{
    std::string settings;

    MCStringNode *nameNode = (MCStringNode*)levelNodeMap["generatorOptions"];
    if(nameNode)
    {
        settings = nameNode->GetValue();
        if(settings.length())
            return settings;
    }

    MCStringNode *nameNode2 = (MCStringNode*)levelNodeMap["generator-settings"];
    if(nameNode2)
    {
        settings = nameNode2->GetValue();
        if(settings.length())
            return settings;
    }

    return settings;
}

int MCLevel::GetGameType() // GameType / gamemode
{
    int gameType = 0;

    MCIntNode *intNode = (MCIntNode*)levelNodeMap["GameType"];
    if(intNode)
        return intNode->GetValue();

    MCByteNode *byteNode = (MCByteNode*)levelNodeMap["GameType"];
    if(byteNode)
        return (int)byteNode->GetValue();

    MCIntNode *intNode2 = (MCIntNode*)levelNodeMap["gamemode"];
    if(intNode2)
        return intNode2->GetValue();

    MCByteNode *byteNode2 = (MCByteNode*)levelNodeMap["gamemode"];
    if(byteNode2)
        return (int)byteNode2->GetValue();

    MCStringNode *stringNode = (MCStringNode*)levelNodeMap["gamemode"];
    if(stringNode)
    {
        std::string value = stringNode->GetValue();
        if(value == "survival")  return 0;
        if(value == "creative")  return 1;
        if(value == "adventure") return 2;
        if(value == "spectator") return 3;
    }

    return gameType;
}

int MCLevel::GetDifficulty() // Difficulty / difficulty
{
    int difficulty = 0;

    // Legacy worlds: top-level Difficulty byte
    MCByteNode *byteNode = (MCByteNode*)levelNodeMap["Difficulty"];
    if(byteNode)
        return (int)byteNode->GetValue();

    MCIntNode *intNode = (MCIntNode*)levelNodeMap["Difficulty"];
    if(intNode)
        return intNode->GetValue();

    // 26.1+: difficulty_settings.difficulty is a string
    MCStringNode *stringNode = (MCStringNode*)levelNodeMap["difficulty"];
    if(stringNode)
    {
        std::string value = stringNode->GetValue();
        if(value == "peaceful") return 0;
        if(value == "easy")     return 1;
        if(value == "normal")   return 2;
        if(value == "hard")     return 3;
    }

    // Just in case some intermediary world/write still stores numeric lowercase difficulty
    MCByteNode *byteNode2 = (MCByteNode*)levelNodeMap["difficulty"];
    if(byteNode2)
        return (int)byteNode2->GetValue();

    MCIntNode *intNode2 = (MCIntNode*)levelNodeMap["difficulty"];
    if(intNode2)
        return intNode2->GetValue();

    return difficulty;
}

int SetSpawnPoint(char *levelPath, char *levelCopyPath, bool dumpToConsole, MC3DPoint spawn)
{
    // Load level.dat
    FILE *levelFile = fopen(levelPath, "rb");
    if(!levelFile)
        return 1;

    MCNodeMap levelNodeMap;
    MCNodeList levelNodeList;
    LoadNBT(levelFile, levelNodeMap, levelNodeList);
    fclose(levelFile);

    // Change something
    MCIntNode *spawnXNode = (MCIntNode*)levelNodeMap["SpawnX"];
    if(spawnXNode)
        spawnXNode->SetValue((int)spawn.x);

    MCIntNode *spawnYNode = (MCIntNode*)levelNodeMap["SpawnY"];
    if(spawnYNode)
        spawnYNode->SetValue((int)spawn.y);

    MCIntNode *spawnZNode = (MCIntNode*)levelNodeMap["SpawnZ"];
    if(spawnZNode)
        spawnZNode->SetValue((int)spawn.z);

    // Write it back out
    FILE *levelCopyFile = fopen(levelCopyPath, "wb");
    if(!levelCopyFile)
    {
        if(levelNodeList.size() && levelNodeList[0])
            delete levelNodeList[0];
        levelNodeMap.clear();
        levelNodeList.clear();
        return 1;
    }

    SaveNBT(levelCopyFile, levelNodeList, STRAT_GZIP);
    fflush(levelCopyFile);
    fclose(levelCopyFile);

    if(dumpToConsole)
        dump_nbt(levelCopyPath);

    if(levelNodeList.size() && levelNodeList[0])
        delete levelNodeList[0];
    levelNodeMap.clear();
    levelNodeList.clear();

    return 0;
}
