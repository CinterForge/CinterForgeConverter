/*
 *  SaberShare.cpp
 *  SaberShare
 *
 *  Copyright 2008 Largeware, Inc. All rights reserved.
 *
 */

#include <string.h>
#include "CraftMaster/Core/CraftMasterBonjour.h"

SaberBonjourCallbackProc	gServiceFoundCallback = NULL;
SaberBonjourCallbackProc	gServiceDroppedCallback = NULL;
void* gUserData = NULL;
#ifdef WIN32

#include <winsock2.h>
#include <ws2tcpip.h>
#include <vector>
#include <string>
#include <windows.h>
#include <shellapi.h>
#include <urlmon.h>
#include <shlobj.h>
#include <iphlpapi.h>
#include <stdio.h>
#include "dns_sd.h"

#pragma comment(lib, "dnssd.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "urlmon.lib")
#pragma comment(lib, "shell32.lib")

static std::vector<DNSServiceRef> gBrowseRefs;
static std::vector<DNSServiceRef> gRegisterRefs;
static HANDLE gBrowseThread = NULL;
static volatile LONG gBrowseRunning = 0;
static bool gWinsockInitialized = false;

// ------------------------------------------------------------
// Windows / Bonjour bootstrap helpers
// ------------------------------------------------------------

static bool EnsureWinsockStarted()
{
	if (gWinsockInitialized)
		return true;

	WSADATA wsaData;
	int rc = WSAStartup(MAKEWORD(2, 2), &wsaData);
	if (rc != 0)
	{
		printf("WSAStartup failed: %d\n", rc);
		return false;
	}

	gWinsockInitialized = true;
	return true;
}

static bool FileExistsA2(const char* path)
{
	DWORD attr = GetFileAttributesA(path);
	return (attr != INVALID_FILE_ATTRIBUTES) && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

static std::string GetExeDirectory()
{
	char path[MAX_PATH] = { 0 };
	DWORD len = GetModuleFileNameA(NULL, path, MAX_PATH);
	if (len == 0 || len >= MAX_PATH)
		return std::string();

	std::string full(path);
	size_t slash = full.find_last_of("\\/");
	if (slash == std::string::npos)
		return std::string();

	return full.substr(0, slash);
}

static std::string JoinPath(const std::string& a, const std::string& b)
{
	if (a.empty())
		return b;

	char last = a[a.size() - 1];
	if (last == '\\' || last == '/')
		return a + b;

	return a + "\\" + b;
}

static std::string FindBundledBonjourInstaller()
{
	std::string exeDir = GetExeDirectory();
	if (exeDir.empty())
		return std::string();

	const char* candidates[] =
	{
		"Installers\\BonjourPSSetup.exe"
	};

	for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); ++i)
	{
		std::string p = JoinPath(exeDir, candidates[i]);
		if (FileExistsA2(p.c_str()))
			return p;
	}

	return std::string();
}

static bool IsMsiPath(const std::string& path)
{
	size_t dot = path.find_last_of('.');
	if (dot == std::string::npos)
		return false;

	std::string ext = path.substr(dot);
	for (size_t i = 0; i < ext.size(); ++i)
		ext[i] = (char)tolower((unsigned char)ext[i]);

	return ext == ".msi";
}

static bool QueryServiceState(const char* serviceName, DWORD* outState)
{
	if (outState)
		*outState = SERVICE_STOPPED;

	SC_HANDLE scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
	if (!scm)
		return false;

	SC_HANDLE svc = OpenServiceA(scm, serviceName, SERVICE_QUERY_STATUS);
	if (!svc)
	{
		CloseServiceHandle(scm);
		return false;
	}

	SERVICE_STATUS_PROCESS ssp;
	DWORD bytesNeeded = 0;
	BOOL ok = QueryServiceStatusEx(
		svc,
		SC_STATUS_PROCESS_INFO,
		reinterpret_cast<LPBYTE>(&ssp),
		sizeof(ssp),
		&bytesNeeded);

	if (ok && outState)
		*outState = ssp.dwCurrentState;

	CloseServiceHandle(svc);
	CloseServiceHandle(scm);
	return ok ? true : false;
}

static bool IsBonjourInstalled()
{
	DWORD state = SERVICE_STOPPED;
	return QueryServiceState("Bonjour Service", &state);
}

static bool IsBonjourRunning()
{
	DWORD state = SERVICE_STOPPED;
	if (!QueryServiceState("Bonjour Service", &state))
		return false;

	return state == SERVICE_RUNNING;
}

static bool StartBonjourService()
{
	SC_HANDLE scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
	if (!scm)
		return false;

	SC_HANDLE svc = OpenServiceA(scm, "Bonjour Service", SERVICE_START | SERVICE_QUERY_STATUS);
	if (!svc)
	{
		CloseServiceHandle(scm);
		return false;
	}

	BOOL ok = StartServiceA(svc, 0, NULL);
	DWORD startErr = GetLastError();

	CloseServiceHandle(svc);
	CloseServiceHandle(scm);

	if (ok)
		return true;

	// already running
	if (startErr == ERROR_SERVICE_ALREADY_RUNNING)
		return true;

	return false;
}

static bool WaitForBonjourRunning(DWORD timeoutMs)
{
	DWORD start = GetTickCount();

	while ((GetTickCount() - start) < timeoutMs)
	{
		if (IsBonjourRunning())
			return true;

		Sleep(250);
	}

	return IsBonjourRunning();
}

