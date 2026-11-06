/*
 */

#ifndef __CraftMaster3D__
#define __CraftMaster3D__


#include <string>
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/FormatSupport/minecraft/MCWorld.h"
#include "CraftMaster/Assets/CraftMaster3DAsset.h"
#include "CraftMaster/Assets/CraftMasterPalettes.h"

#include <sys/stat.h>
#include <vector>
#include <unordered_map>
#include <memory>

#ifdef HAVE_CM_SUPPORT_LIBS
#include "scene.h"
#include "cexport.h"
#include "cimport.h"
#include "assimp_config.h"
#include "mesh.h"
#include "postprocess.h"
#include "Exporter.hpp"

#include <Magick++.h>
#endif

#define kCMImportTypeImage "image"
#define kCMImportType3D	"3d"


class CraftMasterTexture {
public:
	CraftMasterTexture() { }
	~CraftMasterTexture() {}

#ifdef HAVE_CM_SUPPORT_LIBS
	Magick::Image	fImage;
#endif
	
};

class CraftMasterImportFormat{
public:
	CraftMasterImportFormat() {}
	CraftMasterImportFormat(std::string  name,std::string ext,std::string typeString ) { fName = name; fExtension = ext; fType = typeString; }
	~CraftMasterImportFormat() {}
	
	std::string					fExtension;
	std::string					fType;
	std::string					fName;
	
};

class CraftMaster3D {
public:
    CraftMaster3D();
    ~CraftMaster3D();
    void									Initialize();
	bool                                    Initialized() { return fCraftMaster3DInitialized; }
    void									Terminate();
	
	int										Read3DJSON();
	int										Write3DJSON();
	bool									Scan3DFiles();
	

	void									Import3DModelDialog();
	std::string								DoImport3DModel(std::string inputPath, std::string assetName, bool skipExport, bool forcePaletteUpdate);
	std::string								Update3DModel(std::string &paletteName);

	CraftMasterPaletteList					&GetPaletteListFromCurrent3DAsset();
	
	bool									Get3DFormat(std::string extension);
	bool									GetImageFormat(std::string extension);

#ifdef HAVE_CM_SUPPORT_LIBS
    int                                        AssetToBuffer(MC3D &asset, char *buffer);
	void									Export3DModel(aiScene * scene, std::string modelDestPath);
    bool                                    IsAssetValid(std::string pathToIdFile, MC3D &recoveredAsset);
   
#endif
    void                                       SetCurrentName(std::string name_i);

    int                                        GetCurrentModelRotation();
    std::string                                GetModelPath(std::string name);
    std::string                                GetModelID(std::string name);
    std::string								Duplicate3DModel(std::string modelName, std::string newModelName, std::string sourceFolderPath);
	void									GetFormatList(std::vector<std::string> &formats,std::string type);
    std::string                                GetCurrentModelPath();
	
	bool									Is3DFormat(std::string extension);
	bool									Is2DFormat(std::string extension);
	void									Convert3DFile(std::string src, std::string dest);
    
    
    
#ifdef HAVE_CM_SUPPORT_LIBS
private:
	std::string								ImportSchematic(std::string inputPath,std::string assetName_i,MC3DIntPoint &schematicSize,CraftMasterPaletteList		&schematicBlockList);


	void									Unzip3DFile(std::string &inputPath, bool &is3D, bool &is2D, bool &isSchematic, bool &isWorld,std::string &extension);

	void									UpdateSchematic(std::string cpcPath);
	
    void                                    WritePlanarOBJ(std::string inputFilePath, Magick::Geometry &imageSize);
	void									ExtrudeImage(	std::string inputFilePath,
															std::string &modelDestPath,
															MC3D		&newAsset,
															bool		forcePaletteUpdate,
															std::string cpcPath,
															bool is3DUpdate);
															
	void									CreateVolumeFrom3D(	Magick::Image	&exportImage,
															aiScene			*scene,
															MC3D			&newAsset,
															bool			forcePaletteUpdate,
															std::string		&modelDestPath,
															std::string		cpcPath);
	
	aiScene									*Load3DScene(bool skipExport,std::string inputFilePath);

	void									AdjustUVs(aiScene *scene,std::map<int,Magick::Offset>  &offsets, std::map<int,Magick::Offset> &sizes, Magick::Geometry &textureSize);
	void									LoadTextures(aiScene *scene,std::string inputFolder,std::map<int, std::shared_ptr<CraftMasterTexture> > &textures,int &maxTextureWidth,int &totalTextureWidth);
	void									PackTextures(aiScene *scene, std::string inputFolder,std::string exportPath, Magick::Image &exportImage);

	void									AddDefaultUVs(aiMesh *mesh);
    
    std::map<std::string, MC3D>                f3DAssetsNameMap;
    std::map<std::string, MC3D>                f3DAssetsIDMap;
    
#endif //#ifdef HAVE_CM_SUPPORT_LIBS
    bool									fCraftMaster3DInitialized;
	
    std::string                             f3DJSONPath;
	
	
	std::string								fCurrentID;
	std::string								fCurrentName;
	
	void											RegisterFormats();
	void											RegisterFormat(std::string name,std::string ext,std::string typeString);
	std::map<std::string, CraftMasterImportFormat>	fSupportedFormats;
	
};

#  ifdef __cplusplus
extern "C" {
#  endif /* __cplusplus */

#  ifdef __cplusplus
}
#  endif /* __cplusplus */

#endif

