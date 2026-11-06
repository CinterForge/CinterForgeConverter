#pragma once

/*
 * Minimal hand-written LevelDB config for CinterForge's embedded build.
 *
 * Keep platform capability macros honest.  In particular, Darwin provides
 * F_FULLFSYNC through fcntl(), but fdatasync() is not available to the iOS
 * target.  Linux has fdatasync(), but not Apple's F_FULLFSYNC.
 */
#define LEVELDB_HAS_PORT_CONFIG_H 1

#if defined(_WIN32)

#define LEVELDB_PLATFORM_WINDOWS 1
#define HAVE_CRC32C 0
#define HAVE_SNAPPY 0
#define HAVE_ZSTD 0

#else

#define LEVELDB_PLATFORM_POSIX 1

#if defined(__APPLE__)
#define HAVE_FDATASYNC 0
#define HAVE_FULLFSYNC 1
#else
#define HAVE_FDATASYNC 1
#define HAVE_FULLFSYNC 0
#endif

#define HAVE_O_CLOEXEC 1
#define HAVE_CRC32C 0
#define HAVE_SNAPPY 0
#define HAVE_ZSTD 0

#endif
