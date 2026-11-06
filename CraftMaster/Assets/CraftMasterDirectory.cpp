//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//
#include "steam/steam_api.h"

#if defined(__APPLE__) || defined(MACOSX)
#include <CoreFoundation/CoreFoundation.h>
#endif

#ifndef WIN32
#include <sys/time.h>
#include <unistd.h>
#include <pwd.h>
#else

#include <shlobj.h>   //for knownFolder
#include <winerror.h> //for HRESULT
#include <atlbase.h>  //for CComPtr
#include <intrin.h>

#include "CraftMaster/Core/CraftMasterConvertUTF.h"
#include <direct.h>
#endif

#include <filesystem>
#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Assets/CraftMasterDirectory.h"

#include <sys/types.h>
#include <dirent.h>

#define S_ISBLK(m) (((m) & S_IFMT) == S_IFBLK)   /* block special */
#define S_ISCHR(m) (((m) & S_IFMT) == S_IFCHR)   /* char special */
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)   /* directory */
#define S_ISFIFO(m) (((m) & S_IFMT) == S_IFIFO)  /* fifo or socket */
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)   /* regular file */
#define S_ISLNK(m) (((m) & S_IFMT) == S_IFLNK)   /* symbolic link */
#define S_ISSOCK(m) (((m) & S_IFMT) == S_IFSOCK) /* socket */

#include <stdio.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <stdexcept>

#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/rapidjson.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/document.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/filereadstream.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/reader.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/writer.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/prettywriter.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/stringbuffer.h"

#include <string.h>
#include <sys/types.h>
#include <algorithm> // std::sort, std::replace
#include <sstream>
#include <string>
#include <vector>
#include <unordered_set>
#include <stdexcept>
#include <iomanip>

#include "CraftMaster/Assets/CraftMasterImageLoader.h"
#include "CraftMaster/FormatSupport/minecraft/MCWorld.h"
#include "CraftMaster/FormatSupport/minecraft/MCSchematic.h"

#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/Assets/CraftMasterZip.h"
#include <algorithm>
#include <cstdio>

namespace
{

    static char MCNativePathSeparator()
    {
#if WIN32
        return '\\';
#else
        return '/';
#endif
    }

    static bool MCPathEndsWithSeparator(const std::string &path)
    {
        if (path.empty())
            return false;
        const char c = path[path.size() - 1];
        return c == '/' || c == '\\';
    }

    static bool MCIsJunkBedrockTemplateEntry(const std::string &pathOrName)
    {
        if (pathOrName.empty())
            return false;

        if (pathOrName == ".DS_Store" || pathOrName == "__MACOSX")
            return true;

        if (pathOrName.find("/__MACOSX/") != std::string::npos ||
            pathOrName.find("\\__MACOSX\\") != std::string::npos ||
            pathOrName.find("/.DS_Store") != std::string::npos ||
            pathOrName.find("\\.DS_Store") != std::string::npos)
            return true;

        return false;
    }

    static bool MCFolderLooksLikeBedrockWorldRoot(const std::string &folderPath)
    {
        return FileExists(MCJoinPath(folderPath, "level.dat")) &&
               FileExists(MCJoinPath(folderPath, "levelname.txt"));
    }

    static bool MCFindBedrockWorldRootRecursive(const std::string &folderPath,
                                                std::string &outWorldRoot,
                                                bool preferFolderWithDB)
    {
        if (!IsDirectory(folderPath))
            return false;

        if (MCFolderLooksLikeBedrockWorldRoot(folderPath))
        {
            const bool hasDB = IsDirectory(MCJoinPath(folderPath, "db"));
            if (!preferFolderWithDB || hasDB)
            {
                outWorldRoot = folderPath;
                return true;
            }
        }

        std::vector<std::string> children;
        GetDirectoryListing(folderPath, children, false);
        for (size_t i = 0; i < children.size(); ++i)
        {
            if (MCIsJunkBedrockTemplateEntry(children[i]))
                continue;

            const std::string childPath = MCJoinPath(folderPath, children[i]);
            if (MCFindBedrockWorldRootRecursive(childPath, outWorldRoot, preferFolderWithDB))
                return true;
        }

        return false;
    }

    static bool MCCopyIfExists(const std::string &srcPath, const std::string &dstPath)
    {
        if (!FileExists(srcPath))
            return true;
        return CopyFileOrDirectory(srcPath, dstPath, false, false);
    }
}

bool GetResourcesOverridePath(std::string &outPath)
{
    std::string www;
    GetCurrentWWWPath(www);

    std::string base = MCJoinPath(www, "../../Minecraft/Resources");
    std::string path = MCJoinPath(base, "ResourcesNew.json");
    ResolvePath(path);
    if (FileExists(path))
    {
        outPath = path;
        return true;
    }

    return false;
}
std::string MCJoinPath(const std::string &a, const std::string &b)
{
    if (a.empty())
        return b;
    if (b.empty())
        return a;

    if (MCPathEndsWithSeparator(a))
        return a + b;

    return a + MCNativePathSeparator() + b;
}

std::string MCParentPath(const std::string &path)
{
    if (path.empty())
        return std::string();

    std::string temp = path;
    while (!temp.empty() && (temp[temp.size() - 1] == '/' || temp[temp.size() - 1] == '\\'))
        temp.erase(temp.size() - 1);

    const size_t pos = temp.find_last_of("\\/");
    if (pos == std::string::npos)
        return std::string();

    return temp.substr(0, pos);
}

bool MCDeleteDirectoryContents(const std::string &folderPath)
{
    if (!IsDirectory(folderPath))
        return true;

    std::vector<std::string> entries;
    if (GetDirectoryListing(folderPath, entries, false) != 0)
        return false;

    for (size_t i = 0; i < entries.size(); ++i)
    {
        const std::string childPath = MCJoinPath(folderPath, entries[i]);
        if (!RemoveFileOrDirectory(childPath))
            return false;
    }

    return true;
}

bool MCFindBedrockWorldRoot(const std::string &searchRootPath, std::string &outWorldRootPath)
{
    outWorldRootPath.clear();

    std::vector<std::string> dirsToCheck;
    dirsToCheck.push_back(searchRootPath);

    for (size_t index = 0; index < dirsToCheck.size(); ++index)
    {
        const std::string currentDir = dirsToCheck[index];

        std::vector<std::string> entries;
        GetDirectoryListing(currentDir, entries, false);

        bool hasLevelDat = false;
        bool hasLevelName = false;

        for (size_t i = 0; i < entries.size(); ++i)
        {
            const std::string name = entries[i];

            if (name.empty())
                continue;

            // Ignore macOS junk / hidden entries
            if (name == "__MACOSX" || name == ".DS_Store" || name[0] == '.')
                continue;

            const std::string fullPath = MCJoinPath(currentDir, name);

            if (FileExists(fullPath))
            {
                if (name == "level.dat")
                    hasLevelDat = true;
                else if (name == "levelname.txt")
                    hasLevelName = true;
            }
        }

        // This is enough. Do NOT require db/ here.
        if (hasLevelDat && hasLevelName)
        {
            outWorldRootPath = currentDir;
            return true;
        }

        // Recurse into child directories
        for (size_t i = 0; i < entries.size(); ++i)
        {
            const std::string name = entries[i];

            if (name.empty())
                continue;

            if (name == "__MACOSX" || name == ".DS_Store" || name[0] == '.')
                continue;

            const std::string fullPath = MCJoinPath(currentDir, name);

            if (IsDirectory(fullPath))
                dirsToCheck.push_back(fullPath);
        }
    }

    return false;
}

bool MCPrepareBedrockTemplateWorld(const std::string &templateMCWorldPath,
                                   const std::string &outputWorldFolderPath,
                                   const std::string &outputWorldName,
                                   const std::string &logPath)
{
    const std::string extractFolderPath = outputWorldFolderPath + "_TemplateExtract";

    RemoveFileOrDirectory(extractFolderPath);
    RemoveFileOrDirectory(outputWorldFolderPath);

    std::string resolvedTemplatePath = templateMCWorldPath;
    ResolvePath(resolvedTemplatePath);

    MCLog("Bedrock template prepare: template path = " + resolvedTemplatePath, logPath);

    if (!FileExists(resolvedTemplatePath))
    {
        MCLog("Bedrock template prepare: template file does not exist.", logPath);
        return false;
    }

    MCCreateDirectory(extractFolderPath);

    const int unzipResult = MCUnzip(resolvedTemplatePath, extractFolderPath, "ALL");
    if (unzipResult != 0)
    {
        MCLog("Bedrock template prepare: unzip failed for " + resolvedTemplatePath, logPath);
        RemoveFileOrDirectory(extractFolderPath);
        return false;
    }

    std::string templateWorldRoot;
    if (!MCFindBedrockWorldRoot(extractFolderPath, templateWorldRoot))
    {
        std::vector<std::string> debugEntries;
        GetDirectoryListing(extractFolderPath, debugEntries, false);
        for (size_t i = 0; i < debugEntries.size(); ++i)
            MCLog("Bedrock template extract entry: " + debugEntries[i], logPath);

        MCLog("Bedrock template prepare: could not find template world root after unzip.", logPath);
        RemoveFileOrDirectory(extractFolderPath);
        return false;
    }

    MCLog("Bedrock template prepare: template world root = " + templateWorldRoot, logPath);

    RemoveFileOrDirectory(outputWorldFolderPath);
    MCCreateDirectory(outputWorldFolderPath);

    const std::string srcLevelDat = MCJoinPath(templateWorldRoot, "level.dat");
    const std::string srcLevelDatOld = MCJoinPath(templateWorldRoot, "level.dat_old");
    const std::string srcLevelName = MCJoinPath(templateWorldRoot, "levelname.txt");
    const std::string srcWorldIcon = MCJoinPath(templateWorldRoot, "world_icon.jpeg");

    const std::string dstLevelDat = MCJoinPath(outputWorldFolderPath, "level.dat");
    const std::string dstLevelDatOld = MCJoinPath(outputWorldFolderPath, "level.dat_old");
    const std::string dstLevelName = MCJoinPath(outputWorldFolderPath, "levelname.txt");
    const std::string dstWorldIcon = MCJoinPath(outputWorldFolderPath, "world_icon.jpeg");
    const std::string dstDB = MCJoinPath(outputWorldFolderPath, "db");

    if (!FileExists(srcLevelDat) || !FileExists(srcLevelName))
    {
        MCLog("Bedrock template prepare: template root missing level.dat or levelname.txt.", logPath);
        RemoveFileOrDirectory(extractFolderPath);
        RemoveFileOrDirectory(outputWorldFolderPath);
        return false;
    }

    if (!CopyFileOrDirectory(srcLevelDat, dstLevelDat, false, false))
    {
        MCLog("Bedrock template prepare: failed copying level.dat.", logPath);
        RemoveFileOrDirectory(extractFolderPath);
        RemoveFileOrDirectory(outputWorldFolderPath);
        return false;
    }

    if (FileExists(srcLevelDatOld))
    {
        if (!CopyFileOrDirectory(srcLevelDatOld, dstLevelDatOld, false, false))
        {
            MCLog("Bedrock template prepare: failed copying level.dat_old.", logPath);
            RemoveFileOrDirectory(extractFolderPath);
            RemoveFileOrDirectory(outputWorldFolderPath);
            return false;
        }
    }

    if (!CopyFileOrDirectory(srcLevelName, dstLevelName, false, false))
    {
        MCLog("Bedrock template prepare: failed copying levelname.txt.", logPath);
        RemoveFileOrDirectory(extractFolderPath);
        RemoveFileOrDirectory(outputWorldFolderPath);
        return false;
    }

    if (FileExists(srcWorldIcon))
    {
        if (!CopyFileOrDirectory(srcWorldIcon, dstWorldIcon, false, false))
        {
            MCLog("Bedrock template prepare: failed copying world_icon.jpeg.", logPath);
            RemoveFileOrDirectory(extractFolderPath);
            RemoveFileOrDirectory(outputWorldFolderPath);
            return false;
        }
    }

    RemoveFileOrDirectory(dstDB);
    MCCreateDirectory(dstDB);

    if (!outputWorldName.empty())
    {
        FILE *f = fopen(dstLevelName.c_str(), "wb");
        if (!f)
        {
            MCLog("Bedrock template prepare: failed rewriting levelname.txt.", logPath);
            RemoveFileOrDirectory(extractFolderPath);
            RemoveFileOrDirectory(outputWorldFolderPath);
            return false;
        }

        fwrite(outputWorldName.data(), 1, outputWorldName.size(), f);
        fclose(f);
    }

    RemoveFileOrDirectory(extractFolderPath);

    MCLog("Bedrock template prepare: clean staging folder created at " + outputWorldFolderPath, logPath);
    return true;
}

bool MCCollectBedrockWorldPackageFiles(const std::string &worldFolderPath,
                                       std::vector<std::string> &outFilePaths)
{
    outFilePaths.clear();

    const std::string levelDat = MCJoinPath(worldFolderPath, "level.dat");
    const std::string levelDatOld = MCJoinPath(worldFolderPath, "level.dat_old");
    const std::string levelName = MCJoinPath(worldFolderPath, "levelname.txt");
    const std::string worldIcon = MCJoinPath(worldFolderPath, "world_icon.jpeg");
    const std::string dbPath = MCJoinPath(worldFolderPath, "db");

    if (!FileExists(levelDat) || !FileExists(levelName) || !IsDirectory(dbPath))
        return false;

    outFilePaths.push_back(levelDat);
    if (FileExists(levelDatOld))
        outFilePaths.push_back(levelDatOld);
    outFilePaths.push_back(levelName);
    if (FileExists(worldIcon))
        outFilePaths.push_back(worldIcon);

    std::vector<std::string> dbFiles;
    MCCCollectPathsFromDirectory(dbPath, dbFiles);
    for (size_t i = 0; i < dbFiles.size(); ++i)
    {
        if (MCIsJunkBedrockTemplateEntry(dbFiles[i]))
            continue;
        outFilePaths.push_back(dbFiles[i]);
    }

    std::sort(outFilePaths.begin(), outFilePaths.end());
    return true;
}

std::string MCMakeBedrockExportWorldPath(const std::string &mapPathPartial,
                                         const std::string &worldFolderName,
                                         MCDimension dim)
{
    std::string dimensionName;
    GetDimensionName(dim, dimensionName);

    const std::string worldMapPath = mapPathPartial + " World Map.png";
    const std::string outputFolder = MCParentPath(worldMapPath);
    return MCJoinPath(outputFolder, worldFolderName + " Bedrock Export " + dimensionName);
}

std::string MCMakeBedrockExportMCWorldPath(const std::string &bedrockWorldFolderPath)
{
    return bedrockWorldFolderPath + ".mcworld";
}

void OpenFinderWindow(std::string path)
{
    ResolvePath(path);
#if WIN32
    std::string openString = "explorer \"" + path + "\"";
#else
    std::string openString = "open \"" + path + "\"";
#endif

#if !defined(CINTERFORGE_FULL_APP)
    system(openString.c_str());
#endif
}

#if WIN32
static bool Utf16ToUtf8Buf(const wchar_t *ws, char *out, int outBytes)
{
    if (!ws || !out || outBytes <= 0)
        return false;
    out[0] = 0;

    int needed = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 0)
        return false;
    if (needed > outBytes)
        return false; // would truncate

    int written = WideCharToMultiByte(CP_UTF8, 0, ws, -1, out, outBytes, nullptr, nullptr);
    return written > 0;
}
#endif

void GetUserFolderPath(std::string &userPath)
{
#if WIN32
    wchar_t szPath[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_MYDOCUMENTS, NULL, 0, szPath)))
    {
        char charStringTemp[4096];
        if (Utf16ToUtf8Buf(szPath, charStringTemp, (int)sizeof(charStringTemp)))
            userPath = std::string(charStringTemp) + "\\";
    }

#else
    const struct passwd *account = getpwuid(geteuid());
    if (account == nullptr || account->pw_dir == nullptr || account->pw_dir[0] == '\0')
    {
        throw std::runtime_error("Unable to resolve the current user's home directory");
    }

    userPath = account->pw_dir;
    if (userPath.back() != '/')
    {
        userPath += '/';
    }
#endif
}

void GetDocumentFolderPath(std::string &docPath)
{
#if WIN32
    wchar_t szPath[MAX_PATH];
    // Get path for each computer, non-user specific and non-roaming data.
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_MYDOCUMENTS, NULL, 0, szPath)))
    {
        char charStringTemp[4096];
        if (Utf16ToUtf8Buf(szPath, charStringTemp, (int)sizeof(charStringTemp)))
            docPath = std::string(charStringTemp) + "\\";
    }
#else
    GetUserFolderPath(docPath);
    docPath += "Documents/";
#endif
}

void GetCinterForgeDataPath(std::string &docPath)
{
    // Product/runtime data lives in the same install-storage root as Cards,
    // Models, Packs, Templates, Registry, CraftMaster, and Progress.  Do not
    // write runtime state to the old user Application Support/CinterForge tree.
    GetCinterForgeInstallPath(docPath);
}

static bool CinterForgePathContains(const std::string &path, const std::string &needle)
{
    return path.find(needle) != std::string::npos;
}

static std::string CinterForgeEnsureTrailingSeparator(const std::filesystem::path &path)
{
#if WIN32
    const std::string separator = "\\";
#else
    const std::string separator = "/";
#endif
    std::string out = path.string();
    if (!out.empty() && out.back() != separator[0])
        out += separator;
    return out;
}

static bool CinterForgeIsDirectoryPath(const std::filesystem::path &path)
{
    std::error_code ec;
    return std::filesystem::is_directory(path, ec);
}

static bool CinterForgeFindSourceCheckoutRootFromPath(const std::filesystem::path &startPath, std::filesystem::path &outCinterForgeRoot)
{
    std::error_code ec;
    std::filesystem::path cursor = std::filesystem::absolute(startPath, ec);
    if (ec)
        cursor = startPath;
    if (!cursor.empty() && !CinterForgeIsDirectoryPath(cursor))
        cursor = cursor.parent_path();

    for (;;)
    {
        if (cursor.empty())
            break;
        // Public source and private Desktop are independent sibling checkouts.
        // A debug session uses only the common parent to resolve authored
        // plugin sources, WebApp products and the one generated Builds tree.
        const std::filesystem::path desktop = cursor / "CinterForgeDesktop" / "Cinter";
        const std::filesystem::path plugins = cursor / "CinterForgePlugins" / "Assistants";
        std::error_code fileEc;
        if (std::filesystem::is_regular_file(desktop, fileEc) && CinterForgeIsDirectoryPath(plugins))
        {
            outCinterForgeRoot = cursor;
            return true;
        }
        const std::filesystem::path parent = cursor.parent_path();
        if (parent == cursor)
            break;
        cursor = parent;
    }

    return false;
}

static bool CinterForgeFindSourceCheckoutRoot(std::filesystem::path &outCinterForgeRoot)
{
    std::string resourcesPathString;
    GetCurrentAppResourcesPath(resourcesPathString);
    if (CinterForgeFindSourceCheckoutRootFromPath(std::filesystem::path(resourcesPathString), outCinterForgeRoot))
        return true;
    return false;
}

static std::filesystem::path CinterForgeBundledResourceRootPath()
{
    std::string resourcesPathString;
    GetCurrentAppResourcesPath(resourcesPathString);
    std::filesystem::path resourceRoot(resourcesPathString);
#if WIN32
    // On Windows GetCurrentAppResourcesPath historically returns the exe path.
    // Bundled app resources live beside the exe, so normalize file -> parent.
    std::error_code ec;
    if (!resourceRoot.empty() && !std::filesystem::is_directory(resourceRoot, ec))
        resourceRoot = resourceRoot.parent_path();
#endif
    return resourceRoot;
}

static bool CinterForgeIsDebugStorageMode()
{
#ifdef _DEBUG
    return true;
#else
    return false;
#endif
}

static bool CinterForgeLooksLikeInnerStorageRoot(const std::filesystem::path &path)
{
    if (path.empty())
        return false;

    // Defensive: if somebody supplied/Steam returned the already-inner path, it
    // is usually .../CinterForge/CinterForge. Do not append CinterForge again,
    // even before the folder has been created.
    std::string leaf = path.filename().string();
    std::string parent = path.parent_path().filename().string();
    if (leaf == "CinterForge" && parent == "CinterForge")
        return true;

    std::error_code ec;
    if (!std::filesystem::is_directory(path, ec))
        return false;

    // The inner runtime storage root is where mutable app data lives:
    //   <install>/CinterForge/DLC
    //   <install>/CinterForge/Progress
    // Source/Debug uses Builds instead and does not reach this Release helper.
    if (std::filesystem::is_directory(path / "DLC", ec) ||
        std::filesystem::is_directory(path / "Progress", ec) ||
        std::filesystem::is_directory(path / "DeletedDLCs", ec))
        return true;

    return false;
}

static std::filesystem::path CinterForgeStorageRootFromSteamInstallDir(const std::filesystem::path &steamInstallDir)
{
    // Steam's app install dir is normally the outer product folder:
    //   .../steamapps/common/CinterForge
    // Runtime mutable product data lives in the inner CinterForge folder:
    //   .../steamapps/common/CinterForge/CinterForge
    //
    // Some local Release/Steam test launches can hand us the inner folder
    // already. Appending again produces .../CinterForge/CinterForge/CinterForge,
    // which makes Python look at an empty Progress/jobs tree and wrong DLC path.
    if (CinterForgeLooksLikeInnerStorageRoot(steamInstallDir))
        return steamInstallDir;
    return steamInstallDir / "CinterForge";
}

static bool CinterForgeGetEnvPath(const char *name, std::filesystem::path &outPath)
{
    const char *value = getenv(name);
    if (!value || !value[0])
        return false;
    outPath = std::filesystem::path(value);
    return true;
}

static bool CinterForgeGetSteamAppInstallDirPath(std::filesystem::path &outInstallDir)
{

#if !CINTERFORGE_FULL_APP
    if (!SteamApps())
        return false;

    AppId_t appId = 4032160;
    if (SteamUtils())
    {
        AppId_t currentAppId = SteamUtils()->GetAppID();
        if (currentAppId != 0)
            appId = currentAppId;
    }

    char folder[4096] = {0};
    const uint32 copied = SteamApps()->GetAppInstallDir(appId, folder, sizeof(folder));
    if (copied == 0 || folder[0] == 0)
        return false;

    outInstallDir = std::filesystem::path(folder);
#endif
    return true;
}

