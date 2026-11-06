//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//


#ifndef __MCDirectory__
#define __MCDirectory__

#include <sys/stat.h>
#include <vector>
#include <string>
#include <map>

//#include "MCWorld.h"

#include "CraftMaster/Core/CraftMasterTypes.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/rapidjson.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/document.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/filereadstream.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/filewritestream.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/reader.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/writer.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/prettywriter.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/stringbuffer.h"



int GetDirectoryListingAsJSON(std::string path, std::string &json, bool onlyDirectories=false);
int GetDirectoryListing(std::string path, std::vector<std::string> &dirNames, bool onlyDirectories=false);

int GetDirectoryListingUL(std::string path, std::string extensionFilter, std::string &ul, bool onlyDirectories=false);
int MCCreateDirectory(std::string path, std::string startFrom=std::string(""));
int FindFilesOfType(std::string path, std::map<std::string,std::string> &paths, std::string extensionToFind);
int MCCCollectPathsFromDirectory(std::string srcPath, std::vector<std::string> &filePaths);


int MCClearLog();
int MCLog(std::string message,std::string state_path=std::string(""));
bool IsDirectory(std::string srcPath);

MCDimension GetDimensionID(std::string &name);
void GetDimensionName(MCDimension dim,std::string &name);
    
//void GetDropboxFolderPaths(std::vector<std::string> &dropBoxFolderPaths);

void OpenFinderWindow(std::string path);
void GetUserFolderPath(std::string &userPath);
void GetDocumentFolderPath(std::string &docPath);
void GetCinterForgeDataPath(std::string &docPath);
void GetCinterForgeInstallPath(std::string &installPath);
bool GetCinterForgeSteamAppInstallRoot(std::string &installRoot);
bool CinterForgeIsDebugBuildStorageMode();
void GetCinterForgeCardsPath(std::string &cardsPath);
void GetCinterForgeDlcModelsPath(std::string &modelsPath);
void GetCinterForgeDeletedDlcModelsPath(std::string &deletedModelsPath);
bool CinterForgeDebugDlcStatus(const std::string& appId, const std::string& modelsFolderName, std::string& outJson);
bool CinterForgeDebugInstallDlc(const std::string& appId, const std::string& modelsFolderName, std::string& outJson);
bool CinterForgeDebugUninstallDlc(const std::string& appId, const std::string& modelsFolderName, std::string& outJson);

// Central DLC bridge entry point. The frontend sends neutral cinterforge.dlc.*
// commands; this native resolver routes Debug to disk/DeletedDLCs and
// Release/Production to Steam without duplicating mode logic in the UI.
bool CinterForgeIsDlcBridgeMessageType(const std::string& type);
bool CinterForgeHandleDlcBridgeMessage(const std::string& type, const rapidjson::Document& payload, const std::string& requestId, std::string& outDoneJson);
bool ResolveCinterForgeCardPathFromUCI(const std::string& uci, std::string& outPath);
void GetCinterForgeProgressPath(std::string &docPath);
void GetCinterForgeScansPath(std::string &docPath);

void GetCraftMasterTempPath(std::string &docPath);
void GetCraftMasterDataPath(std::string &docPath);
void GetMinecraftPath(std::string &minecraftPath);
void CopyStructureFiles(std::string filePath,std::string filePath2);
void GetMinecraftSavesPath(std::string &minecraftSavePath);
bool GetMinecraftLatestMinecraftVersionPath(std::string &latestMinecraftVersionPath, std::string &versionString);
bool CheckDeveloperMode();
void ToggleDeveloperMode();
void GetCurrentWWWPath(std::string &wwwPath);

void GetCurrentMapPNGPath(std::string &mapPath, std::string &mapNamePart);
void GetMapPNGPath(std::string worldName, MCDimension dim, std::string &mapPath, std::string &mapNamePart);
void GetMapZoomifyPath(std::string worldName, MCDimension dim, std::string &mapPath);
void GetJavaMapRegionPath(std::string worldName, MCDimension dim, std::string &regionPath);
    
void GetCurrentMapZoomifyPath(std::string &mapPath);
void GetJavaRegionPath(MCDimension dim,std::string &mapPath);
//bool AskUserForPassword(std::string& userName,std::string &password);

void GetCurrentAppResourcesPath(std::string &outPath);

std::string GetConsoleLogPath();

bool RemoveFileOrDirectory(std::string destPath);
bool CopyFileOrDirectory(std::string srcPath,std::string destPath,bool assetRename=false, bool trashIfExists=false);
bool LinkFileOrDirectory(std::string srcPath,std::string destPath);
bool FileExists(std::string path);
bool ResolvePath(std::string &srcPath);
std::string GetModDateString(const std::string& path);

/******************************************************************************/
double GetTimeAsDouble();

std::string urlEncode(const std::string &toEncode,bool encodeSlash = true);
std::string urlDecode(const std::string &toDecode);
std::string &MCReplaceString(std::string &original, std::string oldString, std::string newString);
std::vector<std::string> MCSplitString(const std::string &s, char delim);
bool StringCompareI(const std::string& a, const std::string& b);


bool IsBedrockWorld(const std::string& path);
void GetMinecraftBedrockWorldRoots(std::vector<std::string> &worldRoots);
bool IsMinecraftBedrockWorldFolder(const std::string &worldFolderPath);
bool GetBedrockWorldDisplayName(const std::string& worldFolderPath, std::string& outName);

std::string MakeSignString(const rapidjson::Value &signObject);
void GetEntityLocation(const rapidjson::Value &signObject, MC3DIntPoint &location);

bool ExtractSignText(const rapidjson::Value &signObject, std::string key, std::string &signText);

void DeleteStoredStructure(std::string structureName);


std::string MCJoinPath(const std::string& a, const std::string& b);
std::string MCParentPath(const std::string& path);
bool MCDeleteDirectoryContents(const std::string& folderPath);
bool MCFindBedrockWorldRoot(const std::string& searchRootPath, std::string& outWorldRoot);
bool MCPrepareBedrockTemplateWorld(const std::string& templateMCWorldPath,
                                   const std::string& outputWorldFolderPath,
                                   const std::string& outputWorldName,
                                   const std::string& logPath);
bool MCCollectBedrockWorldPackageFiles(const std::string& worldFolderPath,
                                       std::vector<std::string>& outFilePaths);
std::string MCMakeBedrockExportWorldPath(const std::string& mapPathPartial,
                                         const std::string& worldFolderName,
                                         MCDimension dim);
std::string MCMakeBedrockExportMCWorldPath(const std::string& bedrockWorldFolderPath);
bool GetResourcesOverridePath(std::string& outPath);

std::string MCGetCraftMasterAssetVersionRoot(const std::string& versionString);
std::string MCGetCraftMasterResourcesJSONPath(const std::string& versionString);
std::string MCGetCraftMasterResourcesNewJSONPath(const std::string& versionString);
std::string MCGetCraftMasterAuxValueToBlockStateMapPath(const std::string& versionString);
std::string MCGetCraftMasterIntrinsicBlockStatesListPath(const std::string& versionString);
std::string MCGetCraftMasterBlockStateAndTraitListingsPath(const std::string& versionString);
std::string MCGetCraftMasterMergedResourcesOutputRoot();

#endif

