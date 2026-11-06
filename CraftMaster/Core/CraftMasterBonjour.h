/*
 *  BonjourServer.h
 *
 *  Copyright 2015 CraftMaster, Inc. All rights reserved.
 *
 */


#ifndef __BonjourServer__
#define __BonjourServer__


typedef void                    *SaberShareObject;
typedef    int                        SaberError;

typedef    unsigned long long        SaberUInt64;
typedef    long                    SaberInt;
typedef    short                    SaberShort;
typedef    char                    SaberChar;
typedef    bool                    SaberBool;
typedef    float                    SaberFloat;
typedef    long                    SaberBitfield;
typedef    void                    *SaberPtr;
typedef    double                    SaberDate;
typedef    float                    SaberColor[4];
typedef    float                    SaberPoint[2];


typedef struct {
    SaberFloat x;
    SaberFloat y;
} SaberXY;
typedef struct {
    SaberFloat width;
    SaberFloat height;
} SaberWH;
typedef struct {
    SaberPtr    baseAddress;
    SaberWH        imageSize;
    SaberInt    rowBytes;
    SaberInt    bytesPerSample;
} SaberBitmap;

#define                kSaberSuccess            0
#define                kSaberUnknownError        1


#include <map>
#include <string>
//Bonjour data structures
typedef struct {
	SaberChar		ipAddress[32];
	SaberChar		domain[32];
	SaberInt		port;
	SaberChar		name[32];
	SaberPtr		userData;
} SaberBonjourServer;

typedef struct {
	SaberChar		utf8ServerName[1024];//"" defaults to device name
	SaberChar		broadcastProtocol[32];//"_Cinter._tcp."
	SaberInt		port;
} SaberServerConfig;
	
typedef void (*SaberBonjourCallbackProc)   (SaberBonjourServer *printer,SaberPtr userData);
typedef void *SaberBonjourInstance;

// Native installation-card commands; status never triggers installation.
bool CinterBonjourInstalled();
bool CinterBonjourInstallOnDemand();

//Finding Bonjour servers
SaberBonjourInstance	StartBonjourSearch(SaberBonjourCallbackProc callbackProc, SaberBonjourCallbackProc droppedCallbackProc, SaberChar *protocol, SaberPtr userData);
SaberError				StopBonjourSearch(SaberBonjourInstance bonjourSearchServer);

//Broadcasting yourself as a server
SaberBonjourInstance StartBroadcastProtocol(SaberBonjourInstance existingServer, SaberServerConfig *serverConfig);
SaberError	StopBroadcastProtocol(SaberBonjourInstance	existingServer);


class CraftMasterHTTPServerDiscovery {
public:
    CraftMasterHTTPServerDiscovery() {bonjourServer=NULL; bonjourSearch= NULL; statusChanged=true;}
    ~CraftMasterHTTPServerDiscovery() {}
    
    int                                             Start (std::string protocol, int port);
    int                                             Stop ();
    
    void                                            AddServer(SaberBonjourServer *server);
    void                                            RemoveServer(SaberBonjourServer *server);
    
    int                                             BroadcastProtocol (std::string protocol, int port);
    std::map<std::string,SaberBonjourServer>        &GetServers() { return bonjourServers; }
    std::string                                     GetServerJSON();
    bool                                            StatusChanged();
    void                                            MakeDirty() { statusChanged=true; }
    SaberServerConfig                               &ServerConfig() {return serverConfig; }
private:

    SaberBonjourInstance                            bonjourSearch;
    SaberBonjourInstance                            bonjourServer;
    SaberServerConfig                               serverConfig;
    std::map<std::string,SaberBonjourServer>        bonjourServers;
    bool                                            statusChanged;
};

#endif