#if defined(__APPLE__) || defined(MACOSX)
static bool CinterForgeGetMacBundleInstallDir(std::filesystem::path &outInstallDir)
{
    CFBundleRef bundle = CFBundleGetMainBundle();
    if (!bundle)
        return false;

    CFURLRef bundleUrl = CFBundleCopyBundleURL(bundle);
    if (!bundleUrl)
        return false;

    CFStringRef bundlePathRef = CFURLCopyFileSystemPath(bundleUrl, kCFURLPOSIXPathStyle);
    CFRelease(bundleUrl);
    if (!bundlePathRef)
        return false;

    char bundlePath[4096] = {0};
    const Boolean converted = CFStringGetCString(
        bundlePathRef,
        bundlePath,
        sizeof(bundlePath),
        kCFStringEncodingUTF8);
    CFRelease(bundlePathRef);
    if (!converted || bundlePath[0] == 0)
        return false;

    // Steam installs the bundle and mutable product folders as siblings:
    //   <Steam library>/steamapps/common/CinterForge/CinterForge.app
    //   <Steam library>/steamapps/common/CinterForge/CinterForge
    //   <Steam library>/steamapps/common/CinterForge/Cards
    // Derive the outer install directory from the running bundle itself so the
    // result is independent of the Steam library volume or mount point.
    outInstallDir = std::filesystem::path(bundlePath).parent_path();
    return !outInstallDir.empty();
}
#endif

bool GetCinterForgeSteamAppInstallRoot(std::string &installRoot)
{
    std::filesystem::path installDir;
#if defined(__APPLE__) || defined(MACOSX)
    // Release-in-tree should use the real installed Steam app directory when
    // Steam can provide it. Installed production on an alternate volume can
    // still recover deterministically from the running bundle location when
    // the Steam lookup is unavailable.
    if (!CinterForgeGetSteamAppInstallDirPath(installDir) &&
        !CinterForgeGetMacBundleInstallDir(installDir))
        return false;
#else
    if (!CinterForgeGetSteamAppInstallDirPath(installDir))
        return false;
#endif
    installRoot = CinterForgeEnsureTrailingSeparator(installDir);
    return true;
}

static bool CinterForgeGetReleaseStorageRoot(std::filesystem::path &outStorageRoot, std::string *outReason = nullptr)
{
    // Release uses only the Steam app install directory, even when launched
    // from Xcode/DerivedData. Never infer storage from the running bundle.
    std::filesystem::path steamInstallDir;
    if (!CinterForgeGetSteamAppInstallDirPath(steamInstallDir))
    {
        if (outReason)
            *outReason = "SteamApps()->GetAppInstallDir did not return the CinterForge installation";
        return false;
    }

    outStorageRoot = CinterForgeStorageRootFromSteamInstallDir(steamInstallDir);
    if (outReason)
        *outReason = "SteamApps()->GetAppInstallDir";
    return true;
}

static void CinterForgeSetNativeStorageEnvironment(const std::filesystem::path &storageRoot, const std::filesystem::path &steamInstallDir = std::filesystem::path())
{
    const std::string mode = CinterForgeIsDebugStorageMode() ? "Debug" : "Release";
    const std::string storage = storageRoot.string();
    const std::string steamInstall = steamInstallDir.empty() ? std::string() : steamInstallDir.string();
#ifdef WIN32
    SetEnvironmentVariableA("CINTERFORGE_BUILD_MODE", mode.c_str());
    SetEnvironmentVariableA("CINTERFORGE_INSTALL_STORAGE_ROOT", storage.c_str());
    if (!steamInstall.empty())
        SetEnvironmentVariableA("CINTERFORGE_STEAM_APP_INSTALL_DIR", steamInstall.c_str());
#else
    setenv("CINTERFORGE_BUILD_MODE", mode.c_str(), 1);
    setenv("CINTERFORGE_INSTALL_STORAGE_ROOT", storage.c_str(), 1);
    if (!steamInstall.empty())
        setenv("CINTERFORGE_STEAM_APP_INSTALL_DIR", steamInstall.c_str(), 1);
#endif
}

static bool CinterForgeFindInstalledDlcTemplatesPath(std::filesystem::path &outTemplatesPath)
{
    std::filesystem::path storageRoot;
    if (CinterForgeIsDebugStorageMode())
    {
        // The native storage authority already resolves the external Builds
        // directory; template consumers must not independently locate it.
        std::string installPath;
        GetCinterForgeInstallPath(installPath);
        storageRoot = std::filesystem::path(installPath);
    }
    else
    {
        std::string reason;
        if (!CinterForgeGetReleaseStorageRoot(storageRoot, &reason))
        {
            fprintf(stderr, "[CinterForgeStorage][FATAL] Release could not resolve Steam storage root for DLC templates: %s\n", reason.c_str());
            return false;
        }
    }

    std::filesystem::path candidate = storageRoot / "DLC" / "PlugIns" / "Templates";
    if (CinterForgeIsDirectoryPath(candidate))
    {
        outTemplatesPath = candidate;
        return true;
    }
    return false;
}

static void CinterForgeGetTemplatesRuntimePath(std::string &templatesPath)
{
    // Debug always uses canonical SVG templates. An installed DLC mirror must
    // never shadow Git-authored templates during development.
    if (CinterForgeIsDebugStorageMode())
    {
        // Canonical authored SVG templates live in the external Builds tree.
        // Do not use the removed Builds/Output/Templates staging layout.
        std::filesystem::path sourceRoot;
        if (!CinterForgeFindSourceCheckoutRoot(sourceRoot))
            throw std::runtime_error("[CinterForgeStorage][FATAL] Debug source checkout missing for SVG templates");
        const std::filesystem::path svgTemplates =
            sourceRoot / "Builds" / "Templates" / "SVG";
        if (!CinterForgeIsDirectoryPath(svgTemplates))
        {
            const std::string message =
                "[CinterForgeStorage][FATAL] Debug SVG templates missing: " +
                svgTemplates.string();
            fprintf(stderr, "%s\n", message.c_str());
            throw std::runtime_error(message);
        }
        templatesPath = CinterForgeEnsureTrailingSeparator(svgTemplates);
        return;
    }

    std::filesystem::path installedTemplatesPath;
    if (CinterForgeFindInstalledDlcTemplatesPath(installedTemplatesPath))
    {
        templatesPath = CinterForgeEnsureTrailingSeparator(installedTemplatesPath);
        return;
    }

    // Release is Production.  Do not fall back to source templates when DLC has
    // not materialized PlugIns/Templates.  Built-in immutable app resources are
    // still allowed as a last resort so the app can boot and log the missing
    // install-state clearly.
    templatesPath = CinterForgeEnsureTrailingSeparator(CinterForgeBundledResourceRootPath() / "Templates");
}

static void CinterForgeStorageFatal(const std::string &message)
{
    fprintf(stderr, "%s\n", message.c_str());
}

void GetCinterForgeInstallPath(std::string &installPath)
{
    static std::string cachedInstallPath;
    if (!cachedInstallPath.empty())
    {
        installPath = cachedInstallPath;
        return;
    }

    std::string resourcesPath;
    GetCurrentAppResourcesPath(resourcesPath);

    std::filesystem::path storageRoot;
    std::string reason;
    if (!CinterForgeGetReleaseStorageRoot(storageRoot, &reason))
    {
        const std::string msg = std::string("[CinterForgeStorage][FATAL] Debug/Release could not resolve install storage root. ") + reason +
                                "; resourcesPath=" + resourcesPath;
        CinterForgeStorageFatal(msg);
        throw std::runtime_error(msg);
    }

    std::filesystem::path steamInstallDir;
    CinterForgeGetSteamAppInstallDirPath(steamInstallDir);
    CinterForgeSetNativeStorageEnvironment(storageRoot, steamInstallDir);

    cachedInstallPath = CinterForgeEnsureTrailingSeparator(storageRoot);
    installPath = cachedInstallPath;
    fprintf(stderr, "[CinterForgeStorage] build mode: %s\n", CinterForgeIsDebugStorageMode() ? "Debug" : "Release/Production");
    fprintf(stderr, "[CinterForgeStorage] app bundle resources root: %s\n", CinterForgeBundledResourceRootPath().string().c_str());
    if (!steamInstallDir.empty())
        fprintf(stderr, "[CinterForgeStorage] Steam app install dir: %s\n", steamInstallDir.string().c_str());
    fprintf(stderr, "[CinterForgeStorage] active storage root: %s (%s)\n", cachedInstallPath.c_str(), reason.c_str());
    fprintf(stderr, "[CinterForgeStorage] DLC Models root: %s\n", (storageRoot / "DLC" / "Models").string().c_str());
    fprintf(stderr, "[CinterForgeStorage] DLC PlugIns root: %s\n", (storageRoot / "DLC" / "PlugIns").string().c_str());
}

bool CinterForgeIsDebugBuildStorageMode()
{
    return CinterForgeIsDebugStorageMode();
}

static std::string CinterForgeJsonString(const std::string &value)
{
    std::string out;
    out.reserve(value.size() + 2);
    out += '"';
    for (char ch : value)
    {
        switch (ch)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(ch) < 0x20)
            {
                char buf[7];
                snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(ch));
                out += buf;
            }
            else
            {
                out += ch;
            }
        }
    }
    out += '"';
    return out;
}

static bool CinterForgePathHasPayload(const std::filesystem::path &path)
{
    std::error_code ec;
    if (std::filesystem::is_regular_file(path, ec))
        return path.filename().string() != ".DS_Store";
    if (!std::filesystem::is_directory(path, ec))
        return false;

    for (std::filesystem::recursive_directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec))
    {
        if (!it->is_regular_file(ec))
            continue;
        const std::string name = it->path().filename().string();
        if (name == ".DS_Store")
            continue;
        if (name.size() >= 4 && (name.rfind(".tmp") == name.size() - 4 || name.rfind(".bak") == name.size() - 4))
            continue;
        return true;
    }
    return false;
}

void GetCinterForgeDlcModelsPath(std::string &modelsPath)
{
    std::string installPath;
    GetCinterForgeInstallPath(installPath);
    std::filesystem::path root = std::filesystem::path(installPath) / "DLC" / "Models";
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    modelsPath = CinterForgeEnsureTrailingSeparator(root);
}

void GetCinterForgeDeletedDlcModelsPath(std::string &deletedModelsPath)
{
    std::string installPath;
    GetCinterForgeInstallPath(installPath);
    std::filesystem::path root = std::filesystem::path(installPath) / "Intermediates" / "DeletedDLCs" / "Models";
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    deletedModelsPath = CinterForgeEnsureTrailingSeparator(root);
}

static std::string CinterForgeSanitizeDlcFolderName(const std::string &rawName)
{
    std::string clean = rawName;
    for (char &ch : clean)
    {
        if (ch == '\\')
            ch = '/';
    }
    while (!clean.empty() && clean.front() == '/')
        clean.erase(clean.begin());
    while (!clean.empty() && clean.back() == '/')
        clean.pop_back();
    const std::string prefix = "DLC/Models/";
    if (clean.rfind(prefix, 0) == 0)
        clean = clean.substr(prefix.size());
    const std::string buildsPrefix = "Builds/DLC/Models/";
    if (clean.rfind(buildsPrefix, 0) == 0)
        clean = clean.substr(buildsPrefix.size());
    if (clean.find("..") != std::string::npos || clean.empty())
        return std::string();
    return clean;
}

static std::filesystem::path CinterForgeDebugLiveDlcPath(const std::string &folderName)
{
    std::string modelsRoot;
    GetCinterForgeDlcModelsPath(modelsRoot);
    return std::filesystem::path(modelsRoot) / CinterForgeSanitizeDlcFolderName(folderName);
}

static std::filesystem::path CinterForgeDebugDeletedDlcPath(const std::string &folderName)
{
    std::string deletedRoot;
    GetCinterForgeDeletedDlcModelsPath(deletedRoot);
    return std::filesystem::path(deletedRoot) / CinterForgeSanitizeDlcFolderName(folderName);
}

static std::string CinterForgeDebugDlcStatusJson(const std::string &appId, const std::string &folderName, const std::string &action, bool ok, const std::string &error = std::string())
{
    const std::string cleanFolder = CinterForgeSanitizeDlcFolderName(folderName);
    const std::filesystem::path livePath = cleanFolder.empty() ? std::filesystem::path() : CinterForgeDebugLiveDlcPath(cleanFolder);
    const std::filesystem::path deletedPath = cleanFolder.empty() ? std::filesystem::path() : CinterForgeDebugDeletedDlcPath(cleanFolder);
    const bool installed = !cleanFolder.empty() && CinterForgePathHasPayload(livePath);
    const bool deleted = !cleanFolder.empty() && CinterForgePathHasPayload(deletedPath);
    // Debug DLC management is deliberately disk-only.  Do not ask Steam here:
    // Debug simulates install/uninstall by moving model folders between
    // DLC/Models and Intermediates/DeletedDLCs, and status is the current disk
    // scan result.  Release/Production Steam ownership is handled by the native
    // bridge, not by these Debug helpers.  Debug never reports Buy: developers
    // are always allowed to restore/copy a local payload and rescan.
    const bool owned = true;
    const bool forSale = false;
    const bool installable = installed || deleted;
    const char *state = installed ? "installed" : (deleted ? "available" : "unavailable");

    return std::string("{\"ok\":") + (ok ? "true" : "false") +
           ",\"mode\":\"debug-disk\"" +
           ",\"action\":" + CinterForgeJsonString(action) +
           ",\"appId\":" + CinterForgeJsonString(appId) +
           ",\"app_id\":" + CinterForgeJsonString(appId) +
           ",\"models_folder_name\":" + CinterForgeJsonString(cleanFolder) +
           ",\"installed\":" + (installed ? "true" : "false") +
           ",\"isInstalled\":" + (installed ? "true" : "false") +
           ",\"owned\":" + (owned ? "true" : "false") +
           ",\"isOwned\":" + (owned ? "true" : "false") +
           ",\"for_sale\":" + (forSale ? "true" : "false") +
           ",\"forSale\":" + (forSale ? "true" : "false") +
           ",\"installable\":" + (installable ? "true" : "false") +
           ",\"state\":" + CinterForgeJsonString(state) +
           ",\"deleted_available\":" + (deleted ? "true" : "false") +
           ",\"live_path\":" + CinterForgeJsonString(livePath.string()) +
           ",\"deleted_path\":" + CinterForgeJsonString(deletedPath.string()) +
           (error.empty() ? std::string() : std::string(",\"error\":") + CinterForgeJsonString(error)) +
           "}";
}

bool CinterForgeDebugDlcStatus(const std::string &appId, const std::string &modelsFolderName, std::string &outJson)
{
    outJson = CinterForgeDebugDlcStatusJson(appId, modelsFolderName, "status", !CinterForgeSanitizeDlcFolderName(modelsFolderName).empty(),
                                            CinterForgeSanitizeDlcFolderName(modelsFolderName).empty() ? "Missing DLC models folder name." : std::string());
    return CinterForgeSanitizeDlcFolderName(modelsFolderName).empty() == false;
}

bool CinterForgeDebugInstallDlc(const std::string &appId, const std::string &modelsFolderName, std::string &outJson)
{
    const std::string cleanFolder = CinterForgeSanitizeDlcFolderName(modelsFolderName);
    if (cleanFolder.empty())
    {
        outJson = CinterForgeDebugDlcStatusJson(appId, modelsFolderName, "install", false, "Missing DLC models folder name.");
        return false;
    }

    std::filesystem::path livePath = CinterForgeDebugLiveDlcPath(cleanFolder);
    std::filesystem::path deletedPath = CinterForgeDebugDeletedDlcPath(cleanFolder);
    std::error_code ec;
    if (CinterForgePathHasPayload(livePath))
    {
        outJson = CinterForgeDebugDlcStatusJson(appId, cleanFolder, "install", true);
        return true;
    }
    if (!CinterForgePathHasPayload(deletedPath))
    {
        // Debug install is a deterministic restore operation.  Reporting success
        // without a live or quarantined payload leaves the UI polling forever for
        // a state that cannot become installed.  A developer may copy/build the
        // payload into DLC/Models and rescan, but Install itself must fail loudly.
        outJson = CinterForgeDebugDlcStatusJson(appId, cleanFolder, "install", false,
                                                "No local DLC payload is available to install. Run the DLC build/copy step, then rescan.");
        return false;
    }
    std::filesystem::create_directories(livePath.parent_path(), ec);
    ec.clear();
    std::filesystem::rename(deletedPath, livePath, ec);
    if (ec)
    {
        outJson = CinterForgeDebugDlcStatusJson(appId, cleanFolder, "install", false, ec.message());
        return false;
    }
    outJson = CinterForgeDebugDlcStatusJson(appId, cleanFolder, "install", true);
    return true;
}

bool CinterForgeDebugUninstallDlc(const std::string &appId, const std::string &modelsFolderName, std::string &outJson)
{
    const std::string cleanFolder = CinterForgeSanitizeDlcFolderName(modelsFolderName);
    if (cleanFolder.empty())
    {
        outJson = CinterForgeDebugDlcStatusJson(appId, modelsFolderName, "uninstall", false, "Missing DLC models folder name.");
        return false;
    }

    std::filesystem::path livePath = CinterForgeDebugLiveDlcPath(cleanFolder);
    std::filesystem::path deletedPath = CinterForgeDebugDeletedDlcPath(cleanFolder);
    std::error_code ec;
    if (!CinterForgePathHasPayload(livePath))
    {
        outJson = CinterForgeDebugDlcStatusJson(appId, cleanFolder, "uninstall", true);
        return true;
    }
    std::filesystem::create_directories(deletedPath.parent_path(), ec);
    if (CinterForgePathHasPayload(deletedPath))
    {
        ec.clear();
        std::filesystem::remove_all(deletedPath, ec);
        if (ec)
        {
            outJson = CinterForgeDebugDlcStatusJson(appId, cleanFolder, "uninstall", false, ec.message());
            return false;
        }
    }
    ec.clear();
    std::filesystem::rename(livePath, deletedPath, ec);
    if (ec)
    {
        outJson = CinterForgeDebugDlcStatusJson(appId, cleanFolder, "uninstall", false, ec.message());
        return false;
    }
    outJson = CinterForgeDebugDlcStatusJson(appId, cleanFolder, "uninstall", true);
    return true;
}

static bool CinterForgeGetStringMemberOptional(const rapidjson::Document &d, const char *name, std::string &out)
{
    if (!d.IsObject() || !d.HasMember(name))
        return false;
    const rapidjson::Value &value = d[name];
    if (value.IsString())
    {
        out = value.GetString();
        return true;
    }
    if (value.IsInt64())
    {
        out = std::to_string(value.GetInt64());
        return true;
    }
    if (value.IsUint64())
    {
        out = std::to_string(value.GetUint64());
        return true;
    }
    return false;
}

static AppId_t CinterForgeGetDlcAppIdMember(const rapidjson::Document &d, std::string &outText)
{
    outText.clear();
    if (!CinterForgeGetStringMemberOptional(d, "appId", outText))
        CinterForgeGetStringMemberOptional(d, "app_id", outText);
    if (outText.empty())
        return 0;
    char *end = nullptr;
    unsigned long parsed = std::strtoul(outText.c_str(), &end, 10);
    if (!end || *end != '\0' || parsed == 0)
        return 0;
    return static_cast<AppId_t>(parsed);
}

static std::string CinterForgeGetDlcModelsFolderMember(const rapidjson::Document &d)
{
    std::string text;
    if (CinterForgeGetStringMemberOptional(d, "modelsFolderName", text) ||
        CinterForgeGetStringMemberOptional(d, "models_folder_name", text) ||
        CinterForgeGetStringMemberOptional(d, "modelsFolder", text) ||
        CinterForgeGetStringMemberOptional(d, "models_folder", text) ||
        CinterForgeGetStringMemberOptional(d, "expectedInstallPath", text) ||
        CinterForgeGetStringMemberOptional(d, "expected_install_path", text))
        return text;
    return std::string();
}

static std::string CinterForgeDlcEnvelopeJson(const std::string &type, const std::string &requestId, bool ok, const std::string &resultJson, const std::string &error = std::string())
{
    return std::string("{\"t\":") + CinterForgeJsonString(type) +
           ",\"id\":" + CinterForgeJsonString(requestId) +
           ",\"phase\":\"done\",\"ok\":" + (ok ? "true" : "false") +
           (resultJson.empty() ? std::string() : std::string(",\"result\":") + resultJson) +
           (error.empty() ? std::string() : std::string(",\"error\":") + CinterForgeJsonString(error)) +
           "}";
}

static bool CinterForgeReleaseLocalDlcPayloadState(const std::string &modelsFolderName, std::filesystem::path &outLivePath, bool &outHasPayload)
{
    const std::string cleanFolder = CinterForgeSanitizeDlcFolderName(modelsFolderName);
    outLivePath.clear();
    outHasPayload = false;
    if (cleanFolder.empty())
        return false;

    // Release/Production uses the same active storage root resolver as Debug.
    // For user-facing DLC availability the local payload is the source of truth
    // once a models folder is known: Steam can accept InstallDLC/UninstallDLC
    // and then take a long time to settle BIsDlcInstalled().  The app should be
    // immediately usable from the live DLC scan path, and repeated
    // install/uninstall clicks in one session must never depend on delayed
    // Steam bookkeeping.
    outLivePath = CinterForgeDebugLiveDlcPath(cleanFolder);
    outHasPayload = CinterForgePathHasPayload(outLivePath);
    return true;
}

static void CinterForgeReleaseCleanupQuarantinedDlcPayload(const std::string &appIdText, const std::string &modelsFolderName, bool steamInstalled)
{
    const std::string cleanFolder = CinterForgeSanitizeDlcFolderName(modelsFolderName);
    if (cleanFolder.empty())
        return;

    const std::filesystem::path livePath = CinterForgeDebugLiveDlcPath(cleanFolder);
    const std::filesystem::path deletedPath = CinterForgeDebugDeletedDlcPath(cleanFolder);
    if (!CinterForgePathHasPayload(deletedPath))
        return;

    // If the payload is live again, the quarantine is stale.  If Steam has now
    // settled to uninstalled and the payload is not live, the quarantine has
    // served its fast-reinstall purpose and should be removed so disk usage does
    // not grow over time.  While Steam still reports installed and the live
    // payload is absent, keep the quarantine as the quick recovery source for a
    // user who immediately clicks Install again.
    const bool livePayloadPresent = CinterForgePathHasPayload(livePath);
    if (!livePayloadPresent && steamInstalled)
        return;

    std::error_code ec;
    const uintmax_t removed = std::filesystem::remove_all(deletedPath, ec);
    if (ec)
    {
        fprintf(stderr, "[CinterForgeDLC][WARN] release quarantine cleanup app_id=%s folder='%s' failed: %s path=%s\n",
                appIdText.c_str(), cleanFolder.c_str(), ec.message().c_str(), deletedPath.string().c_str());
        return;
    }

    fprintf(stderr, "[CinterForgeDLC] release quarantine cleanup app_id=%s folder='%s' removed=%llu reason=%s path=%s\n",
            appIdText.c_str(), cleanFolder.c_str(), static_cast<unsigned long long>(removed),
            livePayloadPresent ? "payload_live" : "steam_uninstalled", deletedPath.string().c_str());
}