static bool RunInstallerElevatedAndWait(const std::string& installerPath)
{
	SHELLEXECUTEINFOA sei;
	ZeroMemory(&sei, sizeof(sei));
	sei.cbSize = sizeof(sei);
	sei.fMask = SEE_MASK_NOCLOSEPROCESS;
	sei.hwnd = NULL;
	sei.nShow = SW_SHOWNORMAL;

	std::string params;
	std::string fileToRun;
	std::string verb = "runas";

	if (IsMsiPath(installerPath))
	{
		fileToRun = "msiexec.exe";
		params = "/i \"" + installerPath + "\" /qn /norestart";
	}
	else
	{
		fileToRun = installerPath;
		//params = "/quiet /norestart";
	}

	sei.lpVerb = verb.c_str();
	sei.lpFile = fileToRun.c_str();
	sei.lpParameters = params.c_str();

	if (!ShellExecuteExA(&sei))
	{
		DWORD err = GetLastError();
		printf("Failed to launch Bonjour installer: %lu\n", err);
		return false;
	}

	if (sei.hProcess)
	{
		WaitForSingleObject(sei.hProcess, INFINITE);

		DWORD exitCode = 1;
		GetExitCodeProcess(sei.hProcess, &exitCode);
		CloseHandle(sei.hProcess);

		printf("Bonjour installer exit code: %lu\n", exitCode);

		// Common success cases: 0 success, 3010 success+reboot required, 1641 success+reboot initiated
		if (exitCode != 0 && exitCode != 3010 && exitCode != 1641)
			return false;
	}

	return true;
}

