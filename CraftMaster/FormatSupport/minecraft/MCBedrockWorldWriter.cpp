#include "CraftMaster/FormatSupport/minecraft/MCBedrockWorld.h"

#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Assets/CraftMasterDirectory.h"

#include "leveldb/db.h"
#include "leveldb/write_batch.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <string>
#include <vector>

namespace
{
    static void AppendLE16(std::string& out, uint16_t v)
    {
        out.push_back((char)(v & 0xff));
        out.push_back((char)((v >> 8) & 0xff));
    }

    static void AppendLE32(std::string& out, uint32_t v)
    {
        out.push_back((char)(v & 0xff));
        out.push_back((char)((v >> 8) & 0xff));
        out.push_back((char)((v >> 16) & 0xff));
        out.push_back((char)((v >> 24) & 0xff));
    }

    static void AppendLE64(std::string& out, uint64_t v)
    {
        for (int i = 0; i < 8; ++i)
            out.push_back((char)((v >> (i * 8)) & 0xff));
    }

    static void AppendNBTName(std::string& out, const std::string& name)
    {
        AppendLE16(out, (uint16_t)name.size());
        out.append(name.data(), name.size());
    }

    static void AppendNBTTagByte(std::string& out, const std::string& name, int8_t value)
    {
        out.push_back((char)1);
        AppendNBTName(out, name);
        out.push_back((char)value);
    }

    static void AppendNBTTagInt(std::string& out, const std::string& name, int32_t value)
    {
        out.push_back((char)3);
        AppendNBTName(out, name);
        AppendLE32(out, (uint32_t)value);
    }

    static void AppendNBTTagLong(std::string& out, const std::string& name, int64_t value)
    {
        out.push_back((char)4);
        AppendNBTName(out, name);
        AppendLE64(out, (uint64_t)value);
    }

    static void AppendNBTTagString(std::string& out, const std::string& name, const std::string& value)
    {
        out.push_back((char)8);
        AppendNBTName(out, name);
        AppendNBTName(out, value);
    }

    static void BeginNBTCompound(std::string& out, const std::string& name)
    {
        out.push_back((char)10);
        AppendNBTName(out, name);
    }

    static void EndNBTCompound(std::string& out)
    {
        out.push_back((char)0);
    }

    static int BitsForPaletteSize(int paletteSize)
    {
        if (paletteSize <= 1)
            return 1;

        int bits = 0;
        int v = paletteSize - 1;
        while (v > 0)
        {
            ++bits;
            v >>= 1;
        }

        // Persistence format accepts aligned 32-bit packing. Common valid widths are
        // 1,2,3,4,5,6,8,16. Clamp upward to the nearest safe width.
        if (bits <= 1) return 1;
        if (bits <= 2) return 2;
        if (bits <= 3) return 3;
        if (bits <= 4) return 4;
        if (bits <= 5) return 5;
        if (bits <= 6) return 6;
        if (bits <= 8) return 8;
        return 16;
    }

    struct BedrockBlockState
    {
        std::string name;
        std::map<std::string, std::string> states;
    };

    static std::string MakePaletteKey(const BedrockBlockState& b)
    {
        std::string key = b.name;
        for (std::map<std::string, std::string>::const_iterator it = b.states.begin(); it != b.states.end(); ++it)
        {
            key += "|";
            key += it->first;
            key += "=";
            key += it->second;
        }
        return key;
    }

    static void AppendStatePayload(std::string& out, const std::string& key, const std::string& value)
    {
        bool isInteger = !value.empty();
        size_t start = 0;
        if (value[0] == '-')
            start = 1;

        for (size_t i = start; i < value.size(); ++i)
        {
            if (value[i] < '0' || value[i] > '9')
            {
                isInteger = false;
                break;
            }
        }

        if (value == "true" || value == "false")
        {
            out.push_back((char)1);
            AppendNBTName(out, key);
            out.push_back((value == "true") ? (char)1 : (char)0);
            return;
        }

        if (isInteger)
        {
            long v = std::strtol(value.c_str(), NULL, 10);
            if (v >= -128 && v <= 127)
            {
                out.push_back((char)1);
                AppendNBTName(out, key);
                out.push_back((char)((int8_t)v));
                return;
            }

            if (v >= -32768 && v <= 32767)
            {
                out.push_back((char)2);
                AppendNBTName(out, key);
                AppendLE16(out, (uint16_t)((int16_t)v));
                return;
            }

            out.push_back((char)3);
            AppendNBTName(out, key);
            AppendLE32(out, (uint32_t)((int32_t)v));
            return;
        }

        AppendNBTTagString(out, key, value);
    }

    static void AppendPaletteEntryNBT(std::string& out,
                                      const BedrockBlockState& block,
                                      int32_t versionTag)
    {
        BeginNBTCompound(out, "");
        AppendNBTTagString(out, "name", block.name);

        out.push_back((char)10);
        AppendNBTName(out, "states");
        for (std::map<std::string, std::string>::const_iterator it = block.states.begin(); it != block.states.end(); ++it)
            AppendStatePayload(out, it->first, it->second);
        EndNBTCompound(out);

        AppendNBTTagInt(out, "version", versionTag);
        EndNBTCompound(out);
    }