static bool CinterForgeReleaseRestoreQuarantinedDlcPayload(const std::string &appIdText, const std::string &modelsFolderName, bool &outRestored, std::string &outError)
{
    outRestored = false;
    outError.clear();
    const std::string cleanFolder = CinterForgeSanitizeDlcFolderName(modelsFolderName);
    if (cleanFolder.empty())
    {
        outError = "Missing DLC models folder name.";
        return false;
    }

    std::filesystem::path livePath = CinterForgeDebugLiveDlcPath(cleanFolder);
    if (CinterForgePathHasPayload(livePath))
    {
        fprintf(stderr, "[CinterForgeDLC] release install app_id=%s folder='%s' local payload already live: %s\n",
                appIdText.c_str(), cleanFolder.c_str(), livePath.string().c_str());
        return true;
    }

    std::filesystem::path deletedPath = CinterForgeDebugDeletedDlcPath(cleanFolder);
    if (!CinterForgePathHasPayload(deletedPath))
    {
        fprintf(stderr, "[CinterForgeDLC] release install app_id=%s folder='%s' no quarantined payload to restore: %s\n",
                appIdText.c_str(), cleanFolder.c_str(), deletedPath.string().c_str());
        return true;
    }

    std::error_code ec;
    std::filesystem::create_directories(livePath.parent_path(), ec);
    if (ec)
    {
        outError = std::string("Could not create live DLC parent folder: ") + ec.message();
        fprintf(stderr, "[CinterForgeDLC][ERROR] release install app_id=%s folder='%s' %s parent=%s\n",
                appIdText.c_str(), cleanFolder.c_str(), outError.c_str(), livePath.parent_path().string().c_str());
        return false;
    }

    ec.clear();
    std::filesystem::rename(deletedPath, livePath, ec);
    if (ec)
    {
        // Cross-volume rename is unlikely here, but copy/remove keeps the DLC
        // action recoverable if Steam or the OS left the quarantine on a
        // different volume.  The copy path is only used after direct restore
        // fails, and it keeps the live scan path deterministic for the UI.
        std::error_code copyEc;
        std::filesystem::copy(deletedPath, livePath,
                              std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing,
                              copyEc);
        if (copyEc || !CinterForgePathHasPayload(livePath))
        {
            outError = std::string("Could not restore quarantined DLC payload: ") +
                       (copyEc ? copyEc.message() : ec.message());
            fprintf(stderr, "[CinterForgeDLC][ERROR] release install app_id=%s folder='%s' %s live=%s deleted=%s\n",
                    appIdText.c_str(), cleanFolder.c_str(), outError.c_str(), livePath.string().c_str(), deletedPath.string().c_str());
            return false;
        }
        std::error_code removeEc;
        std::filesystem::remove_all(deletedPath, removeEc);
    }

    outRestored = CinterForgePathHasPayload(livePath);
    if (!outRestored)
    {
        outError = "Restored DLC payload is not visible in the live DLC folder.";
        fprintf(stderr, "[CinterForgeDLC][ERROR] release install app_id=%s folder='%s' %s live=%s\n",
                appIdText.c_str(), cleanFolder.c_str(), outError.c_str(), livePath.string().c_str());
        return false;
    }

    fprintf(stderr, "[CinterForgeDLC] release install app_id=%s folder='%s' restored quarantined payload live=%s\n",
            appIdText.c_str(), cleanFolder.c_str(), livePath.string().c_str());
    return true;
}

static bool CinterForgeReleaseRemoveLocalDlcPayload(const std::string &appIdText, const std::string &modelsFolderName, std::string &outError)
{
    outError.clear();
    const std::string cleanFolder = CinterForgeSanitizeDlcFolderName(modelsFolderName);
    if (cleanFolder.empty())
    {
        outError = "Missing DLC models folder name.";
        return false;
    }

    std::filesystem::path livePath = CinterForgeDebugLiveDlcPath(cleanFolder);
    if (!CinterForgePathHasPayload(livePath))
    {
        fprintf(stderr, "[CinterForgeDLC] release uninstall app_id=%s folder='%s' local payload already absent: %s\n",
                appIdText.c_str(), cleanFolder.c_str(), livePath.string().c_str());
        return true;
    }

    // Release uninstall must leave the app in a reversible in-session state.
    // Move the payload out of the live DLC scan path first instead of deleting
    // it.  That makes status flip to Install immediately, and a rapid reinstall
    // can restore the quarantined payload without waiting for Steam to finish
    // its delayed uninstall bookkeeping.
    std::error_code ec;
    std::filesystem::path deletedPath = CinterForgeDebugDeletedDlcPath(cleanFolder);
    std::filesystem::create_directories(deletedPath.parent_path(), ec);
    if (CinterForgePathHasPayload(deletedPath))
    {
        std::error_code removeDeletedEc;
        std::filesystem::remove_all(deletedPath, removeDeletedEc);
        if (removeDeletedEc)
        {
            outError = std::string("Could not clear previous deleted DLC payload: ") + removeDeletedEc.message();
            fprintf(stderr, "[CinterForgeDLC][ERROR] release uninstall app_id=%s folder='%s' %s path=%s\n",
                    appIdText.c_str(), cleanFolder.c_str(), outError.c_str(), deletedPath.string().c_str());
            return false;
        }
    }

    std::error_code renameEc;
    std::filesystem::rename(livePath, deletedPath, renameEc);
    if (renameEc || CinterForgePathHasPayload(livePath))
    {
        outError = std::string("Could not remove or quarantine local DLC payload: ") +
                   (renameEc ? renameEc.message() : (ec ? ec.message() : std::string("payload is still present")));
        fprintf(stderr, "[CinterForgeDLC][ERROR] release uninstall app_id=%s folder='%s' %s live=%s deleted=%s\n",
                appIdText.c_str(), cleanFolder.c_str(), outError.c_str(), livePath.string().c_str(), deletedPath.string().c_str());
        return false;
    }

    fprintf(stderr, "[CinterForgeDLC] release uninstall app_id=%s folder='%s' quarantined local payload for fast reinstall live=%s deleted=%s\n",
            appIdText.c_str(), cleanFolder.c_str(), livePath.string().c_str(), deletedPath.string().c_str());
    return true;
}

static std::string CinterForgeSteamDlcStatusJson(AppId_t appId, const std::string &modelsFolderName = std::string())
{

#if !CINTERFORGE_FULL_APP
    ISteamApps *apps = SteamApps();
    if (!apps || appId == 0)
    {
        return std::string("{\"ok\":false,\"appId\":") + std::to_string(static_cast<uint32_t>(appId)) +
               ",\"error\":\"Steam Apps API is unavailable or AppID is missing.\"}";
    }

    const bool steamInstalled = apps->BIsDlcInstalled(appId);
    std::filesystem::path livePath;
    bool localPayloadPresent = false;
    const bool localPayloadKnown = CinterForgeReleaseLocalDlcPayloadState(modelsFolderName, livePath, localPayloadPresent);
    if (localPayloadKnown)
        CinterForgeReleaseCleanupQuarantinedDlcPayload(std::to_string(static_cast<uint32_t>(appId)), modelsFolderName, steamInstalled);
    const bool installed = localPayloadKnown ? localPayloadPresent : steamInstalled;
    // Until the Steam store/package side is actually selling these DLCs, a
    // missing subscription must mean "installable but not local", not Buy.
    // The frontend only shows Buy when the native bridge explicitly reports a
    // sale state.  Release/Production install still goes through SteamApps().
    const bool owned = true;
    const bool forSale = false;
    const bool installable = owned || forSale;
    const char *state = installed ? "installed" : "available";
    uint64 bytesDownloaded = 0;
    uint64 bytesTotal = 0;
    const bool hasProgress = apps->GetDlcDownloadProgress(appId, &bytesDownloaded, &bytesTotal);
    double progress = 0.0;
    if (hasProgress && bytesTotal > 0)
        progress = static_cast<double>(bytesDownloaded) / static_cast<double>(bytesTotal);
    char progressBuf[64];
    snprintf(progressBuf, sizeof(progressBuf), "%.4f", progress);

    return std::string("{\"ok\":true") +
           ",\"mode\":\"steam\"" +
           ",\"appId\":" + std::to_string(static_cast<uint32_t>(appId)) +
           ",\"app_id\":" + std::to_string(static_cast<uint32_t>(appId)) +
           ",\"installed\":" + (installed ? "true" : "false") +
           ",\"isInstalled\":" + (installed ? "true" : "false") +
           ",\"steam_installed\":" + (steamInstalled ? "true" : "false") +
           ",\"local_payload_known\":" + (localPayloadKnown ? "true" : "false") +
           ",\"local_payload_present\":" + (localPayloadPresent ? "true" : "false") +
           (localPayloadKnown ? std::string(",\"live_path\":") + CinterForgeJsonString(livePath.string()) : std::string()) +
           ",\"owned\":" + (owned ? "true" : "false") +
           ",\"isOwned\":" + (owned ? "true" : "false") +
           ",\"for_sale\":" + (forSale ? "true" : "false") +
           ",\"forSale\":" + (forSale ? "true" : "false") +
           ",\"installable\":" + (installable ? "true" : "false") +
           ",\"state\":" + CinterForgeJsonString(state) +
           ",\"download_progress_available\":" + (hasProgress ? "true" : "false") +
           ",\"bytes_downloaded\":" + std::to_string(static_cast<unsigned long long>(bytesDownloaded)) +
           ",\"bytes_total\":" + std::to_string(static_cast<unsigned long long>(bytesTotal)) +
           ",\"download_progress\":" + progressBuf +
           "}";
#endif
    return std::string("");
}

static std::string CinterForgeSteamDlcListJson()
{

    std::string out = "{\"ok\":true,\"mode\":\"steam\",\"dlcs\":[";
#if !CINTERFORGE_FULL_APP
    ISteamApps *apps = SteamApps();
    if (!apps)
        return "{\"ok\":false,\"error\":\"Steam Apps API is unavailable.\"}";

    const int count = apps->GetDLCCount();
    bool first = true;
    for (int i = 0; i < count; ++i)
    {
        AppId_t appId = 0;
        bool available = false;
        char name[256] = {0};
        if (!apps->BGetDLCDataByIndex(i, &appId, &available, name, sizeof(name)))
            continue;
        const bool installed = appId != 0 && apps->BIsDlcInstalled(appId);
        // No DLCs are for sale yet.  Listing data is used for UI button state,
        // so non-installed entries remain installable unless a future explicit
        // store/sale flag is added.
        const bool owned = true;
        if (!first)
            out += ",";
        first = false;
        out += std::string("{\"appId\":") + std::to_string(static_cast<uint32_t>(appId)) +
               ",\"app_id\":" + std::to_string(static_cast<uint32_t>(appId)) +
               ",\"name\":" + CinterForgeJsonString(name) +
               ",\"available\":" + (available ? "true" : "false") +
               ",\"installed\":" + (installed ? "true" : "false") +
               ",\"isInstalled\":" + (installed ? "true" : "false") +
               ",\"owned\":" + (owned ? "true" : "false") +
               ",\"isOwned\":" + (owned ? "true" : "false") +
               ",\"for_sale\":" + (!owned ? "true" : "false") +
               ",\"forSale\":" + (!owned ? "true" : "false") +
               "}";
    }
#endif
    out += "]}";
    return out;
}

static bool CinterForgeDlcStatusJsonForMode(const std::string &appIdText, AppId_t appId, const std::string &modelsFolderName, std::string &outResultJson)
{
    if (CinterForgeIsDebugBuildStorageMode())
        return CinterForgeDebugDlcStatus(appIdText, modelsFolderName, outResultJson);
    outResultJson = CinterForgeSteamDlcStatusJson(appId, modelsFolderName);
    return outResultJson.find("\"ok\":true") != std::string::npos;
}

static std::string CinterForgeCompactIdentity(const std::string &value)
{
    std::string out;
    out.reserve(value.size());
    for (unsigned char c : value)
    {
        if (std::isalnum(c))
            out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

static bool CinterForgeReadJsonDocument(const std::filesystem::path &path, rapidjson::Document &out)
{
    FILE *file = fopen(path.string().c_str(), "rb");
    if (!file)
        return false;
    char buffer[65536];
    rapidjson::FileReadStream stream(file, buffer, sizeof(buffer));
    out.ParseStream(stream);
    fclose(file);
    return !out.HasParseError();
}

static bool CinterForgeFindFeatureManifest(const std::string &fileName, std::filesystem::path &outPath)
{
    std::vector<std::filesystem::path> candidates;
    std::filesystem::path sourceRoot;
    if (CinterForgeFindSourceCheckoutRoot(sourceRoot))
        candidates.push_back(sourceRoot / "CinterForgeWebApp" / "data" / fileName);

    const std::filesystem::path resources = CinterForgeBundledResourceRootPath();
    candidates.push_back(resources / "websites" / "dev" / "data" / fileName);
    candidates.push_back(resources / "websites" / "dev" / "Code" / "Workspaces" / "Collection" / fileName);
    candidates.push_back(resources / "websites" / "prod" / "data" / fileName);
    candidates.push_back(resources / "data" / fileName);

    for (const auto &candidate : candidates)
    {
        std::error_code ec;
        if (std::filesystem::is_regular_file(candidate, ec))
        {
            outPath = candidate;
            return true;
        }
    }
    return false;
}

struct CinterForgePlatformProfile
{
    bool isMac = false;
    bool isWindows = false;
    bool hasNvidiaGpu = false;
    bool hasAmdGpu = false;
    bool hasAmdCpu = false;
    bool isRyzenCpu = false;
};

static std::string CinterForgeLowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c)
                   { return static_cast<char>(std::tolower(c)); });
    return value;
}

static const CinterForgePlatformProfile &CinterForgeCurrentPlatformProfile()
{
    static const CinterForgePlatformProfile profile = []()
    {
        CinterForgePlatformProfile detected;
#if WIN32
        detected.isWindows = true;

        int extendedLeaf[4] = {0, 0, 0, 0};
        __cpuid(extendedLeaf, 0x80000000);
        if (static_cast<unsigned int>(extendedLeaf[0]) >= 0x80000004u)
        {
            char cpuBrand[49] = {0};
            int registers[4] = {0, 0, 0, 0};
            for (int leaf = 0; leaf < 3; ++leaf)
            {
                __cpuid(registers, 0x80000002 + leaf);
                memcpy(cpuBrand + (leaf * 16), registers, 16);
            }
            const std::string cpu = CinterForgeLowerAscii(cpuBrand);
            detected.hasAmdCpu = cpu.find("amd") != std::string::npos;
            detected.isRyzenCpu = cpu.find("ryzen") != std::string::npos;
        }

        DISPLAY_DEVICEA adapter = {};
        adapter.cb = sizeof(adapter);
        for (DWORD index = 0; EnumDisplayDevicesA(nullptr, index, &adapter, 0); ++index)
        {
            const std::string description = CinterForgeLowerAscii(
                std::string(adapter.DeviceString) + " " + adapter.DeviceName + " " + adapter.DeviceID);
            if (description.find("nvidia") != std::string::npos ||
                description.find("geforce") != std::string::npos ||
                description.find("quadro") != std::string::npos)
                detected.hasNvidiaGpu = true;
            if (description.find("amd") != std::string::npos ||
                description.find("radeon") != std::string::npos ||
                description.find("advanced micro devices") != std::string::npos)
                detected.hasAmdGpu = true;
            adapter = {};
            adapter.cb = sizeof(adapter);
        }
#else
        detected.isMac = true;
#endif
        fprintf(stderr,
                "[CinterForgePlatform] windows=%s mac=%s nvidiaGpu=%s amdGpu=%s amdCpu=%s ryzenCpu=%s\n",
                detected.isWindows ? "true" : "false",
                detected.isMac ? "true" : "false",
                detected.hasNvidiaGpu ? "true" : "false",
                detected.hasAmdGpu ? "true" : "false",
                detected.hasAmdCpu ? "true" : "false",
                detected.isRyzenCpu ? "true" : "false");
        return detected;
    }();
    return profile;
}

static bool CinterForgePlatformBindingAllowed(const rapidjson::Value &binding)
{
    if (!binding.IsObject())
        return true;
    const char *keys[] = {"support", "platform", "supported_platforms"};
    std::string text;
    for (const char *key : keys)
    {
        if (binding.HasMember(key) && binding[key].IsString())
        {
            text += " ";
            text += binding[key].GetString();
        }
    }

    const std::string compact = CinterForgeCompactIdentity(text);
    if (compact.empty() || compact == "all" || compact == "any")
        return true;

    const CinterForgePlatformProfile &profile = CinterForgeCurrentPlatformProfile();
    const bool asksAmd = compact.find("amd") != std::string::npos || compact.find("radeon") != std::string::npos;
    const bool asksNonRyzen = compact.find("nonryzen") != std::string::npos;
    const bool asksRyzen = !asksNonRyzen && compact.find("ryzen") != std::string::npos;
    const bool asksMac = compact.find("mac") != std::string::npos;
    const bool asksNvidia = compact.find("nvidia") != std::string::npos || compact.find("cuda") != std::string::npos;
    const bool asksWindows = compact.find("windows") != std::string::npos || compact.find("win") != std::string::npos;

    // A binding that explicitly names Ryzen is Ryzen-only even when the
    // binding text does not also contain AMD.
    if (asksRyzen)
        return profile.isWindows && profile.isRyzenCpu;

    if (asksAmd)
    {
        if (!profile.isWindows)
            return false;

        // Generic AMD and the existing "AMD Non-Ryzen" ONNX rows work on
        // Ryzen too. If Windows cannot identify either GPU vendor, preserve
        // the prior permissive behavior instead of returning an empty menu.
        const bool gpuVendorKnown = profile.hasAmdGpu || profile.hasNvidiaGpu;
        return profile.hasAmdGpu || profile.hasAmdCpu || !gpuVendorKnown;
    }

    if (asksMac || asksNvidia)
    {
        if (profile.isMac && asksMac)
            return true;
        if (profile.isWindows && asksNvidia && profile.hasNvidiaGpu)
            return true;
        if (profile.isWindows && asksNvidia && !profile.hasNvidiaGpu && !profile.hasAmdGpu && !profile.hasAmdCpu)
            return true;
        return false;
    }

    if (asksWindows)
        return profile.isWindows;
    return true;
}

static bool CinterForgeModelRowAllowed(const rapidjson::Value &model)
{
    if (!model.IsObject())
        return false;

    const CinterForgePlatformProfile &profile = CinterForgeCurrentPlatformProfile();

    std::string selectionKind;
    if (model.HasMember("selection_kind") && model["selection_kind"].IsString())
        selectionKind = CinterForgeLowerAscii(model["selection_kind"].GetString());

    // Imaging utilities are platform-independent once their installed payload
    // has survived the Pack projection.
    if (selectionKind == "imaging_model")
        return true;

    std::string runtime;
    if (model.HasMember("model_runtime") && model["model_runtime"].IsString())
        runtime = CinterForgeLowerAscii(model["model_runtime"].GetString());
    else if (model.HasMember("runtime") && model["runtime"].IsString())
        runtime = CinterForgeLowerAscii(model["runtime"].GetString());

    // Ryzen models are additive: Ryzen systems receive these in addition to
    // the ordinary AMD/ONNX rows.
    if (runtime == "ryzenai")
        return profile.isWindows && profile.isRyzenCpu;

    // DirectML/ONNX image models are selected by GPU capability, not CPU
    // vendor. A Ryzen CPU paired with an NVIDIA GPU must not be classified as
    // an AMD graphics machine. If no GPU vendor can be identified, preserve
    // the existing permissive fallback rather than producing an empty menu.
    if (runtime == "onnx")
    {
        if (!profile.isWindows)
            return false;
        if (profile.hasAmdGpu)
            return true;
        if (profile.hasNvidiaGpu)
            return false;
        return true;
    }

    // Standard Diffusers/PyTorch image models are the Metal/MPS path on macOS
    // and the CUDA path on NVIDIA Windows. CPU vendor is irrelevant here: an
    // NVIDIA GPU remains the CUDA path even when the host CPU is AMD Ryzen.
    if (selectionKind == "sd_model")
    {
        if (profile.isMac)
            return true;
        if (!profile.isWindows)
            return false;
        if (profile.hasNvidiaGpu)
            return true;
        if (profile.hasAmdGpu)
            return false;
        return true;
    }

    // LoRAs, LLMs and other rows retain their existing installed-Pack behavior.
    // Their compatibility is evaluated by the existing selected-base-model and
    // workspace-specific logic.
    return true;
}

static std::string CinterForgeJsonValueString(const rapidjson::Value &value)
{
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
    value.Accept(writer);
    return buffer.GetString();
}

