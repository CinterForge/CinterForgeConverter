/*
 */

#ifndef __CraftMaster__
#define __CraftMaster__

//#include "CraftMasterApp.h"
#include "CraftMaster/FormatSupport/minecraft/MCWorlds.h"
//#include "CraftMaster/FormatSupport/minecraft/MCServers.h"
#include "CraftMaster/FormatSupport/minecraft/MCBlocks.h"
#include "CraftMaster/FormatSupport/minecraft/MCContours.h"
#include "CraftMaster/FormatSupport/minecraft/MCPlayers.h"
#include "CraftMaster/Assets/CraftMaster3D.h"
#include "CraftMaster/Assets/CraftMasterPalettes.h"

#include <string>
#include <sys/stat.h>
#include <vector>
#include <unordered_map>
#include <atomic>
#include <thread>
#include <mutex>

 class CraftMasterPropertiesFiles {
public:
    CraftMasterPropertiesFiles() {}
    ~CraftMasterPropertiesFiles() {}
    
    std::string name;
    std::string json;
    std::string html;
    std::string png;
};

class CraftMaster {
public:
    CraftMaster();
    ~CraftMaster();
    bool									Initialize();
	bool                                    Initialized() { return fCraftMasterInitialized.load(); }
    bool                                    InitializationRunning() { return fInitializationRunning.load(); }
    bool                                    InventoryRefreshRunning() { return fInventoryRefreshRunning.load(); }
    std::string                             InitializationState();
    void									Terminate();
	bool									IsProxyProcess() { return fIsProxyProcess; }
	void									SetIsProxyProcess(bool isProxy) { fIsProxyProcess = isProxy; }
	void									RunProxy();
	
	//Utility Functions
	std::string 							SaveFileAs(std::string srcFilePath);
	bool									DownloadURL(std::string &url);
	void									UpdateAppFromZip(std::string zipPath);

	//Sub-objects
	CraftMasterWorlds						*GetCraftMasterWorlds() { return &fCraftMasterWorlds; }
//	CraftMasterServers						*GetCraftMasterServers() { return &fCraftMasterServers; }
	CraftMasterBlocks						*GetCraftMasterBlocks() { return &fCraftMasterBlocks; }
	CraftMasterContours						*GetCraftMasterContours()  { return &fCraftMasterContours; }
	CraftMaster3D							*GetCraftMaster3D()  { return &fCraftMaster3D; }
	CraftMasterPalettes						*GetCraftMasterPalettes()  { return &fCraftMasterPalettes; }
	
private:
	//Initialization
	void									CheckDocumentsFolder();
	void									ReadPropertiesFiles();
    void                                    StartAsyncInitialization();
    void                                    SetInitializationState(const std::string& state);
    std::atomic<bool>                       fCraftMasterInitialized{false};

	//3D
    CraftMaster3D							fCraftMaster3D;
    CraftMasterWorlds						fCraftMasterWorlds;
	CraftMasterContours						fCraftMasterContours;
//	CraftMasterServers						fCraftMasterServers;
	CraftMasterBlocks						fCraftMasterBlocks;
	CraftMasterPalettes						fCraftMasterPalettes;
    CraftMasterPlayers                      fCraftMasterPlayers;
	
	bool									fIsProxyProcess;
    std::string                             fMinecraftVersion;
    std::atomic<bool>                       fInitializationRunning{false};
    std::atomic<bool>                       fInventoryRefreshRunning{false};
    std::thread                             fInitializationThread;
    std::mutex                              fInitializationStateMutex;
    std::string                             fInitializationState{"not_started"};
};

#  ifdef __cplusplus
extern "C" {
#  endif /* __cplusplus */

void														StartCraftMaster();
void														TerminateCraftMaster();

CraftMaster													*GetCraftMaster();
CraftMasterWorlds											*GetCraftMasterWorlds();
//CraftMasterServers											*GetCraftMasterServers();
CraftMasterBlocks											*GetCraftMasterBlocks();
CraftMasterContours											*GetCraftMasterContours();
CraftMaster3D												*GetCraftMaster3D();
CraftMasterPalettes											*GetCraftMasterPalettes();


#  ifdef __cplusplus
}
#  endif /* __cplusplus */

#endif

