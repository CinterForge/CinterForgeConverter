/*

CraftMaster's main application class


 */

//#ifdef WIN32
////#include "cefclient/browser/client_handler.h"
//#else
#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Core/CraftMasterMessageHandler.h"
#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/FormatSupport/leveldb/cm_leveldb.h"

//#endif

#include <string>

#include "CraftMaster/Assets/CraftMasterZip.h"

CraftMaster *gCraftMaster=NULL;


/**************************************************

Constructor/Destructor

**************************************************/

static void TestLevelDBLink()
{
    leveldb::Options options;
    options.create_if_missing = false;

    leveldb::DB* db = nullptr;

    // This alone forces linker to resolve LevelDB symbols
    leveldb::Status status = leveldb::DB::Open(options, "/tmp/does_not_exist", &db);

    // Don’t even care if it succeeds
    if (db)
        delete db;
}

CraftMaster::CraftMaster()
{
    TestLevelDBLink();
    MCClearLog();
    fCraftMasterInitialized = false;
	fIsProxyProcess = false;
	//In CraftMasterBlocks.cpp
    RegisterBlocks();
	
}

CraftMaster::~CraftMaster()
{
    Terminate();
}

/**************************************************

Initialize/Terminate

**************************************************/

bool CraftMaster::Initialize()
{
    if (fCraftMasterInitialized.load() || fInitializationRunning.load())
        return true;

    StartAsyncInitialization();
    return true;
}

void CraftMaster::SetInitializationState(const std::string& state)
{
    std::lock_guard<std::mutex> lock(fInitializationStateMutex);
    fInitializationState = state;
}

std::string CraftMaster::InitializationState()
{
    std::lock_guard<std::mutex> lock(fInitializationStateMutex);
    return fInitializationState;
}

void CraftMaster::StartAsyncInitialization()
{
    if (fInitializationRunning.exchange(true))
        return;

    if (fInitializationThread.joinable())
        fInitializationThread.join();

    SetInitializationState("initializing");
    fInitializationThread = std::thread([this]()
    {
        printf("CraftMaster Initialize begin\n");
        ReadPropertiesFiles();

#if NDEBUG
        CheckDocumentsFolder();
#endif

        // At this point snapshots are available. On a fresh install the missing
        // inventories were built by the sub-object Initialize() calls above.
        fCraftMasterInitialized = true;
        fInitializationRunning = false;
        SetInitializationState("ready");
        printf("CraftMaster Initialize ready\n");

        // Existing snapshots are refreshed once on every launch. This remains
        // asynchronous and never prevents entry into a CraftMaster workspace.
        const bool refreshWorlds = fCraftMasterWorlds.LoadedSnapshot();
        const bool refreshPlayers = fCraftMasterPlayers.LoadedSnapshot();
        if (!refreshWorlds && !refreshPlayers)
        {
            SetInitializationState("complete");
            printf("CraftMaster initialization complete (fresh snapshots built)\n");
            return;
        }

        fInventoryRefreshRunning = true;
        SetInitializationState("refreshing");
        printf("CraftMaster background inventory refresh begin worlds=%s players=%s\n",
               refreshWorlds ? "yes" : "no",
               refreshPlayers ? "yes" : "no");

        if (refreshWorlds)
            fCraftMasterWorlds.ScanForWorldUpdates();
        if (refreshPlayers)
            fCraftMasterPlayers.ScanForPlayerUpdates();

        fInventoryRefreshRunning = false;
        SetInitializationState("complete");
        printf("CraftMaster background inventory refresh complete\n");
    });
}

void CraftMaster::Terminate()
{
    if (fInitializationThread.joinable())
        fInitializationThread.join();
    fInitializationRunning = false;
    fInventoryRefreshRunning = false;

	fCraftMasterWorlds.Terminate();
//	fCraftMasterServers.Terminate();
	fCraftMasterBlocks.Terminate();
	fCraftMasterContours.Terminate();
	fCraftMaster3D.Terminate();
	fCraftMasterPalettes.Terminate();
    fCraftMasterPlayers.Terminate();
}

/**************************************************

Initialization Routines

**************************************************/

void CraftMaster::CheckDocumentsFolder()
{
	std::vector<std::string> fileNames;
	
	std::string appDataPath("./Data");
	
	std::string docPath;
	GetDocumentFolderPath(docPath);
	
	std::string cmDocPath;
	cmDocPath = docPath + "CraftMaster/";
	
	std::string cmDataPath;
	cmDataPath = cmDocPath;// + "Data/";
	
	//CraftMaster folder is not there - make it
	if(GetDirectoryListing(cmDocPath, fileNames))
		MCCreateDirectory(cmDocPath);
	
	//CraftMaster folder is there but not Data is not - make it
	if(GetDirectoryListing(cmDocPath, fileNames))
		CopyFileOrDirectory(appDataPath, cmDataPath);

#ifndef WIN32
	//make the symlink
	ResolvePath(appDataPath);
	
	struct stat buf;
    int x;
	
    x = lstat (appDataPath.c_str(), &buf);
    if (!S_ISLNK(buf.st_mode) && !GetDirectoryListing(cmDocPath, fileNames))
	{
		//This is not a symlink - must be a new install
		//Make sure there is data to link to
		//Kill it and make one
		RemoveFileOrDirectory(appDataPath);
		LinkFileOrDirectory(cmDocPath,appDataPath);
	}
#endif
}