static bool CinterForgeBuildNativeModelManifest(
    const std::vector<std::string> &installedFolders,
    rapidjson::Document &outManifest,
    std::string &outModelManifestPath,
    std::string &outPackManifestPath)
{
    std::filesystem::path modelManifestPath;
    std::filesystem::path packManifestPath;
    if (!CinterForgeFindFeatureManifest("generative_models.json", modelManifestPath) ||
        !CinterForgeFindFeatureManifest("cinterforge_packs.json", packManifestPath))
        return false;

    rapidjson::Document models;
    rapidjson::Document packs;
    if (!CinterForgeReadJsonDocument(modelManifestPath, models) || !models.IsObject() || !models.HasMember("buckets") || !models["buckets"].IsArray())
        return false;
    if (!CinterForgeReadJsonDocument(packManifestPath, packs) || !packs.IsObject() || !packs.HasMember("packs") || !packs["packs"].IsArray())
        return false;

    // Installed Pack identity comes from the same runtime manifest consumed by
    // Collection. Match it only to the generated Pack record's authoritative
    // pack_models_folder. All Pack-to-model relationships then come directly
    // from generated data. No aliases, substring matching, filename searching,
    // or inferred folder relationships are allowed here.
    std::unordered_set<std::string> installedPackFolders;
    for (const auto &folder : installedFolders)
        installedPackFolders.insert(CinterForgeCompactIdentity(folder));

    std::unordered_set<std::string> installedModelFolderIds;
    size_t matchedInstalledPacks = 0;
    for (const auto &pack : packs["packs"].GetArray())
    {
        if (!pack.IsObject() || !pack.HasMember("pack_models_folder") || !pack["pack_models_folder"].IsString())
            continue;

        const std::filesystem::path authoredPackFolderPath(pack["pack_models_folder"].GetString());
        const std::string authoredPackFolder = authoredPackFolderPath.filename().string();
        if (authoredPackFolder.empty() ||
            installedPackFolders.count(CinterForgeCompactIdentity(authoredPackFolder)) == 0)
            continue;

        ++matchedInstalledPacks;

        // Normal generated Pack/DLC relationships.
        if (pack.HasMember("bound_dlcs") && pack["bound_dlcs"].IsArray())
        {
            for (const auto &binding : pack["bound_dlcs"].GetArray())
            {
                if (!binding.IsObject() || !CinterForgePlatformBindingAllowed(binding))
                    continue;
                if (!binding.HasMember("models_folder_name") || !binding["models_folder_name"].IsString())
                    continue;
                const std::string id = CinterForgeCompactIdentity(binding["models_folder_name"].GetString());
                if (!id.empty())
                    installedModelFolderIds.insert(id);
            }
        }

        // Packs with external downloader-backed model content use generated
        // dlc-sheet references instead of bound_dlcs (for example SmoLLM3).
        if (pack.HasMember("card_references") && pack["card_references"].IsArray())
        {
            for (const auto &reference : pack["card_references"].GetArray())
            {
                if (!reference.IsObject() || !reference.HasMember("kind") || !reference["kind"].IsString() ||
                    std::string(reference["kind"].GetString()) != "dlc-sheet" ||
                    !reference.HasMember("id") || !reference["id"].IsString())
                    continue;
                const std::string id = CinterForgeCompactIdentity(reference["id"].GetString());
                if (!id.empty())
                    installedModelFolderIds.insert(id);
            }
        }
    }

    auto rowBelongsToInstalledPack = [&](const rapidjson::Value &model) -> bool
    {
        if (!model.IsObject())
            return false;
        const char *authoritativeKeys[] = {"dlc_name", "dlc_path"};
        for (const char *key : authoritativeKeys)
        {
            if (!model.HasMember(key) || !model[key].IsString())
                continue;
            const std::string id = CinterForgeCompactIdentity(model[key].GetString());
            if (!id.empty() && installedModelFolderIds.count(id) != 0)
                return true;
        }
        return false;
    };

    fprintf(stderr,
            "[CinterForgeFeatureInventory] deterministic pack projection installedFolders=%zu matchedPacks=%zu modelFolderIds=%zu\n",
            installedPackFolders.size(), matchedInstalledPacks, installedModelFolderIds.size());

    outManifest.SetObject();
    auto &allocator = outManifest.GetAllocator();
    for (auto it = models.MemberBegin(); it != models.MemberEnd(); ++it)
    {
        if (std::string(it->name.GetString()) == "buckets")
            continue;
        rapidjson::Value name(it->name, allocator);
        rapidjson::Value value(it->value, allocator);
        outManifest.AddMember(name, value, allocator);
    }
    rapidjson::Value outBuckets(rapidjson::kArrayType);
    size_t emittedModelRows = 0;
    for (const auto &bucket : models["buckets"].GetArray())
    {
        if (!bucket.IsObject() || !bucket.HasMember("models") || !bucket["models"].IsArray())
            continue;
        rapidjson::Value outBucket(rapidjson::kObjectType);
        for (auto it = bucket.MemberBegin(); it != bucket.MemberEnd(); ++it)
        {
            if (std::string(it->name.GetString()) == "models")
                continue;
            rapidjson::Value name(it->name, allocator);
            rapidjson::Value value(it->value, allocator);
            outBucket.AddMember(name, value, allocator);
        }
        rapidjson::Value outModels(rapidjson::kArrayType);
        for (const auto &model : bucket["models"].GetArray())
        {
            if (!model.IsObject())
                continue;
            // A generated catalog row is available only when its exact authored
            // DLC relationship resolves through an installed Model Pack.  Do not
            // treat catalog metadata such as `included`, `built_in`, `available`,
            // or a discovered model file as installation state.  Those fields are
            // descriptive and setup may regenerate them; the shared installed Pack
            // projection is the sole authority used by Collection and CinterForgeSteam.
            if (!rowBelongsToInstalledPack(model))
                continue;
            if (!CinterForgeModelRowAllowed(model))
                continue;

            rapidjson::Value copy(model, allocator);
            copy.RemoveMember("installed");
            copy.AddMember("installed", true, allocator);
            copy.RemoveMember("local_available");
            copy.AddMember("local_available", true, allocator);
            outModels.PushBack(copy, allocator);
            ++emittedModelRows;
        }
        if (outModels.Empty())
            continue;
        outBucket.AddMember("models", outModels, allocator);
        outBuckets.PushBack(outBucket, allocator);
    }
    outManifest.AddMember("buckets", outBuckets, allocator);
    outManifest.AddMember("native_authority", true, allocator);
    fprintf(stderr,
            "[CinterForgeFeatureInventory] deterministic model projection emittedRows=%zu\n",
            emittedModelRows);
    outModelManifestPath = modelManifestPath.string();
    outPackManifestPath = packManifestPath.string();
    return true;
}

bool CinterForgeIsDlcBridgeMessageType(const std::string &type)
{
    return type == "cinterforge.dlc.list" ||
           type == "cinterforge.dlc.status" ||
           type == "cinterforge.dlc.install" ||
           type == "cinterforge.dlc.uninstall" ||
           type == "cinterforge.dlc.openStorePage" ||
           type == "cinterforge.feature.inventory" ||
           type == "cinterforge.content.rescan" ||
           type == "steam.dlc.list" ||
           type == "steam.dlc.isInstalled" ||
           type == "steam.dlc.install" ||
           type == "steam.dlc.uninstall" ||
           type == "steam.dlc.openStorePage" ||
           type == "steam.content.rescan";
}

bool CinterForgeHandleDlcBridgeMessage(const std::string &type, const rapidjson::Document &payload, const std::string &requestId, std::string &outDoneJson)
{

#if !CINTERFORGE_FULL_APP
    if (!CinterForgeIsDlcBridgeMessageType(type))
        return false;

    if (type == "cinterforge.feature.inventory")
    {
        std::string installRootText;
        GetCinterForgeInstallPath(installRootText);
        const std::filesystem::path storageRoot = std::filesystem::path(installRootText);
        const std::filesystem::path modelsRoot = storageRoot / "DLC" / "Models";
        std::vector<std::string> folders;
        std::vector<std::string> cards;

        // Use the exact same installed-payload projection consumed by Collection.
        // The runtime PlugIns manifest is rebuilt from authoritative payload state;
        // its entry.source paths identify installed Model Pack folders exactly.
        // Do not infer installation from arbitrary sibling model directories.
        const std::filesystem::path installedManifestPath = storageRoot / "DLC" / "PlugIns" / ".cinterforge_installed_plugins.json";
        rapidjson::Document installedManifest;
        if (CinterForgeReadJsonDocument(installedManifestPath, installedManifest) &&
            installedManifest.IsObject() && installedManifest.HasMember("entries") && installedManifest["entries"].IsArray())
        {
            std::unordered_set<std::string> seenFolders;
            std::unordered_set<std::string> seenCards;
            for (const auto &entry : installedManifest["entries"].GetArray())
            {
                if (!entry.IsObject())
                    continue;
                std::string source;
                const char *sourceKeys[] = {"source_payload_absolute_debug", "source_absolute_debug", "source"};
                for (const char *key : sourceKeys)
                {
                    if (entry.HasMember(key) && entry[key].IsString() && entry[key].GetStringLength() > 0)
                    {
                        source = entry[key].GetString();
                        break;
                    }
                }
                if (source.empty())
                    continue;

                std::filesystem::path sourcePath(source);
                std::string folderName;

                // Absolute Debug paths can be compared directly.  Relative
                // manifest refs use Builds/DLC/Models/<Pack>/Cards/<card>;
                // extract the component immediately following Models.
                for (std::filesystem::path cursor = sourcePath; !cursor.empty(); cursor = cursor.parent_path())
                {
                    if (cursor.parent_path() == modelsRoot)
                    {
                        folderName = cursor.filename().string();
                        break;
                    }
                    if (cursor == cursor.parent_path())
                        break;
                }
                if (folderName.empty())
                {
                    std::vector<std::string> components;
                    for (const auto &component : sourcePath)
                        components.push_back(component.string());
                    for (size_t ci = 0; ci + 1 < components.size(); ++ci)
                    {
                        if (components[ci] == "Models")
                        {
                            folderName = components[ci + 1];
                            break;
                        }
                    }
                }
                if (folderName.empty())
                    continue;

                if (seenFolders.insert(folderName).second)
                    folders.push_back(folderName);

                std::string cardName;
                if (entry.HasMember("source_card_name") && entry["source_card_name"].IsString())
                    cardName = entry["source_card_name"].GetString();
                if (cardName.empty() && sourcePath.has_filename())
                    cardName = sourcePath.filename().string();
                if (!cardName.empty() && seenCards.insert(cardName).second)
                    cards.push_back(cardName);
            }
        }
        else
        {
            fprintf(stderr, "[CinterForgeFeatureInventory][FATAL] installed PlugIns manifest unavailable path=%s\n",
                    installedManifestPath.string().c_str());
        }
        fprintf(stderr, "[CinterForgeFeatureInventory] installed manifest path=%s entries=%zu modelFolders=%zu payloadCards=%zu\n",
                installedManifestPath.string().c_str(),
                installedManifest.IsObject() && installedManifest.HasMember("entries") && installedManifest["entries"].IsArray()
                    ? static_cast<size_t>(installedManifest["entries"].Size())
                    : static_cast<size_t>(0),
                folders.size(), cards.size());
        std::sort(folders.begin(), folders.end());
        std::sort(cards.begin(), cards.end());
        cards.erase(std::unique(cards.begin(), cards.end()), cards.end());

        // Cinter is a Debug-only source checkout feature. Resolve the checkout
        // with the same native helper used by the rest of Debug storage; never
        // infer it from the active Models path (Release/Production may point at Steam).
        std::filesystem::path sourceRoot;
        const bool haveSourceRoot = CinterForgeIsDebugBuildStorageMode() && CinterForgeFindSourceCheckoutRoot(sourceRoot);
        const std::filesystem::path cinterManifestPath = sourceRoot /
                                                         "CinterForgePlugins" / "Templates" / "CONV-HOPE" / "RAG" / "manifest.json";
        std::error_code cinterEc;
        const bool cinterAvailable = haveSourceRoot &&
                                     std::filesystem::is_regular_file(cinterManifestPath, cinterEc);
        fprintf(stderr, "[CinterForgeFeatureInventory] Cinter debug menu available=%s manifest=%s\n",
                cinterAvailable ? "true" : "false", cinterManifestPath.string().c_str());

        auto hasCard = [&cards](const char *wanted)
        {
            return std::find(cards.begin(), cards.end(), std::string(wanted)) != cards.end();
        };
        std::vector<std::string> conversationTypes;
        if (cinterAvailable)
            conversationTypes.push_back("CONV-HOPE");
        conversationTypes.push_back("CONV-CINTER");
        if (hasCard("Cinter-MagicScryfallAssistantPack.jpg"))
            conversationTypes.push_back("CONV-SCRY");
        if (hasCard("Cinter-YuGiOhYGDBAssistantPack.jpg"))
            conversationTypes.push_back("CONV-YGDB");
        if (hasCard("Cinter-PokemonPTCGAssistantPack.jpg"))
            conversationTypes.push_back("CONV-PTCG");
        if (hasCard("Cinter-CraftMasterMinecraftAssistantPack.jpg"))
            conversationTypes.push_back("CONV-CRFT");

        std::vector<std::string> identifirePlugins;
        if (hasCard("Identifire-MagicScryfallPack.jpg"))
            identifirePlugins.push_back("UCREG-SCRY");
        if (hasCard("Identifire-PokemonPTCGPack.jpg"))
            identifirePlugins.push_back("UCREG-PTCG");
        if (hasCard("Identifire-YuGiOhYGDBPack.jpg"))
            identifirePlugins.push_back("UCREG-YGDB");

        rapidjson::Document nativeModelManifest;
        std::string modelManifestPath;
        std::string packManifestPath;
        const bool haveNativeModelManifest = CinterForgeBuildNativeModelManifest(folders, nativeModelManifest, modelManifestPath, packManifestPath);
        std::filesystem::path stylePresetPath;
        rapidjson::Document nativeStylePresets;
        const bool haveNativeStylePresets = CinterForgeFindFeatureManifest("style_presets.json", stylePresetPath) &&
                                            CinterForgeReadJsonDocument(stylePresetPath, nativeStylePresets) && nativeStylePresets.IsObject();
        fprintf(stderr, "[CinterForgeFeatureInventory] native model manifest available=%s models=%s packs=%s styles=%s\n",
                haveNativeModelManifest ? "true" : "false", modelManifestPath.c_str(), packManifestPath.c_str(),
                haveNativeStylePresets ? stylePresetPath.string().c_str() : "");
        fprintf(stderr, "[CinterForgeRuntimeAudit] snapshot mode=%s storageRoot=%s sourceRoot=%s\n",
                CinterForgeIsDebugBuildStorageMode() ? "debug-disk" : "steam",
                storageRoot.string().c_str(), haveSourceRoot ? sourceRoot.string().c_str() : "");
        for (const auto &folder : folders)
            fprintf(stderr, "[CinterForgeRuntimeAudit] installed model-pack folder=%s\n", folder.c_str());
        for (const auto &card : cards)
            fprintf(stderr, "[CinterForgeRuntimeAudit] installed payload-card=%s\n", card.c_str());
        for (const auto &conv : conversationTypes)
            fprintf(stderr, "[CinterForgeRuntimeAudit] enabled conversation=%s\n", conv.c_str());
        for (const auto &plugin : identifirePlugins)
            fprintf(stderr, "[CinterForgeRuntimeAudit] enabled identifire-plugin=%s\n", plugin.c_str());
        if (haveNativeModelManifest && nativeModelManifest.HasMember("buckets") && nativeModelManifest["buckets"].IsArray())
        {
            size_t runtimeModelRows = 0;
            for (const auto &bucket : nativeModelManifest["buckets"].GetArray())
            {
                if (!bucket.IsObject())
                    continue;
                const char *bucketName = bucket.HasMember("name") && bucket["name"].IsString() ? bucket["name"].GetString() : "";
                const size_t bucketRows = bucket.HasMember("models") && bucket["models"].IsArray()
                                              ? static_cast<size_t>(bucket["models"].Size())
                                              : static_cast<size_t>(0);
                runtimeModelRows += bucketRows;
                fprintf(stderr, "[CinterForgeRuntimeAudit] model bucket=%s rows=%zu\n", bucketName, bucketRows);
            }
            fprintf(stderr, "[CinterForgeRuntimeAudit] summary payloadCards=%zu modelFolders=%zu conversations=%zu identifirePlugins=%zu modelRows=%zu\n",
                    cards.size(), folders.size(), conversationTypes.size(), identifirePlugins.size(), runtimeModelRows);
        }

        std::string result = "{\"ok\":true,\"schema\":\"cinterforge.feature.inventory.v3\",\"mode\":" + CinterForgeJsonString(CinterForgeIsDebugBuildStorageMode() ? "debug-disk" : "steam") +
                             ",\"cinter_available\":" + (cinterAvailable ? "true" : "false") + ",\"conversation_types\":[";
        for (size_t i = 0; i < conversationTypes.size(); ++i)
        {
            if (i)
                result += ',';
            result += CinterForgeJsonString(conversationTypes[i]);
        }
        result += "],\"assistants\":[";
        auto appendAssistant = [&result](bool &firstAssistant,
                                         const std::string &assistantId,
                                         const std::string &name,
                                         const std::string &convType,
                                         const std::string &label,
                                         const std::string &game,
                                         const std::string &publisher,
                                         const std::string &dataCode,
                                         const std::string &ragPack,
                                         bool ragRequired,
                                         int sortOrder)
        {
            if (!firstAssistant)
                result += ',';
            firstAssistant = false;
            result += "{\"assistant_id\":" + CinterForgeJsonString(assistantId) +
                      ",\"name\":" + CinterForgeJsonString(name) +
                      ",\"installed\":true,\"visible\":true,\"rag_available\":" + (ragRequired ? "true" : "false") +
                      ",\"runtime\":{\"conv_type\":" + CinterForgeJsonString(convType) +
                      ",\"label\":" + CinterForgeJsonString(label) +
                      ",\"title\":" + CinterForgeJsonString(name) +
                      ",\"game\":" + CinterForgeJsonString(game) +
                      ",\"rag\":" + CinterForgeJsonString(publisher) +
                      ",\"data\":" + CinterForgeJsonString(dataCode) +
                      ",\"rag_pack\":" + CinterForgeJsonString(ragPack) +
                      ",\"rag_required\":" + (ragRequired ? "true" : "false") +
                      ",\"sort_order\":" + std::to_string(sortOrder) + "}}";
        };
        bool firstAssistant = true;
        for (const auto &convType : conversationTypes)
        {
            if (convType == "CONV-HOPE")
                appendAssistant(firstAssistant, "cinter", "Cinter", convType, "Cinter", "cinter", "HOPE", "HOPE", "rag.cinter", true, 5);
            else if (convType == "CONV-CINTER")
                appendAssistant(firstAssistant, "cinter", "Cinter", convType, "Cinter", "cinter", "CFHELP", "CNTR", "rag.cinter", true, 10);
            else if (convType == "CONV-SCRY")
                appendAssistant(firstAssistant, "magic", "Magic Assistant", convType, "Magic", "magic", "WIZCST", "SCRY", "rag.magic", true, 20);
            else if (convType == "CONV-YGDB")
                appendAssistant(firstAssistant, "yugioh", "Yu-Gi-Oh! Assistant", convType, "Yu-Gi-Oh!", "yugioh", "KONAMI", "YGDB", "rag.yugioh", true, 30);
            else if (convType == "CONV-PTCG")
                appendAssistant(firstAssistant, "pokemon", "Pokémon Assistant", convType, "Pokémon", "pokemon", "POKEMN", "PTCG", "rag.pokemon", true, 40);
            else if (convType == "CONV-CRFT")
                appendAssistant(firstAssistant, "minecraft", "CraftMaster Minecraft Assistant", convType, "CraftMaster", "minecraft", "MOJANG", "CRFT", "rag.minecraft", true, 50);
        }
        result += "],\"identifire_plugins\":[";
        for (size_t i = 0; i < identifirePlugins.size(); ++i)
        {
            if (i)
                result += ',';
            result += CinterForgeJsonString(identifirePlugins[i]);
        }
        result += "],\"model_folders\":[";
        for (size_t i = 0; i < folders.size(); ++i)
        {
            if (i)
                result += ',';
            result += CinterForgeJsonString(folders[i]);
        }
        result += "],\"payload_cards\":[";
        for (size_t i = 0; i < cards.size(); ++i)
        {
            if (i)
                result += ',';
            result += CinterForgeJsonString(cards[i]);
        }
        result += "],\"model_manifest\":";
        result += haveNativeModelManifest ? CinterForgeJsonValueString(nativeModelManifest) : "null";
        result += ",\"model_manifest_path\":" + CinterForgeJsonString(modelManifestPath);
        result += ",\"pack_manifest_path\":" + CinterForgeJsonString(packManifestPath);
        result += ",\"style_presets\":";
        result += haveNativeStylePresets ? CinterForgeJsonValueString(nativeStylePresets) : "null";
        result += ",\"style_presets_path\":" + CinterForgeJsonString(haveNativeStylePresets ? stylePresetPath.string() : std::string());
        result += "}";
        outDoneJson = CinterForgeDlcEnvelopeJson(type, requestId, true, result);
        return true;
    }

    if (type == "cinterforge.content.rescan" || type == "steam.content.rescan")
    {
        outDoneJson = CinterForgeDlcEnvelopeJson(type, requestId, true, "{\"ok\":true,\"rescanned\":true}");
        return true;
    }

    if (type == "cinterforge.dlc.list" || type == "steam.dlc.list")
    {
        const std::string result = CinterForgeIsDebugBuildStorageMode()
                                       ? "{\"ok\":true,\"mode\":\"debug-disk\",\"dlcs\":[]}"
                                       : CinterForgeSteamDlcListJson();
        outDoneJson = CinterForgeDlcEnvelopeJson(type, requestId, result.find("\"ok\":true") != std::string::npos, result);
        return true;
    }

    std::string appIdText;
    const AppId_t appId = CinterForgeGetDlcAppIdMember(payload, appIdText);
    const std::string modelsFolderName = CinterForgeGetDlcModelsFolderMember(payload);
    if (appIdText.empty() && appId != 0)
        appIdText = std::to_string(static_cast<uint32_t>(appId));

    if (type == "cinterforge.dlc.status" || type == "steam.dlc.isInstalled")
    {
        std::string result;
        const bool ok = CinterForgeDlcStatusJsonForMode(appIdText, appId, modelsFolderName, result);
        outDoneJson = CinterForgeDlcEnvelopeJson(type, requestId, ok, result);
        return true;
    }

    if (type == "cinterforge.dlc.install" || type == "steam.dlc.install")
    {
        std::string result;
        bool ok = false;
        if (CinterForgeIsDebugBuildStorageMode())
        {
            ok = CinterForgeDebugInstallDlc(appIdText, modelsFolderName, result);
        }
        else if (!SteamApps() || appId == 0)
        {
            outDoneJson = CinterForgeDlcEnvelopeJson(type, requestId, false, std::string(), "Steam Apps API is unavailable or AppID is missing.");
            return true;
        }
        else
        {
            bool restoredLocalPayload = false;
            std::string restoreError;
            const bool restoreOk = CinterForgeReleaseRestoreQuarantinedDlcPayload(appIdText, modelsFolderName, restoredLocalPayload, restoreError);
            if (!restoreOk)
            {
                result = CinterForgeSteamDlcStatusJson(appId, modelsFolderName);
                outDoneJson = CinterForgeDlcEnvelopeJson(type, requestId, false, result, restoreError);
                return true;
            }

            fprintf(stderr, "[CinterForgeDLC] InstallDLC requested appId=%u modelsFolder='%s' mode=Steam restoredLocalPayload=%s\n",
                    static_cast<unsigned>(appId), modelsFolderName.c_str(), restoredLocalPayload ? "true" : "false");
            SteamApps()->InstallDLC(appId);
            ok = CinterForgeDlcStatusJsonForMode(appIdText, appId, modelsFolderName, result);
            fprintf(stderr, "[CinterForgeDLC] InstallDLC immediate status appId=%u ok=%s result=%s\n",
                    static_cast<unsigned>(appId), ok ? "true" : "false", result.c_str());
        }
        outDoneJson = CinterForgeDlcEnvelopeJson(type, requestId, ok, result);
        return true;
    }

    if (type == "cinterforge.dlc.uninstall" || type == "steam.dlc.uninstall")
    {
        std::string result;
        bool ok = false;
        if (CinterForgeIsDebugBuildStorageMode())
        {
            ok = CinterForgeDebugUninstallDlc(appIdText, modelsFolderName, result);
        }
        else if (!SteamApps() || appId == 0)
        {
            outDoneJson = CinterForgeDlcEnvelopeJson(type, requestId, false, std::string(), "Steam Apps API is unavailable or AppID is missing.");
            return true;
        }
        else
        {
            SteamApps()->UninstallDLC(appId);
            std::string localError;
            const bool localRemoved = CinterForgeReleaseRemoveLocalDlcPayload(appIdText, modelsFolderName, localError);
            ok = CinterForgeDlcStatusJsonForMode(appIdText, appId, modelsFolderName, result);
            if (!localRemoved)
            {
                ok = false;
                if (result.empty())
                    result = CinterForgeSteamDlcStatusJson(appId, modelsFolderName);
                outDoneJson = CinterForgeDlcEnvelopeJson(type, requestId, false, result, localError);
                return true;
            }
        }
        outDoneJson = CinterForgeDlcEnvelopeJson(type, requestId, ok, result);
        return true;
    }

    if (type == "cinterforge.dlc.openStorePage" || type == "steam.dlc.openStorePage")
    {
        if (appId == 0 || !SteamFriends())
        {
            outDoneJson = CinterForgeDlcEnvelopeJson(type, requestId, false, std::string(), "Steam Friends overlay API is unavailable or AppID is missing.");
            return true;
        }
        SteamFriends()->ActivateGameOverlayToStore(appId, k_EOverlayToStoreFlag_None);
        outDoneJson = CinterForgeDlcEnvelopeJson(type, requestId, true, CinterForgeSteamDlcStatusJson(appId, modelsFolderName));
        return true;
    }
#endif
    return false;
}