    static std::string BuildSubchunkV9SingleLayer(int subY,
                                                  const std::vector<BedrockBlockState>& palette,
                                                  const std::vector<uint32_t>& indices,
                                                  int32_t versionTag)
    {
        std::string out;
        out.reserve(2048);

        const int bitsPerBlock = BitsForPaletteSize((int)palette.size());
        const int valuesPerWord = 32 / bitsPerBlock;
        const size_t wordCount = (size_t)((4096 + valuesPerWord - 1) / valuesPerWord);

        out.push_back((char)9);   // subchunk version
        out.push_back((char)1);   // storage layer count
        out.push_back((char)((int8_t)subY));

        const unsigned char storageHeader = (unsigned char)(bitsPerBlock << 1); // persistence palette => runtime bit clear
        out.push_back((char)storageHeader);

        for (size_t wordIndex = 0; wordIndex < wordCount; ++wordIndex)
        {
            uint32_t word = 0;
            for (int valueIndex = 0; valueIndex < valuesPerWord; ++valueIndex)
            {
                const size_t flatIndex = wordIndex * (size_t)valuesPerWord + (size_t)valueIndex;
                if (flatIndex >= 4096)
                    break;

                const uint32_t paletteIndex = indices[flatIndex];
                const int shift = valueIndex * bitsPerBlock;
                word |= (paletteIndex << shift);
            }
            AppendLE32(out, word);
        }

        AppendLE32(out, (uint32_t)palette.size());
        for (size_t i = 0; i < palette.size(); ++i)
            AppendPaletteEntryNBT(out, palette[i], versionTag);

        return out;
    }

    static std::string BuildChunkKey(int chunkX, int chunkZ, MCDimension dim, unsigned char tag)
    {
        std::string key;
        key.reserve((dim == kDimensionOverworld) ? 9 : 13);

        AppendLE32(key, (uint32_t)((int32_t)chunkX));
        AppendLE32(key, (uint32_t)((int32_t)chunkZ));

        if (dim != kDimensionOverworld)
        {
            int32_t dimID = (dim == kDimensionNether) ? 1 : 2;
            AppendLE32(key, (uint32_t)dimID);
        }

        key.push_back((char)tag);
        return key;
    }

    static std::string BuildSubchunkKey(int chunkX, int chunkZ, MCDimension dim, int subY)
    {
        std::string key = BuildChunkKey(chunkX, chunkZ, dim, 0x2f);
        key.push_back((char)((int8_t)subY));
        return key;
    }

    static std::string BuildHeightmapData(int topY)
    {
        std::string value;
        value.reserve(512);
        for (int i = 0; i < 256; ++i)
            AppendLE16(value, (uint16_t)topY);
        return value;
    }

    static std::string BuildLevelDatPayload(const std::string& worldName,
                                            int64_t seed,
                                            int spawnX,
                                            int spawnY,
                                            int spawnZ)
    {
        std::string nbt;
        nbt.reserve(1024);

        BeginNBTCompound(nbt, "");
        AppendNBTTagString(nbt, "LevelName", worldName);
        AppendNBTTagLong(nbt, "RandomSeed", seed);
        AppendNBTTagInt(nbt, "GameType", 1);       // creative for a fast validation pass
        AppendNBTTagInt(nbt, "Generator", 1);      // infinite
        AppendNBTTagInt(nbt, "Difficulty", 1);
        AppendNBTTagInt(nbt, "SpawnX", spawnX);
        AppendNBTTagInt(nbt, "SpawnY", spawnY);
        AppendNBTTagInt(nbt, "SpawnZ", spawnZ);
        AppendNBTTagInt(nbt, "Dimension", 0);
        AppendNBTTagByte(nbt, "commandsEnabled", 1);
        AppendNBTTagByte(nbt, "ForceGameType", 0);
        AppendNBTTagLong(nbt, "Time", 0);
        AppendNBTTagLong(nbt, "LastPlayed", (int64_t)std::time(NULL) * 1000LL);
        EndNBTCompound(nbt);

        std::string file;
        file.reserve(8 + nbt.size());
        AppendLE32(file, 3);                    // current level.dat header type
        AppendLE32(file, (uint32_t)nbt.size());
        file += nbt;
        return file;
    }
}

bool MCBedrockWorld::CreateNewWorld(const std::string& worldFolderPath,
                                    const std::string& worldName,
                                    int64_t seed)
{
    CloseDatabase();

    fWorldFolderPath = worldFolderPath;
    fFolderName = worldName;
    fName = worldName;

    MCCreateDirectory(fWorldFolderPath);
    MCCreateDirectory(GetDBPath());

    fDBPath = GetDBPath();

    leveldb::Options options;
    options.create_if_missing = true;
    options.compression = leveldb::kZstdCompression;
    leveldb::DB* db = NULL;
    leveldb::Status status = leveldb::DB::Open(options, fDBPath, &db);
    if (!status.ok() || !db)
    {
        MCLog("Bedrock writer: failed to create/open LevelDB at " + fDBPath);
        return false;
    }

    fDB = db;

    if (!WriteLevelDat(worldName, seed, 8, 5, 8))
        return false;

    MCLog("Bedrock writer: created world folder " + fWorldFolderPath);
    return true;
}

