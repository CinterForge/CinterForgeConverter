#ifndef _MCJavaScriptBindings_H_
#define _MCJavaScriptBindings_H_
#pragma once

#include <string>

namespace MCJavaScriptBindings {

//Init/Term
const char kInitializeCraftmasterMessageName[] = "MCInitialize";
const char kInitializationStatusMessageName[] = "MCInitializationStatus";
const char kQuitMessageName[] = "MCQuit";
const char kGenerateMapMessageName[] = "MCGenerateMap";


const char kStartServerMessageName[] = "MCStartServer";
const char kStopServerMessageName[] = "MCStopServer";
const char kURenderStatusMessageName[] = "MCMapRenderStatus";

//I/O
const char kCreateDirMessageName[] = "MCCreateDirectory";
const char kSaveStringMessageName[] = "MCSaveStringToFileDirectory";
const char kDeleteFolderMessageName[] = "MCDeleteFolder";
const char kDirectoryListMessageName[] = "MCDirectoryList";
const char kCopyFileMessageName[] = "MCCopyFileOrFolder";
const char kAddToZipMessageName[] = "MCAddToZip";
const char kWriteZipMessageName[] = "MCWriteZip";
const char kUnZipMessageName[] = "MCUnZip";
const char kSaveFileAsMessageName[] = "MCSaveFileAs";
const char kZipFolderMessageName[] = "MCZipFolder";
const char kOpenFinderMessageName[] = "MCOpenFinderWindow";
const char kDownloadFileMessageName[] = "MCDownloadFile";


//Maps - User Cards
const char kGetCurrentMapMessageName[] = "MCGetCurrentMap";
const char kSetCurrentMapMessageName[] = "MCSetCurrentMap";
const char kExportTileMessageName[] = "MCExportTileAsPNG";
const char kSaveMapAsPNGMessageName[] = "MCSaveMapAsPNG";
const char kSaveMapsToDropboxMessageName[] = "MCSaveMapsToDropbox";
const char kMapSizeMessageName[] = "MCMapSize";
const char kDumpMapsMessageName[] = "MCDumpMaps";
const char kUpdateVidualizationsMessageName[] = "MCUpdateVisualizations";


//Worlds - Collections
const char kGetCurrentDimensionMessageName[] = "MCGetCurrentDimension";
const char kSetCurrentDimensionMessageName[] = "MCSetCurrentDimension";
const char kLoadCurrentWorldMessageName[] = "MCLoadWorld";
const char kImportWorldMessageName[] = "MCImportWorld";
const char kDeleteWorldMessageName[] = "MCDeleteWorld";
const char kUpdateWorldListMessageName[] = "MCUpdateWorldList";

//3D - Decks
const char kImportModelMessageName[] = "MCImportModel";
const char kUpdateModelMessageName[] = "MCUpdateModel";
const char kShareModelMessageName[] = "MCShareModel";
const char kConvertModelMessageName[] = "MCConvertModel";
const char kDuplicate3DModelMessageName[] = "MCDuplicate3DModel";

//Schematics - Rules
const char kImportSchematicMessageName[] = "MCImportSchematic";
const char kExtractSchematicMessageName[] = "MCExtractSchematic";
const char kSetCurrentSchmaticMessageName[] = "MCSetCurrentSchmatic";
const char kExportProgressMessageName[] = "MCExportProgress"; // Unused

//Players - Users
const char kCheckProxyMessageName[] = "MCCheckProxy";
const char kAddPlayerMessageName[] = "MCAddPlayerToList";
const char kRemovePlayerMessageName[] = "MCRemovePlayerFromList";

//Real Time Commands
const char kFillMessageName[] = "MCFill";
const char kSendCommandMessageName[] = "MCSendCommand";
const char kWriteSchematicCommandsMessageName[] = "MCWriteSchematicCommands";
const char kSaveStructureMessageName[] = "MCSaveStructure";
const char kDeleteStoredStructureMessageName[] = "MCDeleteStoredStructure";


bool ProcessCraftMasterCommand( const std::string& cmd, const std::string& formJson, std::string& outJson);
bool NormalizeCardImagePayload(const std::string& payloadJson, std::string& outJson);
bool RecognizeCardPayload(const std::string& payloadJson, std::string& outJson);

bool	HandleJavaScriptMessage(std::string message_name, std::string message_json, std::string &result,std::string ip);
}
#endif