std::string UrlEncode(const std::string &value)
{
    std::ostringstream escaped;
    escaped.fill('0');
    escaped << std::hex << std::uppercase;

    for (unsigned char c : value)
    {
        // RFC 3986 unreserved characters
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
        {
            escaped << c;
        }
        else
        {
            escaped << '%' << std::setw(2) << int(c);
        }
    }

    return escaped.str();
}

void GetCinterForgeCardsPath(std::string &cardsPath)
{
    std::filesystem::path cardsRoot;

    // Cards are user content, not install mechanics.  Debug and Release share
    // one card library at the outer Steam app install folder so local dev builds
    // and Production see the same generated cards:
    //   <steamapps>/common/CinterForge/Cards
    // If Steam is unavailable in a non-Steam dev launch, fall back to the active
    // storage root to preserve old standalone behavior.
    std::filesystem::path steamInstallDir;
    if (CinterForgeGetSteamAppInstallDirPath(steamInstallDir) && !steamInstallDir.empty())
    {
        cardsRoot = steamInstallDir / "Cards";
    }
    else
    {
        std::string installPath;
        GetCinterForgeInstallPath(installPath);
        cardsRoot = std::filesystem::path(installPath) / "Cards";
    }

    std::error_code ec;
    std::filesystem::create_directories(cardsRoot, ec);
    cardsPath = cardsRoot.string();
#if WIN32
    if (!cardsPath.empty() && cardsPath.back() != '\\')
        cardsPath += "\\";
#else
    if (!cardsPath.empty() && cardsPath.back() != '/')
        cardsPath += "/";
#endif
}

static bool CinterForgeIsSourceRegistryType(const std::string &typeCode)
{
    return typeCode == "SCRY" || typeCode == "YGDB" || typeCode == "PTCG";
}

static std::string CinterForgeGeneratedPublisherStorageFolder(const std::string &cardsRoot, const std::string &publisher)
{
    // Generated-card UCIs keep the six-character publisher id, but the
    // user-visible disk folder is UserName(publisher).  Resolve by suffix so
    // C++ can read files created by Python without needing to know the current
    // Steam persona string.
    const std::string suffix = "(" + publisher + ")";
    try
    {
        for (const auto &entry : std::filesystem::directory_iterator(std::filesystem::path(cardsRoot)))
        {
            if (!entry.is_directory())
                continue;
            const std::string name = entry.path().filename().string();
            if (name == publisher)
                return name;
            if (name.size() >= suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0)
                return name;
        }
    }
    catch (...)
    {
    }
    return publisher;
}

bool ResolveCinterForgeCardPathFromUCI(const std::string &uci, std::string &outPath)
{
    outPath.clear();

    const size_t hash = uci.find('#');
    if (hash == std::string::npos || uci.size() < 14)
    {
        MCLog(std::string("[CinterForgeCardStorage][FATAL] invalid v1 UCI for card path resolution: '") + uci + "'");
        return false;
    }

    const std::string publisher = uci.substr(0, 6);
    const std::string typeCode = uci.substr(6, 4);
    const std::string rest = uci.substr(10, hash - 10);
    std::string storageFolder;

    if (publisher.size() != 6 || typeCode.size() != 4 || rest.empty())
    {
        MCLog(std::string("[CinterForgeCardStorage][FATAL] malformed v1 UCI fields for card path resolution: '") + uci + "'");
        return false;
    }

    if (CinterForgeIsSourceRegistryType(typeCode))
    {
        storageFolder = rest;
    }
    else
    {
        if (rest.size() < 9 || rest.size() > 16)
        {
            MCLog(std::string("[CinterForgeCardStorage][FATAL] generated UCI rest must be YYYYMMDD+identifier for card path resolution: '") + uci + "'");
            return false;
        }
        const std::string dateCode = rest.substr(0, 8);
        const std::string identifier = rest.substr(8);
        for (char c : dateCode)
        {
            if (c < '0' || c > '9')
            {
                MCLog(std::string("[CinterForgeCardStorage][FATAL] malformed generated UCI date for card path resolution: '") + uci + "'");
                return false;
            }
        }
        storageFolder = dateCode;
        if (typeCode == "SRCE")
        {
            std::string cardsRoot;
            GetCinterForgeCardsPath(cardsRoot);
            const std::string publisherFolder = CinterForgeGeneratedPublisherStorageFolder(cardsRoot, publisher);
            std::filesystem::path resolved = std::filesystem::path(cardsRoot) / publisherFolder / typeCode / identifier / dateCode / (uci + ".jpg");
            outPath = resolved.string();
            if (!FileExists(outPath))
            {
                MCLog(std::string("[CinterForgeCardStorage][FATAL] UCI resolved to missing source card file: uci='") + uci + "' path='" + outPath + "'");
                outPath.clear();
                return false;
            }
            return true;
        }
    }

    std::string cardsRoot;
    GetCinterForgeCardsPath(cardsRoot);
    const std::string publisherFolder = CinterForgeIsSourceRegistryType(typeCode) ? publisher : CinterForgeGeneratedPublisherStorageFolder(cardsRoot, publisher);
    std::filesystem::path resolved = std::filesystem::path(cardsRoot) / publisherFolder / typeCode / storageFolder / (uci + ".jpg");
    outPath = resolved.string();

    if (!FileExists(outPath))
    {
        MCLog(std::string("[CinterForgeCardStorage][FATAL] UCI resolved to missing card file: uci='") + uci + "' path='" + outPath + "'");
        outPath.clear();
        return false;
    }

    return true;
}

void GetCraftMasterDataPath(std::string &docPath)
{
    std::string installPath;
    GetCinterForgeInstallPath(installPath);
    std::filesystem::path path = std::filesystem::path(installPath) / "CraftMaster";
    docPath = CinterForgeEnsureTrailingSeparator(path);
}

void GetCraftMasterTempPath(std::string &docPath)
{
    GetCraftMasterDataPath(docPath);
#if WIN32
    docPath += "Temp\\";
#else
    docPath += "Temp/";
#endif
}

void GetCinterForgeScansPath(std::string &docPath)
{
    GetCinterForgeDataPath(docPath);
#if WIN32
    docPath += "Scans\\";
#else
    docPath += "Scans/";
#endif
}
void GetCinterForgeProgressPath(std::string &docPath)
{
    GetCinterForgeDataPath(docPath);
#if WIN32
    docPath += "Progress\\";
#else
    docPath += "Progress/";
#endif
}
void GetMinecraftPath(std::string &minecraftPath)
{
    GetUserFolderPath(minecraftPath);
#if WIN32
    minecraftPath += "..\\AppData\\Roaming\\.minecraft\\";
#else
    minecraftPath += "Library/Application Support/minecraft/";
#endif
}

std::string GetModDateString(const std::string &path)
{
    namespace fs = std::filesystem;

    auto ftime = fs::last_write_time(path);

    // Convert filesystem clock → system clock
    auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ftime - fs::file_time_type::clock::now() + std::chrono::system_clock::now());

    std::time_t cftime = std::chrono::system_clock::to_time_t(sctp);

    std::stringstream ss;
    ss << std::put_time(std::localtime(&cftime), "%Y-%m-%d %H:%M:%S");

    return ss.str();
}
bool GetMinecraftLatestMinecraftVersionPath(std::string &latestMinecraftVersionPath, std::string &versionString)
{
    std::string minecraftPath;
    GetMinecraftPath(minecraftPath);
    std::string savePath("versions");
    std::string separator("/");
#ifdef WIN32
    separator = "\\";
#endif
    std::string jar(".jar");

    std::string minecraftVersionsPath = minecraftPath + savePath + separator;

    std::vector<std::string> versions;
    if (GetDirectoryListing(minecraftVersionsPath, versions, true))
    {
        // Minecraft not installed
        return false;
    }

    //    double highestVersion = 0;
    int versionIndex = 0;
    int major = 0, minor = 0, dot = 0;

    for (int i = 0; i < (int)versions.size(); i++)
    {
        std::vector<std::string> versionNumbers = MCSplitStringSTD(versions[i], '.');
        if (versionNumbers.size() < 2 || versionNumbers.size() > 3)
            continue;
        if (versionNumbers[1].rfind("-") != std::string::npos)
        { // Snapshot builds - ignore for now
            continue;
        }
        if (versionNumbers.size() == 2)
            versionNumbers.push_back("0");

        if (atoi(versionNumbers[0].c_str()) > major)
        {
            major = atoi(versionNumbers[0].c_str());
            minor = atoi(versionNumbers[1].c_str());
            dot = atoi(versionNumbers[2].c_str());
            versionIndex = i;
        }
        else if (atoi(versionNumbers[0].c_str()) == major)
        {
            if (atoi(versionNumbers[1].c_str()) > minor)
            {
                major = atoi(versionNumbers[0].c_str());
                minor = atoi(versionNumbers[1].c_str());
                dot = atoi(versionNumbers[2].c_str());
                versionIndex = i;
            }
            else if (atoi(versionNumbers[1].c_str()) == minor)
            {
                if (atoi(versionNumbers[2].c_str()) > dot)
                {
                    major = atoi(versionNumbers[0].c_str());
                    minor = atoi(versionNumbers[1].c_str());
                    dot = atoi(versionNumbers[2].c_str());
                    versionIndex = i;
                }
            }
        }
    }

    if (versionIndex >= versions.size())
        return false;

    versionString = versions[versionIndex];
    latestMinecraftVersionPath = minecraftVersionsPath + versions[versionIndex] + separator + versions[versionIndex] + jar;

    return true;
}

std::string GetConsoleLogPath()
{
    std::stringstream ss;

    std::string frameworksPath;
    GetCurrentAppResourcesPath(frameworksPath);
    ss << frameworksPath;
#if defined(WIN32)
    ss << "\\";
#else
    ss << "/";
#endif
    ss << "console.log";

    return ss.str();
}
void GetMinecraftSavesPath(std::string &minecraftSavePath)
{
    std::string minecraftPath;
    GetMinecraftPath(minecraftPath);
    std::string savePath("saves");
    std::string separator("/");
#ifdef WIN32
    separator = "\\";
#endif

    minecraftSavePath = minecraftPath + savePath + separator;
}

// filePath is partial path to structure file
// filePath2 is name of minecraft save folder
void CopyStructureFiles(std::string filePath, std::string filePath2)
{
    std::string srcFolder = "./Data/3D/" + std::string(filePath);

    std::string assetName = filePath.substr(filePath.find_last_of("/") + 1);

    std::string srcPathRoot = srcFolder + "/" + assetName;

    std::string destFolder = "minecraft://" + std::string(filePath2) + "/structure/";
    MCCreateDirectory(destFolder);
    std::string destPathRoot = destFolder + assetName;
    DeleteStoredStructure(assetName);

    std::string srcPath = srcPathRoot + ".nbt";
    std::string destPath = destPathRoot + ".nbt";

    CopyFileOrDirectory(srcPath, destPath);

    std::map<std::string, std::string> foundFiles;
    FindFilesOfType(srcFolder, foundFiles, "nbt");

    // Fix paths of all assets
    std::map<std::string, std::string>::iterator scanIterator = foundFiles.begin();
    while (scanIterator != foundFiles.end())
    {
        srcPath = scanIterator->second;
        destPath = destFolder + scanIterator->first;
        CopyFileOrDirectory(srcPath, destPath);
        scanIterator++;
    }
}

void DeleteStoredStructure(std::string structureName)
{
    std::string srcFolder = "minecraft://" + GetCraftMasterWorlds()->GetCurrentWorldName() + "/structure/";

    ResolvePath(srcFolder);
    std::vector<std::string> dirNames;
    GetDirectoryListing(srcFolder, dirNames);

    // Fix paths of all assets
    std::string coordBlock = structureName + " (";
    std::string rotatedBlock = structureName + " Rotated";
    for (size_t i = 0; i < dirNames.size(); i++)
    {
        std::string extension = dirNames[i].substr(dirNames[i].size() - 3);
        std::string nbtFileName = dirNames[i].substr(0, dirNames[i].size() - 4);
        if (extension == "nbt" &&
            (nbtFileName == structureName ||
             nbtFileName == rotatedBlock ||
             nbtFileName.substr(0, coordBlock.size()) == coordBlock))
        {
            std::string fileToRemove = srcFolder + nbtFileName + ".nbt";
            RemoveFileOrDirectory(fileToRemove);
        }
    }
}
void GetMapPNGPath(std::string worldName, MCDimension dim, std::string &mapPath, std::string &mapNamePart)
{
    std::string worldSavePath;
    GetCraftMasterDataPath(worldSavePath);

    char mapExtensionC[4096];
    sprintf(mapExtensionC, ".png");
    std::string separator("/");

#ifdef WIN32
    separator = "\\";
#endif
    std::string mapExtension(mapExtensionC);

    std::string dimensionString;
    GetDimensionName(dim, dimensionString);

    std::string maps("Maps");
    std::string space(" ");
    std::string outputFolderPath = worldSavePath + maps + separator + worldName + separator;
    outputFolderPath += dimensionString + separator;
    MCCreateDirectory(outputFolderPath);

    if (mapNamePart != "")
    {
        // If it didn't get passed in, we will be adding it later'
        outputFolderPath += worldName + space + mapNamePart + mapExtension;
    }
    else
    {
        outputFolderPath += worldName;
    }
    mapPath = outputFolderPath;
}

void GetMapZoomifyPath(std::string worldName, MCDimension dim, std::string &mapPath)
{
    std::string worldSavePath;
    GetCraftMasterDataPath(worldSavePath);

    std::string dimensionString;
    GetDimensionName(dim, dimensionString);

    std::string separator("/");

#ifdef WIN32
    separator = std::string("\\");
#endif
    std::string maps("Maps");
    std::string mapsPath = worldSavePath + maps + separator;
    //    MCCreateDirectory(mapsPath);
    std::string outputFolderPath = mapsPath + worldName + separator;
    //    MCCreateDirectory(outputFolderPath);
    outputFolderPath += dimensionString + separator;
    //    MCCreateDirectory(outputFolderPath);
    outputFolderPath += worldName;

    mapPath = outputFolderPath;
}

// Java Edition Anvil-region path only. Bedrock worlds use LevelDB under db/
// and must never flow through this helper.
void GetJavaMapRegionPath(std::string worldName, MCDimension dim, std::string &regionPath)
{
    std::string minecraftSavesPath;
    GetMinecraftSavesPath(minecraftSavesPath);

    std::string separator("/");

#ifdef WIN32
    separator = "\\";
#endif
    std::string regionPartialPath;
    GetJavaRegionPath(dim, regionPartialPath);

    std::string dimensionName;
    GetDimensionName(dim, dimensionName);

    regionPath = minecraftSavesPath + worldName + separator + regionPartialPath;
}
void GetCurrentMapPNGPath(std::string &mapPath, std::string &mapNamePart)
{
    GetMapPNGPath(GetCraftMasterWorlds()->GetCurrentWorldName(), GetCraftMasterWorlds()->GetCurrentDimension(), mapPath, mapNamePart);
}

void GetCurrentMapZoomifyPath(std::string &mapPath)
{
    GetMapZoomifyPath(GetCraftMasterWorlds()->GetCurrentWorldName(), GetCraftMasterWorlds()->GetCurrentDimension(), mapPath);
}

void GetRegionFullPath()
{
}
// Relative path for the three built-in Java Edition dimensions only.
// This helper is intentionally Java-specific; Bedrock dimension selection is
// handled by MCBedrockWorld/LevelDB and does not use region directories.
void GetJavaRegionPath(MCDimension dim, std::string &regionPartialPath)
{
    std::string overworldRegionPath("dimensions/minecraft/overworld/region");
    std::string netherRegionPath("dimensions/minecraft/the_nether/region");
    std::string endRegionPath("dimensions/minecraft/the_end/region");
    std::string winseparator("\\");
    std::string macseparator("/");

#ifdef WIN32
    overworldRegionPath = MCReplaceString(overworldRegionPath, macseparator, winseparator);
    netherRegionPath = MCReplaceString(netherRegionPath, macseparator, winseparator);
    endRegionPath = MCReplaceString(endRegionPath, macseparator, winseparator);
#endif
    switch (dim)
    {
    case kDimensionOverworld:
        regionPartialPath = overworldRegionPath;
        break;
    case kDimensionNether:
        regionPartialPath = netherRegionPath;
        break;
    case kDimensionEnd:
        regionPartialPath = endRegionPath;
        break;
    }
}

void GetDimensionName(MCDimension dim, std::string &name)
{
    std::string overworldName("Overworld");
    std::string netherName("Nether");
    std::string endName("End");

    switch (dim)
    {
    case kDimensionOverworld:
        name = overworldName;
        break;
    case kDimensionNether:
        name = netherName;
        break;
    case kDimensionEnd:
        name = endName;
        break;
    }
}

MCDimension GetDimensionID(std::string &name)
{
    std::string overworldName("Overworld");
    std::string netherName("Nether");
    std::string endName("End");

    if (overworldName == name)
        return kDimensionOverworld;
    if (netherName == name)
        return kDimensionNether;
    if (endName == name)
        return kDimensionEnd;

    return kDimensionOverworld;
}

#if defined(__APPLE__) || defined(MACOSX)
#include <CoreFoundation/CFBundle.h>
#include <CoreFoundation/CFUserNotification.h>
#endif
/*

bool AskUserForPassword(std::string &userName, std::string &password)
{
    std::string bodyMessage = "Your Minecraft password is required to continue";
    std::string headerMessage = "Hello " + userName;

    CFUserNotificationRef passwordDialog;
    SInt32 error;
    CFOptionFlags responseFlags;
    int button;
    CFStringRef passwordRef;

    CFStringRef headerMessageCF = CFStringCreateWithCString(kCFAllocatorDefault, headerMessage.c_str(), kCFStringEncodingUTF8);
    CFStringRef bodyMessageCF = CFStringCreateWithCString(kCFAllocatorDefault, bodyMessage.c_str(), kCFStringEncodingUTF8);

    CFMutableDictionaryRef panelDict = CFDictionaryCreateMutable(NULL, 0, &kCFCopyStringDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);

    CFDictionarySetValue(panelDict, kCFUserNotificationAlertHeaderKey, headerMessageCF);

    CFDictionarySetValue(panelDict, kCFUserNotificationAlertMessageKey, bodyMessageCF);

    CFDictionarySetValue(panelDict, kCFUserNotificationTextFieldTitlesKey, CFSTR(""));

    CFDictionarySetValue(panelDict, kCFUserNotificationAlternateButtonTitleKey, CFSTR("Quit"));

    passwordDialog = CFUserNotificationCreate(kCFAllocatorDefault,
                                              0,
                                              kCFUserNotificationPlainAlertLevel
                                              |
                                              CFUserNotificationSecureTextField(0),
                                              &error,
                                              (CFDictionaryRef)panelDict);


    if (error){
        // There was an error creating the password dialog
        CFRelease(passwordDialog);
        return false;
    }

    error = CFUserNotificationReceiveResponse(passwordDialog,
                                              0,
                                              &responseFlags);

    if (error){
        CFRelease(passwordDialog);
        return false;
    }


    button = responseFlags & 0x3;
    if (button == kCFUserNotificationAlternateResponse) {
        CFRelease(passwordDialog);
        return false;
    }

    passwordRef = CFUserNotificationGetResponseValue(passwordDialog,
                                                     kCFUserNotificationTextFieldValuesKey,
                                                     0);

    const CFIndex kCStringSize = 128;
    char temporaryCString[kCStringSize];
    bzero(temporaryCString,kCStringSize);
    CFStringGetCString(passwordRef, temporaryCString, kCStringSize, kCFStringEncodingUTF8);

    password = temporaryCString;

    CFRelease(passwordDialog); // Note that this will release the passwordRef as well

    return true;
}
*/

void GetCurrentAppResourcesPath(std::string &outPath)
{
    int tempSize = 4096;
#if WIN32
    char charStringTemp[4096];
    charStringTemp[0] = 0;

    HINSTANCE currentAppInstance = NULL;
    TCHAR winAppPath[MAX_PATH];
    winAppPath[0] = 0;
    currentAppInstance = GetModuleHandle(NULL);
    if (currentAppInstance == NULL)
        return;

    GetModuleFileName(currentAppInstance, winAppPath, MAX_PATH);
    std::string path(winAppPath);
    outPath = path;
#elif defined(__APPLE__) || defined(MACOSX)
    outPath = "";
    CFBundleRef myAppsBundle = CFBundleGetMainBundle();
    if (myAppsBundle != NULL)
    {
        CFURLRef url = CFBundleCopyBundleURL(myAppsBundle);
        if (url != NULL)
        {
            CFStringRef pathRef = CFURLCopyFileSystemPath(url, kCFURLPOSIXPathStyle);

            char frameworksPath[4096];
            frameworksPath[0] = 0;
            CFStringGetCString(pathRef, frameworksPath, tempSize, kCFStringEncodingUTF8);
            strlcat(frameworksPath, "/Contents/Resources/", tempSize);
            outPath = frameworksPath;
            CFRelease(pathRef);
            CFRelease(url);
        }
    }
#else

#endif
}

