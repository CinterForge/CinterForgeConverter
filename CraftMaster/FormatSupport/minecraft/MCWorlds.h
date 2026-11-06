/*

This class manages the Worlds data
- what worlds exist
- where are they
- what is current
- I/O

 */



#ifndef __CraftMasterWorlds__
#define __CraftMasterWorlds__

#include <string>
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/FormatSupport/minecraft/MCWorld.h"
#include "CraftMaster/FormatSupport/minecraft/MCMapRenderJob.h"

#include <memory>
#include <sys/stat.h>
#include <vector>
#include <unordered_map>
#include <atomic>
#include <thread>


class CraftMasterWorlds {
public:
    CraftMasterWorlds();
    ~CraftMasterWorlds();
    void									Initialize();
	bool                                    Initialized() { return fWorldsInitialized; }
    bool                                    LoadedSnapshot() const { return fLoadedSnapshot; }
    void									Terminate();
	
	//JSON I/O
    bool									WriteWorldsJSON();
    bool									ReadWorldsJSON();
    bool									ScanForWorldUpdates();
	
	//World Loading
    int										LoadCurrentMap();
    int										LoadCurrentMapUnlocked();
    int										LoadCurrentLevel();
	
	//Get/Set Current
    void									SetCurrentWorldAndDimension(std::string worldAndDim);
    void									SetCurrentDimension(MCDimension dim);
    MCWorld *								GetCurrentWorld();
    std::string								GetCurrentWorldName() { return fCurrentWorldName; }
    MCDimension								GetCurrentDimension() { return fCurrentDimension; }
	std::string								GetCurrentDimensionName() { std::string dimensionString; GetDimensionName(fCurrentDimension,dimensionString);return dimensionString; }
	
	//Import/Export
	bool									ImportWorld();
	std::string								DoWorldImport(std::string inputPath);
    
    bool                                    RenderCurrentMapIfMissing();
    bool                                    RenderAllMaps();
    void                                    RenderCurrentMapIfMissingOld();
    void									SaveCurrentMapAsPNG();
	void									DeleteMapAndAssociatedWorld(std::string mapPath);

	std::string								Fill(MC3DIntPoint &p1,MC3DIntPoint &p2,std::string blockName);
	
	bool									GetPOIsJSON(std::string jsonPath, rapidjson::Document &signsJSON);
    
    bool                                    WritePOIsOnly(std::string partialPath, MCDimension dim);
    bool                                    IsRenderJobRunning();
    void                                    GetRenderJobStatus(bool& running, bool& done, int& phase, int& chunksCompleted, int& chunkCount, double& percentComplete);
    void                                    GetRenderBatchStatus(int& completedWorlds, int& totalWorlds, int& failedWorlds);
private:
    int										FindWorldID(std::string &fCurrentWorldName, std::vector<std::string> &savedWorlds);
    
    bool                                    EnsureCurrentMapBaseImageIsUpToDate();
    bool                                    EnsureEmptyMapBasesForDirtyWorlds();
    bool                                    EnsureEmptyMapBaseForWorld(std::string worldName, MCDimension dim);
    bool                                    WriteEmptyWorldMapPNG(std::string filePath, MCDimension dim);
    
	std::string								fCurrentWorldName;
    MCDimension								fCurrentDimension;
	std::map<std::string, MCWorld*>			fWorldList;
	bool									fWorldsInitialized;
    bool                                    fLoadedSnapshot = false;
    MCMapRenderJob*                         fActiveRenderJob = NULL;
    std::atomic<bool>                       fRenderLaunchPending{false};
    std::atomic<bool>                       fRenderBatchRunning{false};
    std::atomic<bool>                       fRenderBatchCancelRequested{false};
    std::atomic<int>                        fRenderBatchCompletedWorlds{0};
    std::atomic<int>                        fRenderBatchTotalWorlds{0};
    std::atomic<int>                        fRenderBatchFailedWorlds{0};
    std::thread                             fRenderBatchThread;
    
    std::mutex                              fRenderJobMutex;
    
    void GetMinecraftBedrockWorldRoots(std::vector<std::string> &worldRoots);
    bool IsMinecraftBedrockWorldFolder(const std::string &worldFolderPath);
    bool GetBedrockWorldDisplayName(const std::string& worldFolderPath, std::string& outName);
    bool ResolveWorldFolderPath(const std::string& worldName,
                                const std::string& format,
                                std::string& outWorldPath);
    bool RenderWorldAllDimensions(const std::string& worldName, MCDimension selectedDimension, const std::string& logPrefix);
	
};

#  ifdef __cplusplus
extern "C" {
#  endif /* __cplusplus */

#  ifdef __cplusplus
}
#  endif /* __cplusplus */

#endif

