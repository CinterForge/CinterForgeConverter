/* * -----------------------------------------------------------------------------
 * "THE BEER-WARE LICENSE" (Revision 42):
 * Lukas Niederbremer <webmaster@flippeh.de> and Clark Gaebel <cg.wowus.cg@gmail.com>
 * wrote this file. As long as you retain this notice you can do whatever you
 * want with this stuff. If we meet some day, and you think this stuff is worth
 * it, you can buy us a beer in return.
 * -----------------------------------------------------------------------------
 */

#ifndef MCNBTTypes_H
#define MCNBTTypes_H
typedef enum {
    NBT_OK   =  0, /* No error. */
    NBT_ERR  = -1, /* Generic error, most likely of the parsing variety. */
    NBT_EMEM = -2, /* Out of memory. */
    NBT_EIO  = -3, /* IO error. */
    NBT_EZ   = -4  /* Zlib compression/decompression error. */
} nbt_status;

typedef enum {
    TAG_INVALID    = 0,  /* tag_end, but we don't use it in the in-memory representation. */
    TAG_BYTE       = 1,  /* char, 8 bits, signed */
    TAG_SHORT      = 2,  /* short, 16 bits, signed */
    TAG_INT        = 3,  /* long, 32 bits, signed */
    TAG_LONG       = 4,  /* long long, 64 bits, signed */
    TAG_FLOAT      = 5,  /* float, 32 bits, signed */
    TAG_DOUBLE     = 6,  /* double, 64 bits, signed */
    TAG_BYTE_ARRAY = 7,  /* char *, 8 bits, unsigned, TAG_INT length */
    TAG_STRING     = 8,  /* char *, 8 bits, signed, TAG_SHORT length */
    TAG_LIST       = 9,  /* X *, X bits, TAG_INT length, no names inside */
    TAG_COMPOUND   = 10, /* nbt_tag * */
    TAG_INT_ARRAY  = 11,
    TAG_LONG_ARRAY  = 12

} nbt_type;

typedef enum {
    STRAT_GZIP=1,   /* Use a gzip header. Use this if you want your data to be
                     compressed like level.dat */

    STRAT_INFLATE /* Use a zlib header. Use this if you want your data to be
                     compressed like a chunk. */
} nbt_compression_strategy;



#endif