void CraftMaster::UpdateAppFromZip(std::string zipPath)
{
    std::string unzipPath = zipPath.substr(0,zipPath.find_last_of("."));
    unzipPath += "/";
    
    //Create a destination folder to copy textures to - if not there already
	MCCreateDirectory(unzipPath);
    
    MCUnzip(zipPath,unzipPath,"ALL");
    
    
    
#if WIN32
	std::string appPath;
	GetCurrentAppResourcesPath(appPath);
	CopyFileOrDirectory(unzipPath, appPath, false, true);
#else
	std::string wwwPath;
	GetCurrentWWWPath(wwwPath);
	int lastindex = (int)wwwPath.find_last_of(".");
    std::string appPath = wwwPath.substr(0,lastindex-11);
    appPath[lastindex-10] =0;
	CopyFileOrDirectory(unzipPath, appPath);
#endif
    
    RemoveFileOrDirectory(unzipPath);
    
    RemoveFileOrDirectory(zipPath);

    //AppTerminate();
#if WIN32
	system("taskkill /F /IM CraftMaster.exe");
#endif
}

void CraftMaster::ReadPropertiesFiles()
{
	//Note - Blocks/Resources need to be loaded before worlds
//    fCraftMasterServers.Initialize();
    fMinecraftVersion = fCraftMasterBlocks.Initialize();
	fCraftMasterWorlds.Initialize();
    fCraftMasterContours.Initialize(fMinecraftVersion);
    fCraftMaster3D.Initialize();
	fCraftMasterPalettes.Initialize();
    fCraftMasterPlayers.Initialize();
}


/**************************************************

Utilities

**************************************************/

bool    CraftMaster::DownloadURL(std::string &url)
{
	if (!url.size())
		return false;

//	std::string javascriptString = "CraftMaster.DownloadURL('" + urlEncode(url) + "');";
//	CefRefPtr<CefBrowser> browser = AppGetBrowser();
//	if(browser)
//	{
//		CefRefPtr<CefFrame> frame = browser->GetMainFrame();
//		CefString urlcef = frame->GetURL();
//		frame->ExecuteJavaScript(javascriptString,urlcef, 0);
//	}

	return true;
}

std::string CraftMaster::SaveFileAs(std::string srcFilePath)
{
    
//#ifndef IS_CEF_HELPER
	
    std::string fileExtension = srcFilePath.substr(srcFilePath.find_last_of("."));
	
//	gSaveAsFileToCopy = srcFilePath;

	std::string fileName = srcFilePath.substr(srcFilePath.find_last_of("\\/") + 1);

    std::vector<std::string> file_types;
	if (fileExtension == ".zip")
	{
		//This is a world
		file_types.push_back(fileExtension);
	}
	else
	{
		//This is a 3D asset
		file_types.push_back(".obj");
		file_types.push_back(".stl");
		file_types.push_back(".nbt");
		file_types.push_back(".schematic");
		file_types.push_back(".cmo");
	}
//    CefRefPtr<SaveAsDialogCallback> png_dialog_callback(new SaveAsDialogCallback(NULL));
//    CefRefPtr<CefBrowser> browser = AppGetBrowser();
//    browser->GetHost()->RunFileDialog(FILE_DIALOG_SAVE, "Save As",
//                                        fileName, file_types,
//										#ifdef WIN32
//										(int)0,
//										#endif
//										png_dialog_callback.get());
//#endif
	return srcFilePath;
}


void CraftMaster::RunProxy()
{
		
	
}

/**************************************************

// C Functions

**************************************************/

void StartCraftMaster()
{
	gCraftMaster = new CraftMaster();
	gCraftMaster->Initialize();
}

CraftMaster    *GetCraftMaster()
{
    if(!gCraftMaster)
		StartCraftMaster();
	
    return gCraftMaster;
}

CraftMasterWorlds *GetCraftMasterWorlds()
{
    return GetCraftMaster()->GetCraftMasterWorlds();
}
CraftMasterBlocks *GetCraftMasterBlocks()
{
	return GetCraftMaster()->GetCraftMasterBlocks();
}

CraftMasterContours *GetCraftMasterContours()
{
	return GetCraftMaster()->GetCraftMasterContours();
}

CraftMaster3D *GetCraftMaster3D()
{
	return GetCraftMaster()->GetCraftMaster3D();
}

CraftMasterPalettes *GetCraftMasterPalettes()
{
	return GetCraftMaster()->GetCraftMasterPalettes();
}

void            TerminateCraftMaster()
{
    if(!gCraftMaster)
        return;
    
    if(!GetCraftMaster()->Initialized())
        return;
    
    if(gCraftMaster)
        delete gCraftMaster;
    gCraftMaster = NULL;
}