// File and Folder Management
int CreateDir(char *destPath)
{
    return MCCreateDirectory(destPath);
}
// Helper function to get a formatted timestamp string
static std::string get_timestamp()
{
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm = *std::localtime(&t); // Not thread-safe, use localtime_s on Windows

    // For a more robust, thread-safe solution, consider libraries like Howard Hinnant's date library or C++20's std::format

    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
    return oss.str();
}

int MCClearLog()
{
    std::string path;
    GetCinterForgeProgressPath(path);
    MCCreateDirectory(path);
    path += std::string("craftmaster_log.txt");
    if (FileExists(path))
    {
        RemoveFileOrDirectory(path);
    }
    return 0;
}
int MCLog(std::string message, std::string statePath)
{
    std::string timestamp = get_timestamp();

    if (!statePath.empty())
    {

        ResolvePath(statePath);
        std::string separator("/");
#if WIN32
        separator = "\\";
#endif
        std::string folderPath = statePath.substr(0, statePath.find_last_of(separator));
        MCCreateDirectory(folderPath);

        std::string progressPath = statePath;
        FILE *f = fopen(progressPath.c_str(), "wb");
        fprintf(f, "[%s] %s\n", timestamp.c_str(), message.c_str());
        fflush(f);
        fclose(f);
    }

    std::string cmPath;
    GetCinterForgeProgressPath(cmPath);
    MCCreateDirectory(cmPath);
    cmPath += std::string("craftmaster_log.txt");
    FILE *f2 = fopen(cmPath.c_str(), "ab");
    if (f2)
    {
        fprintf(f2, "[%s] %s\n", timestamp.c_str(), message.c_str());
        fflush(f2);
        fclose(f2);
    }

    return 1;
}

#include <thread>
int MCCreateDirectory(std::string path, std::string startFrom)
{
    int result = 0;
    ResolvePath(path);
    ResolvePath(startFrom);
    std::string tempPath = path;
    std::string separator("/");
#if WIN32
    separator = "\\";
#endif

    if (path[strlen(path.c_str()) - 1] != separator[0])
    {
        path = path + separator;
    }

    int startIndex = (int)strlen(startFrom.c_str());
    if (startIndex == 0)
    {
        startIndex = 1;
    }
    // int pathLen = (int)strlen(path.c_str());
    startIndex = (int)path.find_first_of(separator, startIndex);

    //    printf("MCCreateDirectory %d\n", startIndex);
    while (startIndex >= 0)
    {
        tempPath = path.substr(0, startIndex);
        std::this_thread::sleep_for(std::chrono::microseconds{10});
        //        printf("MCCreateDirectory %s\n", tempPath.c_str());
        if (!IsDirectory(tempPath))
        {

#if WIN32
            result = _mkdir((const char *)tempPath.c_str());
#else
            result = mkdir((char *)tempPath.c_str(), 0777);
#endif
        }
        startIndex++;
        startIndex = (int)path.find_first_of(separator, startIndex);
    }
    return result;
}

bool IsDirectory(std::string srcPath)
{
    ResolvePath(srcPath);
    struct stat filestats;
    stat(srcPath.c_str(), &filestats);

    if (S_ISDIR(filestats.st_mode))
        return true;

    return false;
}

/**************************************************

Classes for generating file lists for file tree control

**************************************************/

class CraftMasterDirectory
{
public:
    CraftMasterDirectory() {}
    ~CraftMasterDirectory() {}

    virtual void SetPath(std::string path) { fBasePath = path; }
    virtual void SetExtensionFilter(std::string extensionFilter) { fExtensionFilter = extensionFilter; }

    virtual void GetULString(std::string &outString) { outString = ulString; }
    virtual void GetDirectoryListing();
    virtual void GenerateULString();

protected:
    virtual bool GetDirString(std::string dirName);
    virtual void GetLIStringForFile(int i);
    virtual void GetLIStringForFolder(int i);

    bool IsFolder(int i);

    std::string fBasePath;
    std::string fExtensionFilter;

    std::vector<std::string> dirNames;
    std::vector<bool> isDirectory;
    std::vector<std::string> blockColors;
    std::vector<std::string> modelColors;

    std::vector<std::string> dirNames2;
    std::string dirString;
    std::string filePath;

    std::string fileName;
    std::string extension;

    std::string liString;
    std::string ulString;
};

void CraftMasterDirectory::GetDirectoryListing()
{
    ulString += "<ul class=\"jqueryFileTree\" style=\"display: none;\">";
}

bool CraftMasterDirectory::GetDirString(std::string dirName)
{
    if (extension == fExtensionFilter)
    {
        filePath += dirName;
        dirString = "file ext_" + extension;
        return true;
    }
    return false;
}

bool CraftMasterDirectory::IsFolder(int i)
{
    bool isFolder = false;
    if (isDirectory.size() > i)
        isFolder = isDirectory[i];
    else
        isFolder = IsDirectory(fBasePath + dirNames[i]);

    return isFolder;
}

void CraftMasterDirectory::GenerateULString()
{
    for (int i = 0; i < (int)dirNames.size(); i++)
    {
        // Skip Icon files - Mac
        if (!strncmp(dirNames[i].c_str(), "Icon", 4) && strlen(dirNames[i].c_str()) == 5)
            continue;

        filePath = fBasePath + dirNames[i];
        fileName = dirNames[i];

        if (IsFolder(i))
        {
            extension = "";
            GetLIStringForFolder(i);
        }
        else
        {
            extension = fileName.substr(fileName.find_last_of(".") + 1);
            GetLIStringForFile(i);
        }

        ulString += liString;
    }

    ulString += "</ul>";
}

void CraftMasterDirectory::GetLIStringForFolder(int)
{
    dirString = "directory collapsed";
    dirNames2.clear();
    ::GetDirectoryListing(filePath, dirNames2, false);
    filePath += "/";

    // We look inside the folder to see if we find anything
    if (fExtensionFilter != "")
    {
        for (int j = 0; j < dirNames2.size(); j++)
        {
            if (IsDirectory(filePath + dirNames2[j]))
                continue;

            int extensionDotIndex = (int)dirNames2[j].find_last_of(".");

            if (extensionDotIndex != -1)
                extension = dirNames2[j].substr(extensionDotIndex + 1);

            if (GetDirString(dirNames2[j]))
                break;
        }
    }

    liString = "<li class=\"" + dirString + "\"><a href=\"#\" rel=\"" + filePath + "\" >" + fileName + "</a></li>";
}

void CraftMasterDirectory::GetLIStringForFile(int)
{
    liString = "<li class=\"file ext_" + extension + "\"><a href=\"#\" rel=\"" + filePath + "\" >" + fileName + "</a></li>";
}

/**************************************************

Palette Overlay on 3D Screen

**************************************************/

class CraftMaster3DBlocksPaletteDirectory : public CraftMasterDirectory
{

private:
    typedef CraftMasterDirectory _super;

public:
    CraftMaster3DBlocksPaletteDirectory() {}
    ~CraftMaster3DBlocksPaletteDirectory() {}
    virtual void GetDirectoryListing() override;
    virtual void GenerateULString() override;

protected:
    virtual void GetLIStringForFile(int i) override;
};

void CraftMaster3DBlocksPaletteDirectory::GetLIStringForFile(int i)
{
    // Block picker
    int extensionDotIndex = (int)fileName.find_last_of(".");

    fileName = fileName.substr(0, extensionDotIndex);
    std::string finalExtension = urlEncode(fileName);
    ReplaceStringInPlace(finalExtension, "%", "_");

    std::string colorSwatch = "";

    colorSwatch = "<div class='color-box' style = 'background-color: " + modelColors[i] + "; '></div>";
    colorSwatch += "<div class='color-box' style = 'background-color: " + blockColors[i] + "; '></div>";
    filePath += "/" + urlEncode(modelColors[i]);

    liString = "<li class=\"file ext_" + finalExtension + "\">" + colorSwatch + "<a href=\"#\" rel=\"" + filePath + "\" >" + fileName + "</a></li>";
}
void CraftMaster3DBlocksPaletteDirectory::GetDirectoryListing()
{
    _super::GetDirectoryListing();

    ulString += "<li class=\"file ext_import\"><a href=\"#\" rel=\"Save Palette\" >Save Palette</a></li>";

    // This is for viewing a 3d asset's palette
    // Gather up all the colors of the current palette
    CraftMasterPaletteList palette = GetCraftMaster3D()->GetPaletteListFromCurrent3DAsset();
    for (size_t i = 0; i < palette.size(); i++)
    {
        dirNames.push_back(palette[i].fBlockName + ".png");

        std::string colorString;
        GetColorString(palette[i].fModelColor, colorString);
        modelColors.push_back(colorString);
        GetColorString(palette[i].fBlockColor, colorString);
        blockColors.push_back(colorString);
    }
}
void CraftMaster3DBlocksPaletteDirectory::GenerateULString()
{
    _super::GenerateULString();
}

/**************************************************

Signs Popup

Make a Structure Class
Folders - Blocks, Files
Add Location/Volume
Clean up name

**************************************************/

class CraftMasterSignsDirectory : public CraftMasterDirectory
{

private:
    typedef CraftMasterDirectory _super;

public:
    CraftMasterSignsDirectory() {}
    ~CraftMasterSignsDirectory() {}
    virtual void GetDirectoryListing() override;
    virtual void GenerateULString() override;

protected:
    void GetLIStringForFile(int i) override;

private:
    void GetSignList();

    std::vector<std::string> fLocationStrings;
};
void CraftMasterSignsDirectory::GetDirectoryListing()
{
    _super::GetDirectoryListing();

    GetSignList();
}
void CraftMasterSignsDirectory::GenerateULString()
{
    _super::GenerateULString();
}

bool ExtractSignText(const rapidjson::Value &signObject, std::string key, std::string &signText)
{
    std::string delimiter = " ";
    bool foundNonNULL = false;
    std::string jsonString = "";
    // var jsonObject=new Object();

    if (signObject[key.c_str()].GetString() != std::string("null"))
    {
        if (foundNonNULL)
            signText += delimiter;
        foundNonNULL = true;
        jsonString = urlDecode(signObject[key.c_str()].GetString());

        std::vector<std::string> signsStrings = MCSplitStringSTD(jsonString, '\"');
        std::string textString;
        if (signsStrings.size() >= 2)
            textString = signsStrings[signsStrings.size() - 2];
        else
            textString = jsonString;

        MCTrimLeft((char *)(textString.c_str()));
        MCTrimRight((char *)(textString.c_str()));

        signText += textString;
    }

    return foundNonNULL;
}

void GetEntityLocation(const rapidjson::Value &signObject, MC3DIntPoint &location)
{
    location.x = signObject["x"].GetInt();
    location.y = signObject["y"].GetInt();
    location.z = signObject["z"].GetInt();
}

std::string MakeSignString(const rapidjson::Value &signObject)
{
    std::string signString = "";

    ExtractSignText(signObject, "text1", signString);
    ExtractSignText(signObject, "text2", signString);
    ExtractSignText(signObject, "text3", signString);
    ExtractSignText(signObject, "text4", signString);

    return signString;
}

void CraftMasterSignsDirectory::GetSignList()
{
    std::vector<std::string> signPathStrings = MCSplitStringSTD(fBasePath, '/');
    if (!signPathStrings.size())
        return;

    std::string lastPathSection = signPathStrings[signPathStrings.size() - 1];
    if (!lastPathSection.size())
        return;

    std::vector<std::string> fileNameStrings = MCSplitStringSTD(lastPathSection, ' ');
    if (!fileNameStrings.size())
        return;

    bool isRoot = false;
    std::string path = fBasePath;
    ResolvePath(path);
    if (fileNameStrings[fileNameStrings.size() - 1] == "POIs.json")
    {
        isRoot = true;
    }
    else
    {
        // Trim off last character
        std::string trimmedPath = fBasePath.substr(0, fBasePath.size() - 1);
        path = fBasePath.substr(0, trimmedPath.find_last_of("\\/"));
    }

    rapidjson::Document signsJSON;
    GetCraftMasterWorlds()->GetPOIsJSON(path, signsJSON);

    const rapidjson::Value &signJSONArray = signsJSON["signs"]; // Using a reference for consecutive access is handy and faster.

    // Gather Up The Chests and Volumes
    std::vector<std::string> chestNames;
    std::vector<MC3DIntPoint> chestLocations;

    std::map<std::string, MC3DIntBBox> signsMap;

    std::vector<std::string> signStrings;
    std::vector<MC3DIntPoint> signLocations;

    MC3DIntPoint location;

    for (int i = 0; i < (int)signJSONArray.Size(); i++)
    {
        const rapidjson::Value &signObject = signJSONArray[i];

        std::string signString = MakeSignString(signObject);
        if (signString != "")
        {
            GetEntityLocation(signObject, location);

            signStrings.push_back(signString);
            signLocations.push_back(location);

            // Check for matching sign name
            if (signsMap.find(signString) == signsMap.end())
            {
                MC3DIntBBox volume;
                volume.min.x = location.x;
                volume.min.y = location.y;
                volume.min.z = location.z;
                volume.max = volume.min;

                signsMap[signString] = volume;
            }
            else
            {
                if (location.x < signsMap[signString].min.x)
                    signsMap[signString].min.x = location.x;
                if (location.y < signsMap[signString].min.y)
                    signsMap[signString].min.y = location.y;
                if (location.z < signsMap[signString].min.z)
                    signsMap[signString].min.z = location.z;

                if (location.x > signsMap[signString].max.x)
                    signsMap[signString].max.x = location.x;
                if (location.y > signsMap[signString].max.y)
                    signsMap[signString].max.y = location.y;
                if (location.z > signsMap[signString].max.z)
                    signsMap[signString].max.z = location.z;
            }

            const rapidjson::Value &chestObject = signObject["chest"];

            // Older JSON this was a string
            if (chestObject.GetType() == rapidjson::kArrayType && chestObject.Size() && signString.size())
            {
                chestNames.push_back(signString);
                chestLocations.push_back(location);
            }
        }
    }

    // Build the entry
    if (signStrings.size())
    {

        // Iterate over the signs map and add any signs whose "MineCraft Volume" is >= 1
        std::map<std::string, MC3DIntBBox> volumes;
        typedef std::map<std::string, MC3DIntBBox>::iterator iterator_bboxes;

        for (iterator_bboxes it_signs = signsMap.begin(); it_signs != signsMap.end(); it_signs++)
        {
            MC3DIntBBox signBBox = it_signs->second;
            if (signBBox.MinecraftVolume() >= 1)
            {
                volumes[it_signs->first] = signBBox;
            }
        }

        int signsPerFolder = 25;
        if (isRoot)
        {
            if (volumes.size())
            {
                dirNames.push_back("Volumes");
                isDirectory.push_back(true);
                fLocationStrings.push_back("");
            }

            if (chestNames.size())
            {
                dirNames.push_back("Chests");
                isDirectory.push_back(true);
                fLocationStrings.push_back("");
            }

            // We need folders for single signs
            fBasePath += "/";
            if (1) // signStrings.size() > signsPerFolder)
            {
                int numGroups = (int)signStrings.size() / signsPerFolder;
                if (signStrings.size() % signsPerFolder)
                    numGroups++;
                for (int group = 0; group < numGroups; group++)
                {
                    std::string dirString2 = "";
                    dirString2 += "Single Signs (";
                    dirString2 += std::to_string(group * signsPerFolder + 1);
                    dirString2 += "-";
                    dirString2 += std::to_string((group + 1) * signsPerFolder + 1);
                    dirString2 += ")";
                    dirNames.push_back(dirString2);
                    isDirectory.push_back(true);
                    fLocationStrings.push_back("");
                }
            }
            else
            {
                dirNames.push_back("Single Signs");
                fLocationStrings.push_back("");
                isDirectory.push_back(true);
            }
        }
        else
        {

            if (lastPathSection.find("Single Signs (") != std::string::npos)
            {
                // Single signs - get the range
                std::vector<std::string> vector1 = MCSplitStringSTD(lastPathSection, '(');
                std::vector<std::string> vector2 = MCSplitStringSTD(vector1[vector1.size() - 1], ')');
                std::vector<std::string> rangeVector = MCSplitStringSTD(vector2[0], '-');

                int startSign = atoi(rangeVector[0].c_str()) - 1;
                int endSign = atoi(rangeVector[1].c_str()) - 1;
                if (endSign > signLocations.size())
                    endSign = (int)signLocations.size();
                for (size_t i = startSign; i < endSign; i++)
                {
                    dirNames.push_back(signStrings[i]);
                    isDirectory.push_back(false);
                    std::string signLocationString = "/" + std::to_string(signLocations[i].x) + "," + std::to_string(signLocations[i].y) + "," + std::to_string(signLocations[i].z);
                    fLocationStrings.push_back(signLocationString);
                }
            }
            else if (lastPathSection.find("Chests") != std::string::npos)
            {
                for (int i = 0; i < chestNames.size(); i++)
                {
                    dirNames.push_back(chestNames[i]);
                    isDirectory.push_back(false);

                    location = chestLocations[i];
                    std::string chestLocationString = "/" + std::to_string(location.x) + "," + std::to_string(location.y) + "," + std::to_string(location.z);
                    fLocationStrings.push_back(chestLocationString);
                }
            }
            else if (lastPathSection.find("Volumes") != std::string::npos)
            {

                for (iterator_bboxes it_volumes = volumes.begin(); it_volumes != volumes.end(); it_volumes++)
                {
                    dirNames.push_back(it_volumes->first);
                    isDirectory.push_back(false);

                    location = it_volumes->second.min;
                    MC3DIntPoint size = it_volumes->second.size;

                    std::string volumeLocationString = "/" + std::to_string(location.x) + "," + std::to_string(location.y) + "," + std::to_string(location.z);
                    volumeLocationString += "/" + std::to_string(size.x) + "," + std::to_string(size.y) + "," + std::to_string(size.z);

                    fLocationStrings.push_back(volumeLocationString);
                }
            }
        }
    }
}
void CraftMasterSignsDirectory::GetLIStringForFile(int i)
{
    liString = "<li class=\"file ext_sign\"><a href=\"#\" rel=\"" + filePath + fLocationStrings[i] + "\" >" + fileName + "</a></li>";
}

/**************************************************

Directory Browser

**************************************************/

class CraftMasterDiskDirectory : public CraftMasterDirectory
{

private:
    typedef CraftMasterDirectory _super;

public:
    CraftMasterDiskDirectory() {}
    ~CraftMasterDiskDirectory() {}
    virtual void GetDirectoryListing() override;
    virtual void GenerateULString() override;
};

void CraftMasterDiskDirectory::GetDirectoryListing()
{
    _super::GetDirectoryListing();

    ::GetDirectoryListing(fBasePath, dirNames, false);
}
void CraftMasterDiskDirectory::GenerateULString()
{
    _super::GenerateULString();
}

/**************************************************

Worlds Popup

**************************************************/

class CraftMasterWorldsDirectory : public CraftMasterDiskDirectory
{

private:
    typedef CraftMasterDiskDirectory _super;

public:
    CraftMasterWorldsDirectory() {}
    ~CraftMasterWorldsDirectory() {}

    virtual void GetDirectoryListing() override;

protected:
    void GetLIStringForFolder(int i) override;
};

void CraftMasterWorldsDirectory::GetLIStringForFolder(int)
{
    std::string thumbPath = "../../../Data/Maps/" + urlEncode(fileName) + "/Overworld/" + urlEncode(fileName) + "%20Thumbnail.png";
    liString = "<li class=\"asset\"><a href=\"#\" rel=\"" + filePath + "\" ><img href=\"#\" class=\"assetThumb\" src=\"" + thumbPath + "\"/><span class=\"assetName\">" + fileName + "</span></a></li>";
}

void CraftMasterWorldsDirectory::GetDirectoryListing()
{
    _super::GetDirectoryListing();

    std::vector<std::string> directoryNames = dirNames;
    dirNames.clear();

    for (size_t i = 0; i < directoryNames.size(); i++)
    {
        if (!IsDirectory(fBasePath + directoryNames[i]))
            continue;

        if (!FileExists(fBasePath + directoryNames[i] + "/level.dat"))
            continue;

        if (directoryNames[i].find(".UNDO") != std::string::npos)
            continue;

        dirNames.push_back(directoryNames[i]);
    }

    ulString += "<li class=\"file ext_import\"><a href=\"#\" rel=\"Import World\" >Import World</a></li>";
    ulString += "<li class=\"file ext_organize\"><a href=\"#\" rel=\"Organize Worlds\" >Organize Worlds</a></li>";
    ulString += "<li class=\"file ext_update\"><a href=\"#\" rel=\"Update All Maps\" >Update All Maps</a></li>";
    ulString += "<li class=\"file ext_add\"><a href=\"#\" rel=\"Update New Maps\" >Update New Maps</a></li>";

    //	if(GetCraftMasterWorlds()->ScanForWorldUpdates())
    //	{
    //		//A new world is here - let the client know
    //		std::string message = "UpdateProperties('Worlds');";
    //		GetCraftMasterServers()->PushServerMessageToJavaScriptNextIdle(message);
    //	}
}

/**************************************************

Structures Popup

**************************************************/

class CraftMasterStructuresDirectory : public CraftMasterDiskDirectory
{

private:
    typedef CraftMasterDiskDirectory _super;

public:
    CraftMasterStructuresDirectory() {}
    ~CraftMasterStructuresDirectory() {}
    virtual void GetDirectoryListing() override;

protected:
    void GetLIStringForFile(int i) override;

private:
    void GetStructureList();

    std::vector<std::string> fLocationStrings;
};
void CraftMasterStructuresDirectory::GetDirectoryListing()
{
    ulString += "<ul class=\"jqueryFileTree\" style=\"display: none;\">";

    if (fBasePath.find("Stored Structures") == -1 &&
        fBasePath.find("Placed Structures") == -1)
        ulString += "<li class=\"file ext_organize\"><a href=\"#\" rel=\"Organize Structures\" >Organize Structures</a></li>";

    GetStructureList();
}

