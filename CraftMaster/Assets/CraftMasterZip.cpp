/* Copyright (C) 2011 rocenting#gmail.com */
 

#include "CraftMaster/Assets/CraftMasterZip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#ifndef WIN32
#include <unistd.h>
#include <dirent.h>
#include <sys/resource.h>
#endif
#include <sys/stat.h>
#include <sys/types.h>
#include <limits.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/types.h>
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include <algorithm>
//#include "zip.h"

const char *prg;
 
static void safe_create_dir(const char *dir)
{
	MCCreateDirectory(dir);
}






int MCZipDirectory(std::string zipPath, std::string directoryPath)
{
    std::vector<std::string> filePaths;
    MCCCollectPathsFromDirectory(directoryPath, filePaths);
    if(filePaths.size())
    {
        MCZip(zipPath, filePaths, directoryPath);
    }
	return 0;
}

int MCZip(std::string zipPath, std::vector<std::string> &zipFilePaths, std::string &rootPath)
{

    int error = 0;
	ResolvePath(zipPath);
	ResolvePath(rootPath);

    struct zip *archive = zip_open(zipPath.c_str(), ZIP_CREATE, &error);
    if(!archive)
    {
        //cout << "could not open or create archive" << endl;
        return false;
    }

	size_t pathIndex = rootPath.length();

    for(size_t i = 0; i < zipFilePaths.size(); i++)
    {
        
        std::string filePath = zipFilePaths[i];
		ResolvePath(filePath);
        
        struct stat filestats;
        stat(filePath.c_str(), &filestats);
		size_t totalBytes = filestats.st_size;
        
		if(!totalBytes)
            continue;
        
        FILE *src = fopen(filePath.c_str(), "rb");
		if(!src)
			continue;
        
		char *data = new char[totalBytes+1];
		size_t bytesRead = fread(data, 1, totalBytes, src);
        
		fclose(src);
    
        zip_source *source = zip_source_buffer(archive, data, bytesRead, 0);
        if(source == NULL)
        {
            //cout << "failed to create source buffer. " << zip_strerror(archive) << endl;
            return false;
        }
        
        std::string file;
        
        if(rootPath == "")
        {
            file = filePath.substr(filePath.find_last_of("\\/")+1);
        }
        else
        {
            file = filePath.substr(pathIndex);
        }

        int index = (int)zip_file_add(archive, file.c_str(), source, ZIP_FL_OVERWRITE);
        if(index < 0)
        {
            //cout << "failed to add file to archive. " << zip_strerror(archive) << endl;
            return false;
        }
    }
    
    zip_close(archive);
    //zip_source_free(source);
    
    return true;
}

int MCUnzip(std::string zipPath, std::string unzipPath, std::string extensionToSkip)
{
    
    std::string wwwPath;
    if(zipPath[0] == '.')
    {
        GetCinterForgeDataPath(wwwPath);
        wwwPath += zipPath.substr(2);
        zipPath = wwwPath;
    }
    if(unzipPath[0] == '.')
    {
        GetCinterForgeDataPath(wwwPath);
        wwwPath += unzipPath.substr(2);
        unzipPath = wwwPath;
    }
	ResolvePath(zipPath);
	ResolvePath(unzipPath);
    struct zip *za;
    struct zip_file *zf;
    struct zip_stat sb;
    char buf[100];
    int err;
    int i, len;
    long long sum;
	char separatorChar = '/';
    safe_create_dir(unzipPath.c_str());
    std::string separator("/");
#if WIN32
	separatorChar = '\\';
	separator = "\\";
#endif
	if(unzipPath[unzipPath.size()-1]  != separatorChar)
		unzipPath += separator;
    
    if ((za = zip_open(zipPath.c_str(), 0, &err)) == NULL) {
        zip_error_to_str(buf, sizeof(buf), err, errno);
        fprintf(stderr, "%s: can't open zip archive : %s/n", prg,
            buf);
        return 1;
    }
	
	
	std::string zipFileName = zipPath.substr(0,zipPath.find_last_of("."));
	zipFileName = zipFileName.substr(zipPath.find_last_of(separatorChar)+1);
	
	int numEntries = (int)zip_get_num_entries(za, 0);
	int firstValidFile =0;
    for (i = 0; i < numEntries; i++) {
        if (zip_stat_index(za, i, 0, &sb) == 0) {
			
            std::string outputFileName(sb.name);
#if WIN32
			if (outputFileName[outputFileName.size() - 1] == '/')
				outputFileName[outputFileName.size() - 1] = '\\';
#else
			if (outputFileName[outputFileName.size() - 1] == '\\')
				outputFileName[outputFileName.size() - 1] = '/';
#endif
            std::string outputFilePath = unzipPath + outputFileName;
			
			size_t position = outputFilePath.find(zipFileName);
            if(i == firstValidFile && numEntries > 1 && position == std::string::npos)
            {
                std::string wrapperPath = unzipPath;

            #if WIN32
                const char sep = '\\';
            #else
                const char sep = '/';
            #endif

                if (!wrapperPath.empty() && wrapperPath.back() != sep)
                    wrapperPath += sep;

                wrapperPath += zipFileName;
                wrapperPath += sep;

                MCCreateDirectory(wrapperPath);

                outputFilePath = wrapperPath + outputFileName;
            }
			
            int isClassFile = -1;
            
            isClassFile = (int)outputFileName.find(extensionToSkip,0);
            len = (int)strlen(sb.name);
            

			ResolvePath(outputFilePath);
            std::string folderPath = outputFilePath.substr(0,outputFilePath.find_last_of(separator));
            MCCreateDirectory(folderPath);
            
            //printf("==================/n");
            //printf("Name: [%s], ", outputFilePath.c_str());
            //printf("Size: [%llu], ", sb.size);
            //printf("mtime: [%u]/n", (unsigned int)sb.mtime);
            
            if (outputFileName[len - 1] == separatorChar) {
                MCCreateDirectory(outputFilePath.c_str());
            } else {
                zf = zip_fopen_index(za, i, 0);
                if (!zf) {
                    fprintf(stderr, "boese, boese\n");
                    zip_close(za);
                    return 1;
                }
                FILE * fd = NULL;
                if(isClassFile == -1) {
                    fd = fopen(outputFilePath.c_str(), "wb");
                    if (!fd) {
                        char strerrbuf[256];
                        strerrbuf[0]=0;
#ifndef WIN32
                        strerror_r(errno, strerrbuf, 256);
#endif           
                        fprintf(stderr, "Error Creating File %s\n",strerrbuf);
                        zip_close(za);
                        return 1;
                    }
                }
                
                sum = 0;
                while (sum != (long long)sb.size) {
                    len = (int) zip_fread(zf, buf, 100);
                    if (len < 0) {
                        fprintf(stderr, "boese, boese\n");
                        zip_close(za);
                        return 1;
                    }
                    if(isClassFile == -1 && fd)
                        fwrite(buf, len, 1, fd);
                    sum += len;
                }
                if(isClassFile == -1 && fd)
                    fclose(fd);
                zip_fclose(zf);
            }
            
        } else {
            //printf("File[%s] Line[%d]/n", __FILE__, __LINE__);
        }
    }   
 
    if (zip_close(za) == -1) {
        fprintf(stderr, "%s: can't close zip archive/n", prg);
        return 1;
    }
    
    return 0;
}

