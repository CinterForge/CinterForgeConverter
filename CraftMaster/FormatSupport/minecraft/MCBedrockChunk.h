#pragma once

#include "CraftMaster/FormatSupport/minecraft/MCChunk.h"

#include <map>
#include <string>
#include <vector>

class MCBedrockWorld;

class MCBedrockChunk : public MCChunk
{
public:
    MCBedrockChunk();
    virtual ~MCBedrockChunk();

    void SetOwningBedrockWorld(MCBedrockWorld* world);

    virtual void FillBlockIDs(MCImageBuffer &blockIDImage,
                              MCImageBuffer &depthImage,
                              MCRect &worldBounds,
                              MCDimension dim) override;

    struct BedrockColumnResult
    {
        int packedBlockID = 0;
        int topY = 0;
        bool valid = false;
    };

    struct BedrockPaletteEntry
    {
        std::string blockName;
        std::map<std::string, std::string> states;
    };

protected:
    bool LoadChunkData(MCDimension dim);
    bool DecodeTopVisibleBlocks(MCDimension dim);
    bool ResolveTopBlockForColumn(int localX, int localZ, BedrockColumnResult& outResult) const;
    int ResolvePackedCMBlockID(const std::string& blockName,
                               const std::map<std::string, std::string>& states) const;

private:
    static uint32_t BedrockReadLE32(const unsigned char* p);
    static int32_t BedrockReadLE32Signed(const unsigned char* p);
    static uint16_t BedrockReadBE16(const unsigned char* p);
    static uint16_t BedrockReadLE16(const unsigned char* p);

    static bool BedrockReadString16(const unsigned char* data,
                                    size_t size,
                                    size_t& offset,
                                    std::string& out);

    static bool BedrockSkipNBTValue(const unsigned char* data,
                                    size_t size,
                                    size_t& offset,
                                    unsigned char tagType);

    static bool BedrockSkipNBTCompound(const unsigned char* data,
                                       size_t size,
                                       size_t& offset);

    static bool BedrockSkipNBTList(const unsigned char* data,
                                   size_t size,
                                   size_t& offset);

    static bool BedrockParseStatesCompound(const unsigned char* data,
                                           size_t size,
                                           size_t& offset,
                                           std::map<std::string, std::string>& outStates);

    static bool BedrockParsePaletteEntryNBT(const unsigned char* data,
                                            size_t size,
                                            size_t& offset,
                                            std::string& outBlockName,
                                            std::map<std::string, std::string>& outStates);

    static int BedrockBitsPerBlockFromPaletteSize(int paletteSize);

    static bool BedrockDecodeWordArrayIndices(const std::vector<uint32_t>& words,
                                              int bitsPerBlock,
                                              std::vector<uint32_t>& outIndices);

    bool ParseSubchunkLayer26(const std::string& blob,
                              std::vector<BedrockPaletteEntry>& outPalette,
                              std::vector<uint32_t>& outIndices,
                              int& outSubchunkY) const;

protected:
    MCBedrockWorld* fBedrockWorld;
    bool fChunkLoaded;
    MCDimension fLoadedDimension;
    std::map<int, std::string> fRawSubchunks;
    std::vector<BedrockColumnResult> fTopColumns;
};
