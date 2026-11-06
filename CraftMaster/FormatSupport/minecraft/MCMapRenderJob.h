//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//

#ifndef __MCMapRenderJob__
#define __MCMapRenderJob__


#include <string>
#include <vector>
#include <thread>
#include <atomic>
#include <mutex>

#include "CraftMaster/FormatSupport/minecraft/MCWorld.h"

enum MCMapRenderPhase
{
    kRenderPhaseIdle = 0,
    kRenderPhaseCalculatingBounds,
    kRenderPhaseAllocatingImages,
    kRenderPhaseWritingInitialImage,
    kRenderPhaseRenderingChunks,
    kRenderPhaseWritingFinalImages,
    kRenderPhaseDone,
    kRenderPhaseFailed,
    kRenderPhaseCancelled
};

class MCMapRenderJob
{
public:
    MCMapRenderJob();
    ~MCMapRenderJob();

    bool Start(MCWorld* world, MCDimension dim, const std::string& worldFolderName);
    void Cancel();
    void Join();

    bool IsFinished() const;
    bool IsRunning() const;

    int GetChunkCount() const;
    int GetChunksCompleted() const;
    double GetPercentComplete() const;
    MCMapRenderPhase GetPhase() const;

private:
    void WorkerMain();
    bool FlushCurrentMapToDisk(bool finalFlush);
    bool FlushFinalArtifactsToDisk();
    void SetFlushRowSpan(int rowSpan);
    
    bool ShouldFlushAfterChunkRect(const MCRect& chunkRect, int& lastFlushedBandBottom) const;
    MCWorld*                 fWorld;
    MCDimension              fDimension;
    std::string              fWorldFolderName;
    std::string              fMapPathPartial;
    std::string              fMapNamePart;
    std::string              fStatePath;

    std::thread              fWorker;
    std::atomic<bool>        fCancelRequested;
    std::atomic<bool>        fRunning;
    std::atomic<int>         fChunkCount;
    std::atomic<int>         fChunksCompleted;
    std::atomic<int>         fPhase;

    std::mutex               fImageMutex;
    MCRect                   fWorldBounds;
    int                      fFlushRowSpan;
};
#ifdef __cplusplus
extern "C" {
#endif
	
    
#ifdef __cplusplus
}
#endif

#endif