void CraftMasterStructuresDirectory::GetStructureList()
{
    std::vector<std::string> structurePathStrings = MCSplitStringSTD(fBasePath, '/');
    if (!structurePathStrings.size())
        return;

    std::string lastPathSection = structurePathStrings[structurePathStrings.size() - 1];
    if (!lastPathSection.size())
        return;

    std::string separator = "/";
#if WIN32
    separator = "\\";
#endif
    bool isRoot = false;
    std::string path = fBasePath;

    if (lastPathSection == "structure")
    {
        isRoot = true;
    }
    else
    {
        // Trim off last character - and then trim off the artifical folder
        std::string trimmedPath = fBasePath.substr(0, fBasePath.size() - 1);
        path = fBasePath.substr(0, trimmedPath.find_last_of("\\/"));
        fBasePath = path + separator;
    }

    rapidjson::Document signsJSON;
    std::string pngPath;
    std::string mapNameExtension("POIs");
    GetCurrentMapPNGPath(pngPath, mapNameExtension);

    std::string jsonPath;
    jsonPath = pngPath.substr(0, pngPath.find_last_of(".")) + ".json";

    GetCraftMasterWorlds()->GetPOIsJSON(jsonPath, signsJSON);

    const rapidjson::Value &structureArray = signsJSON["structures"]; // Using a reference for consecutive access is handy and faster.

    std::vector<std::string> structureBlockNames;
    std::vector<std::string> structureBlockLocationStrings;
    std::vector<std::string> structureSaveFiles;

    ::GetDirectoryListing(path, dirNames, false);
    structureSaveFiles = dirNames;

    dirNames.clear();
    fLocationStrings.clear();
    isDirectory.clear();

    MC3DIntPoint location;

    for (size_t i = 0; i < structureArray.Size(); i++)
    {
        const rapidjson::Value &structureObject = structureArray[(rapidjson::SizeType)i];

        // Works for structures too

        std::string structureName = structureObject["name"].GetString();

        if (structureObject["mode"].GetString() == std::string("LOAD") ||
            structureObject["mode"].GetString() == std::string("SAVE"))
        {

            structureBlockNames.push_back(structureName);

            GetEntityLocation(structureObject, location);

            location.x += structureObject["posX"].GetInt();
            location.y += structureObject["posY"].GetInt();
            location.z += structureObject["posZ"].GetInt();

            MC3DIntPoint size;
            size.x = structureObject["sizeX"].GetInt();
            size.y = structureObject["sizeY"].GetInt();
            size.z = structureObject["sizeZ"].GetInt();

            std::string volumeLocationString = "/" + std::to_string(location.x) + "," + std::to_string(location.y) + "," + std::to_string(location.z);
            volumeLocationString += "/" + std::to_string(size.x) + "," + std::to_string(size.y) + "," + std::to_string(size.z);
            structureBlockLocationStrings.push_back(volumeLocationString);
        }
    }

    // Build the entry
    if (structureBlockNames.size() || structureSaveFiles.size())
    {

        if (isRoot)
        {
            if (structureSaveFiles.size())
            {
                dirNames.push_back("Stored Structures");
                isDirectory.push_back(true);
                fLocationStrings.push_back("");
            }

            if (structureBlockNames.size())
            {
                dirNames.push_back("Placed Structures");
                isDirectory.push_back(true);
                fLocationStrings.push_back("");
            }
        }
        else
        {

            if (lastPathSection.find("Stored Structures") != std::string::npos)
            {
                // We don't want to show any multi-block structures in the file list
                // So, we find any files with (0,0,0).nbt in it and skip those

                std::map<std::string, std::string> rotatedFileNames;
                std::string rotatedString(" (0,0,0).nbt");
                int r = 0;
                for (r = 0; r < structureSaveFiles.size(); r++)
                {
                    if (structureSaveFiles[r].find(rotatedString) != -1)
                    {
                        std::string rotatedFileName = structureSaveFiles[r].substr(0, structureSaveFiles[r].size() - rotatedString.size());
                        rotatedFileNames[rotatedFileName] = r;
                    }
                }

                for (int j = 0; j < structureSaveFiles.size(); j++)
                {
                    size_t lastPeriod = structureSaveFiles[j].find_last_of('.');
                    std::string noExtension1 = structureSaveFiles[j].substr(0, lastPeriod);
                    size_t lastParen = noExtension1.find_last_of('(');
                    std::string noExtension = noExtension1;
                    if (lastParen >= 3)
                        noExtension = noExtension1.substr(0, lastParen - 1);

                    std::string baseFileName = "";
                    bool isMultiFile = false;
                    if (rotatedFileNames.find(noExtension) != rotatedFileNames.end())
                    {
                        baseFileName = rotatedFileNames.find(noExtension)->first;
                        isMultiFile = true;
                    }

                    if ((!isMultiFile &&
                         structureSaveFiles[j].find(" Rotated.nbt") == -1) ||
                        (isMultiFile &&
                         structureSaveFiles[j].substr(0, structureSaveFiles[j].size() - 4) == baseFileName))
                    {
                        dirNames.push_back(structureSaveFiles[j]);
                        isDirectory.push_back(false);

                        // No location
                        fLocationStrings.push_back("");
                    }
                }
            }
            else if (lastPathSection.find("Placed Structures") != std::string::npos)
            {
                for (int j = 0; j < structureBlockNames.size(); j++)
                {
                    dirNames.push_back(urlDecode(structureBlockNames[j]));
                    isDirectory.push_back(false);

                    // No location
                    fLocationStrings.push_back(structureBlockLocationStrings[j]);
                }
            }
        }
    }
}
void CraftMasterStructuresDirectory::GetLIStringForFile(int i)
{
    liString = "<li class=\"file ext_nbt\"><a href=\"#\" rel=\"" + filePath + fLocationStrings[i] + "\" >" + fileName + "</a></li>";
}

/**************************************************

Block List Tree

**************************************************/

class CraftMasterBlocksDirectory : public CraftMasterDiskDirectory
{

private:
    typedef CraftMasterDiskDirectory _super;

public:
    CraftMasterBlocksDirectory() {}
    ~CraftMasterBlocksDirectory() {}

protected:
    virtual void GetLIStringForFile(int i) override;
};

void CraftMasterBlocksDirectory::GetLIStringForFile(int)
{
    // fileName is a block png names
    // final extension is the encoded name of the block (which is a Block name in the jqueryFileTree.css)

    int extensionDotIndex = (int)fileName.find_last_of(".");

    fileName = fileName.substr(0, extensionDotIndex);
    std::string finalExtension = urlEncode(fileName);
    ReplaceStringInPlace(finalExtension, "%", "_");

    liString = "<li class=\"file ext_" + finalExtension + "\"><a href=\"#\" rel=\"" + filePath + "\" >" + fileName + "</a></li>";
}

/**************************************************

Palette List Tree

**************************************************/

class CraftMasterPaletteListDirectory : public CraftMasterDiskDirectory
{

private:
    typedef CraftMasterDiskDirectory _super;

public:
    CraftMasterPaletteListDirectory() {}
    ~CraftMasterPaletteListDirectory() {}
    virtual void GetDirectoryListing() override;

protected:
    virtual bool GetDirString(std::string dirName) override;
};

bool CraftMasterPaletteListDirectory::GetDirString(std::string dirName)
{
    // Folders show as items if they have a png inside them - it's a valid palette
    if (extension == "png")
    {
        dirString = "file ext_" + fExtensionFilter;
        return true;
    }

    return false;
}

void CraftMasterPaletteListDirectory::GetDirectoryListing()
{
    _super::GetDirectoryListing();
    if (fBasePath == "./Data/Palettes/")
        ulString += "<li class=\"file ext_organize\"><a href=\"#\" rel=\"Organize Palettes\" >Organize Palettes</a></li>";
}

/**************************************************

3D Tree

**************************************************/

class CraftMaster3DDirectory : public CraftMasterDiskDirectory
{

private:
    typedef CraftMasterDiskDirectory _super;

public:
    CraftMaster3DDirectory() {}
    ~CraftMaster3DDirectory() {}
    virtual void GetDirectoryListing() override;
    virtual void GetLIStringForFolder(int) override;
};

void CraftMaster3DDirectory::GetDirectoryListing()
{
    if (GetCraftMaster3D()->Scan3DFiles())
    {
        GetCraftMaster3D()->Write3DJSON();
        //		GetCraftMasterServers()->PushServerMessageToJavaScriptNextIdle("CraftMaster.gDontReloadProperties=true; UpdateProperties('3D');");
    }

    _super::GetDirectoryListing();

    if (fBasePath == "./Data/3D/")
    {
        ulString += "<li class=\"file ext_import\"><a href=\"#\" rel=\"Import 2D/3D\" >Import 2D/3D</a></li>";
        ulString += "<li class=\"file ext_organize\"><a href=\"#\" rel=\"Organize 3D Objects\" >Organize 3D Objects</a></li>";
    }
}

void CraftMaster3DDirectory::GetLIStringForFolder(int)
{

    std::string basePath = "./Data/3D/";

    size_t index = filePath.find("Data/3D/");
    std::string inputPartialPath;
    if (index == -1)
    {
        inputPartialPath = filePath;
    }
    else
    {
        inputPartialPath = filePath.substr(index + 8);
    }

    std::string name = inputPartialPath;

    std::string assetPath = GetCraftMaster3D()->GetModelPath(name);

    MC3D asset;
    std::string pathToAssetID = filePath + "/" + GetCraftMaster3D()->GetModelID(name);

#ifdef HAVE_CM_SUPPORT_LIBS
    if (!GetCraftMaster3D()->IsAssetValid(pathToAssetID, asset))
    {
        _super::GetLIStringForFolder(0);
        return;
    }
#endif

    // Thumbnail css
    size_t dotIndex = assetPath.find_last_of(".");
    std::string thumbPath = "../../." + urlEncode(assetPath.substr(0, dotIndex + 1) + "cob.png"); //,false);

    liString = "<li class=\"asset\"><a href=\"#\" rel=\"" + assetPath + "\" ><img href=\"#\" class=\"assetThumb\" src=\"" + thumbPath + "\"/><span class=\"assetName\">" + fileName + "</span></a></li>";
    //	liString = "<li class=\"asset\"><a href=\"#\" rel=\"" + filePath + "\" ><img href=\"#\" class=\"assetThumb\" src=\"" + thumbPath + "\"/><span class=\"assetName\">" + fileName + "</span></a></li>";
}

/**************************************************

3D Tree - Worlds

**************************************************/

class CraftMaster3DPlacementDirectory : public CraftMaster3DDirectory
{

private:
    typedef CraftMasterDiskDirectory _super;

public:
    CraftMaster3DPlacementDirectory() {}
    ~CraftMaster3DPlacementDirectory() {}
    virtual void GetDirectoryListing() override;
};

void CraftMaster3DPlacementDirectory::GetDirectoryListing()
{
    _super::GetDirectoryListing();
}

/**************************************************

Current Palette Tree

**************************************************/

class CraftMasterCurrentPaletteDirectory : public CraftMasterBlocksDirectory
{

private:
    typedef CraftMasterBlocksDirectory _super;

public:
    CraftMasterCurrentPaletteDirectory() {}
    ~CraftMasterCurrentPaletteDirectory() {}
    virtual void GetDirectoryListing() override;
};

void CraftMasterCurrentPaletteDirectory::GetDirectoryListing()
{
    _super::GetDirectoryListing();

    ulString += "<li class=\"file ext_add\"><a href=\"#\" rel=\"Add Block\" >Add Block</a></li>";
}

/**************************************************

Replace Block Tree

**************************************************/

class CraftMasterReplaceBlockDirectory : public CraftMasterBlocksDirectory
{

private:
    typedef CraftMasterBlocksDirectory _super;

public:
    CraftMasterReplaceBlockDirectory() {}
    ~CraftMasterReplaceBlockDirectory() {}
    virtual void GetDirectoryListing() override;
};

void CraftMasterReplaceBlockDirectory::GetDirectoryListing()
{
    _super::GetDirectoryListing();
    if (fBasePath == "./Data/Palettes/")
        ulString += "<li class=\"file ext_delete\"><a href=\"#\" rel=\"Delete Block\" >Delete Block</a></li>";
}

/**************************************************

C Funtion for getting directory listing as a UL for the TreeView overlay

**************************************************/

int GetDirectoryListingUL(std::string path_i, std::string extensionFilter, std::string &ulString, bool)
{
    // extensionFilter is tricky....
    // If you get a folder and it contains one of these kinds of files
    //	Make the folder look like a file of that type

    CraftMasterDirectory *directory = NULL;

    // Figure out which one to create...
    if (extensionFilter == "palette")
    {
        directory = (CraftMasterDirectory *)new CraftMaster3DBlocksPaletteDirectory;
    }
    else if (extensionFilter == "sign")
    {
        directory = (CraftMasterDirectory *)new CraftMasterSignsDirectory;
    }
    else if (extensionFilter == "nbt")
    {
        directory = (CraftMasterDirectory *)new CraftMasterStructuresDirectory;
    }
    else if (extensionFilter == "world")
    {
        directory = (CraftMasterDirectory *)new CraftMasterWorldsDirectory;
    }
    else if (extensionFilter == "block")
    {
        directory = (CraftMasterDirectory *)new CraftMasterBlocksDirectory;
    }
    else if (extensionFilter == "block_replace")
    {
        directory = (CraftMasterDirectory *)new CraftMasterReplaceBlockDirectory;
    }
    else if (extensionFilter == "current_palette")
    {
        directory = (CraftMasterDirectory *)new CraftMasterCurrentPaletteDirectory;
    }

    else if (extensionFilter == "palette_list")
    {
        directory = (CraftMasterDirectory *)new CraftMasterPaletteListDirectory;
    }
    else if (extensionFilter == "schematic")
    {
        directory = (CraftMasterDirectory *)new CraftMaster3DPlacementDirectory;
    }
    else if (extensionFilter == "cob")
    {
        directory = (CraftMasterDirectory *)new CraftMaster3DDirectory;
    }
    else
    {
        // It's just a directory of stuff on disk
        directory = (CraftMasterDirectory *)new CraftMasterDiskDirectory;
    }

    if (!directory)
        return 0;

    directory->SetPath(urlDecode(urlDecode(path_i)));
    directory->SetExtensionFilter(extensionFilter);

    directory->GetDirectoryListing();
    directory->GenerateULString();

    directory->GetULString(ulString);

    delete directory;

    return 0;
}

int GetDirectoryListingAsJSON(std::string path, std::string &json, bool onlyDirectories)
{
    std::vector<std::string> dirNames;
    GetDirectoryListing(path, dirNames, onlyDirectories);

    json = "{\"directory\":[";
    for (size_t i = 0; i < dirNames.size(); i++)
    {
        if (!strncmp(dirNames[i].c_str(), "Icon", 4) && strlen(dirNames[i].c_str()) == 5)
            continue;
        json += "{";

        json += "\"name\":\"" + dirNames[i] + "\",";
        std::string separator = "/";
        if (path[path.size() - 1] == '/')
            separator = "";

        json += "\"path\":\"" + path + separator + dirNames[i] + "\"";
        // Path..
        json += "}";
        if (i < dirNames.size() - 1)
            json += ",";
    }

    json += "] }";

    return 0;
}

int FindFilesOfType(std::string path, std::map<std::string, std::string> &paths, std::string extensionToFind)
{
    std::string wwwPath;
    GetCurrentWWWPath(wwwPath);
    //	size_t wwwPathLen = wwwPath.size();

    std::string partialPath = wwwPath + path.substr(2);

    std::vector<std::string> filePaths;
    MCCCollectPathsFromDirectory(path, filePaths);
    for (int i = 0; i < (int)filePaths.size(); i++)
    {
        std::string extension = filePaths[i].substr(filePaths[i].find_last_of(".") + 1);
        if (extension == extensionToFind)
        {
            size_t srcPathLen = partialPath.size();
            std::string fileName = filePaths[i].substr(srcPathLen + 1);
            paths[fileName] = filePaths[i];
        }
    }
    return (0);
}

int MCCCollectPathsFromDirectory(std::string srcPath, std::vector<std::string> &filePaths)
{
    std::string originalSrc = srcPath;

    if (srcPath[0] == '.')
    {
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
        wwwPath += srcPath.substr(2);
        srcPath = wwwPath;
    }

    struct stat filestats;
    stat(srcPath.c_str(), &filestats);

    if (S_ISDIR(filestats.st_mode))
    {
        // Recurse
        DIR *dir;     /* Directory */
        dirent *dent; /* Directory entry */
        dir = opendir(srcPath.c_str());

        while (dir && (dent = readdir(dir)) != NULL)
        {
            if (dent->d_name[0] == 0)
                continue;
            else if (strlen(dent->d_name) == 1 && dent->d_name[0] == '.')
                continue;
            else if (strlen(dent->d_name) == 2 && dent->d_name[0] == '.' && dent->d_name[1] == '.')
                continue;

            char fullSrcPath[2048]; // , fullDestPath[2048];
            if (srcPath[strlen(srcPath.c_str()) - 1] == '/')
                sprintf(fullSrcPath, "%s%s", srcPath.c_str(), dent->d_name);
            else
                sprintf(fullSrcPath, "%s/%s", srcPath.c_str(), dent->d_name);

            MCCCollectPathsFromDirectory(fullSrcPath, filePaths);
        }
        if (dir)
            closedir(dir);
    }
    else
    {
        filePaths.push_back(srcPath);
    }

    return true;
}

int GetDirectoryListing(std::string path, std::vector<std::string> &dirNames, bool onlyDirectories)
{

    ResolvePath(path);

    struct dirent *de = (struct dirent *)1; // NULL;
    DIR *d = NULL;

    d = opendir(path.c_str());
    if (d == NULL)
    {
        // perror("Couldn't open directory");
        return (2);
    }
#if WIN32
    std::string separator = "\\";
#else
    std::string separator = "/";
#endif
    // Loop while not NULL
    while (de)
    {
        de = readdir(d);
        if (de)
        {

            char fullPath[2048];
            if (path[path.size() - 1] == '/' || path[path.size() - 1] == '\\')
                sprintf(fullPath, "%s%s", path.c_str(), de->d_name);
            else
                sprintf(fullPath, "%s%s%s", path.c_str(), separator.c_str(), de->d_name);

            if (de->d_name[0] == 0)
                continue;
            else if (strlen(de->d_name) == 1 && de->d_name[0] == '.')
                continue;
            else if (strlen(de->d_name) == 2 && de->d_name[0] == '.' && de->d_name[1] == '.')
                continue;

            // printf("%s\n",de->d_name);
            if ((!onlyDirectories ||
                 (onlyDirectories && IsDirectory(fullPath))))
            {
                std::string tempString(de->d_name);

                dirNames.push_back(tempString);
            }
        }
    }
    closedir(d);
    return (0);
}
bool CheckDeveloperMode()
{
    std::string wwwPath;
    GetCurrentWWWPath(wwwPath);
    std::string developerCookie = wwwPath + "developer_mode.json";
    FILE *f = fopen(developerCookie.c_str(), "rb");
    if (f)
    {
        fclose(f);
        return true;
    }
    return false;
}

void ToggleDeveloperMode()
{
    std::string wwwPath;
    GetCurrentWWWPath(wwwPath);
    std::string developerCookie = wwwPath + "developer_mode.json";
    if (CheckDeveloperMode())
    {
        remove(developerCookie.c_str());
    }
    else
    {
        FILE *f2 = fopen(developerCookie.c_str(), "wb");
        fprintf(f2, "Developer");
        fclose(f2);
    }
}
void GetCurrentWWWPath(std::string &wwwPath)
{
    // Both build configurations stage the same Hugo dev website layout into
    // the application.  Runtime paths must point at that staged snapshot,
    // never at a mutable Builds/websites source directory.
    const std::filesystem::path wwwRoot =
        CinterForgeBundledResourceRootPath() / "websites" / "dev";
    wwwPath = CinterForgeEnsureTrailingSeparator(wwwRoot);
}

bool RemoveFileOrDirectory(std::string path)
{

    ResolvePath(path);

    DIR *dir;
    dirent *dent;
    dir = opendir(path.c_str());

    while (dir && (dent = readdir(dir)) != NULL)
    {
        char fullPath[2048];
#if WIN32
        sprintf(fullPath, "%s\\%s", path.c_str(), dent->d_name);
#else
        sprintf(fullPath, "%s/%s", path.c_str(), dent->d_name);
#endif
        if (dent->d_name[0] == 0)
            continue;
        else if (strlen(dent->d_name) == 1 && dent->d_name[0] == '.')
            continue;
        else if (strlen(dent->d_name) == 2 && dent->d_name[0] == '.' && dent->d_name[1] == '.')
            continue;
        else if (IsDirectory(fullPath))
            RemoveFileOrDirectory(fullPath);
        else
            remove(fullPath);
    }
    if (dir)
        closedir(dir);
#if WIN32
    if (IsDirectory(path))
    {
        if (_rmdir(path.c_str()))
        {
            return false;
        }
    }
    else
    {
        remove(path.c_str());
    }
#else
    remove(path.c_str());
#endif
    return true;
}

size_t ReplaceMTLString(char *copyBuffer, size_t &bufLen, std::string srcPath, std::string destPath)
{
    if (!copyBuffer || !bufLen)
        return bufLen;
    if (srcPath == "")
        return bufLen;
    if (destPath == "")
        return bufLen;

    if (srcPath.find_last_of(".") == std::string::npos)
        return bufLen;

    if (srcPath.find_last_of("\\/") == std::string::npos)
        return bufLen;

    std::string extension = srcPath.substr(srcPath.find_last_of(".") + 1);
    if (extension == "")
        return bufLen;

    std::string objExtension("obj");
    std::string mtlExtension("mtl");

    // String off file names of template and block
    std::string srcFileName = srcPath.substr(srcPath.find_last_of("\\/") + 1);
    std::string destFileName = destPath.substr(destPath.find_last_of("\\/") + 1);

    std::string srcName = srcFileName.substr(0, srcFileName.find_last_of("."));
    std::string destName = destFileName.substr(0, destFileName.find_last_of("."));

    std::string bufferString(copyBuffer);

    if (extension == objExtension)
    {
        // Replace template string inside copybuffer with destPath
        size_t findIndex = bufferString.find(srcName);
        if (findIndex == std::string::npos)
            return bufLen;

        bufferString = bufferString.replace(findIndex, srcName.length(), destName);
        strcpy(copyBuffer, bufferString.c_str());
        bufLen = strlen(bufferString.c_str());
    }

    else if (extension == mtlExtension)
    {
        srcName += ".png";
        destName += ".png";

        // Replace template string inside copybuffer with destPath
        size_t findIndex = bufferString.find(srcName);
        if (findIndex == std::string::npos)
            return bufLen;

        while (findIndex != std::string::npos)
        {
            bufferString = bufferString.replace(findIndex, srcName.length(), destName);
            findIndex = bufferString.find(srcName);
        }
        strcpy(copyBuffer, bufferString.c_str());
        bufLen = strlen(bufferString.c_str());
    }
    return bufLen;
}

