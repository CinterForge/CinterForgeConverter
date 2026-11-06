#include "CraftMaster/FormatSupport/minecraft/MCBedrockChunk.h"
#include "CraftMaster/FormatSupport/minecraft/MCBedrockWorld.h"

#include "CraftMaster/Core/CraftMaster.h"

#include "leveldb/db.h"
#include "leveldb/options.h"

#include <algorithm>
#include <cmath>
#include <cstring>

uint32_t MCBedrockChunk::BedrockReadLE32(const unsigned char* p)
{
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

int32_t MCBedrockChunk::BedrockReadLE32Signed(const unsigned char* p)
{
    return (int32_t)BedrockReadLE32(p);
}

uint16_t MCBedrockChunk::BedrockReadBE16(const unsigned char* p)
{
    return ((uint16_t)p[0] << 8) | (uint16_t)p[1];
}

uint16_t MCBedrockChunk::BedrockReadLE16(const unsigned char* p)
{
    return ((uint16_t)p[0]) |
           ((uint16_t)p[1] << 8);
}

bool MCBedrockChunk::BedrockReadString16(const unsigned char* data,
                                         size_t size,
                                         size_t& offset,
                                         std::string& out)
{
    if (offset + 2 > size)
        return false;

    uint16_t len = BedrockReadLE16(data + offset);
    offset += 2;

    if (offset + len > size)
        return false;

    out.assign((const char*)(data + offset), (size_t)len);
    offset += len;
    return true;
}

bool MCBedrockChunk::BedrockSkipNBTCompound(const unsigned char* data,
                                            size_t size,
                                            size_t& offset)
{
    while (offset < size)
    {
        unsigned char tagType = data[offset++];
        if (tagType == 0)
            return true;

        std::string tagName;
        if (!BedrockReadString16(data, size, offset, tagName))
            return false;

        if (!BedrockSkipNBTValue(data, size, offset, tagType))
            return false;
    }

    return false;
}

bool MCBedrockChunk::BedrockSkipNBTList(const unsigned char* data,
                                        size_t size,
                                        size_t& offset)
{
    if (offset + 5 > size)
        return false;

    unsigned char childType = data[offset++];
    int32_t count = BedrockReadLE32Signed(data + offset);
    offset += 4;

    if (count < 0)
        return false;

    for (int32_t i = 0; i < count; ++i)
    {
        if (!BedrockSkipNBTValue(data, size, offset, childType))
            return false;
    }

    return true;
}

bool MCBedrockChunk::BedrockSkipNBTValue(const unsigned char* data,
                                         size_t size,
                                         size_t& offset,
                                         unsigned char tagType)
{
    switch (tagType)
    {
        case 1: if (offset + 1 > size) return false; offset += 1; return true;
        case 2: if (offset + 2 > size) return false; offset += 2; return true;
        case 3: if (offset + 4 > size) return false; offset += 4; return true;
        case 4: if (offset + 8 > size) return false; offset += 8; return true;
        case 5: if (offset + 4 > size) return false; offset += 4; return true;
        case 6: if (offset + 8 > size) return false; offset += 8; return true;

        case 7:
        {
            if (offset + 4 > size) return false;
            int32_t len = BedrockReadLE32Signed(data + offset);
            offset += 4;
            if (len < 0 || offset + (size_t)len > size) return false;
            offset += (size_t)len;
            return true;
        }

        case 8:
        {
            std::string ignored;
            return BedrockReadString16(data, size, offset, ignored);
        }

        case 9: return BedrockSkipNBTList(data, size, offset);
        case 10: return BedrockSkipNBTCompound(data, size, offset);

        case 11:
        {
            if (offset + 4 > size) return false;
            int32_t len = BedrockReadLE32Signed(data + offset);
            offset += 4;
            if (len < 0 || offset + (size_t)len * 4 > size) return false;
            offset += (size_t)len * 4;
            return true;
        }

        case 12:
        {
            if (offset + 4 > size) return false;
            int32_t len = BedrockReadLE32Signed(data + offset);
            offset += 4;
            if (len < 0 || offset + (size_t)len * 8 > size) return false;
            offset += (size_t)len * 8;
            return true;
        }

        default:
            return false;
    }
}

bool MCBedrockChunk::BedrockParseStatesCompound(const unsigned char* data,
                                                size_t size,
                                                size_t& offset,
                                                std::map<std::string, std::string>& outStates)
{
    while (offset < size)
    {
        unsigned char tagType = data[offset++];
        if (tagType == 0)
            return true;

        std::string tagName;
        if (!BedrockReadString16(data, size, offset, tagName))
            return false;

        switch (tagType)
        {
            case 1:
            {
                if (offset + 1 > size) return false;
                int v = (int)(signed char)data[offset++];
                outStates[tagName] = std::to_string(v);
                break;
            }
            case 2:
            {
                if (offset + 2 > size) return false;
                int16_t v = (int16_t)BedrockReadLE16(data + offset);
                offset += 2;
                outStates[tagName] = std::to_string((int)v);
                break;
            }
            case 3:
            {
                if (offset + 4 > size) return false;
                int32_t v = BedrockReadLE32Signed(data + offset);
                offset += 4;
                outStates[tagName] = std::to_string((int)v);
                break;
            }
            case 8:
            {
                std::string v;
                if (!BedrockReadString16(data, size, offset, v))
                    return false;
                outStates[tagName] = v;
                break;
            }
            default:
            {
                if (!BedrockSkipNBTValue(data, size, offset, tagType))
                    return false;
                break;
            }
        }
    }

    return false;
}

bool MCBedrockChunk::BedrockParsePaletteEntryNBT(const unsigned char* data,
                                                 size_t size,
                                                 size_t& offset,
                                                 std::string& outBlockName,
                                                 std::map<std::string, std::string>& outStates)
{
    outBlockName.clear();
    outStates.clear();

    if (offset >= size)
        return false;

    if (data[offset++] != 10)
        return false;

    if (offset + 2 > size)
        return false;

    uint16_t nameLen = BedrockReadLE16(data + offset);

    if (nameLen < 256 && offset + 2 + nameLen <= size)
    {
        offset += 2 + nameLen;
    }
    else
    {
        // unnamed compound; do not advance
    }

    while (offset < size)
    {
        unsigned char tagType = data[offset++];
        if (tagType == 0)
            return !outBlockName.empty();

        std::string tagName;
        if (!BedrockReadString16(data, size, offset, tagName))
            return false;

        if (tagName == "name" && tagType == 8)
        {
            if (!BedrockReadString16(data, size, offset, outBlockName))
                return false;
        }
        else if (tagName == "states" && tagType == 10)
        {
            if (!BedrockParseStatesCompound(data, size, offset, outStates))
                return false;
        }
        else if (tagName == "version" && tagType == 3)
        {
            if (offset + 4 > size)
                return false;
            offset += 4;
        }
        else
        {
            if (!BedrockSkipNBTValue(data, size, offset, tagType))
                return false;
        }
    }

    return false;
}

int MCBedrockChunk::BedrockBitsPerBlockFromPaletteSize(int paletteSize)
{
    if (paletteSize <= 1) return 1;
    int bits = 0;
    int v = paletteSize - 1;
    while (v > 0)
    {
        ++bits;
        v >>= 1;
    }
    if (bits < 1) bits = 1;
    if (bits > 32) bits = 32;
    return bits;
}

bool MCBedrockChunk::BedrockDecodeWordArrayIndices(const std::vector<uint32_t>& words,
                                                   int bitsPerBlock,
                                                   std::vector<uint32_t>& outIndices)
{
    outIndices.clear();
    outIndices.resize(4096, 0);

    if (bitsPerBlock <= 0 || bitsPerBlock > 32)
        return false;

    const int valuesPerWord = 32 / bitsPerBlock;
    if (valuesPerWord <= 0)
        return false;

    const uint32_t mask = (bitsPerBlock == 32)
        ? 0xffffffffu
        : (uint32_t)((1u << bitsPerBlock) - 1u);

    size_t outIndex = 0;
    for (size_t wordIndex = 0; wordIndex < words.size() && outIndex < 4096; ++wordIndex)
    {
        const uint32_t word = words[wordIndex];

        for (int valueIndex = 0; valueIndex < valuesPerWord && outIndex < 4096; ++valueIndex)
        {
            const int shift = valueIndex * bitsPerBlock;
            outIndices[outIndex++] = (word >> shift) & mask;
        }
    }

    return outIndex == 4096;
}

bool MCBedrockChunk::ParseSubchunkLayer26(const std::string& blob,
                                          std::vector<BedrockPaletteEntry>& outPalette,
                                          std::vector<uint32_t>& outIndices,
                                          int& outSubchunkY) const
{
    outPalette.clear();
    outIndices.clear();
    outSubchunkY = 0;

    const unsigned char* data = (const unsigned char*)blob.data();
    const size_t size = blob.size();
    if (size < 1)
        return false;

    size_t offset = 0;
    const unsigned char version = data[offset++];
    fprintf(stderr, "[BEDROCK] Subchunk parse start: size=%zu version=%d\n", size, (int)version);

    if (version != 8 && version != 9)
        return false;

    signed char subchunkY = 0;
    unsigned char layerCount = 0;

    if (version == 9)
    {
        if (offset + 2 > size)
            return false;

        layerCount = data[offset++];
        subchunkY = (signed char)data[offset++];
    }
    else
    {
        if (offset + 1 > size)
            return false;

        layerCount = data[offset++];
    }

    outSubchunkY = (int)subchunkY;
    fprintf(stderr, "[BEDROCK] subchunkY=%d layerCount=%d\n", (int)subchunkY, (int)layerCount);
    if (version == 9)
    {
        fprintf(stderr,
                "[BEDROCK] v9 header interpreted as layerCount=%d subchunkY=%d\n",
                (int)layerCount, (int)subchunkY);
    }

    if (layerCount == 0)
    {
        outPalette.resize(1);
        outPalette[0].blockName = "minecraft:air";
        outIndices.resize(4096, 0);
        return true;
    }

    std::vector<BedrockPaletteEntry> resolvedEntries(4096);
    for (int i = 0; i < 4096; ++i)
        resolvedEntries[(size_t)i].blockName = "minecraft:air";

    for (unsigned char layer = 0; layer < layerCount; ++layer)
    {
        fprintf(stderr, "[BEDROCK] Layer %d offset=%zu\n", (int)layer, offset);
        if (offset >= size)
            return false;

        const unsigned char storageHeader = data[offset++];
        const bool isRuntime = (storageHeader & 1) != 0;
        const int bitsPerBlock = (int)(storageHeader >> 1);
        fprintf(stderr, "[BEDROCK] Layer %d bitsPerBlock=%d runtime=%d\n",
                (int)layer, bitsPerBlock, (int)isRuntime);

        std::vector<BedrockPaletteEntry> layerPalette;
        std::vector<uint32_t> layerIndices;

        if (bitsPerBlock == 0)
        {
            if (offset + 4 > size)
                return false;

            const int32_t paletteCount = BedrockReadLE32Signed(data + offset);
            offset += 4;

            if (paletteCount <= 0 || paletteCount > 1)
                return false;

            layerPalette.resize(1);
            if (!BedrockParsePaletteEntryNBT(data, size, offset,
                                             layerPalette[0].blockName,
                                             layerPalette[0].states))
            {
                return false;
            }

            layerIndices.resize(4096, 0);
        }
        else
        {
            if (bitsPerBlock < 1 || bitsPerBlock > 32)
                return false;

            const int valuesPerWord = 32 / bitsPerBlock;
            if (valuesPerWord <= 0)
                return false;

            const size_t wordCount = (size_t)((4096 + valuesPerWord - 1) / valuesPerWord);

            if (offset + wordCount * 4 > size)
                return false;

            std::vector<uint32_t> words(wordCount);
            for (size_t i = 0; i < wordCount; ++i)
            {
                words[i] = BedrockReadLE32(data + offset);
                offset += 4;
            }

            if (offset + 4 > size)
                return false;

            if (isRuntime)
            {
                const uint32_t runtimePaletteWord = BedrockReadLE32(data + offset);
                fprintf(stderr,
                        "[BEDROCK] Layer %d runtime palette unsupported at offset=%zu raw=0x%08x\n",
                        (int)layer, offset, (unsigned int)runtimePaletteWord);
                return false;
            }

            const int32_t paletteCount = BedrockReadLE32Signed(data + offset);
            offset += 4;
            fprintf(stderr, "[BEDROCK] Layer %d paletteCount=%d\n", (int)layer, (int)paletteCount);

            if (paletteCount <= 0)
                return false;

            if (paletteCount > 65535)
                return false;

            layerPalette.resize((size_t)paletteCount);
            for (int32_t i = 0; i < paletteCount; ++i)
            {
                if (!BedrockParsePaletteEntryNBT(data, size, offset,
                                                 layerPalette[(size_t)i].blockName,
                                                 layerPalette[(size_t)i].states))
                {
                    return false;
                }
            }

            if (!BedrockDecodeWordArrayIndices(words, bitsPerBlock, layerIndices))
                return false;

            for (size_t i = 0; i < layerIndices.size(); ++i)
            {
                if ((int)layerIndices[i] >= paletteCount)
                    layerIndices[i] = 0;
            }
        }

        for (int i = 0; i < 4096; ++i)
        {
            const uint32_t paletteIndex = layerIndices[(size_t)i];
            if (paletteIndex >= layerPalette.size())
                continue;

            const BedrockPaletteEntry& entry = layerPalette[(size_t)paletteIndex];
            if (entry.blockName.empty() ||
                entry.blockName == "minecraft:air" ||
                entry.blockName == "minecraft:cave_air" ||
                entry.blockName == "minecraft:void_air")
            {
                continue;
            }

            resolvedEntries[(size_t)i] = entry;
        }
    }

    int nonAirCount = 0;
    for (int i = 0; i < 4096; ++i)
    {
        const std::string& n = resolvedEntries[(size_t)i].blockName;
        if (!n.empty() && n != "minecraft:air" && n != "minecraft:cave_air" && n != "minecraft:void_air")
            ++nonAirCount;
    }
    fprintf(stderr, "[BEDROCK] resolved non-air voxels=%d\n", nonAirCount);

    outPalette.resize(1);
    outPalette[0].blockName = "minecraft:air";
    outIndices.resize(4096, 0);

    std::map<std::string, uint32_t> paletteLookup;
    paletteLookup["minecraft:air"] = 0;

    for (int i = 0; i < 4096; ++i)
    {
        const BedrockPaletteEntry& entry = resolvedEntries[(size_t)i];
        if (entry.blockName.empty() ||
            entry.blockName == "minecraft:air" ||
            entry.blockName == "minecraft:cave_air" ||
            entry.blockName == "minecraft:void_air")
        {
            outIndices[(size_t)i] = 0;
            continue;
        }

        std::string key = entry.blockName;
        for (std::map<std::string, std::string>::const_iterator it = entry.states.begin(); it != entry.states.end(); ++it)
        {
            key += "|";
            key += it->first;
            key += "=";
            key += it->second;
        }

        std::map<std::string, uint32_t>::iterator found = paletteLookup.find(key);
        uint32_t paletteIndex = 0;

        if (found == paletteLookup.end())
        {
            paletteIndex = (uint32_t)outPalette.size();
            outPalette.push_back(entry);
            paletteLookup[key] = paletteIndex;
        }
        else
        {
            paletteIndex = found->second;
        }

        outIndices[(size_t)i] = paletteIndex;
    }

    std::vector<uint32_t> rotated(4096, 0);

    for (int srcY = 0; srcY < 16; ++srcY)
    {
        for (int srcZ = 0; srcZ < 16; ++srcZ)
        {
            for (int srcX = 0; srcX < 16; ++srcX)
            {
                const int srcIndex = srcX + srcZ * 16 + srcY * 256;

                const int dstX = srcX;
                const int dstY = srcZ;
                const int dstZ = 15 - srcY;

                const int dstIndex = dstX + dstZ * 16 + dstY * 256;
                rotated[(size_t)dstIndex] = outIndices[(size_t)srcIndex];
            }
        }
    }

    outIndices.swap(rotated);
    return true;
}

MCBedrockChunk::MCBedrockChunk()
: fBedrockWorld(NULL),
  fChunkLoaded(false),
  fLoadedDimension(kDimensionOverworld)
{
}

MCBedrockChunk::~MCBedrockChunk()
{
}

void MCBedrockChunk::SetOwningBedrockWorld(MCBedrockWorld* world)
{
    fBedrockWorld = world;
}

void MCBedrockChunk::FillBlockIDs(MCImageBuffer &blockIDImage,
                                  MCImageBuffer &depthImage,
                                  MCRect &worldBounds,
                                  MCDimension dim)
{
    if (!LoadChunkData(dim))
        return;

    if (!DecodeTopVisibleBlocks(dim))
        return;

    const int imageWidth = (const int)blockIDImage.imageSize.h;
    const int imageHeight = (const int)blockIDImage.imageSize.v;

    const int chunkPixelLeft = (const int)(xPos * 16 - worldBounds.left);
    const int chunkPixelTop = (const int)(zPos * 16 - worldBounds.top);
    fprintf(stderr,
            "[BEDROCK] FillBlockIDs chunk=(%d,%d) chunkPixelLeft=%d chunkPixelTop=%d worldBounds=(%d,%d,%d,%d) image=%dx%d depthRowBytes=%d\n",
            xPos, zPos,
            chunkPixelLeft, chunkPixelTop,
            worldBounds.left, worldBounds.top, worldBounds.right, worldBounds.bottom,
            imageWidth, imageHeight,
            depthImage.rowBytes);

    bool loggedCornerTL = false;
    bool loggedCornerTR = false;
    bool loggedCornerBL = false;
    bool loggedCornerBR = false;
    int writtenPixels = 0;
    int skippedOutOfBounds = 0;
    int skippedInvalid = 0;
    int minWrittenX = 999999;
    int minWrittenY = 999999;
    int maxWrittenX = -999999;
    int maxWrittenY = -999999;

    for (int localZ = 0; localZ < 16; ++localZ)
    {
        for (int localX = 0; localX < 16; ++localX)
        {
            BedrockColumnResult result;
            if (!ResolveTopBlockForColumn(localX, localZ, result) || !result.valid)
            {
                ++skippedInvalid;
                continue;
            }

            int pixelX = chunkPixelLeft + localX;
            int pixelY = chunkPixelTop + localZ;

            if (result.valid)
            {
                if (localX == 0 && localZ == 0 && !loggedCornerTL)
                {
                    fprintf(stderr,
                            "[BEDROCK] Corner TL chunk=(%d,%d) local=(%d,%d) pixel=(%d,%d) packed=%d topY=%d\n",
                            xPos, zPos, localX, localZ, pixelX, pixelY,
                            result.packedBlockID, result.topY);
                    loggedCornerTL = true;
                }
                else if (localX == 15 && localZ == 0 && !loggedCornerTR)
                {
                    fprintf(stderr,
                            "[BEDROCK] Corner TR chunk=(%d,%d) local=(%d,%d) pixel=(%d,%d) packed=%d topY=%d\n",
                            xPos, zPos, localX, localZ, pixelX, pixelY,
                            result.packedBlockID, result.topY);
                    loggedCornerTR = true;
                }
                else if (localX == 0 && localZ == 15 && !loggedCornerBL)
                {
                    fprintf(stderr,
                            "[BEDROCK] Corner BL chunk=(%d,%d) local=(%d,%d) pixel=(%d,%d) packed=%d topY=%d\n",
                            xPos, zPos, localX, localZ, pixelX, pixelY,
                            result.packedBlockID, result.topY);
                    loggedCornerBL = true;
                }
                else if (localX == 15 && localZ == 15 && !loggedCornerBR)
                {
                    fprintf(stderr,
                            "[BEDROCK] Corner BR chunk=(%d,%d) local=(%d,%d) pixel=(%d,%d) packed=%d topY=%d\n",
                            xPos, zPos, localX, localZ, pixelX, pixelY,
                            result.packedBlockID, result.topY);
                    loggedCornerBR = true;
                }
            }

            if (pixelX < 0 || pixelY < 0 || pixelX >= imageWidth || pixelY >= imageHeight)
            {
                ++skippedOutOfBounds;
                continue;
            }

            unsigned char* blockIDPtr = blockIDImage.pixels + pixelY * blockIDImage.rowBytes + pixelX * 4;
            unsigned char* depthPtr = depthImage.pixels + pixelY * depthImage.rowBytes + pixelX * 2;

            blockIDPtr[0] = (unsigned char)(result.packedBlockID & 0xff);
            blockIDPtr[1] = (unsigned char)((result.packedBlockID >> 8) & 0xff);
            blockIDPtr[2] = 0;
            blockIDPtr[3] = 255;

            const uint16_t depthSample = (result.topY < 0)
                ? 0
                : (result.topY > 65535 ? 65535 : (uint16_t)result.topY);

            depthPtr[0] = (unsigned char)((depthSample >> 8) & 0xff);
            depthPtr[1] = (unsigned char)(depthSample & 0xff);

            ++writtenPixels;
            if (pixelX < minWrittenX) minWrittenX = pixelX;
            if (pixelY < minWrittenY) minWrittenY = pixelY;
            if (pixelX > maxWrittenX) maxWrittenX = pixelX;
            if (pixelY > maxWrittenY) maxWrittenY = pixelY;
        }
    }

    fprintf(stderr,
            "[BEDROCK] FillBlockIDs summary chunk=(%d,%d) written=%d skippedInvalid=%d skippedOOB=%d writtenRect=(%d,%d)-(%d,%d) expectedRect=(%d,%d)-(%d,%d) sampleDepth=%d\n",
            xPos, zPos,
            writtenPixels,
            skippedInvalid,
            skippedOutOfBounds,
            (writtenPixels > 0) ? minWrittenX : -1,
            (writtenPixels > 0) ? minWrittenY : -1,
            (writtenPixels > 0) ? maxWrittenX : -1,
            (writtenPixels > 0) ? maxWrittenY : -1,
            chunkPixelLeft,
            chunkPixelTop,
            chunkPixelLeft + 15,
            chunkPixelTop + 15,
            (fTopColumns.size() > 0 && fTopColumns[0].valid) ? fTopColumns[0].topY : -1);
}

bool MCBedrockChunk::LoadChunkData(MCDimension dim)
{
    if (!fBedrockWorld)
        return false;

    if (fChunkLoaded && fLoadedDimension == dim && !fRawSubchunks.empty())
        return true;

    if (!fBedrockWorld->OpenDatabase())
        return false;

    fRawSubchunks.clear();
    fLoadedDimension = dim;
    fChunkLoaded = false;

    leveldb::DB* db = fBedrockWorld->GetDB();
    if (!db)
        return false;

    const unsigned char kSubchunkTag = 0x2f;

    std::string prefix;
    size_t tagOffset = 0;
    if (!fBedrockWorld->BuildChunkKeyPrefix(xPos, zPos, dim, prefix, tagOffset))
        return false;

    const size_t exactKeySize = tagOffset + 2;

    std::unique_ptr<leveldb::Iterator> it(db->NewIterator(leveldb::ReadOptions()));
    for (it->Seek(prefix); it->Valid(); it->Next())
    {
        const leveldb::Slice keySlice = it->key();

        if (keySlice.size() < prefix.size() ||
            memcmp(keySlice.data(), prefix.data(), prefix.size()) != 0)
        {
            break;
        }

        const unsigned char* keyData = (const unsigned char*)keySlice.data();
        const size_t keySize = keySlice.size();

        if (keySize <= tagOffset)
            continue;

        if (keyData[tagOffset] != kSubchunkTag)
            continue;

        if (keySize != exactKeySize)
        {
            fprintf(stderr,
                    "[BEDROCK] Skip non-canonical subchunk key: chunk=(%d,%d) keySize=%zu expected=%zu tag=%u subYByte=%d\n",
                    xPos, zPos, keySize, exactKeySize,
                    (unsigned int)keyData[tagOffset],
                    (keySize > tagOffset + 1) ? (int)(signed char)keyData[tagOffset + 1] : 9999);
            continue;
        }

        std::string value = it->value().ToString();
        if (value.empty())
            continue;

        const int subY = (int)(signed char)keyData[tagOffset + 1];

        fprintf(stderr,
                "[BEDROCK] Accept canonical subchunk key: chunk=(%d,%d) subY=%d keySize=%zu valueSize=%zu\n",
                xPos, zPos, subY, keySize, value.size());

        fRawSubchunks[subY] = value;
    }

    fprintf(stderr,
            "[BEDROCK] LoadChunkData chunk=(%d,%d) acceptedSubchunks=%zu\n",
            xPos, zPos, fRawSubchunks.size());

    fChunkLoaded = !fRawSubchunks.empty();
    return fChunkLoaded;
}

bool MCBedrockChunk::DecodeTopVisibleBlocks(MCDimension dim)
{
    (void)dim;

    fTopColumns.clear();
    fTopColumns.resize(16 * 16);

    if (!fChunkLoaded || fRawSubchunks.empty())
        return false;

    const std::string statePath = fBedrockWorld ? fBedrockWorld->GetStateLogPath(dim) : std::string();

    int parsedSubchunks = 0;
    int validColumns = 0;

    for (auto it = fRawSubchunks.rbegin(); it != fRawSubchunks.rend(); ++it)
    {
        std::vector<BedrockPaletteEntry> palette;
        std::vector<uint32_t> indices;
        int parsedSubchunkY = it->first;

        bool parsed = false;
        try
        {
            parsed = ParseSubchunkLayer26(it->second, palette, indices, parsedSubchunkY);
        }
        catch (...)
        {
            parsed = false;
        }

        if (!parsed)
            continue;

        fprintf(stderr, "[BEDROCK] Parsed subchunkY=%d palette=%zu indices=%zu\n",
                parsedSubchunkY, palette.size(), indices.size());

        ++parsedSubchunks;

        if (palette.empty() || indices.size() != 4096)
            continue;

        for (int localZ = 0; localZ < 16; ++localZ)
        {
            for (int localX = 0; localX < 16; ++localX)
            {
                BedrockColumnResult& out = fTopColumns[localZ * 16 + localX];
                if (out.valid)
                    continue;

                for (int localY = 15; localY >= 0; --localY)
                {
                    const int index = localY + (15 - localX) * 16 + localZ * 256;
                    if (index < 0 || index >= (int)indices.size())
                        continue;

                    const uint32_t paletteIndex = indices[(size_t)index];
                    if (paletteIndex >= palette.size())
                        continue;

                    const BedrockPaletteEntry& entry = palette[(size_t)paletteIndex];
                    if (entry.blockName.empty())
                        continue;

                    if (entry.blockName == "minecraft:air" ||
                        entry.blockName == "minecraft:cave_air" ||
                        entry.blockName == "minecraft:void_air")
                    {
                        continue;
                    }

                    const int packed = ResolvePackedCMBlockID(entry.blockName, entry.states);
                    if (packed <= 0)
                        continue;

                    if ((localX == 0 && localZ == 0 && localY == 15) ||
                        (localX == 15 && localZ == 0 && localY == 15) ||
                        (localX == 0 && localZ == 15 && localY == 15) ||
                        (localX == 15 && localZ == 15 && localY == 15))
                    {
                        fprintf(stderr,
                                "[BEDROCK] Top scan candidate chunk=(%d,%d) subY=%d local=(%d,%d,%d) index=%d block=%s packed=%d\n",
                                xPos, zPos, parsedSubchunkY,
                                localX, localY, localZ,
                                index,
                                entry.blockName.c_str(),
                                packed);
                    }

                    out.packedBlockID = packed;
                    out.topY = parsedSubchunkY * 16 + localY;
                    out.valid = true;
                    ++validColumns;
                    if ((validColumns % 64) == 0)
                        fprintf(stderr, "[BEDROCK] validColumns=%d\n", validColumns);
                    break;
                }
            }
        }
    }

    if (validColumns < 256 && fBedrockWorld && fBedrockWorld->OpenDatabase())
    {
        leveldb::DB* db = fBedrockWorld->GetDB();
        if (db)
        {
            const unsigned char kHeightmapTag = 0x2D;

            std::string key;
            size_t tagOffset = 0;
            if (fBedrockWorld->BuildChunkKeyPrefix(xPos, zPos, dim, key, tagOffset))
            {
                key.resize(tagOffset + 1);
                key[tagOffset] = (char)kHeightmapTag;

                std::string value;
                leveldb::Status s = db->Get(leveldb::ReadOptions(), key, &value);
                if (s.ok() && !value.empty())
                {
                    const unsigned char* h = (const unsigned char*)value.data();
                    const size_t hsize = value.size();

                    fprintf(stderr,
                            "[BEDROCK] Heightmap fallback chunk=(%d,%d) rawSize=%zu validColumnsBefore=%d\n",
                            xPos, zPos, hsize, validColumns);

                    char buf[256];
                    sprintf(buf, "Heightmap raw size=%zu chunk=(%d,%d)", hsize, xPos, zPos);
                    MCLog(buf, statePath);

                    CraftMasterBlocks* blocks = GetCraftMasterBlocks();

                    for (int z = 0; z < 16; ++z)
                    {
                        for (int x = 0; x < 16; ++x)
                        {
                            const int i = z * 16 + x;
                            BedrockColumnResult& out = fTopColumns[i];
                            if (out.valid)
                                continue;

                            int y = 64;

                            if (hsize >= 512)
                            {
                                const size_t off = (size_t)i * 2;
                                if (off + 1 < hsize)
                                    y = (int)((uint16_t)h[off] | ((uint16_t)h[off + 1] << 8));
                            }
                            else if (hsize >= 256)
                            {
                                y = (int)h[i];
                            }

                            int packed = 1;

                            if (blocks)
                            {
                                if (y >= 63)
                                {
                                    MCBlock* b = blocks->GetBlockByMinecraftID("minecraft:grass_block");
                                    if (b) packed = b->GetBlockID();
                                }
                                else if (y >= 58)
                                {
                                    MCBlock* b = blocks->GetBlockByMinecraftID("minecraft:dirt");
                                    if (b) packed = b->GetBlockID();
                                }
                                else
                                {
                                    MCBlock* b = blocks->GetBlockByMinecraftID("minecraft:sand");
                                    if (b) packed = b->GetBlockID();
                                }
                            }

                            out.packedBlockID = packed;
                            out.topY = y;
                            out.valid = true;
                            ++validColumns;
                        }
                    }

                    fprintf(stderr,
                            "[BEDROCK] Heightmap fallback chunk=(%d,%d) validColumnsAfter=%d\n",
                            xPos, zPos, validColumns);
                }
            }
        }
    }

    if (validColumns < 256)
    {
        char buf[256];
        sprintf(buf, "Fallback to flat chunk chunk=(%d,%d)", xPos, zPos);
        MCLog(buf, statePath);

        const int fallbackPacked = 1;
        for (int z = 0; z < 16; ++z)
        {
            for (int x = 0; x < 16; ++x)
            {
                BedrockColumnResult& out = fTopColumns[z * 16 + x];
                if (out.valid)
                    continue;
                out.packedBlockID = fallbackPacked;
                out.topY = 64;
                out.valid = true;
                ++validColumns;
            }
        }
    }

    {
        char buf[256];
        sprintf(buf,
                "Bedrock chunk decode chunk=(%d,%d) rawSubchunks=%zu parsedSubchunks=%d validColumns=%d",
                xPos, zPos, fRawSubchunks.size(), parsedSubchunks, validColumns);
        MCLog(buf, statePath);
    }

    fprintf(stderr,
            "[BEDROCK] FINAL validColumns=%d parsedSubchunks=%d chunk=(%d,%d) TLvalid=%d TRvalid=%d BLvalid=%d BRvalid=%d\n",
            validColumns, parsedSubchunks,
            xPos, zPos,
            (fTopColumns.size() > 0  && fTopColumns[0].valid)   ? 1 : 0,
            (fTopColumns.size() > 15 && fTopColumns[15].valid)  ? 1 : 0,
            (fTopColumns.size() > 240 && fTopColumns[240].valid)? 1 : 0,
            (fTopColumns.size() > 255 && fTopColumns[255].valid)? 1 : 0);

    if (fTopColumns.size() >= 256)
    {
        fprintf(stderr,
                "[BEDROCK] Column samples chunk=(%d,%d) C00={valid=%d,id=%d,y=%d} C15_0={valid=%d,id=%d,y=%d} C0_15={valid=%d,id=%d,y=%d} C15_15={valid=%d,id=%d,y=%d}\n",
                xPos, zPos,
                fTopColumns[0].valid ? 1 : 0,
                fTopColumns[0].packedBlockID,
                fTopColumns[0].topY,
                fTopColumns[15].valid ? 1 : 0,
                fTopColumns[15].packedBlockID,
                fTopColumns[15].topY,
                fTopColumns[240].valid ? 1 : 0,
                fTopColumns[240].packedBlockID,
                fTopColumns[240].topY,
                fTopColumns[255].valid ? 1 : 0,
                fTopColumns[255].packedBlockID,
                fTopColumns[255].topY);
    }

    return true;
}

bool MCBedrockChunk::ResolveTopBlockForColumn(int localX, int localZ, BedrockColumnResult& outResult) const
{
    if (localX < 0 || localX >= 16 || localZ < 0 || localZ >= 16)
        return false;

    const int index = localZ * 16 + localX;
    if (index < 0 || index >= (int)fTopColumns.size())
        return false;

    outResult = fTopColumns[index];
    return outResult.valid;
}

int MCBedrockChunk::ResolvePackedCMBlockID(const std::string& blockName,
                                           const std::map<std::string, std::string>& states) const
{
    (void)states;

    CraftMasterBlocks* blocks = GetCraftMasterBlocks();
    if (!blocks)
        return 0;

    MCBlock* block = blocks->GetBlockByMinecraftID(blockName);
    if (block)
        return block->GetBlockID();

    block = blocks->FindBlockWithKey(blockName);
    if (block)
        return block->GetBlockID();

    std::string noNamespace = blockName;
    size_t colon = noNamespace.find(':');
    if (colon != std::string::npos)
        noNamespace = noNamespace.substr(colon + 1);

    block = blocks->FindBlockByName(noNamespace);
    if (block)
        return block->GetBlockID();

    block = blocks->FindBlockWithKey(noNamespace);
    if (block)
        return block->GetBlockID();

    return 0;
}
