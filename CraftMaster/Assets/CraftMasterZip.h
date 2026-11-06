//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//


#ifndef __MCZip__
#define __MCZip__

#include <sys/stat.h>
#include <vector>
#include <string>
#include "../libzip/lib/zip.h"

#  ifdef __cplusplus
extern "C" {
#  endif /* __cplusplus */

int MCUnzip(std::string zipPath, std::string unzipPath, std::string skipExtension);
int MCZip(std::string zipPath, std::vector<std::string> &zipFilePaths, std::string &rootPath);
int MCZipDirectory(std::string zipPath, std::string srcPath);

#  ifdef __cplusplus
}
#  endif /* __cplusplus */

#endif