bool LinkFileOrDirectory(std::string srcPath, std::string destPath)
{

    ResolvePath(srcPath);
    ResolvePath(destPath);

    int result = 0;
#if WIN32
    /*TCHAR wideCharSrc[4096];
    TCHAR wideCharDest[4096];

    srcPath += "\\";
    destPath += "\\";
    destPath = ".\\minecraft_server.win\\Every Block\\";
    MCUtf8ToUtf16((UTF8*)srcPath.c_str(), (UTF16*)wideCharSrc, 4096);
    MCUtf8ToUtf16((UTF8*)destPath.c_str(), (UTF16*)wideCharDest,4096);

    BOOLEAN success = CreateSymbolicLink(wideCharDest, wideCharSrc, SYMBOLIC_LINK_FLAG_DIRECTORY);
    if (success)
        result = 0;
    else
    {
        DWORD lastError = GetLastError();
        printf("%d", lastError);
        result = 1;
    }*/
#else
    result = symlink(srcPath.c_str(), destPath.c_str());
#endif

    if (result)
        return 1;

    return 0;
}

bool ResolvePath(std::string &srcPath)
{
    // An empty path is not a valid resource reference. In particular, do not
    // index srcPath[0] before checking its length.
    if (srcPath.empty())
        return false;

    if (srcPath[0] == '.')
    {
        std::string wwwPath;
        GetCinterForgeDataPath(wwwPath);
        if (srcPath.size() > 2)
            wwwPath += urlDecode(srcPath.substr(2));
        srcPath = wwwPath;
    }
    if (srcPath.size() > 5 && srcPath.find("user?") != std::string::npos)
    {
        std::string partialPath = srcPath.substr(srcPath.find("user?") + 5);
        std::string decodedPartialPath = urlDecode(partialPath);

        // Route only explicit Templates/ references to the canonical template
        // root. A filename containing "Templates" is not a template request.
        const std::string templateReference =
            !decodedPartialPath.empty() && decodedPartialPath.front() == '/'
                ? decodedPartialPath.substr(1)
                : decodedPartialPath;
        if (templateReference.rfind("Templates/", 0) == 0 ||
            templateReference.rfind("Templates\\", 0) == 0)
        {
            // Template-card runtime assets come from the active build behavior.
            // Debug can fall back to source Builds/Templates. Release is Production:
            // installed Pack templates should be materialized under the Steam
            // storage root at DLC/PlugIns/Templates.
            std::string templatesPath;
            CinterForgeGetTemplatesRuntimePath(templatesPath);
            std::string relativeTemplatePath = decodedPartialPath;
            if (relativeTemplatePath.rfind("/", 0) == 0)
                relativeTemplatePath = relativeTemplatePath.substr(1);
            if (relativeTemplatePath.rfind("Templates/", 0) == 0)
                relativeTemplatePath = relativeTemplatePath.substr(10);
            if (relativeTemplatePath.rfind("Templates\\", 0) == 0)
                relativeTemplatePath = relativeTemplatePath.substr(10);
            srcPath = templatesPath + relativeTemplatePath;
        }
        else if (decodedPartialPath.rfind("/Cards/", 0) == 0 || decodedPartialPath.rfind("Cards/", 0) == 0)
        {
            std::string cardsPath;
            GetCinterForgeCardsPath(cardsPath);
            std::string relativeCardsPath = decodedPartialPath;
            if (relativeCardsPath.rfind("/Cards/", 0) == 0)
                relativeCardsPath = relativeCardsPath.substr(7);
            else if (relativeCardsPath.rfind("Cards/", 0) == 0)
                relativeCardsPath = relativeCardsPath.substr(6);
            srcPath = cardsPath + relativeCardsPath;
        }
        else
        {
            std::string userPath;
            GetCinterForgeDataPath(userPath);
            srcPath = userPath + decodedPartialPath;
        }
    }
    if (srcPath.size() > 7 && srcPath.find("aistep?") != std::string::npos)
    {
        std::string progressPath;
        std::string step = srcPath.substr(srcPath.find("aistep?") + 7);
        GetCinterForgeProgressPath(progressPath);

        const std::string decodedProgressPath = urlDecode(progressPath);
        const std::string jpgPath = decodedProgressPath + std::string("step_") + step + std::string(".jpg");
        const std::string pngPath = decodedProgressPath + std::string("step_") + step + std::string(".png");

        // Existing AI steps are JPEG. Native Identifire writes PNG so it can use the
        // cross-platform CraftMaster image writer without inventing another HTTP path.
        // Prefer the historical JPEG name and only fall back to PNG when it exists.
        std::error_code aistepEc;
        srcPath = (!std::filesystem::exists(jpgPath, aistepEc) && std::filesystem::exists(pngPath, aistepEc))
                      ? pngPath
                      : jpgPath;
    }
    if (srcPath.size() > 4 && srcPath.find("/ai?") != std::string::npos)
    {
        std::string progressPath;
        GetCinterForgeProgressPath(progressPath);
        std::string ai_command = srcPath.substr(srcPath.find("/ai?") + 4);
        srcPath = progressPath + ai_command + std::string(".jpg");
    }
    if (srcPath[0] == '~')
    {
        std::string userPath;
        GetUserFolderPath(userPath);
        if (srcPath.size() > 2)
            userPath += srcPath.substr(2);
        srcPath = userPath;
    }

    if (srcPath.size() > 7 && !strncmp(srcPath.c_str(), "file://", 7))
    {
        srcPath = urlDecode(srcPath.substr(7));
    }

    if (!strncmp(srcPath.c_str(), "minecraft://", 12))
    {
        std::string minecraftSavePath;
        GetMinecraftSavesPath(minecraftSavePath);
        minecraftSavePath = minecraftSavePath + srcPath.substr(12);
        srcPath = minecraftSavePath;
    }
#if WIN32
    std::replace(srcPath.begin(), srcPath.end(), '/', '\\');

    int indexFound = (int)srcPath.find("..\\");
    while (indexFound != -1)
    {
        int beginningIndex = indexFound - 2;
        while (srcPath[beginningIndex] != '\\')
        {
            beginningIndex--;
        }
        beginningIndex++;
        std::string newPath = srcPath.substr(0, beginningIndex) + srcPath.substr(indexFound + 3);
        srcPath = newPath;
        indexFound = (int)srcPath.find("..\\");
    }
#endif
    return true;
}

std::string &MCReplaceString(std::string &original, std::string oldString, std::string newString)
{
    size_t index = original.find(oldString);
    if (index != std::string::npos)
    {
        original.erase(index, oldString.size());
        original.insert(index, newString);
    }
    return original;
}

bool CopyFileOrDirectory(std::string srcPath, std::string destPath, bool assetRename, bool trashIfExists)
{
    std::string originalSrc = srcPath;
    std::string originalDest = destPath;

    ResolvePath(srcPath);
    ResolvePath(destPath);

    struct stat filestats;
    stat(srcPath.c_str(), &filestats);

    std::string separator("/");
#if WIN32
    separator = "\\";
#endif

    if (IsDirectory(srcPath))
    {
        std::string srcFileName;
        std::string destFileName;

        if (assetRename)
        {
            // We are copying an asset replace all
            if (srcPath[strlen(srcPath.c_str()) - 1] == '/' || srcPath[strlen(srcPath.c_str()) - 1] == '\\')
                srcPath = srcPath.substr(0, srcPath.size() - 1);
            srcFileName = srcPath.substr(srcPath.find_last_of("\\/") + 1);
            srcPath += separator;

            if (destPath[strlen(destPath.c_str()) - 1] == '/' || destPath[strlen(srcPath.c_str()) - 1] == '\\')
                destPath = destPath.substr(0, destPath.size() - 1);
            destFileName = destPath.substr(destPath.find_last_of("\\/") + 1);
            destPath += separator;
        }
        // Create the directory
        int mkdir_status;
        mkdir_status = MCCreateDirectory(destPath);

        // Recurse
        DIR *dir;     /* Directory */
        dirent *dent; /* Directory entry */
        dir = opendir(srcPath.c_str());

        while (dir && (dent = readdir(dir)) != NULL)
        {
            if (dent->d_name[0] == 0)
                continue;
            else if (strlen(dent->d_name) == 1 && dent->d_name[0] == '.')
                continue;
            else if (strlen(dent->d_name) == 2 && dent->d_name[0] == '.' && dent->d_name[1] == '.')
                continue;

            std::string finalFileName = dent->d_name;
            if (assetRename)
                MCReplaceString(finalFileName, srcFileName, destFileName);

            MCReplaceString(srcPath, "\\", "/");

            char fullSrcPath[2048], fullDestPath[2048];
            if (srcPath[strlen(srcPath.c_str()) - 1] == '/')
                sprintf(fullSrcPath, "%s%s", srcPath.c_str(), dent->d_name);
            else
                sprintf(fullSrcPath, "%s/%s", srcPath.c_str(), dent->d_name);
            if (destPath[strlen(destPath.c_str()) - 1] == '/')
                sprintf(fullDestPath, "%s%s", destPath.c_str(), finalFileName.c_str());
            else
                sprintf(fullDestPath, "%s/%s", destPath.c_str(), finalFileName.c_str());

            CopyFileOrDirectory(fullSrcPath, fullDestPath, assetRename, trashIfExists);
        }
        if (dir)
            closedir(dir);
    }
    else
    {
        if (trashIfExists && FileExists(destPath))
        {
#if WIN32
            // On Windows, we can't write over stuff in our app directory.  So, we need to move it first.

            MCReplaceString(destPath, "\\", "/");
            MCReplaceString(srcPath, "\\", "/");

            TCHAR wideCharSrc[4096];
            TCHAR wideCharDest[4096];

            MCUtf8ToUtf16((UTF8 *)destPath.c_str(), (UTF16 *)wideCharSrc, 4096);

            std::string fileName = destPath.substr(destPath.find_last_of('\\') + 1);

            std::string wwwPath;
            GetCurrentWWWPath(wwwPath);
            std::replace(wwwPath.begin(), wwwPath.end(), '/', '\\');
            std::string moveDestFolder = wwwPath + "Temp\\CraftMaster\\Trash\\";
            MCCreateDirectory(moveDestFolder);

            std::string moveDest = moveDestFolder + fileName;

            MCUtf8ToUtf16((UTF8 *)moveDest.c_str(), (UTF16 *)wideCharDest, 4096);

            MoveFile(wideCharSrc, wideCharDest);

#endif
        }

        std::string extension = "";

        int extensionDotIndex = (int)srcPath.find_last_of(".");

        if (extensionDotIndex != -1)
            extension = srcPath.substr(extensionDotIndex + 1);

        if (extension == "cmid" && assetRename)
            return false;

        // Copy the file
        size_t totalBytes = filestats.st_size;
        int bufSize = (int)(totalBytes + 8 * 1024 * 1024);
        char *copyBuffer = (char *)(malloc(bufSize));

        size_t bytesRead = 0;
        size_t bytesProcessed = 0;

        FILE *src = fopen(srcPath.c_str(), "rb");
        if (!src)
            return false;
        FILE *dst = fopen(destPath.c_str(), "wb");
        if (!dst)
        {
            fclose(src);
            return false;
        }
        if (totalBytes)
            bytesRead = fread(copyBuffer, 1, bufSize, src);

        ReplaceMTLString(copyBuffer, bytesRead, originalSrc, originalDest);
        while (bytesProcessed < totalBytes && bytesRead)
        {
            size_t bytesToWrite = bytesRead;

            // Shouldn't happen...
            if (bytesProcessed + bytesToWrite > totalBytes)
                bytesToWrite = totalBytes - bytesProcessed;

            fwrite(copyBuffer, bytesToWrite, 1, dst);
            bytesProcessed += bytesToWrite;

            bytesRead = fread(copyBuffer, 1, bufSize, src);
        }

        fflush(dst);
        fclose(dst);
        fclose(src);
        free(copyBuffer);
    }

    return true;
}

/******************************************************************************/
double GetTimeAsDouble()
{
    // Returns secons since Jan 1, 1970
    double theTime = 0.0;
#if defined(__APPLE__) || defined(MACOSX)
    timeval endTime;
    gettimeofday(&endTime, NULL);
    theTime = (((double)(endTime.tv_sec)) * 1000000.0 + ((double)(endTime.tv_usec))) / 1000000.0;
#else
    static bool timeOffsetComputed = false;
    static double timeOffset = 0.0;

    // This timing code has better precision on Windows. But it's based off of startup time...
    LARGE_INTEGER counter_end;
    static LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter_end);
    theTime = ((double)(counter_end.QuadPart)) / ((double)freq.QuadPart);

    if (!timeOffsetComputed)
    {
        // ...This timing code is apparently only precise down to 15ms increments...
        FILETIME time;

        GetSystemTimeAsFileTime(&time);

        // Win32 has units of 1e-7 sec (hundreds of nanosecs)
        // 4294967296 is 2^32, to shift high word over
        // 11644473600 is the number of seconds between
        // the Win32 epoch 1601-Jan-01 and the Unix epoch 1970-Jan-01

        timeOffset = ((time.dwHighDateTime * 4294967296e-7) - 11644473600.0) +
                     (time.dwLowDateTime * 1e-7);
        timeOffset = timeOffset - theTime;
        timeOffsetComputed = true;
    }

    // ...So we combine the two to give us precise timing relative to the epoch.
    theTime += timeOffset;

#endif
    return theTime;
}

bool GetBedrockWorldDisplayName(const std::string &worldFolderPath, std::string &outName)
{
    outName = "";

#if WIN32
    std::string levelNamePath = worldFolderPath + "\\levelname.txt";
#else
    std::string levelNamePath = worldFolderPath + "/levelname.txt";
#endif

    FILE *f = fopen(levelNamePath.c_str(), "rb");
    if (!f)
        return false;

    char buffer[2048];
    size_t bytesRead = fread(buffer, 1, sizeof(buffer) - 1, f);
    fclose(f);

    buffer[bytesRead] = 0;
    outName = buffer;

    while (!outName.empty() &&
           (outName.back() == '\r' || outName.back() == '\n'))
    {
        outName.pop_back();
    }

    return !outName.empty();
}
bool IsBedrockWorld(const std::string &path)
{
    return FileExists(path + "/level.dat") &&
           IsDirectory(path + "/db");
}
bool IsMinecraftBedrockWorldFolder(const std::string &worldFolderPath)
{
#if WIN32
    std::string dbPath = worldFolderPath + "\\db";
    std::string levelDatPath = worldFolderPath + "\\level.dat";
#else
    std::string dbPath = worldFolderPath + "/db";
    std::string levelDatPath = worldFolderPath + "/level.dat";
#endif

    return IsDirectory(dbPath) && FileExists(levelDatPath);
}
void GetMinecraftBedrockWorldRoots(std::vector<std::string> &worldRoots)
{
    worldRoots.clear();

#if WIN32
    std::string userPath;
    GetUserFolderPath(userPath);

    // Confirmed Bedrock install layout
    std::string bedrockUsersRoot = userPath + "AppData\\Roaming\\Minecraft Bedrock\\Users\\";
    if (IsDirectory(bedrockUsersRoot))
    {
        std::vector<std::string> userIDs;
        GetDirectoryListing(bedrockUsersRoot, userIDs, true);

        for (size_t i = 0; i < userIDs.size(); ++i)
        {
            std::string worldsPath =
                bedrockUsersRoot + userIDs[i] + "\\games\\com.mojang\\minecraftWorlds\\";
            if (IsDirectory(worldsPath))
                worldRoots.push_back(worldsPath);
        }
    }

    // Shared worlds if present
    std::string sharedWorlds =
        userPath + "AppData\\Roaming\\Minecraft Bedrock\\Shared\\games\\com.mojang\\minecraftWorlds\\";
    if (IsDirectory(sharedWorlds))
        worldRoots.push_back(sharedWorlds);

    // Education Edition fallback
    std::string eduPath =
        userPath + "AppData\\Roaming\\Minecraft Education Edition\\games\\com.mojang\\minecraftWorlds\\";
    if (IsDirectory(eduPath))
        worldRoots.push_back(eduPath);

    // UWP / package fallback
    std::string packagesPath = userPath + "AppData\\Local\\Packages\\";
    if (IsDirectory(packagesPath))
    {
        std::vector<std::string> packageFolders;
        GetDirectoryListing(packagesPath, packageFolders, true);

        for (size_t i = 0; i < packageFolders.size(); ++i)
        {
            const std::string &packageName = packageFolders[i];

            if (packageName.find("Microsoft.MinecraftUWP_") == 0 ||
                packageName.find("Microsoft.MinecraftEducationEdition") == 0)
            {
                std::string worldsPath =
                    packagesPath + packageName +
                    "\\LocalState\\games\\com.mojang\\minecraftWorlds\\";
                if (IsDirectory(worldsPath))
                    worldRoots.push_back(worldsPath);
            }
        }
    }

#else
    std::string userPath;
    GetUserFolderPath(userPath);

    // Real macOS Education / Bedrock-style root you showed
    std::string macUsersWorlds =
        userPath + "Library/Application Support/minecraftpe/Users/";
    if (IsDirectory(macUsersWorlds))
    {
        std::vector<std::string> userIDs;
        GetDirectoryListing(macUsersWorlds, userIDs, true);

        for (size_t i = 0; i < userIDs.size(); ++i)
        {
            std::string worldsPath =
                macUsersWorlds + userIDs[i] + "/games/com.mojang/minecraftWorlds/";
            if (IsDirectory(worldsPath))
                worldRoots.push_back(worldsPath);
        }
    }

    std::string macSharedWorlds =
        userPath + "Library/Application Support/minecraftpe/Shared/games/com.mojang/minecraftWorlds/";
    if (IsDirectory(macSharedWorlds))
        worldRoots.push_back(macSharedWorlds);

    std::string macDirectWorlds =
        userPath + "Library/Application Support/minecraftpe/games/com.mojang/minecraftWorlds/";
    if (IsDirectory(macDirectWorlds))
        worldRoots.push_back(macDirectWorlds);

    std::string altMacWorlds =
        userPath + "Library/Application Support/com.mojang/minecraftWorlds/";
    if (IsDirectory(altMacWorlds))
        worldRoots.push_back(altMacWorlds);
#endif

    std::sort(worldRoots.begin(), worldRoots.end());
    worldRoots.erase(std::unique(worldRoots.begin(), worldRoots.end()), worldRoots.end());
}
bool FileExists(std::string path)
{

    ResolvePath(path);
    FILE *f = fopen(path.c_str(), "rb");
    if (!f)
        return false;

    fclose(f);
    return true;
}

#include <string>
#include <cctype>

static inline bool isUnreserved(unsigned char c)
{
    return (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') ||
           c == '-' || c == '_' || c == '.' || c == '~';
}

static inline char hex(unsigned char v)
{
    return v < 10 ? char('0' + v) : char('A' + (v - 10));
}

std::string urlEncode(const std::string &in, bool encodeSlash)
{
    std::string out;
    out.reserve(in.size() * 3);

    for (unsigned char c : in)
    {
        if (isUnreserved(c) || (!encodeSlash && c == '/'))
        {
            out.push_back(c);
        }
        else
        {
            out.push_back('%');
            out.push_back(hex(c >> 4));
            out.push_back(hex(c & 15));
        }
    }
    return out;
}
static inline int hexVal(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c = (char)tolower((unsigned char)c);
    if (c >= 'a' && c <= 'f')
        return 10 + (c - 'a');
    return -1;
}

std::string urlDecode(const std::string &in)
{
    std::string out;
    out.reserve(in.size());

    for (size_t i = 0; i < in.size(); ++i)
    {
        char c = in[i];
        if (c == '%' && i + 2 < in.size())
        {
            int hi = hexVal(in[i + 1]);
            int lo = hexVal(in[i + 2]);
            if (hi >= 0 && lo >= 0)
            {
                out.push_back((char)((hi << 4) | lo));
                i += 2;
            }
            else
            {
                out.push_back('%');
            }
        }
        else
        {
            out.push_back(c);
        }
    }
    return out;
}

bool StringCompareI(const std::string &a, const std::string &b)
{
    unsigned int sz = (unsigned int)a.size();
    if (b.size() != sz)
        return false;
    for (unsigned int i = 0; i < sz; ++i)
        if (tolower(a[i]) != tolower(b[i]))
            return false;
    return true;
}

std::string MCGetCraftMasterAssetVersionRoot(const std::string &versionString)
{
    // Minecraft version data is external build data, never WebApp content.
    std::filesystem::path sourceRoot;
    if (!CinterForgeFindSourceCheckoutRoot(sourceRoot))
        throw std::runtime_error("CraftMaster version assets require the sibling CinterForgeDesktop and CinterForgePlugins source checkouts.");
    const std::filesystem::path versionsRoot =
        sourceRoot / "Builds" / "CraftMaster" / "Versions";
    return (versionsRoot / versionString).string();
}

std::string MCGetCraftMasterResourcesJSONPath(const std::string &versionString)
{
    return MCJoinPath(MCGetCraftMasterAssetVersionRoot(versionString), "Resources.json");
}

std::string MCGetCraftMasterResourcesNewJSONPath(const std::string &versionString)
{
    return MCJoinPath(MCGetCraftMasterAssetVersionRoot(versionString), "ResourcesNew.json");
}

std::string MCGetCraftMasterAuxValueToBlockStateMapPath(const std::string &versionString)
{
    return MCJoinPath(MCGetCraftMasterAssetVersionRoot(versionString), "AuxValueToBlockStateMap.md");
}

std::string MCGetCraftMasterIntrinsicBlockStatesListPath(const std::string &versionString)
{
    return MCJoinPath(MCGetCraftMasterAssetVersionRoot(versionString), "IntrinsicBlockStatesList.md");
}

std::string MCGetCraftMasterBlockStateAndTraitListingsPath(const std::string &versionString)
{
    return MCJoinPath(MCGetCraftMasterAssetVersionRoot(versionString), "BlockStateAndTraitListings.md");
}

std::string MCGetCraftMasterMergedResourcesOutputRoot()
{
    std::string wwwPath;
    GetCurrentWWWPath(wwwPath);

    std::string up1 = MCParentPath(wwwPath);
    std::string up2 = MCParentPath(up1);

    return MCJoinPath(up2, std::string("Minecraft") + MCNativePathSeparator() + std::string("Resources"));
}