// Keep downloaded installers in the user's local application data, not in card payloads.
static std::string DownloadBonjourInstaller()
{
    char appData[MAX_PATH] = { 0 };
    if (FAILED(SHGetFolderPathA(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, appData)))
    {
        printf("Bonjour: unable to locate local application data directory.\n");
        return std::string();
    }

    std::string installDirectory = JoinPath(appData, "CinterForge\\Installers");
    std::string parentDirectory = JoinPath(appData, "CinterForge");
    if (!CreateDirectoryA(parentDirectory.c_str(), NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return std::string();
    if (!CreateDirectoryA(installDirectory.c_str(), NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return std::string();

    std::string installerPath = JoinPath(installDirectory, "BonjourPSSetup.exe");
    if (FileExistsA2(installerPath.c_str()))
        return installerPath;

    std::string temporaryPath = installerPath + ".download";
    DeleteFileA(temporaryPath.c_str());

    // Apple-hosted Bonjour Print Services installer; do not redistribute it in cards.
    const char* downloadUrl =
        "https://download.info.apple.com/Mac_OS_X/061-8098.20100603.gthyu/BonjourPSSetup.exe";

    printf("Bonjour: downloading installer from Apple.\n");
    HRESULT result = URLDownloadToFileA(NULL, downloadUrl, temporaryPath.c_str(), 0, NULL);
    if (FAILED(result))
    {
        printf("Bonjour: installer download failed (HRESULT 0x%08lx).\n", (unsigned long)result);
        DeleteFileA(temporaryPath.c_str());
        return std::string();
    }

    // Reject empty or unexpectedly small responses before attempting elevation.
    WIN32_FILE_ATTRIBUTE_DATA attributes;
    if (!GetFileAttributesExA(temporaryPath.c_str(), GetFileExInfoStandard, &attributes) ||
        attributes.nFileSizeHigh != 0 || attributes.nFileSizeLow < 1024 * 1024)
    {
        printf("Bonjour: downloaded installer is invalid or incomplete.\n");
        DeleteFileA(temporaryPath.c_str());
        return std::string();
    }

    if (!MoveFileExA(temporaryPath.c_str(), installerPath.c_str(), MOVEFILE_REPLACE_EXISTING))
    {
        printf("Bonjour: unable to finalize downloaded installer.\n");
        DeleteFileA(temporaryPath.c_str());
        return std::string();
    }

    return installerPath;
}

static bool PromptUserToInstallBonjour()
{
    static bool promptedThisSession = false;
    if (promptedThisSession)
        return false;

    promptedThisSession = true;
    return MessageBoxA(
        NULL,
        "CinterForge uses Bonjour for local network discovery on Windows.\n\n"
        "Bonjour is not installed. Install it now?\n\n"
        "If necessary, the installer will be downloaded from Apple. "
        "Windows may ask for administrator permission.",
        "CinterForge - Install Bonjour",
        MB_ICONQUESTION | MB_YESNO | MB_SYSTEMMODAL) == IDYES;
}

static bool EnsureBonjourAvailable(bool promptForInstallation = true)
{
	if (!EnsureWinsockStarted())
		return false;

	if (IsBonjourRunning())
		return true;

	if (IsBonjourInstalled())
	{
		printf("Bonjour installed but not running. Attempting to start service.\n");

		if (StartBonjourService() && WaitForBonjourRunning(5000))
			return true;

		MessageBoxA(
			NULL,
			"Bonjour is installed but could not be started.\n"
			"Please start the 'Bonjour Service' from Windows Services and try again.",
			"CinterForge - Bonjour Not Running",
			MB_ICONERROR | MB_OK | MB_SYSTEMMODAL);

		return false;
	}

    if (promptForInstallation && !PromptUserToInstallBonjour())
    {
        printf("User declined Bonjour installation.\n");
        return false;
    }

    std::string installerPath = FindBundledBonjourInstaller();
    if (installerPath.empty())
        installerPath = DownloadBonjourInstaller();

    if (installerPath.empty())
    {
        MessageBoxA(
            NULL,
            "Could not download the Bonjour installer from Apple. "
            "Check your internet connection and try again.",
            "CinterForge - Bonjour Download Failed",
            MB_ICONERROR | MB_OK | MB_SYSTEMMODAL);
        return false;
    }

	if (!RunInstallerElevatedAndWait(installerPath))
	{
		MessageBoxA(
			NULL,
			"Bonjour installation failed or was cancelled.\n"
			"Local discovery cannot start until Bonjour is installed.",
			"CinterForge - Bonjour Install Failed",
			MB_ICONERROR | MB_OK | MB_SYSTEMMODAL);

		return false;
	}

	// Installer may have installed the service but not started it yet.
	if (!IsBonjourRunning())
		StartBonjourService();

	if (!WaitForBonjourRunning(10000))
	{
		MessageBoxA(
			NULL,
			"Bonjour installation completed, but the Bonjour Service is still not running.\n"
			"Please restart the app, or start 'Bonjour Service' manually in Windows Services.",
			"CinterForge - Bonjour Still Not Running",
			MB_ICONERROR | MB_OK | MB_SYSTEMMODAL);

		return false;
	}

	return true;
}

// ------------------------------------------------------------
// Existing Bonjour interface selection / callbacks
// ------------------------------------------------------------

static std::vector<uint32_t> GetActiveBonjourInterfaceIndices()
{
	std::vector<uint32_t> result;

	ULONG bufferSize = 0;
	GetAdaptersAddresses(AF_UNSPEC, 0, NULL, NULL, &bufferSize);
	if (bufferSize == 0)
		return result;

	std::vector<unsigned char> buffer(bufferSize);
	IP_ADAPTER_ADDRESSES* addresses =
		reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());

	if (GetAdaptersAddresses(AF_UNSPEC, 0, NULL, addresses, &bufferSize) != NO_ERROR)
		return result;

	for (IP_ADAPTER_ADDRESSES* addr = addresses; addr; addr = addr->Next)
	{
		if (addr->OperStatus != IfOperStatusUp)
			continue;

		result.push_back(addr->IfIndex);
	}

	return result;
}

static void DNSSD_API OnResolve(
	DNSServiceRef sdRef,
	DNSServiceFlags flags,
	uint32_t interfaceIndex,
	DNSServiceErrorType errorCode,
	const char* fullname,
	const char* hosttarget,
	uint16_t port,
	uint16_t txtLen,
	const unsigned char* txtRecord,
	void* context)
{
	if (errorCode != kDNSServiceErr_NoError)
	{
		if (sdRef)
			DNSServiceRefDeallocate(sdRef);
		return;
	}

	struct addrinfo hints;
	struct addrinfo* res = NULL;
	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;

	if (getaddrinfo(hosttarget, NULL, &hints, &res) == 0 && res && res->ai_addr)
	{
		sockaddr_in* addr = (sockaddr_in*)res->ai_addr;

		SaberBonjourServer serverInfo;
		memset(&serverInfo, 0, sizeof(serverInfo));

		char ipStr[INET_ADDRSTRLEN] = { 0 };
		if (InetNtopA(AF_INET, &addr->sin_addr, ipStr, INET_ADDRSTRLEN))
			strcpy(serverInfo.ipAddress, ipStr);

		strcpy(serverInfo.name, fullname ? fullname : "");
		strcpy(serverInfo.domain, hosttarget ? hosttarget : "");
		serverInfo.port = static_cast<SaberInt>(ntohs(port));

		if (gServiceFoundCallback)
			gServiceFoundCallback(&serverInfo, gUserData);

		freeaddrinfo(res);
	}

	if (sdRef)
		DNSServiceRefDeallocate(sdRef);
}

static void DNSSD_API OnBrowse(
	DNSServiceRef sdRef,
	DNSServiceFlags flags,
	uint32_t interfaceIndex,
	DNSServiceErrorType errorCode,
	const char* serviceName,
	const char* regtype,
	const char* replyDomain,
	void* context)
{
	if (errorCode != kDNSServiceErr_NoError)
		return;

	if (flags & kDNSServiceFlagsAdd)
	{
		DNSServiceRef resolveRef = NULL;
		DNSServiceErrorType err = DNSServiceResolve(
			&resolveRef,
			0,
			interfaceIndex,
			serviceName,
			regtype,
			replyDomain,
			OnResolve,
			NULL);

		if (err == kDNSServiceErr_NoError && resolveRef)
		{
			int fd = DNSServiceRefSockFD(resolveRef);
			if (fd >= 0)
			{
				fd_set readfds;
				FD_ZERO(&readfds);
				FD_SET((SOCKET)fd, &readfds);

				timeval tv;
				tv.tv_sec = 2;
				tv.tv_usec = 0;

				int sel = select(fd + 1, &readfds, NULL, NULL, &tv);
				if (sel > 0 && FD_ISSET((SOCKET)fd, &readfds))
				{
					DNSServiceProcessResult(resolveRef);
				}
				else
				{
					DNSServiceRefDeallocate(resolveRef);
				}
			}
			else
			{
				DNSServiceRefDeallocate(resolveRef);
			}
		}
		else if (resolveRef)
		{
			DNSServiceRefDeallocate(resolveRef);
		}
	}
	else
	{
		SaberBonjourServer serverInfo;
		memset(&serverInfo, 0, sizeof(serverInfo));

		strcpy(serverInfo.name, serviceName ? serviceName : "");
		strcpy(serverInfo.domain, replyDomain ? replyDomain : "");
		serverInfo.port = 0;
		serverInfo.ipAddress[0] = 0;

		if (gServiceDroppedCallback)
			gServiceDroppedCallback(&serverInfo, gUserData);
	}
}

static DWORD WINAPI BonjourBrowseThreadProc(LPVOID)
{
	while (InterlockedCompareExchange(&gBrowseRunning, 0, 0))
	{
		fd_set readfds;
		FD_ZERO(&readfds);

		int maxfd = -1;

		for (auto ref : gBrowseRefs)
		{
			if (!ref)
				continue;

			int fd = DNSServiceRefSockFD(ref);
			if (fd >= 0)
			{
				FD_SET((SOCKET)fd, &readfds);
				if (fd > maxfd)
					maxfd = fd;
			}
		}

		for (auto ref : gRegisterRefs)
		{
			if (!ref)
				continue;

			int fd = DNSServiceRefSockFD(ref);
			if (fd >= 0)
			{
				FD_SET((SOCKET)fd, &readfds);
				if (fd > maxfd)
					maxfd = fd;
			}
		}

		if (maxfd < 0)
		{
			Sleep(50);
			continue;
		}

		timeval tv;
		tv.tv_sec = 0;
		tv.tv_usec = 250000;

		int sel = select(maxfd + 1, &readfds, NULL, NULL, &tv);
		if (sel <= 0)
			continue;

		for (auto ref : gBrowseRefs)
		{
			if (!ref)
				continue;

			int fd = DNSServiceRefSockFD(ref);
			if (fd >= 0 && FD_ISSET((SOCKET)fd, &readfds))
			{
				DNSServiceErrorType err = DNSServiceProcessResult(ref);
				if (err != kDNSServiceErr_NoError)
					printf("Browse DNSServiceProcessResult error: %d\n", err);
			}
		}

		for (auto ref : gRegisterRefs)
		{
			if (!ref)
				continue;

			int fd = DNSServiceRefSockFD(ref);
			if (fd >= 0 && FD_ISSET((SOCKET)fd, &readfds))
			{
				DNSServiceErrorType err = DNSServiceProcessResult(ref);
				if (err != kDNSServiceErr_NoError)
					printf("Register DNSServiceProcessResult error: %d\n", err);
			}
		}
	}

	return 0;
}

SaberBonjourInstance StartBonjourSearch(
	SaberBonjourCallbackProc callbackProc,
	SaberBonjourCallbackProc droppedCallbackProc,
	SaberChar* protocol,
	SaberPtr userData)
{
	gServiceFoundCallback = callbackProc;
	gServiceDroppedCallback = droppedCallbackProc;
	gUserData = userData;

	if (!EnsureBonjourAvailable())
	{
		printf("StartBonjourSearch aborted because Bonjour is unavailable.\n");
		return NULL;
	}

	if (gBrowseThread)
	{
		InterlockedExchange(&gBrowseRunning, 0);
		WaitForSingleObject(gBrowseThread, 1000);
		CloseHandle(gBrowseThread);
		gBrowseThread = NULL;
	}

	for (auto ref : gBrowseRefs)
		DNSServiceRefDeallocate(ref);
	gBrowseRefs.clear();

	std::vector<uint32_t> interfaces = GetActiveBonjourInterfaceIndices();

	for (uint32_t iface : interfaces)
	{
		DNSServiceRef ref = NULL;

		DNSServiceErrorType err = DNSServiceBrowse(
			&ref,
			0,
			iface,
			protocol,
			NULL,
			OnBrowse,
			NULL);

		if (err == kDNSServiceErr_NoError && ref)
		{
			printf("Browsing on interface %u\n", iface);
			gBrowseRefs.push_back(ref);
		}
		else
		{
			printf("Browse failed on interface %u: %d\n", iface, err);
		}
	}

	if (gBrowseRefs.empty())
	{
		printf("ERROR: No browse interfaces\n");
		return NULL;
	}

	InterlockedExchange(&gBrowseRunning, 1);

	gBrowseThread = CreateThread(
		NULL,
		0,
		BonjourBrowseThreadProc,
		NULL,
		0,
		NULL);

	if (!gBrowseThread)
	{
		InterlockedExchange(&gBrowseRunning, 0);

		for (auto ref : gBrowseRefs)
			DNSServiceRefDeallocate(ref);
		gBrowseRefs.clear();

		return NULL;
	}

	return (SaberBonjourInstance)gBrowseRefs[0];
}

SaberError StopBonjourSearch(SaberBonjourInstance bonjourSearchServer)
{
	InterlockedExchange(&gBrowseRunning, 0);

	if (gBrowseThread)
	{
		WaitForSingleObject(gBrowseThread, 1000);
		CloseHandle(gBrowseThread);
		gBrowseThread = NULL;
	}

	for (auto ref : gBrowseRefs)
		DNSServiceRefDeallocate(ref);
	gBrowseRefs.clear();

	gServiceFoundCallback = NULL;
	gServiceDroppedCallback = NULL;
	gUserData = NULL;

	return kSaberSuccess;
}

SaberBonjourInstance StartBroadcastProtocol(
	SaberBonjourInstance existingServer,
	SaberServerConfig* serverConfig)
{
	for (auto ref : gRegisterRefs)
		DNSServiceRefDeallocate(ref);
	gRegisterRefs.clear();

	if (!serverConfig)
		return NULL;

	if (serverConfig->port < 0 || serverConfig->port > 65535)
		return NULL;

	if (!EnsureBonjourAvailable())
	{
		printf("StartBroadcastProtocol aborted because Bonjour is unavailable.\n");
		return NULL;
	}

	uint16_t port16 = static_cast<uint16_t>(serverConfig->port);

	std::vector<uint32_t> interfaces = GetActiveBonjourInterfaceIndices();

	for (uint32_t iface : interfaces)
	{
		DNSServiceRef ref = NULL;

		DNSServiceErrorType err = DNSServiceRegister(
			&ref,
			0,
			iface,
			serverConfig->utf8ServerName,
			serverConfig->broadcastProtocol,
			NULL,
			NULL,
			htons(port16),
			0,
			NULL,
			NULL,
			NULL);

		if (err == kDNSServiceErr_NoError && ref)
		{
			printf("Registered on interface %u\n", iface);
			gRegisterRefs.push_back(ref);
		}
		else
		{
			printf("Register failed on interface %u: %d\n", iface, err);
		}
	}

	if (gRegisterRefs.empty())
		return NULL;

	if (!gBrowseThread)
	{
		InterlockedExchange(&gBrowseRunning, 1);

		gBrowseThread = CreateThread(
			NULL,
			0,
			BonjourBrowseThreadProc,
			NULL,
			0,
			NULL);

		if (!gBrowseThread)
		{
			InterlockedExchange(&gBrowseRunning, 0);

			for (auto ref : gRegisterRefs)
				DNSServiceRefDeallocate(ref);
			gRegisterRefs.clear();

			return NULL;
		}
	}

	return (SaberBonjourInstance)gRegisterRefs[0];
}

SaberError StopBroadcastProtocol(SaberBonjourInstance existingServer)
{
	for (auto ref : gRegisterRefs)
		DNSServiceRefDeallocate(ref);

	gRegisterRefs.clear();
	return kSaberSuccess;
}

// Called by the card command bridge. Never use discovery initialization for status.
bool CinterBonjourInstalled()
{
    return IsBonjourInstalled();
}

bool CinterBonjourInstallOnDemand()
{
    // The card's Install click is explicit consent; no second prompt is needed.
    return EnsureBonjourAvailable(false);
}


#else

#include <netinet/in.h>
#import <Foundation/Foundation.h>

NSString* const TCPServerErrorDomain = @"TCPServerErrorDomain";

//CLASSES:

@class TCPServer;

//ERRORS:

typedef enum {
	kTCPServerCouldNotBindToIPv4Address = 1,
	kTCPServerCouldNotBindToIPv6Address = 2,
	kTCPServerNoSocketsAvailable = 3,
} TCPServerErrorCode;

//PROTOCOLS:

@protocol TCPServerDelegate <NSObject>
@optional
- (void)serverDidEnableBonjour:(TCPServer*)server withName : (NSString*)name;
-(void)server:(TCPServer*)server didNotEnableBonjour : (NSDictionary*)errorDict;
-(void)didAcceptConnectionForServer:(TCPServer*)server inputStream : (NSInputStream*)istr outputStream : (NSOutputStream*)ostr;
@end

//CLASS INTERFACES:

@interface TCPServer : NSObject<NSNetServiceDelegate, NSNetServiceBrowserDelegate>{
@private
	id _delegate;
	NSNetService* _netService;

	NSString* _ownName;
	NSNetService* _ownEntry;

	NSMutableArray* _services;
	NSNetServiceBrowser* _netServiceBrowser;
	NSNetService* _currentResolve;
	NSTimer* _timer;

}

- (BOOL)enableBonjourWithDomain:(NSString*)domain applicationProtocol : (NSString*)protocol name : (NSString*)name  port : (int)port; //Pass "nil" for the default local domain - Pass only the application protocol for "protocol" e.g. "myApp"
-(void)disableBonjour;

-(BOOL)searchForServicesOfType:(NSString*)type inDomain : (NSString*)domain;

@property(assign) id<TCPServerDelegate> delegate;

@end


@interface TCPServer()
@property(nonatomic, retain) NSNetService* netService;

@property(nonatomic, retain, readwrite) NSNetService* ownEntry;

@property(nonatomic, retain, readwrite) NSMutableArray* services;
@property(nonatomic, retain, readwrite) NSNetServiceBrowser* netServiceBrowser;
@property(nonatomic, retain, readwrite) NSNetService* currentResolve;

-(void)stopCurrentResolve;
//- (void)initialWaitOver:(NSTimer*)timer;
@end
@implementation TCPServer


@synthesize delegate = _delegate, netService = _netService;

@synthesize ownEntry = _ownEntry;
@synthesize currentResolve = _currentResolve;
@synthesize netServiceBrowser = _netServiceBrowser;
@synthesize services = _services;

-(BOOL)enableBonjourWithDomain:(NSString*)domain applicationProtocol : (NSString*)protocol name : (NSString*)name port : (int)port
{
	if (![domain length])
		domain = @""; //Will use default Bonjour registration doamins, typically just ".local"
	if (![name length])
		name = @""; //Will use default Bonjour name, e.g. the name assigned to the device in iTunes

	if (!protocol || ![protocol length])// || _ipv4socket == NULL)
		return NO;


	self.netService = [[NSNetService alloc]initWithDomain:domain type : protocol name : name port : port];
	if (self.netService == nil)
		return NO;

	[self.netService scheduleInRunLoop:[NSRunLoop currentRunLoop] forMode : NSRunLoopCommonModes] ;
    [self.netService setDelegate:self] ;
	[self.netService publish] ;


	//[self.gameKitSession initWithSessionID:protocol displayName:name sessionMode:GKSessionModeServer];
	//[self.gameKitSession setDelegate:self];
	return YES;
}



/*
 Bonjour will not allow conflicting service instance names (in the same domain), and may have automatically renamed
 the service if there was a conflict.  We pass the name back to the delegate so that the name can be displayed to
 the user.
 See http://developer.apple.com/networking/bonjour/faq.html for more information.
 */

-(void)netServiceDidPublish:(NSNetService*)sender
{
	if (self.delegate && [self.delegate respondsToSelector : @selector(serverDidEnableBonjour:withName:)])
		[self.delegate serverDidEnableBonjour:self withName : sender.name];
}

-(void)serverDidEnableBonjour:(TCPServer*)server withName : (NSString*)name
{
    printf("serverDidEnableBonjour: %s\n",[name UTF8String]);
}
- (void)netService:(NSNetService*)sender didNotPublish : (NSDictionary*)errorDict
{
	//[super netServiceDidPublish:sender];
	if (self.delegate && [self.delegate respondsToSelector : @selector(server:didNotEnableBonjour:)])
		[self.delegate server:self didNotEnableBonjour : errorDict];
}

- (void) disableBonjour
{
	[self stopCurrentResolve] ;

	if (self.netService) {
		[self.netService stop] ;
		[self.netService setDelegate:nil] ;
		[self.netService removeFromRunLoop:[NSRunLoop currentRunLoop] forMode : NSRunLoopCommonModes] ;
		[self.netService release] ;
		self.netService = nil;
	}

	//if(self.gameKitSession) {
//	[self.gameKitSession setDelegate:nil];
	//	[self.gameKitSession release];
	//}

	if (self.netServiceBrowser) {
		[self.netServiceBrowser stop] ;
		[self.netServiceBrowser setDelegate:nil] ;
		[self.netServiceBrowser removeFromRunLoop:[NSRunLoop currentRunLoop] forMode : NSRunLoopCommonModes] ;
		[self.netServiceBrowser release] ;
		//self.netServiceBrowser = nil;
	}
}

// Creates an NSNetServiceBrowser that searches for services of a particular type in a particular domain.
// If a service is currently being resolved, stop resolving it and stop the service browser from
// discovering other services.
-(BOOL)searchForServicesOfType:(NSString*)type inDomain : (NSString*)domain {

	[self stopCurrentResolve] ;
	[self.netServiceBrowser stop] ;
	self.services = [[NSMutableArray alloc]init];

	NSNetServiceBrowser* aNetServiceBrowser = [[NSNetServiceBrowser alloc]init];
	if (!aNetServiceBrowser) {
		// The NSNetServiceBrowser couldn't be allocated and initialized.
		return NO;
	}

	aNetServiceBrowser.delegate = self;
	self.netServiceBrowser = aNetServiceBrowser;
	[aNetServiceBrowser release] ;
	[self.netServiceBrowser searchForServicesOfType:type inDomain : domain] ;

	//[self.tableView reloadData];

//	[self.gameKitSession initWithSessionID:type displayName:nil sessionMode:GKSessionModeClient];
//	[self.gameKitSession setDelegate:self];

	return YES;
}
- (NSTimer*)timer {
	return _timer;
}
/*
// When this is called, invalidate the existing timer before releasing it.
- (void)setTimer:(NSTimer *)newTimer {
	[_timer invalidate];
	[newTimer retain];
	[_timer release];
	_timer = newTimer;
}*/
-(void)stopCurrentResolve {

	//self.needsActivityIndicator = NO;
	//self.timer = nil;
	if (self.currentResolve == nil)
		return;

	[self.currentResolve stop] ;
	self.currentResolve = nil;
}



-(void)netServiceBrowser:(NSNetServiceBrowser*)netServiceBrowser didRemoveService : (NSNetService*)service moreComing : (BOOL)moreComing {
	if (gServiceDroppedCallback != nil)// && [self addressesComplete:[netService addresses] forServiceType:[netService type]])
	{
		SaberBonjourServer printerInfo;
		strcpy(printerInfo.domain, (char*)[service.domain UTF8String]);
		strcpy(printerInfo.name, (char*)[service.name UTF8String]);
		printerInfo.port = service.port;

		gServiceDroppedCallback(&printerInfo, gUserData);
	}

	// If a service went away, stop resolving it if it's currently being resolve,
	// remove it from the list and update the table view if no more events are queued.
	if (self.currentResolve && [service isEqual : self.currentResolve]) {
		[self stopCurrentResolve] ;
		[service stop] ;
	}



	[self.services removeObject:service];
	if (self.ownEntry == service)
		self.ownEntry = nil;

	// If moreComing is NO, it means that there are no more messages in the queue from the Bonjour daemon, so we should update the UI.
	// When moreComing is set, we don't update the UI so that it doesn't 'flash'.
	if (!moreComing)
	{
		//[self sortAndUpdateUI];
	}



}
- (NSString*)ownName {
	return _ownName;
}

// Holds the string that's displayed in the table view during service discovery.
- (void)setOwnName:(NSString*)name {
	if (_ownName != name) {
		_ownName = [name copy];

		if (self.ownEntry)
			[self.services addObject:self.ownEntry];

		NSNetService* service;

		for (service in self.services) {
			if ([service.name isEqual : name]) {
				self.ownEntry = service;
				[_services removeObject:service] ;
				break;
			}
		}

	}
}

- (void)netServiceBrowser:(NSNetServiceBrowser*)netServiceBrowser didFindService : (NSNetService*)service moreComing : (BOOL)moreComing {
	// If a service came online, add it to the list and update the table view if no more events are queued.
	if (!moreComing) {
		//[self sortAndUpdateUI];
	}

	if ([service.name isEqual : self.ownName])
	{
		self.ownEntry = service;
	}
	else
	{
		[self.services addObject:service] ;
		[service setDelegate:self] ;
		[service resolveWithTimeout:20] ;
	}
	// If moreComing is NO, it means that there are no more messages in the queue from the Bonjour daemon, so we should update the UI.
	// When moreComing is set, we don't update the UI so that it doesn't 'flash'.

}


// This should never be called, since we resolve with a timeout of 0.0, which means indefinite
-(void)netService:(NSNetService*)sender didNotResolve : (NSDictionary*)errorDict {
	[self stopCurrentResolve] ;
	//[self.tableView reloadData];
}


- (void)netServiceDidResolveAddress:(NSNetService*)service {
	//assert(service == self.currentResolve);

	[service retain] ;
	[self stopCurrentResolve] ;

	if (gServiceFoundCallback != nil)// && [self addressesComplete:[netService addresses] forServiceType:[netService type]])
	{
		struct sockaddr_in addr4;
		NSData* theData = (NSData*)[service.addresses objectAtIndex:0];
		memcpy(&addr4, [theData bytes], [theData length]);

		unsigned int temp = ntohl(addr4.sin_addr.s_addr);
		SaberBonjourServer printerInfo;

		sprintf(printerInfo.ipAddress, "%d.%d.%d.%d", (temp >> 24) & 255,
			(temp >> 16) & 255, (temp >> 8) & 255, temp & 255);
		strcpy(printerInfo.domain, (char*)[service.domain UTF8String]);
		strcpy(printerInfo.name, (char*)[service.name UTF8String]);
		printerInfo.port = service.port;

		gServiceFoundCallback(&printerInfo, gUserData);
	}
	//[self.delegate browserViewController:self didResolveInstance:service];
	[service release];
}
/*
- (void)session:(GKSession *)session peer:(NSString *)peerID didChangeState:(GKPeerConnectionState)state
{
	if(gServiceDroppedCallback != nil && state == GKPeerStateUnavailable)
	{
		SaberBonjourServer printerInfo;
		strcpy(printerInfo.domain, (char*)"Bluetooth");
		strcpy(printerInfo.name, (char*)[peerID UTF8String]);
		strcpy(printerInfo.ipAddress, (char*)[peerID UTF8String]);
		printerInfo.port = 0;
		printerInfo.userData = session;

		gServiceDroppedCallback(&printerInfo, gUserData);
	}

	if(gServiceFoundCallback != nil && state == GKPeerStateAvailable)
	{
		SaberBonjourServer printerInfo;

		sprintf(printerInfo.ipAddress, (char*)[peerID UTF8String]);
		strcpy(printerInfo.domain, (char*)"Bluetooth");
		strcpy(printerInfo.name, (char*)[peerID UTF8String]);
		printerInfo.port = 0;
		printerInfo.userData = session;

		gServiceFoundCallback(&printerInfo, gUserData);
	}
}

- (void)session:(GKSession *)session didReceiveConnectionRequestFromPeer:(NSString *)peerID
{
	[session denyConnectionFromPeer:peerID];
}*/

@end

//TCPServer						*gBonjourBroadcastWebDAVServer;
//SaberBonjourCallbackProc	gServiceFoundCallback;
//SaberBonjourCallbackProc	gServiceDroppedCallback;
//void						*gUserData;




//Finding Bonjour Servers
SaberBonjourInstance			StartBonjourSearch(SaberBonjourCallbackProc callbackProc, SaberBonjourCallbackProc droppedCallbackProc, SaberChar* protocol, SaberPtr userData)
{

	gServiceDroppedCallback = droppedCallbackProc;
	gServiceFoundCallback = callbackProc;
	gUserData = userData;


	TCPServer* bonjourSearchServer = [[TCPServer alloc]init];
	[bonjourSearchServer searchForServicesOfType:[NSString stringWithUTF8String:protocol] inDomain : (NSString*)@""] ;
	//Printers - "_ipp._tcp."
	//Our game - "_SaberShare._tcp."
	return bonjourSearchServer;
}

SaberError			StopBonjourSearch(SaberBonjourInstance bonjourSearchServer)
{
	TCPServer* server = (TCPServer*)bonjourSearchServer;
	[server disableBonjour] ;
	[server release] ;

	gServiceFoundCallback = NULL;
	gServiceDroppedCallback = NULL;
	gUserData = NULL;
	return kSaberSuccess;
}

//Public API
SaberBonjourInstance StartBroadcastProtocol(SaberBonjourInstance existingServer, SaberServerConfig* serverConfig)
{

	TCPServer* existingBroadcastWebDAVServer = (TCPServer*)existingServer;
	if (existingBroadcastWebDAVServer)
	{
		[existingBroadcastWebDAVServer disableBonjour] ;
		[existingBroadcastWebDAVServer release] ;
		existingBroadcastWebDAVServer = NULL;
	}

	TCPServer* gBonjourBroadcastWebDAVServer = [[TCPServer alloc]init];
	if (![gBonjourBroadcastWebDAVServer enableBonjourWithDomain : @"" applicationProtocol: [NSString stringWithUTF8String : serverConfig->broadcastProtocol] name : [NSString stringWithUTF8String : serverConfig->utf8ServerName] port : (int)serverConfig->port])
	{
		//[self _showAlert:@"Failed advertising server"];
		[gBonjourBroadcastWebDAVServer release] ;
		return NULL;
	}
	return (SaberBonjourInstance)gBonjourBroadcastWebDAVServer;

}

SaberError	StopBroadcastProtocol(SaberBonjourInstance	existingServer)
{
	TCPServer* gBonjourBroadcastWebDAVServer = (TCPServer*)existingServer;
	if (gBonjourBroadcastWebDAVServer)
	{
		[gBonjourBroadcastWebDAVServer disableBonjour] ;
		[gBonjourBroadcastWebDAVServer release] ;
		gBonjourBroadcastWebDAVServer = NULL;
	}
	return kSaberSuccess;
}


TCPServer* FindCraftMasterServers(SaberServerConfig* serverConfig, SaberBonjourCallbackProc joinedCallback, SaberBonjourCallbackProc droppedCallback, SaberPtr userData)
{
	char protocol[256];
	if (serverConfig->broadcastProtocol[0] == 0)
		strcpy(protocol, "_Cinter._tcp.");
	else
		strcpy(protocol, serverConfig->broadcastProtocol);

	TCPServer* gServerFinder = (TCPServer*)StartBonjourSearch(joinedCallback, droppedCallback, protocol, userData);

	TCPServer* bonjourSearchServer = [[TCPServer alloc]init];
	[bonjourSearchServer searchForServicesOfType:[NSString stringWithUTF8String:protocol] inDomain : (NSString*)@""] ;

	return bonjourSearchServer;
}

SaberError		StopFindCraftMasterServers(TCPServer* server)
{
	[server disableBonjour] ;
	[server release] ;
	return kSaberSuccess;
}


#endif

void MyCraftMasterClientStartedCallbackProc(SaberBonjourServer* server, SaberPtr userData)
{
	CraftMasterHTTPServerDiscovery* craftMaster = (CraftMasterHTTPServerDiscovery*)userData;
	craftMaster->AddServer(server);
}

void MyCraftMasterClientDroppedCallbackProc(SaberBonjourServer* server, SaberPtr userData)
{
	CraftMasterHTTPServerDiscovery* craftMaster = (CraftMasterHTTPServerDiscovery*)userData;
	craftMaster->RemoveServer(server);

}

void CraftMasterHTTPServerDiscovery::AddServer(SaberBonjourServer* server)
{
	std::string key = std::string(server->name) + "|" + std::string(server->domain);
	bonjourServers[key] = *server;
	statusChanged = true;
}

void CraftMasterHTTPServerDiscovery::RemoveServer(SaberBonjourServer* server)
{
	std::string key = std::string(server->name) + "|" + std::string(server->domain);
	bonjourServers.erase(key);
	statusChanged = true;
}

int	CraftMasterHTTPServerDiscovery::Stop ()
{
	//MDH_stop_fileserver (httpServer);
	StopBonjourSearch(bonjourSearch);
	StopBroadcastProtocol(bonjourServer);
	statusChanged = true;
	bonjourSearch = NULL;
	bonjourServer = NULL;

	return 0;
}

int	CraftMasterHTTPServerDiscovery::BroadcastProtocol (std::string protocol, int port)
{
	if (bonjourSearch)
		StopBonjourSearch(bonjourSearch);

	serverConfig.utf8ServerName[0] = 0;//"" defaults to device name
	strcpy(serverConfig.broadcastProtocol, protocol.c_str());
	serverConfig.port = port;

	std::string			protocolWanted = "_Cinter._tcp.";

	bonjourSearch = StartBonjourSearch(MyCraftMasterClientStartedCallbackProc, MyCraftMasterClientDroppedCallbackProc, (SaberChar*)protocolWanted.c_str(), (SaberPtr)this);

	bonjourServer = StartBroadcastProtocol(bonjourServer, &serverConfig);
	statusChanged = true;

	return 0;
}

int	CraftMasterHTTPServerDiscovery::Start (std::string protocol, int port)
{
	char portStr[32];
	sprintf(portStr, "%d", port);
	BroadcastProtocol (protocol, port);
	statusChanged = true;

	return 0;
}
bool CraftMasterHTTPServerDiscovery::StatusChanged()
{
	return statusChanged;
}
std::string CraftMasterHTTPServerDiscovery::GetServerJSON()
{
	//Add in the bonjour data
	std::string connectionStatus = "";
	connectionStatus = connectionStatus + "{\"cm_clients\":[";


	typedef std::map<std::string, SaberBonjourServer>::iterator it_type;
	int i = 0;
	for (it_type iterator = bonjourServers.begin(); iterator != bonjourServers.end(); iterator++)
	{
		std::string ip = iterator->second.ipAddress;
		std::string domain = iterator->second.domain;
		std::string port = std::to_string(iterator->second.port);
		std::string name = iterator->second.name;

		connectionStatus = connectionStatus + "{";
		connectionStatus = connectionStatus + "\"ip\":\"" + ip + "\",";
		connectionStatus = connectionStatus + "\"domain\":\"" + domain + "\",";
		connectionStatus = connectionStatus + "\"port\":\"" + port + "\",";
		connectionStatus = connectionStatus + "\"name\":\"" + name + "\"";
		connectionStatus = connectionStatus + "}";

		i++;
	}

	connectionStatus = connectionStatus + "]}";

	statusChanged = false;
	return connectionStatus;
}