bool MCBedrockWorld::WriteLevelDat(const std::string& worldName,
                                   int64_t seed,
                                   int spawnX,
                                   int spawnY,
                                   int spawnZ)
{
    if (fWorldFolderPath.empty())
        return false;

#if WIN32
    std::string levelDatPath = fWorldFolderPath + "\\level.dat";
    std::string levelNamePath = fWorldFolderPath + "\\levelname.txt";
#else
    std::string levelDatPath = fWorldFolderPath + "/level.dat";
    std::string levelNamePath = fWorldFolderPath + "/levelname.txt";
#endif

    const std::string payload = BuildLevelDatPayload(worldName, seed, spawnX, spawnY, spawnZ);

    FILE* f = fopen(levelDatPath.c_str(), "wb");
    if (!f)
        return false;

    if (!payload.empty())
        fwrite(payload.data(), 1, payload.size(), f);
    fclose(f);

    FILE* f2 = fopen(levelNamePath.c_str(), "wb");
    if (f2)
    {
        fwrite(worldName.data(), 1, worldName.size(), f2);
        fclose(f2);
    }

    MCLog("Bedrock writer: wrote level.dat for " + worldName);
    return true;
}

bool MCBedrockWorld::WriteFlatTestChunk(int chunkX,
                                        int chunkZ,
                                        MCDimension dim,
                                        int groundY)
{
    if (!fDB && !OpenDatabase())
        return false;

    // Conservative persistent block version for state NBT. This is the one most tools
    // and docs still show for modern persistent block states.
    const int32_t kPersistentBlockVersion = 17959425;

    std::vector<BedrockBlockState> palette;
    palette.push_back(BedrockBlockState());
    palette[0].name = "minecraft:air";

    palette.push_back(BedrockBlockState());
    palette[1].name = "minecraft:bedrock";

    palette.push_back(BedrockBlockState());
    palette[2].name = "minecraft:dirt";

    palette.push_back(BedrockBlockState());
    palette[3].name = "minecraft:grass";

    leveldb::WriteBatch batch;

    const int minSubY = 0;
    const int maxSubY = std::max(0, groundY / 16);

    for (int subY = minSubY; subY <= maxSubY; ++subY)
    {
        std::vector<uint32_t> indices(4096, 0);

        for (int localX = 0; localX < 16; ++localX)
        {
            for (int localZ = 0; localZ < 16; ++localZ)
            {
                for (int localY = 0; localY < 16; ++localY)
                {
                    const int worldY = subY * 16 + localY;

                    uint32_t paletteIndex = 0; // air
                    if (worldY == 0)
                        paletteIndex = 1; // bedrock
                    else if (worldY < groundY)
                        paletteIndex = 2; // dirt
                    else if (worldY == groundY)
                        paletteIndex = 3; // grass

                    // Bedrock persistent storage is XZY order with Y advancing fastest.
                    const int voxelIndex = localY + localZ * 16 + localX * 16 * 16;
                    indices[(size_t)voxelIndex] = paletteIndex;
                }
            }
        }

        const std::string key = BuildSubchunkKey(chunkX, chunkZ, dim, subY);
        const std::string value = BuildSubchunkV9SingleLayer(subY, palette, indices, kPersistentBlockVersion);
        batch.Put(key, value);
    }

    // Heightmap / Data2D record.
    batch.Put(BuildChunkKey(chunkX, chunkZ, dim, 0x2d), BuildHeightmapData(groundY));

    // Chunk version record. Higher values indicate infinite-world style chunks.
    const unsigned char versionByte = 40;
    batch.Put(BuildChunkKey(chunkX, chunkZ, dim, 0x2c), std::string(1, (char)versionByte));

    // Finalized state. Keeping this non-zero avoids the engine treating the chunk as half-baked.
    std::string finalized;
    AppendLE32(finalized, 2);
    batch.Put(BuildChunkKey(chunkX, chunkZ, dim, 0x36), finalized);

    leveldb::Status s = fDB->Write(leveldb::WriteOptions(), &batch);
    if (!s.ok())
    {
        MCLog("Bedrock writer: failed writing flat test chunk");
        return false;
    }

    char buf[256];
    sprintf(buf,
            "Bedrock writer: wrote flat test chunk chunk=(%d,%d) dim=%d groundY=%d subYRange=%d..%d",
            chunkX, chunkZ, (int)dim, groundY, minSubY, maxSubY);
    MCLog(buf);
    return true;
}

bool MCBedrockWorld::ExportFlatTestWorld(const std::string& worldFolderPath,
                                         const std::string& worldName,
                                         int chunkX,
                                         int chunkZ,
                                         int groundY,
                                         int64_t seed)
{
    if (!CreateNewWorld(worldFolderPath, worldName, seed))
        return false;

    if (!WriteFlatTestChunk(chunkX, chunkZ, kDimensionOverworld, groundY))
        return false;

    CloseDatabase();
    return true;
}
