#ifndef __MCRegion__
#define __MCRegion__

#include "CraftMaster/Core/CraftMasterTypes.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBT.h"
#include "CraftMaster/FormatSupport/minecraft/MCChunk.h"
#include "CraftMaster/FormatSupport/minecraft/MCSchematic.h"

typedef struct {
    unsigned char    offset[3];
    unsigned char    sectorCount;
} MCRegionLocation;

class MCRegionFileData {
public:
    MCRegionFileData() {}
    ~MCRegionFileData() {}
    
    void GetChunkInformation(int index, unsigned long &offset, unsigned long &size);
    void SetChunkInformation(int index, unsigned long &offset, unsigned long &size);

    MCRegionLocation    locations[1024];
    uint32                timestamps[1024];
} ;

class MCRegion{
public:
    MCRegion();
    ~MCRegion();
    
    int CreateRegion(int regionX,int regionZ);
    static MCRegion *LoadRegion(std::string &path, std::string &fileName);
    
    int Write(char *regionCopyPath);
    void SetHeader(    MCRegionFileData &header_i);
    
    void SetChunkList(    std::vector<MCChunk*> &chunkList_i );
    void MakeItAllGold();
    void SetLocation(int x, int z) {regionX=x; regionZ=z; }
    void GetLocation(int &x, int &z) {x=regionX; z=regionZ; }
    void GetFileName(std::string &fileName);
    
    void    FillBlockIDs(MCImageBuffer &blockIDImage,MCImageBuffer &depthImage,MCRect &worldBounds, MCDimension dim);
    void    GetSignsList(std::vector<MCSign *> &signs);
    void    GetChestList(std::vector<MCChest *> &chests);
    void    GetStructureList(std::vector<MCStructure *> &structures);
    void    GetVillageList(std::vector<MCVillageInfo *> &villages);

    void    FindMinMaxY(MCRect &extractBounds, long &minY, long &maxY);
    void    FillSchematic(MCRect &extractBounds, MCRect &worldBounds, long minY, long maxY, MCSchematic &schematic);
    
    void    LoadEntityRegionIfExists(const std::string &regionPath);
    void    Render() {}
    void    GetVillageEntityPoints(std::vector<MCVillageEntityPoint> &villagers,
                                   std::vector<MCVillageEntityPoint> &ironGolems);
    MCChunk*                chunks[Z_CHUNKS_PER_REGION][X_CHUNKS_PER_REGION];
private:
    
    void                    CalculateWorldBounds(MCRect &worldBounds,std::string levelName);
    int                        regionX;
    int                        regionZ;
    MCRegionFileData        header;
    
    std::string                fFilePath;
    MCRegion*                fEntityRegion;
};

typedef std::vector<MCRegion*> MCRegionArray;

#ifdef __cplusplus
extern "C" {
#endif

MCRegion *ReadRegionFile(char *regionPath, int regionX, int regionZ, char *chunkDumpPath=NULL, bool dumpToConsole=false, bool dumpChunks=false);
bool ScanPathForRegionXZ(std::string path, int &regionX, int &regionZ);
#ifdef __cplusplus
}
#endif

#endif
