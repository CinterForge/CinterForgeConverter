/*

This class manages the Server data
- what worlds exist
- where are they
- what is current
- I/O

 */

#ifndef __CinterForgeServers__
#define __CinterForgeServers__

// #include "CraftMasterApp.h"
#include <string>
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/FormatSupport/minecraft/MCWorld.h"
#include "CraftMaster/FormatSupport/cmproxy/cmproxy.h"
// #include "CraftMasterSketchfab.h"

#include <sys/stat.h>
#include <vector>
#include <unordered_map>

// #include "../../webserver/CraftMasterWebServer.h"

class CraftMasterServers
{
public:
	CraftMasterServers();
	~CraftMasterServers();
	void Initialize();
	bool Initialized() { return fCraftMasterServersInitialized; }
	void Terminate();

	// Cinterfully I don't have to actually do this and there's just something weird aboutmy and Jonny's machine
	void AddCraftmasterToServerList();

	// Server Dicovery
	SaberBonjourServer &GetServerByIP(std::string ip) { return fHTTPServer.GetServers()[ip]; }

	// Server Start/Stop
	void StartProxy();
	bool StartMinecraftServer();

	void SetServerProperties(MCLevel *level, std::string worldName);
	void UpdateServerForNewCurrentWorld(bool isConverting);
	bool KillServers();
	std::string GetKillProcessCookiePath();
	void ProxyProcessDied();

	// Minecraft commands
	int SendCommand(char *command);
	void PushServerMessageToJavaScript(std::string message);

	// Connection Status
	void CheckMessageQueue();

	void PushServerMessageToJavaScriptNextIdle(std::string serverMessage);

	bool CheckProxy(std::string &connectionStatus);
	CMProxyServer *GetProxy() { return &fProxy; }
	std::string GetUserName();
	void SetUserName(std::string userName) { gUserName = userName; }
	std::string GetCurrentUserID();
	std::string GetCurrentUserDisplayName();

	std::string GetServerProperty(std::string name);
	std::string GetCurrentUserProperty(std::string name);

	void SetSketchfabToken(char *contents, size_t size);
	bool URLHandler(std::string url);
	std::string ShareModel(std::string srcPath, std::string serviceName, std::string newModelName, std::string description);

	bool SetAutheticationJson(void *contents, bool saveFile);
	MCAuthenticationData &GetAutheticationData(bool &isValid)
	{
		isValid = authenticationDataValid;
		return authenticationData;
	}
	void InvalidateAutheticationData() { authenticationDataValid = false; }

	bool GetOpsList(std::vector<std::string> &opList);
	bool GetWhiteList(std::vector<std::string> &whiteList);

	bool OpUser(std::string user);
	bool WhiteListUser(std::string user);

	bool DeopUser(std::string user);
	bool DeWhiteListUser(std::string user);

	std::string GetJavaScriptMessages();

	std::map<std::string, std::string> &GetPlayerListMap() { return gPlayerList; }

	bool IsMinecraftServerReady();

private:
	bool LoadAuthenticationData();
	void ValidateAuthenticationData();
	void Authenticate(std::string password);
	void InitializeFileServer();
	bool LoadLauncherJSON();

	CraftMasterHTTPServerDiscovery fHTTPServer;
	CMServer fMinecraftServerWrapper;
	CMProxyServer fProxy;
	std::string fConnectionStatus;
	std::vector<std::string> fDelayedServerMessages;
	bool gAssemblingServerMessage;

	double fLastBroadcastTime;
	bool fCraftMasterServersInitialized;

	rapidjson::Document launcherProfilesJsonDocument;
	bool fPropertiesRead;

	MCAuthenticationData authenticationData;
	bool authenticationDataValid;

	void CheckSketchfab();

	SketchfabV2Uploader *fSketchfabUploader;
	std::string fSketchfabModelID;
	std::string fSketchfabModelURL;

	bool fIsRefresh;
	std::string fJavaScriptMessages;

	// Moved from commandhandler
	void CheckForServerMessages();
	void CheckForProxyRunning();

	bool gMessageCheckInProgress;

	std::map<std::string, std::string> gPlayerList;
	std::string gUserName;

	cmpid_t gMinecraftProxyProcessID;
};

#ifdef __cplusplus
extern "C"
{
#endif /* __cplusplus */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif
