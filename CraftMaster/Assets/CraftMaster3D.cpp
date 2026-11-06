/*

This class manages CraftMaster's 3D Data
- Imported Models
- Chests/Palettes
- Import Properties

 */

//assimp


#include "CraftMaster/Core/CraftMasterMessageHandler.h"
#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Assets/CraftMasterZip.h"
#include "CraftMaster/Assets/CraftMasterImageLoader.h"
#include "CinterForge/CinterForgeBase64.h"
#include "CraftMaster/Assets/CraftMasterPacker.h"
#include "CraftMaster/Assets/CraftMaster3D.h"
#include "CraftMaster/Assets/CraftMasterPalettes.h"
#include "CraftMaster/Assets/CraftMasterVoxelizer.h"
#include "CraftMaster/FormatSupport/minecraft/MCWorld.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBTReader.h"
#include "CraftMaster/FormatSupport/minecraft/MCSchematic.h"

#include <string>
#include <algorithm>

//#include <unistd.h>

#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/rapidjson.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/document.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/filereadstream.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/filewritestream.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/reader.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/writer.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/prettywriter.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/stringbuffer.h"




/**************************************************

Constructor/Destructor

**************************************************/


CraftMaster3D::CraftMaster3D()
{
    fCraftMaster3DInitialized=false;
    
}



CraftMaster3D::~CraftMaster3D()
{
    Terminate();
}

/**************************************************

Initialize/Terminate

**************************************************/

void CraftMaster3D::Initialize()
{
    if(fCraftMaster3DInitialized)
        Terminate();
	
#ifdef HAVE_CM_SUPPORT_LIBS
	Magick::InitializeMagick(NULL);
#endif
	RegisterFormats();
	
	std::string frameworksPath;
    GetCurrentWWWPath(frameworksPath);
    std::string threeDJSONFileName = "Code/Database/3D.json";
    f3DJSONPath = frameworksPath + threeDJSONFileName;
	
    //Write3DJSON();
	
    Read3DJSON();
	Scan3DFiles();
	Write3DJSON();
	
    fCraftMaster3DInitialized=true;
}

void	CraftMaster3D::GetFormatList(std::vector<std::string> &formats,std::string type)
{
	typedef std::map<std::string, CraftMasterImportFormat>::iterator it_format;
//	int i=0;
	for(it_format iterator = fSupportedFormats.begin(); iterator != fSupportedFormats.end(); iterator++)
	{
	
		if(iterator->second.fType == type)
		{
			formats.push_back(iterator->second.fExtension);
		}
	}
}

bool	CraftMaster3D::Is3DFormat(std::string extension_i)
{
	std::string extension;
	
	for(int i = 0; extension_i[i]; i++){
	  extension += tolower(extension_i[i]);
	}
	
	if(fSupportedFormats.find(extension) != fSupportedFormats.end())
	{
		if(fSupportedFormats[extension].fType == "3d")
			return true;
		return false;
	}
	
	return false;
}
bool	CraftMaster3D::Is2DFormat(std::string extension_i)
{
	std::string extension;
	
	for(int i = 0; extension_i[i]; i++){
	  extension += tolower(extension_i[i]);
	}
	
	if(fSupportedFormats.find(extension) != fSupportedFormats.end())
	{
		if(fSupportedFormats[extension].fType == "image")
			return true;
		return false;
	}
	
	return false;
}

bool CraftMaster3D::Get3DFormat(std::string extension_i)
{
	std::string extension;
	
	for(int i = 0; extension_i[i]; i++){
	  extension += tolower(extension_i[i]);
	}
	if(fSupportedFormats.find(extension) != fSupportedFormats.end())
	{
		if (fSupportedFormats[extension].fType == "3d")
		{

			return true;
		}
		return false;
	}
	
	return false;
}

bool CraftMaster3D::GetImageFormat(std::string extension_i)
{
	std::string extension;
	
	for(int i = 0; extension_i[i]; i++){
	  extension += tolower(extension_i[i]);
	}
	if(fSupportedFormats.find(extension) != fSupportedFormats.end())
	{
		if(fSupportedFormats[extension].fType == "image")
		{
			return true;
		}
		return false;
	}
	
	return false;
}

void CraftMaster3D::RegisterFormat(std::string name,std::string ext,std::string typeString)
{
	CraftMasterImportFormat format(name, ext,typeString);
	fSupportedFormats[ext] = format;
}

void CraftMaster3D::RegisterFormats()
{
	fSupportedFormats.clear();
	
	RegisterFormat("CraftMaster Object", "cmo","3d");
	RegisterFormat("Schematic", "schematic","3d");
	RegisterFormat("Structure","nbt","3d");
	
	RegisterFormat("Portable Network Graphic", "png","image");
	RegisterFormat("Portable Network Graphic","PNG","image");
	RegisterFormat("JPEG", "jpg","image");
	RegisterFormat("JPEG", "jpeg","image");
	RegisterFormat("JPEG", "JPG","image");
	//RegisterFormat("Scalable Vector Graphic","svg","image");

	RegisterFormat("Autodesk","fbx","3d");
	RegisterFormat("Collada","dae","3d");
	RegisterFormat("Google Earth","kmz","3d");
	RegisterFormat("glTF","glb","3d");
	RegisterFormat("glTF","gltf","3d");
	RegisterFormat("Blender 3D","blend","3d");
	RegisterFormat("3ds Max 3DS","3ds","3d");
	RegisterFormat("3ds Max ASE","ase","3d");
	RegisterFormat("Wavefront Object","obj","3d");
	RegisterFormat("Industry Foundation Classes (IFC/Step)","ifc","3d");
	RegisterFormat("XGL","zgl","3d");
	RegisterFormat("XGL","xgl","3d");
	RegisterFormat("Stanford Polygon Library","ply","3d");
	RegisterFormat("AutoCAD DXF","dxf","3d");
	RegisterFormat("LightWave","lwo","3d");
	RegisterFormat("LightWave Scene","lws","3d");
	RegisterFormat("Modo","lxo","3d");
	RegisterFormat("Stereolithography","stl","3d");
	RegisterFormat("DirectX X","x","3d");
	RegisterFormat("AC3D","ac","3d");
	RegisterFormat("Milkshape 3D","ms3d","3d");
	RegisterFormat("TrueSpace","scn","3d");

	RegisterFormat("Ogre XML","xml","3d");
	RegisterFormat("Irrlicht Mesh","irrmesh","3d");
	RegisterFormat("Irrlicht Scene","irr","3d");

	RegisterFormat("Quake I","mdl","3d");
	RegisterFormat("Quake II","md2","3d");
	RegisterFormat("Quake III Mesh","md3","3d");
	RegisterFormat("Quake III Map/BSP","pk3","3d");
	RegisterFormat("Return to Castle Wolfenstein","mdc","3d");
	RegisterFormat("Doom 3","md5*","3d");
	RegisterFormat("Valve Model","smd","3d");
	RegisterFormat("Valve Model","vta","3d");
	RegisterFormat("Open Game Engine Exchange","ogex","3d");
	RegisterFormat("Unreal","3d","3d");

	RegisterFormat("BlitzBasic 3D","b3d","3d");
	RegisterFormat("Quick3D","q3d,.q3s","3d");
	RegisterFormat("Neutral File Format","nff","3d");
	RegisterFormat("Sense8 WorldToolKit","nff","3d");
	RegisterFormat("Object File Format","off","3d");
	RegisterFormat("PovRAY Raw","raw","3d");
	RegisterFormat("Terragen Terrain","ter","3d");
	RegisterFormat("3D GameStudio (3DGS)","mdl","3d");
	RegisterFormat("3D GameStudio (3DGS) Terrain","hmp","3d");
	RegisterFormat("Izware Nendo","ndo","3d");
}

void CraftMaster3D::Terminate()
{
    
#ifdef HAVE_CM_SUPPORT_LIBS
	Magick::TerminateMagick();
#endif
}

std::string CraftMaster3D::Update3DModel(std::string &paletteName)
{
    std::string inputPath = paletteName;
    bool forcePaletteUpdate = false;
    GetCraftMasterPalettes()->Initialize();
    Read3DJSON();
    Scan3DFiles();

#ifdef HAVE_CM_SUPPORT_LIBS
    if(paletteName == "Current")
    {
        //We may come in here without a pallette.  If so, we need to
        //grab the current palette and make that ours
        if(f3DAssetsNameMap[fCurrentName].fBlockList.size() == 0)
        {
            f3DAssetsNameMap[fCurrentName].fBlockList = GetCraftMasterPalettes()->GetCurrentPaletteList();
            f3DAssetsIDMap[f3DAssetsNameMap[fCurrentName].fID].fBlockList = GetCraftMasterPalettes()->GetCurrentPaletteList();
            forcePaletteUpdate = true;
        }
    }
    else
    {
        //Force a new palette
        f3DAssetsNameMap[fCurrentName].fBlockList = GetCraftMasterPalettes()->GetPaletteList(paletteName);
        f3DAssetsIDMap[f3DAssetsNameMap[fCurrentName].fID].fBlockList = GetCraftMasterPalettes()->GetPaletteList(paletteName);
            
        forcePaletteUpdate = true;
    }
    
    //Write3DJSON();
    
    std::string cpcPath = f3DAssetsNameMap[fCurrentName].fPath;
    std::string inputFolderPath = cpcPath.substr(0,cpcPath.find_last_of(".")+1);
    inputPath = inputFolderPath + "obj";
    
    if(fSupportedFormats[f3DAssetsNameMap[fCurrentName].fOriginalExtension].fType=="image")
    {
        inputPath = inputFolderPath + f3DAssetsNameMap[fCurrentName].fOriginalExtension;
    }
    else if(f3DAssetsNameMap[fCurrentName].fOriginalExtension == "nbt" ||
        f3DAssetsNameMap[fCurrentName].fOriginalExtension == "schematic")
    {
        //We're updating a schematic or nbt
        //If the original doesn't exist - make a copy of the current (it must be the original)
        inputPath = inputFolderPath + f3DAssetsNameMap[fCurrentName].fOriginalExtension;
        
        std::string copyPath = inputFolderPath + "original." + f3DAssetsNameMap[fCurrentName].fOriginalExtension;
        
        if(!FileExists(copyPath))
        {
            if(!FileExists(inputPath))
                return "";
            CopyFileOrDirectory(inputPath, copyPath);
        }
        else
        {
            //Replace the current schematic with the original so it can be re-imported
            RemoveFileOrDirectory(inputPath);
            CopyFileOrDirectory(copyPath, inputPath);
        }
    }
    ResolvePath(inputPath);
#endif
    return DoImport3DModel(inputPath, fCurrentName, true, forcePaletteUpdate);
}
/**************************************************

//3D Data I/O

**************************************************/
std::string CraftMaster3D:: GetCurrentModelPath() {
#ifdef HAVE_CM_SUPPORT_LIBS
    return f3DAssetsNameMap[fCurrentName].fPath;
#else
    return std::string("");
#endif
}

int CraftMaster3D::GetCurrentModelRotation() {
#ifdef HAVE_CM_SUPPORT_LIBS
    return f3DAssetsNameMap[fCurrentName].fRotationAngle;
#else
    return 0;
#endif
}
std::string CraftMaster3D::GetModelPath(std::string name) {
#ifdef HAVE_CM_SUPPORT_LIBS
    return f3DAssetsNameMap[name].fPath;
#else
    return 0;
#endif
}
std::string CraftMaster3D::GetModelID(std::string name) {
    
#ifdef HAVE_CM_SUPPORT_LIBS
    return f3DAssetsNameMap[name].fID;
#else
    return std::string("");
#endif
}
void CraftMaster3D::SetCurrentName(std::string name_i) {
    fCurrentName = name_i;
}


int CraftMaster3D::Write3DJSON()
{

    FILE *f = fopen(f3DJSONPath.c_str(),"wb");
    if(!f)
        return 0;
    
    int index =0;
    int currentIndex = 0;
#ifdef HAVE_CM_SUPPORT_LIBS
    std::map<std::string, MC3D>::iterator iterator1 = f3DAssetsNameMap.begin();
    while (iterator1 != f3DAssetsNameMap.end())
    {
        std::string modelName = iterator1->second.fName;
        
        if(fCurrentName == modelName)
            currentIndex = index;
    
        index++;
        ++iterator1;
    }
#endif // HAVE_CM_SUPPORT_LIBS
    fprintf(f,"{ \"models\": [");
    
#ifdef HAVE_CM_SUPPORT_LIBS
    typedef std::map<std::string, MC3D>::iterator it_3D_asset;
    int i=0;
    for(it_3D_asset iterator = f3DAssetsNameMap.begin(); iterator != f3DAssetsNameMap.end(); iterator++)
    {
        char *tempBuffer = new char[1024*1024];
        MC3D asset = iterator->second;
        AssetToBuffer(asset, tempBuffer);

        
        //String accumulated into tempBuffer
        size_t lastSlashIdex = asset.fPath.find_last_of("\\/");
        std::string partialPath = asset.fPath.substr(0,lastSlashIdex+1);
        std::string idPath = partialPath + asset.fID + ".cmid";
        
        ResolvePath(idPath);
        
        FILE *idFile = fopen(idPath.c_str(), "w");
        if(idFile)
        {
            fprintf(idFile,"%s\r\n",tempBuffer);
            fflush(idFile);
            fclose(idFile);
        }
    
        fprintf(f,"%s\r\n",tempBuffer);
        
        if(i < f3DAssetsNameMap.size()-1)
            fprintf(f,",\r\n");
        i++;

        delete[]tempBuffer;
    }
#endif // HAVE_CM_SUPPORT_LIBS
    fprintf(f,"],\r\n"); //models
    
    fprintf(f,"\"formats\": [");
    typedef std::map<std::string, CraftMasterImportFormat>::iterator FormatIteratorType;
    
    int i=0;
    for(FormatIteratorType iterator = fSupportedFormats.begin(); iterator != fSupportedFormats.end(); iterator++)
    {
        std::string formatExtension = iterator->second.fExtension;
        std::string formatType = iterator->second.fType;
        std::string formatName = iterator->second.fName;
        
        fprintf(f,"{\"name\": \"%s\",\"type\": \"%s\",\"extension\": \"%s\"}\r\n",
                    formatName.c_str(),
                    formatType.c_str(),
                    formatExtension.c_str()
                    );
        
        if(i < fSupportedFormats.size()-1)
            fprintf(f,",\r\n");
        i++;
        
    }
    fprintf(f,"],\r\n");//formats
    
    fprintf(f,"\"current\": %d\r\n",currentIndex);
    
    fprintf(f,"}\r\n");//3D
            
    fflush(f);
    fclose(f);
    
    return 1;
}

int CraftMaster3D::Read3DJSON()
{
    ResolvePath(f3DJSONPath);
    FILE* pFile = fopen(f3DJSONPath.c_str(), "rb");
    if (!pFile)
        return 0;

    char buffer[65536];
    rapidjson::FileReadStream is(pFile,buffer,65536);
    rapidjson::Document jsonDocument;
    jsonDocument.ParseStream<0>(is);
    
#ifdef HAVE_CM_SUPPORT_LIBS
    //models
    f3DAssetsNameMap.clear();
    f3DAssetsIDMap.clear();
    
    int currentIndex=0;
    if(jsonDocument.HasMember("current"))
    {
        const rapidjson::Value& current = jsonDocument["current"];    // Using a reference for consecutive access is handy and faster.
        currentIndex = current.GetInt();
    }
    
    const rapidjson::Value& models = jsonDocument["models"];    // Using a reference for consecutive access is handy and faster.
    for (rapidjson::SizeType m = 0; m < models.Size(); m++)
    {
        const rapidjson::Value& modelObject = models[m];
        
        if(!modelObject.HasMember("name"))
            continue;
    
        MC3D asset(modelObject);
        f3DAssetsNameMap[asset.fName]=asset;
        f3DAssetsIDMap[asset.fID]=asset;
        if(m == (unsigned int)currentIndex)
            fCurrentName = asset.fName;
    }
#endif // HAVE_CM_SUPPORT_LIBS
    fclose(pFile);
    return 0;
}
bool CraftMaster3D::Scan3DFiles()
{
    std::string modelsDirectoryPath = "./Data/3D";
	MCCreateDirectory(modelsDirectoryPath);
    
    std::map<std::string,std::string> foundFiles;
    FindFilesOfType(modelsDirectoryPath, foundFiles, "cmid");
    std::string wwwPath;
    GetCurrentWWWPath(wwwPath);
    size_t wwwPathLen = wwwPath.size();
    
    bool assetsChanged = false;
    
#ifdef HAVE_CM_SUPPORT_LIBS
    //Fix paths of all assets
    std::map<std::string, std::string>::iterator scanIterator = foundFiles.begin();
    while (scanIterator != foundFiles.end())
    {
        std::string modelIDPathWithoutExtension = scanIterator->first.substr(0,scanIterator->first.size()-5);
        
        std::string modelID = modelIDPathWithoutExtension.substr(modelIDPathWithoutExtension.find_last_of("\\/")+1);
        
        std::string choppedPath = "./" + scanIterator->second.substr(wwwPathLen);
        
        
        
        bool foundAsset = false;
        if(f3DAssetsIDMap.find(modelID) != f3DAssetsIDMap.end())
        {
            foundAsset = true;
        }
        else
        {
            //See if this folder has all necessary parts
            MC3D recoveredAsset;
            foundAsset = IsAssetValid(modelsDirectoryPath + "/" + scanIterator->first, recoveredAsset);
            if(foundAsset)
            {
                assetsChanged = true;
                f3DAssetsIDMap[recoveredAsset.fID] = recoveredAsset;
            }
        }
        
        if(foundAsset)
        {
            std::string assetPath = choppedPath.substr(0,choppedPath.find_last_of("\\/")+1);
            std::string assetFileName = f3DAssetsIDMap[modelID].fPath.substr(f3DAssetsIDMap[modelID].fPath.find_last_of("\\/")+1);
            std::string assetPartialPath = assetPath.substr(modelsDirectoryPath.size()+1);
            
            bool changeCurrent = false;
            if(f3DAssetsIDMap[modelID].fName == fCurrentName)
                changeCurrent = true;
            if(f3DAssetsIDMap[modelID].fPath != assetPath + assetFileName)
                assetsChanged = true;
                
            f3DAssetsIDMap[modelID].fPath = assetPath + assetFileName;
            f3DAssetsIDMap[modelID].fName = assetPartialPath.substr(0,assetPartialPath.find_last_of("\\/"));
            if(changeCurrent)
                fCurrentName = f3DAssetsIDMap[modelID].fName;
            
        }
        ++scanIterator;
    }
    
    //Remove any missing items - populate name list
    f3DAssetsNameMap.clear();
    std::map<std::string, MC3D>::iterator iterator = f3DAssetsIDMap.begin();
    //int index =0;
    while (iterator != f3DAssetsIDMap.end())
    {
        std::string modelID = iterator->second.fID;
        
        std::string filePathToFind = iterator->second.fName + "/" + modelID + ".cmid";
        if(foundFiles.find(filePathToFind) == foundFiles.end())
        {
            f3DAssetsIDMap.erase(iterator++);
            assetsChanged = true;
        }
        else
        {
            MC3D idAsset = f3DAssetsIDMap[modelID];
            f3DAssetsNameMap[f3DAssetsIDMap[modelID].fName] = idAsset;
            
            ++iterator;
        }
    }
#endif // HAVE_CM_SUPPORT_LIBS
    return assetsChanged;
}

void  CraftMaster3D::Convert3DFile(std::string src, std::string dest)
{

    ResolvePath(src);
    ResolvePath(dest);
    
#ifdef HAVE_CM_SUPPORT_LIBS
    //Load
    aiScene *scene = Load3DScene(false,src);
    
    if(!scene)
        return;
    
    std::string extension = dest.substr(dest.find_last_of(".")+1);
    std::string extension2 = src.substr(src.find_last_of(".")+1);
    
    if(extension != "stl")
    {
        //Copy texture
        std::string textureSrcPath = src.substr(0,src.find_last_of(".")) + ".png";
        std::string textureDestPath = dest.substr(0,dest.find_last_of(".")) + ".png";
        
        if(FileExists(textureSrcPath))
        {
            CopyFileOrDirectory(textureSrcPath,textureDestPath);
        }
        else
        {
            textureSrcPath = src.substr(0,src.find_last_of("\\/")+1) + "master.png";
            textureDestPath = dest.substr(0,dest.find_last_of("\\/")+1) + "master.png";
            CopyFileOrDirectory(textureSrcPath,textureDestPath);
        }
    }
    
    

    if(extension == "obj")
    {
        if(extension2 == "obj")
        {
            CopyFileOrDirectory(src,dest);
            CopyFileOrDirectory(src.substr(0,src.size()-4)+".mtl",dest.substr(0,dest.size()-4)+".mtl");
        }
        else
            Export3DModel(scene, dest);
    /*
        //assimp obj exporter doesn't make a triangle for this material - trips up PS and other imported.
        FILE *f = fopen(dest.c_str(), "a");
        if(f)
        {
            fprintf(f, "\r\nusemtl DefaultMaterial\r\nf  0/0/0 0/0/0 0/0/0\r\n");
            fflush(f);
            fclose(f);
        }
    */
    }
    else
    {
        Export3DModel(scene, dest);
    }
    delete scene;
#endif // HAVE_CM_SUPPORT_LIBS
}
#ifdef HAVE_CM_SUPPORT_LIBS
bool  CraftMaster3D::IsAssetValid(std::string pathToIdFile, MC3D &recoveredAsset)
{
	std::string separator = "/";
	#if WIN32
	separator = "\\";
	#endif
	std::string assetFolderPath = pathToIdFile.substr(0,pathToIdFile.find_last_of("\\/"));
	std::string assetName = assetFolderPath.substr(assetFolderPath.find_last_of("\\/")+1);
	std::string assetPath = assetFolderPath + separator;
	
	//if(!FileExists(assetPath + assetName + ".obj"))			return false;
	//if(!FileExists(assetPath + assetName + ".cpc"))			return false;
	if(!FileExists(assetPath + assetName + ".cob"))			return false;
	//if(!FileExists(assetPath + assetName + ".obj.mtl"))		return false;
	//if(!FileExists(assetPath + assetName + ".png"))			return false;
	if(!FileExists(assetPath + assetName + ".schematic"))	return false;

	ResolvePath(pathToIdFile);
	FILE* pFile = fopen(pathToIdFile.c_str(), "rb");
	if(pFile)
	{
		char buffer[65536];
		rapidjson::FileReadStream is(pFile,buffer,65536);
		rapidjson::Document jsonDocument;
		jsonDocument.ParseStream<0>(is);
		fclose(pFile);
		if(!jsonDocument.HasParseError() && jsonDocument.HasMember("name"))
		{
			MC3D asset(jsonDocument);
			recoveredAsset = asset;
		}
	}
	
	return true;
}



int CraftMaster3D::AssetToBuffer(MC3D &asset, char *buffer)
{
	sprintf(buffer,"{\"name\": \"%s\", \"path\": \"%s\", \"id\":\"%s\",\"rotation\":%d, \"viewerMode\": \"%s\", \"blurRadius\": %d, \"numColors\": %d, \"importHeight\": %d, \"x\": %d, \"y\": %d, \"z\": %d, \"flipY\": %d, \"rotate\": %d, \"extrusionHeight\": %d, \"originalExtension\": \"%s\", \"blockList\":[ \r\n",
		asset.fName.c_str(),
		asset.fPath.c_str(),
		asset.fID.c_str(),
		asset.fRotationAngle,
		asset.fViewerMode.c_str(),
		asset.fBlurRadius,
		asset.fNumColors,
		asset.fImportHeight,
		asset.x,
		asset.y,
		asset.z,
		asset.fFlipY,
		asset.fRotation,
		asset.fExtrusionHeight,
		asset.fOriginalExtension.c_str()
		);

	for (size_t c = 0; c < asset.fBlockList.size(); c++)
	{
		CraftMasterPaletteEntry &entry = asset.fBlockList[c];
		
		sprintf(&buffer[strlen(buffer)],"{ \"block\": \"%s\", \"block_color\": \"#%02x%02x%02x\", \"model_color\": \"#%02x%02x%02x\" }\r\n",
			entry.fBlockName.c_str(),
			entry.fBlockColor.red,
			entry.fBlockColor.green,
			entry.fBlockColor.blue,
			entry.fModelColor.red,
			entry.fModelColor.green,
			entry.fModelColor.blue
			);
		
		if(c < asset.fBlockList.size()-1)
			sprintf(&buffer[strlen(buffer)],",\r\n");
		
	}
	sprintf(&buffer[strlen(buffer)],"]}\r\n"); //models

	return 0;
}

/**************************************************

//3D Import

**************************************************/






std::string CraftMaster3D::ImportSchematic(std::string inputPath,std::string assetName_i,MC3DIntPoint &schematicSize,CraftMasterPaletteList		&schematicBlockList)
{
    // Send a message back to the render process with the list of file paths.
    //Get the file name
    std::string inputFileName = inputPath.substr(inputPath.find_last_of("\\/") + 1);
    
    std::string inputFolderName = inputFileName.substr(0,inputFileName.find_last_of("."));
	
	std::string extension = inputFileName.substr(inputFileName.find_last_of(".")+1);
	
    //Get minecraft saves dir
    std::string modelFolderPath("./Data/3D/");
	MCCreateDirectory(modelFolderPath);
    
    //Construct dest path
    std::string modelDestFolderPath = modelFolderPath + assetName_i;
    
	MCCreateDirectory(modelDestFolderPath);
    
    std::string modelDestPath = modelDestFolderPath + "/" + assetName_i;
	
	
    std::string cobExtension(".cob");
    std::string cobPath = modelDestPath + cobExtension;
	
    std::string nbtExtension(".nbt");
    std::string nbtPath = modelDestPath + nbtExtension;
    
    std::string schematicExtension(".schematic");
    std::string schematicPath = modelDestPath + schematicExtension;
	
    std::string objExtension(".obj");
    std::string objPath = modelDestPath + objExtension;
	
    MCSchematic schematic;
	ResolvePath(inputPath);
	ResolvePath(schematicPath);
	if(extension == "nbt")
	{
		if(!schematic.LoadStructure(inputPath))
			return "Error: Multi-file Structures cannot be imported at this time.  Please check back in a later build of CraftMater.";
		schematic.SaveSchematic(schematicPath);
	}
	else
	{
		if(inputPath != schematicPath)
			CopyFileOrDirectory(inputPath,schematicPath);
		schematic.Load(schematicPath);
	}
	
	if(schematicSize.x!=0 && schematicSize.y != 0 && schematicSize.z != 0)
	{
		//This is an update
		schematic.Scale(schematicSize);
		schematic.MapBlocks(schematicBlockList);
		schematic.SaveSchematic(schematicPath);
	}
	else
		schematic.GetBlockList(schematicBlockList);
	
	if(schematic.sceneX != 0 && schematic.sceneY != 0 && schematic.sceneZ != 0)
	{
		schematic.SaveOBJ(objPath);
		schematic.SaveCOB(cobPath);
	}
	
	if(schematicSize.x==0 || schematicSize.y == 0 || schematicSize.z == 0)
	{
		schematicSize.x = schematic.sceneX;
		schematicSize.y = schematic.sceneY;
		schematicSize.z = schematic.sceneZ;
	}

	return objPath;

}



void CraftMaster3D::Unzip3DFile(std::string &inputPath, bool &is3D, bool &is2D, bool &isSchematic, bool &isWorld,std::string &extension)
{
	
	//Get the file name
	std::string inputFileNameWExt = inputPath.substr(inputPath.find_last_of("\\/") + 1);
	std::string inputFileName = inputFileNameWExt.substr(0,inputFileNameWExt.find_last_of("."));
	std::string extension_in = inputPath.substr(inputPath.find_last_of(".")+1);
	
	//If it's a zip file uzip and point inputPath at the obj file
	std::string unzipPath;
	std::string wwwPath;
	GetCurrentWWWPath(wwwPath);
	
	unzipPath = wwwPath + "Temp/CraftMaster/Exports/" + inputFileName + "/";
	MCCreateDirectory(unzipPath);

	std::string skipExtension(".class");
	MCUnzip(inputPath,unzipPath,skipExtension);

	//Scan folder for known file type
	if(extension == "kmz")
	{
		unzipPath = unzipPath + "models/";
	}
	
	inputPath = unzipPath;
		
	std::vector<std::string> unzippedFiles;
	if(GetDirectoryListing(unzipPath, unzippedFiles, false) == 0)
	{
		for(int i=0;i<unzippedFiles.size();i++)
		{
			extension = unzippedFiles[i].substr(unzippedFiles[i].find_last_of(".")+1);
			is3D = Get3DFormat(extension);
			if(is3D)
			{
				inputPath += unzippedFiles[i];
				break;
			}

		}
		if(!is3D)
		{
			for(int i=0;i<unzippedFiles.size();i++)
			{
				extension = unzippedFiles[i].substr(unzippedFiles[i].find_last_of(".")+1);
				is2D = GetImageFormat(extension);
				if(is2D)
				{
					inputPath += unzippedFiles[i];
					break;
				}
				else if(extension == "schematic" || extension == "nbt")
				{
					inputPath += unzippedFiles[i];
					isSchematic = true;
					break;
				}
				else if(extension == "dat")
				{
					inputPath += unzippedFiles[i];
					isWorld = true;
					break;
				}

			}
		}
	}

}

void CraftMaster3D::Export3DModel(aiScene * scene, std::string modelDestPath)
{
	std::string exportFormat = modelDestPath.substr(modelDestPath.find_last_of(".")+1);
	std::string resolvedPath = modelDestPath;
	ResolvePath(resolvedPath);
	RemoveFileOrDirectory(resolvedPath);
	Assimp::Exporter *exporter = new Assimp::Exporter();
	aiExportScene( scene, exportFormat.c_str(), resolvedPath.c_str(),0);
	
	delete exporter;
}

aiScene *CraftMaster3D::Load3DScene(bool flatten,std::string inputFilePath)
{
	//Load into assimp
	
	//export as obj into modelFolderPath
	aiPropertyStore* props = aiCreatePropertyStore();
	aiSetImportPropertyInteger(props, AI_CONFIG_PP_SBP_REMOVE, aiPrimitiveType_LINE | aiPrimitiveType_POINT );
	
	//If we're loading an obj we saved, we don't want to mess with the incoming data
	unsigned int aiPostProccesFlags = aiProcess_FlipUVs;
	
	//If this is an initia load, we need to do all of the processing we can to get it normalized
	if(flatten)
		aiPostProccesFlags = aiProcessPreset_TargetRealtime_MaxQuality | aiProcess_Triangulate | aiProcess_FlipUVs | aiProcess_PreTransformVertices | 0;
	
	aiScene *scene = (aiScene*) aiImportFileExWithProperties(inputFilePath.c_str(), aiPostProccesFlags , NULL, props);
	if(!scene)
	{
		return NULL;
	}
	
	aiReleasePropertyStore(props);
	
	return scene;
}

void CraftMaster3D::CreateVolumeFrom3D(	Magick::Image	&exportImage,
										aiScene			*scene,
										MC3D			&newAsset,
										bool			,//forcePaletteUpdate,
										std::string		&modelDestPath,
										std::string		cpcPath)
										
{
	CMVoxelizer voxelizer(scene, exportImage);
	
	//Color reduce texture
	voxelizer.UpdateColors(newAsset.fNumColors, newAsset.fBlurRadius);
	
	//Generate volume at the give scale
	MC3DIntBBox bbox;
	bbox.min.x=0;
	bbox.min.y=0;
	bbox.min.z=0;
	bbox.max.x=newAsset.fImportHeight;
	bbox.max.y=newAsset.fImportHeight;
	bbox.max.z=newAsset.fImportHeight;
	voxelizer.Voxelize(bbox);
	
	CMVolume &volume = voxelizer.GetVolume();
	
	//Flip
	if(newAsset.fFlipY)
		volume.Flip(1);
	
	//Rotate
	if(newAsset.fRotation)
		volume.Rotate(0,90);
	
	
	//Generate a volume with original colors
	CraftMasterPaletteList tempPalette = newAsset.fBlockList;
	volume.GeneratePalette(tempPalette, false);
	if(tempPalette.size() != newAsset.fBlockList.size())
	{
		//Loop through fPalette and add to currentPalette
		newAsset.fBlockList.clear();
		for (size_t i=0;i<tempPalette.size();i++)
		{
			newAsset.fBlockList.push_back(tempPalette[i]);
		}

	}
	//Export original color point cloud
	std::string inputPath = cpcPath.substr(0,cpcPath.find_last_of("."));
	std::string opcPath = inputPath + ".opc";
	volume.WriteCPC(opcPath);
	
	//Color reduce the volume
	//volume.GeneratePalette(tempPalette, forcePaletteUpdate);
	
	//Export mapped color point cloud
	volume.WriteCPC(cpcPath);
	modelDestPath=cpcPath;
	
	newAsset.x = volume.BBox().x;
	newAsset.y = volume.BBox().y;
	newAsset.z = volume.BBox().z;
	
	Write3DJSON();
}

void CraftMaster3D::WritePlanarOBJ(std::string inputFilePath, Magick::Geometry &imageSize)
{
	ResolvePath(inputFilePath);
	
	std::string imageFileNameWExt = inputFilePath.substr(inputFilePath.find_last_of("\\/") + 1);
	std::string inputPath = inputFilePath.substr(0,inputFilePath.find_last_of("."));
	std::string path = inputPath + ".obj";
	std::string objFileNameWExt = path.substr(path.find_last_of("\\/") + 1);
	
	FILE *f = fopen(path.c_str(),"wb");
	if(!f)
		return;
	
	
					
	fprintf(f,"mtllib %s.mtl\n",objFileNameWExt.c_str());
	fprintf(f,"v  %d  %d  %d\n",	0,					0,					0);
	fprintf(f,"v  %d  %lu  %d\n",	0,					(unsigned long)imageSize.height(),	0);
	fprintf(f,"v  %lu  %lu  %d\n", (unsigned long)imageSize.width(),  (unsigned long)imageSize.height(),	0);
	fprintf(f,"v  %lu  %d  %d\n", (unsigned long)imageSize.width(),	0,					0);
	
	fprintf(f,"vt 0.0 0.0\n");
	fprintf(f,"vt 0.0 1.0\n");
	fprintf(f,"vt 1.0 1.0\n");
	fprintf(f,"vt 1.0 0.0\n");

	//Material definition
	fprintf(f,"usemtl texture\n");
	fprintf(f,"f 1/1 2/2 3/3\n");
	fprintf(f,"f 1/1 3/3 4/4\n");

	fflush(f);
	fclose(f);
	
	//Write out mtl
	path = path + ".mtl";
	f = fopen(path.c_str(),"wb");
	if(!f)
		return;
	
	fprintf(f,"newmtl texture\n");
	fprintf(f,"map_Kd %s\n",imageFileNameWExt.c_str());
	
	
	
	fflush(f);
	fclose(f);

}

void CraftMaster3D::ExtrudeImage(		std::string inputFilePath,
										std::string &modelDestPath,
										MC3D		&newAsset,
										bool		forcePaletteUpdate,
										std::string cpcPath,
										bool		is3DUpdate)
{
	
	//Load image
	ResolvePath(inputFilePath);
	Magick::Image image(inputFilePath);
	
	//Scale image to size
	image.interpolate(Magick::NearestInterpolatePixel);
	image.filterType(Magick::PointFilter);
	
	Magick::Geometry imageSize = image.size();
	
	if(!is3DUpdate)
	{
		float maxSize = 64;
		newAsset.fImportHeight = (int)imageSize.height();
		
		float aspectRatio = ((float)imageSize.width())/((float)imageSize.height());
		if(aspectRatio > 1)
		{
			if(imageSize.width() > maxSize)
			{
				newAsset.fImportHeight = maxSize/aspectRatio;
			}
		}
		else
		{
			if(imageSize.height() > maxSize)
			{
				newAsset.fImportHeight = maxSize;
			}
		}
	}
		
	float scale = ((float)imageSize.height())/((float)newAsset.fImportHeight);
	int width = ((float)imageSize.width())/scale;
	Magick::Geometry scaledSizeSize(width,newAsset.fImportHeight);
	image.resize(scaledSizeSize);
	
	
	WritePlanarOBJ(modelDestPath, scaledSizeSize);
	
	//Quantize
	if(newAsset.fBlurRadius)
		image.gaussianBlur(newAsset.fBlurRadius,newAsset.fBlurRadius);
	
	int numColors = newAsset.fNumColors;
	
	Magick::Color background(0,QuantumRange,QuantumRange);
	image.strip();
	image.backgroundColor(background);
	image.compose(Magick::BlendCompositeOp);
	image.quantizeDither(false);
	image.quantizeColors(numColors+1);
	image.quantize();
	
	//Create volume
	CMVolume extrudedVolume(image, newAsset.fExtrusionHeight);
	
	//Generate a volume with original colors
	CraftMasterPaletteList emptyList;
	extrudedVolume.GeneratePalette(emptyList, false);
	
	//Export original color point cloud
	std::string inputPath = cpcPath.substr(0,cpcPath.find_last_of("."));
	std::string opcPath = inputPath + ".opc";
	extrudedVolume.WriteCPC(opcPath);
	
	if(newAsset.fFlipY)
		extrudedVolume.Flip(1);
	
	if(newAsset.fRotation)
		extrudedVolume.Rotate(0,90);
	
	
	if(extrudedVolume.GeneratePalette(newAsset.fBlockList, forcePaletteUpdate))
		Write3DJSON();
	
	//Write CPC
	extrudedVolume.WriteCPC(cpcPath);
	
	
	//std::string texturePath = cpcPath;
	//ResolvePath(texturePath);
	//texturePath += "_Texture.png";
	//image.write(texturePath);
	
	modelDestPath=cpcPath;
	
	newAsset.x = extrudedVolume.BBox().x;
	newAsset.y = extrudedVolume.BBox().y;
	newAsset.z = extrudedVolume.BBox().z;
}
void CraftMaster3D::UpdateSchematic(std::string cpcPath)
{
	std::string rootPath = cpcPath.substr(0,cpcPath.find_last_of("."));
	
	std::string cobExtension(".cob");
	std::string cobPath = rootPath + cobExtension;
	
	std::string nbtExtension(".nbt");
	std::string nbtPath = rootPath + nbtExtension;
	
	std::string schematicExtension(".schematic");
	std::string schematicPath = rootPath + schematicExtension;

	MCSchematic schematic;
	schematic.CreateFromCPC(cpcPath);
	//schematic.SaveStructure(nbtPath);
	schematic.SaveSchematic(schematicPath);
	schematic.SaveCOB(cobPath);
	
	
	//std::string cmdExtension(".cmc");
	//std::string commandPath = schematicPath + cmdExtension;
	//schematic.SaveCommands(commandPath);
}

void CraftMaster3D::AdjustUVs(aiScene *scene,std::map<int,Magick::Offset>  &offsets, std::map<int,Magick::Offset> &sizes, Magick::Geometry &textureSize)
{
	for (unsigned int m = 0; m < scene->mNumMeshes; m++)
	{
		aiMesh *mesh = scene->mMeshes[m];
		if(mesh->mNumUVComponents[0] >= 2 && mesh->mTextureCoords[0])
		{
			int material = mesh->mMaterialIndex;
			
			double uScale = ((double)sizes[material].x()/((double)textureSize.width()));
			double vScale = ((double)sizes[material].y()/((double)textureSize.height()));
			
			double uOffset = ((double)offsets[material].x())/((double)textureSize.width());
			double vOffset = ((double)offsets[material].y())/((double)textureSize.height());
			
			for(unsigned int t=0;t<mesh->mNumVertices;t++)
			{
				mesh->mTextureCoords[0][t].x*=uScale;
				mesh->mTextureCoords[0][t].x += uOffset;
				
				mesh->mTextureCoords[0][t].y*=vScale;
				mesh->mTextureCoords[0][t].y += vOffset;
			}
		}
	}
}

void CraftMaster3D::AddDefaultUVs(aiMesh *mesh)
{
	if(mesh->mNumUVComponents[0] == 0 || !mesh->mTextureCoords[0])
	{
		mesh->mNumUVComponents[0] = 2;
		mesh->mTextureCoords[0] = new aiVector3D[mesh->mNumVertices];
		
		for(unsigned int t=0;t<mesh->mNumVertices;t++)
		{
			mesh->mTextureCoords[0][t].x=0.5;
			mesh->mTextureCoords[0][t].y=0.5;
			mesh->mTextureCoords[0][t].z=0.0;
		}
		
	}
	
	
}

void CraftMaster3D::LoadTextures(aiScene *scene,
										std::string inputFolder,
										std::map<int, std::shared_ptr<CraftMasterTexture> > &textures,
										int &maxTextureWidth,
										int &totalTextureWidth
									)
{
	//First lets give every mesh UVs
	int texIndex = 0;
	aiString path;	// filename
	maxTextureWidth=0;
	totalTextureWidth=0;
	/*for (unsigned int m = 0; m < scene->mNumMeshes; m++)
	{
		aiMesh *mesh = scene->mMeshes[m];
		AddDefaultUVs(mesh);
		texIndex = 0;

		
		if(scene->mMaterials[mesh->mMaterialIndex]->GetTexture(aiTextureType_DIFFUSE, texIndex, &path) == aiReturn_SUCCESS)
		{
			std::shared_ptr<CraftMasterTexture> texture1(new CraftMasterTexture);
			std::string texturePath = path.data;
			std::string textureName = texturePath.substr(texturePath.find_last_of("\\/") + 1);
			
			try {
				texture1.get()->fImage.read(inputFolder + "/" + texturePath);
			} catch(...) {
			}
			
			Magick::Geometry bbox = texture1.get()->fImage.size();
			if(bbox.width() != 0 && bbox.height() != 0)
			{
				
				textures[m] = texture1;
				
				totalTextureWidth += (int)bbox.width();
				if(bbox.width() > maxTextureWidth)
					maxTextureWidth = (int)bbox.width();
				texIndex++;
			}
		}
	}*/
	std::string separator = "/";
#if WIN32
	separator = "\\";
#endif
	for (unsigned int m = 0; m < scene->mNumMaterials; m++)
	{
		texIndex = 0;
		aiReturn texFound = AI_SUCCESS;
		
		
		texFound = scene->mMaterials[m]->GetTexture(aiTextureType_DIFFUSE, texIndex, &path);
		
		bool textureLoaded = false;
		
		std::shared_ptr<CraftMasterTexture> texture(new CraftMasterTexture);
		if(texFound == aiReturn_SUCCESS)
		{
			if(textures.find(m) == textures.end())
			{
				std::string texturePath = path.data;
				std::string textureName = texturePath.substr(texturePath.find_last_of("\\/") + 1);
				
				try {
					std::string tempPath = inputFolder + separator + texturePath;
					ResolvePath(tempPath);
					texture.get()->fImage.read(tempPath);
					Magick::Geometry bbox = texture.get()->fImage.size();
					if(bbox.width() != 0 && bbox.height() != 0)
					{
						textureLoaded = true;
						
						textures[m] = texture;
						
						totalTextureWidth += (int)bbox.width();
						if(bbox.width() > maxTextureWidth)
							maxTextureWidth = (int)bbox.width();
						//texIndex++;
					}
				} catch(...) {
				}
			}
		}
		
		
		if(!textureLoaded)
		{
			//Make Texture from diffuse color
			//Size = ....
			aiColor4D diffuse(1,1,1,1);
			aiGetMaterialColor(scene->mMaterials[m], AI_MATKEY_COLOR_DIFFUSE, &diffuse);
			
			int singleColorImageSize = maxTextureWidth/2;
			if(singleColorImageSize < 32)
				singleColorImageSize = 32;
				
			Magick::Color color(diffuse.r*QuantumRange,diffuse.g*QuantumRange,diffuse.b*QuantumRange);
			
			Magick::Geometry imageSize(singleColorImageSize,singleColorImageSize,0,0);
			Magick::Image image( imageSize, color );
			texture.get()->fImage = image;
			textures[m] = texture;
			
			Magick::Geometry bbox = textures[m].get()->fImage.size();
			totalTextureWidth += (int)bbox.width();
			if(bbox.width() > maxTextureWidth)
				maxTextureWidth = (int)bbox.width();
		}
		
		
	}
	
}

void CraftMaster3D::PackTextures(aiScene *scene, std::string inputFolder,std::string exportPath, Magick::Image &exportImage)
{
	std::map<int,Magick::Offset> offsets;
	std::map<int,Magick::Offset> sizes;
	
	/* getTexture Filenames and Numb of Textures */
	std::map<int, std::shared_ptr<CraftMasterTexture> > textures;
	Magick::Geometry totalBounds(0,0,0,0);
	int maxTextureWidth=0;
	int totalTextureWidth=0;
	
	LoadTextures(scene, inputFolder, textures,maxTextureWidth,totalTextureWidth);
	if(!maxTextureWidth)
		return;
	
	int binSize = 256;
	
	while(binSize < totalTextureWidth/2 || binSize < maxTextureWidth)
		binSize *=2;
	
	CraftMasterPacker packer(binSize,100000);
	for (unsigned int m = 0; m < scene->mNumMaterials; m++)
	{
		Magick::Geometry bbox = textures[m].get()->fImage.size();
		
		
		Rect location = packer.Insert((int)bbox.width(), (int)bbox.height(), CraftMasterPacker::RectBottomLeftRule);
		
		if(location.x + bbox.width() > totalBounds.width())
			totalBounds.width(location.x + bbox.width());
		
		if(location.y + bbox.height() > totalBounds.height())
			totalBounds.height(location.y + bbox.height());
		
		Magick::Offset offset(location.x,location.y);
		offsets[m] = offset;
		
		Magick::Offset size(bbox.width(),bbox.height());
		sizes[m] = size;
		
		
		std::string exportName = exportPath.substr(exportPath.find_last_of("\\/") + 1);
		
		aiString texturePathAI(exportName);
		scene->mMaterials[m]->RemoveProperty(AI_MATKEY_TEXTURE_DIFFUSE(0));
		scene->mMaterials[m]->AddProperty( &texturePathAI, AI_MATKEY_TEXTURE_DIFFUSE(0));
		
		
	}
	
	if(totalBounds.width() && totalBounds.height())
	{
		textures.begin()->second.get()->fImage.extent(totalBounds);
		
		typedef std::map<int, std::shared_ptr<CraftMasterTexture> >::iterator texture_iterator_type;
		
//		int i=0;
		texture_iterator_type texture_iterator = textures.begin();
		texture_iterator++;
		for(; texture_iterator != textures.end(); texture_iterator++)
		{
			if(textures.begin()->second.get() && texture_iterator->second.get())
				textures.begin()->second.get()->fImage.copyPixels(texture_iterator->second.get()->fImage, texture_iterator->second.get()->fImage.size(), offsets[texture_iterator->first]);
		}
		
		ResolvePath(exportPath);
		textures.begin()->second.get()->fImage.write(exportPath);
		
		AdjustUVs(scene, offsets, sizes, totalBounds);
		if (textures.begin()->second.get())
			exportImage = textures.begin()->second.get()->fImage;
	}
	
	
}		
	

// Callback executed when the file dialog is dismissed.
class ImportModelDialogCallback : public CefRunFileDialogCallback {
 public:
  explicit ImportModelDialogCallback() {
  }

   virtual void OnFileDialogDismissed(
#if WIN32
	   int,
#else
      CefRefPtr<CefBrowserHost> browser_host,
#endif
      const std::vector<CefString>& file_paths) OVERRIDE {
	if(file_paths.size())  {
		// Send a message back to the render process with the list of file paths.
		std::string inputPath = file_paths[0];
		std::replace(inputPath.begin(), inputPath.end(), '\\', '/');

         std::string message = "FileDownloaded(\"" + inputPath + "\");";
		
		GetCraftMasterServers()->PushServerMessageToJavaScript(message);

	}
  }


 private:

  IMPLEMENT_REFCOUNTING(ImportModelDialogCallback);
};



#endif // HAVE_CM_SUPPORT_LIBS

void CraftMaster3D::Import3DModelDialog()
{
    
//#ifndef IS_CEF_HELPER
    std::string space(" ");
    std::vector<std::string> file_types;
    typedef std::map<std::string, CraftMasterImportFormat>::iterator it_type;

    for(it_type iterator = fSupportedFormats.begin(); iterator != fSupportedFormats.end(); iterator++)
    {
        std::string formatExtension = "." + iterator->second.fExtension;
        file_types.push_back(formatExtension);
    }
    
    
    std::string sourceMapName;

//    CefRefPtr<ImportModelDialogCallback> png_dialog_callback(new ImportModelDialogCallback());
//    CefRefPtr<CefBrowser> browser = AppGetBrowser();
//    browser->GetHost()->RunFileDialog(FILE_DIALOG_OPEN, "Import 3D Model",
//                                        sourceMapName, file_types,
//                                        #ifdef WIN32
//                                        (int)file_types.size(),
//                                        #endif
//                                        png_dialog_callback.get());
    
//#endif
    
}
CraftMasterPaletteList    &CraftMaster3D::GetPaletteListFromCurrent3DAsset()
{
    GetCraftMasterPalettes()->Initialize();
    Read3DJSON();
    Scan3DFiles();
    //Write3DJSON();
    static CraftMasterPaletteList list;// = f3DAssetsNameMap[fCurrentName].fBlockList;
    
    return list;
}

std::string CraftMaster3D::DoImport3DModel(std::string inputPath, std::string assetName_i, bool is3DUpdate, bool forcePaletteUpdate)
{
    //is3DUpdate means this is not an initial import
    //the user has changed some parameter and we are updating the assets
    std::string modelDestPath("");
    
    if(!is3DUpdate)
    {
        //No need to do this twice
        Scan3DFiles();
    }
    
    //Do some path name munging
    ResolvePath(inputPath);
    std::string inputFileNameWExt = inputPath.substr(inputPath.find_last_of("\\/") + 1);
    std::string inputFileName = inputFileNameWExt.substr(0,inputFileNameWExt.find_last_of("."));
    std::string extension_in = inputPath.substr(inputPath.find_last_of(".")+1);
    std::string extension = inputPath.substr(inputPath.find_last_of(".")+1);
    std::string destFileName = inputFileName;
    std::string destFileNameWExt = inputFileNameWExt;
    
    
    bool assetCollision = false;
    //If these names are different, the import can't be put into this folder or it will stomp on an existing asset
    if(inputFileName != assetName_i)
    {
        destFileName = assetName_i;
        destFileNameWExt = destFileName + "." + extension_in;
        assetCollision = true;
    }
    
    //CraftMasterImportFormat format;
    bool is3D=false;
    bool is2D=false;
    bool isSchematic=false;
    bool isWorld=false;
    
    is3D = Get3DFormat(extension);
    
    if(extension == "schematic" || extension == "nbt")
        isSchematic = true;
    
    if(extension == "cmo")
    {
//Needs to go to temp
        
        std::string unzipPath;
        std::string wwwPath;
        GetCurrentWWWPath(wwwPath);
        
        unzipPath = wwwPath + "Temp/CraftMaster/Exports/" + inputFileName + "/";
		MCCreateDirectory(unzipPath);

        std::string skipExtension(".class");
        MCUnzip(inputPath,unzipPath,skipExtension);

        Duplicate3DModel(inputFileName, destFileName, unzipPath);
        RemoveFileOrDirectory(unzipPath);
        
        Read3DJSON();
        Scan3DFiles();
        Write3DJSON();
        return unzipPath;
    }
    
    
    
#ifdef HAVE_CM_SUPPORT_LIBS
    if(extension == "zip" || extension == "kmz")
        Unzip3DFile(inputPath, is3D, is2D, isSchematic, isWorld, extension);
    
    if(isWorld)
        return GetCraftMaster()->GetCraftMasterWorlds()->DoWorldImport(inputPath);

    MC3DIntPoint                schematicSize={0,0,0};
    CraftMasterPaletteList        schematicBlockList;
    
    if(isSchematic)
    {
        if(is3DUpdate)
        {
            
            schematicSize.x = f3DAssetsNameMap[fCurrentName].x;
            schematicSize.y = f3DAssetsNameMap[fCurrentName].y;
            schematicSize.z = f3DAssetsNameMap[fCurrentName].z;
            
            schematicBlockList = f3DAssetsNameMap[fCurrentName].fBlockList;
        }
        
        inputPath = ImportSchematic(inputPath, destFileName, schematicSize, schematicBlockList);
        if(inputPath.substr(0,5) == "Error")
        {
            return inputPath;
        }
        usleep(100);
    }
    //Do some more path name munging
    ResolvePath(inputPath);
    
    //MC3D currentAsset;
    bool hasCurrent=false;
    if(f3DAssetsNameMap.find(fCurrentName) != f3DAssetsNameMap.end())
    {
        hasCurrent = true;
    }
    
    size_t index = inputPath.find("Data/3D/");
    std::string inputPartialPath;
    std::string destPartialPath;
    
    std::string inputFolder = inputPath.substr(0, inputPath.find_last_of("\\/"));
    std::string resolvedFileName = inputPath.substr(inputPath.find_last_of("\\/") + 1);
    std::string destFolderName = resolvedFileName.substr(0,resolvedFileName.find_last_of("."));
    
    if(index == -1)
    {
        inputPartialPath = inputFileName;
        destPartialPath = destFileName;
        destFolderName = destFileName;
        
    }
    else
    {
        size_t dotIndex = inputPath.find_last_of("\\/");
        inputPartialPath = inputPath.substr(index + 8,dotIndex-(index + 8));
        
        //This is an existing asset and can therefore never be an import so we can use the same name
        destPartialPath = inputPartialPath;
    }
    
    if(extension_in == "kmz" || extension_in == "zip")
        destFolderName = destFileName;
        
    
    //Construct dest path
    std::string modelFolderPath = "./Data/3D/" + destPartialPath;
	MCCreateDirectory(modelFolderPath);
    
    modelDestPath = modelFolderPath;
    std::string cpcPath = modelFolderPath + "/" + destFolderName + ".cpc";

    if(!is3DUpdate)
    {
        MC3D newAsset;
        
        //This is an import
        
        newAsset.fName = destFileName;
        newAsset.fPath = modelDestPath + "/" + destFolderName + ".cpc";
        if(isSchematic)
        {
            newAsset.fBlockList = schematicBlockList;
            newAsset.fNumColors = (int)schematicBlockList.size();
            newAsset.fImportHeight = schematicSize.y;
            
            newAsset.x = schematicSize.x;
            newAsset.y = schematicSize.y;
            newAsset.z = schematicSize.z;
            
            newAsset.fRotation = 0;
        }
        else
        {
            newAsset.fBlockList = GetCraftMasterPalettes()->GetCurrentPaletteList();
            newAsset.fNumColors = (int)newAsset.fBlockList.size();
            newAsset.fImportHeight = 24;
            
            if(extension_in == "stl")
                newAsset.fRotation = 1;
            else
                newAsset.fRotation = 0;
            
        }
        
        newAsset.fBlurRadius = 0;
        newAsset.fFlipY = 0;
        newAsset.fRotationAngle = 0;
        newAsset.fExtrusionHeight = 1;
        newAsset.fOriginalExtension = extension;
        if(newAsset.fOriginalExtension == "nbt")
            newAsset.fOriginalExtension = "schematic";
            
        if(extension_in == "kmz")
        {
            newAsset.fFlipY = false;
        }
        else if(inputFileNameWExt == "scan.zip")
        {
            //Models that came from the scanning app need to be flipped
            newAsset.fFlipY = true;
        }
        
        std::string idPath = modelDestPath + "/" + newAsset.fID + ".cmid";
        ResolvePath(idPath);
        if(!FileExists(idPath))
        {
            FILE*f=fopen(idPath.c_str(),"w");
            if(f)
            {
                char *tempBuffer=new char[1024*1024];
                AssetToBuffer(newAsset, tempBuffer);
                fprintf(f,"%s\r\n",tempBuffer);
                fclose(f);
                delete[]tempBuffer;
            }
        }
        
        f3DAssetsNameMap[destPartialPath] = newAsset;
        f3DAssetsIDMap[newAsset.fID] = newAsset;
        
        
        fCurrentName = destPartialPath;
        
    }
    
    MC3D currentAsset = f3DAssetsNameMap[destPartialPath];
    
    if(!isSchematic)
    {
        if(Get3DFormat(extension))
        {
            //3D file
            bool flattenScene = true;
            bool generateTextures = true;
            bool doExport = true;
            
            if(is3DUpdate)
            {
                flattenScene = false;
                generateTextures = false;
                doExport = false;
            }
            
            //Load
            aiScene *scene = Load3DScene(flattenScene,inputPath);
            if(!scene)
                return "";
            
            //Create or load texture
            Magick::Image exportImage;
            std::string texturePath = "./Data/3D/" + destPartialPath + "/" + destFolderName + ".png";
            
            
            if(generateTextures)
            {
                //Pack textures also generates textures and adds UVs when needed
                PackTextures(scene, inputFolder, texturePath, exportImage);
            }
            else
            {
                ResolvePath(texturePath);
                exportImage.read(texturePath);
            }
            
            
            //Export the scene
            if(doExport)
            {
                //Export the model
                std::string exportFormat("obj");
                modelDestPath = modelDestPath + "/" + destFolderName + "." + exportFormat;
                Export3DModel(scene, modelDestPath);
            }
            
            //Create volume, save cpc
            CreateVolumeFrom3D(exportImage,scene,currentAsset,forcePaletteUpdate,modelDestPath,cpcPath);
            
            //TODO: If I delete, it crashes - big leak :-(
            //aiReleaseImport(scene);
        }
        else
        {
            //Image - copy it over
            std::string imagePath = modelDestPath + "/" + destFileNameWExt;
            if(!is3DUpdate)
            {
                CopyFileOrDirectory(inputPath,imagePath);
            }
            
            //Create volume, save cpc
            ExtrudeImage(inputPath,imagePath,currentAsset,forcePaletteUpdate,cpcPath,is3DUpdate);
            
        }
    
        UpdateSchematic(cpcPath);
    }
    
    f3DAssetsNameMap[destPartialPath] = currentAsset;
    f3DAssetsIDMap[currentAsset.fID] = currentAsset;
    Write3DJSON();
#endif // HAVE_CM_SUPPORT_LIBS
    
    return modelDestPath;
}

std::string    CraftMaster3D::Duplicate3DModel(std::string modelName, std::string newModelName, std::string sourceFolderPath)
{
    Read3DJSON();
    Scan3DFiles();
    
    std::string destFolderPath = "./Data/3D/" + newModelName;
    
    bool renameAsset = true;
    if(modelName == newModelName) //Must be a cmo import
        renameAsset = false;
    
    CopyFileOrDirectory(sourceFolderPath,destFolderPath,renameAsset);
    
#ifdef HAVE_CM_SUPPORT_LIBS
    if(f3DAssetsNameMap.find(modelName)!=f3DAssetsNameMap.end())
    {
        //This asset already existed
        MC3D newAsset = f3DAssetsNameMap[modelName];
        
        //Find the id file and read it in
        std::vector<std::string> dirNames;
        ::GetDirectoryListing(sourceFolderPath, dirNames);
        
        //It may have been an import
        //Lets read in it's parameters just to be safe
        for(size_t i=0;i<dirNames.size();i++)
        {
            if(dirNames[i].substr(dirNames[i].size()-4) == "cmid")
            {
                std::string idPath = sourceFolderPath + "/" + dirNames[i];
                
                
                ResolvePath(idPath);
                if(FileExists(idPath))
                {
                    FILE*f=fopen(idPath.c_str(),"r");
                    if(f)
                    {
                        
                        char buffer[65536];
                        rapidjson::FileReadStream is(f);
                        rapidjson::Document jsonDocument;
                        jsonDocument.ParseStream<0>(is);
                        MC3D asset(jsonDocument);
                        newAsset = asset;
                    }
                }
                break;
            }
        }
    
        //Folder and file
        MCReplaceString(newAsset.fPath, "/" + modelName + ".", "/" + newModelName + ".");
        MCReplaceString(newAsset.fPath, "/" + modelName + "/", "/" + newModelName + "/");
        newAsset.fName = newModelName;
        
        newAsset.fID = std::to_string(GetTimeAsDouble());
        
        f3DAssetsNameMap[newModelName] = newAsset;
        f3DAssetsIDMap[newAsset.fID] = newAsset;
    
        fCurrentName = newModelName;

        Write3DJSON();
    }
    else
    {
        Scan3DFiles();
        fCurrentName = newModelName;
        Write3DJSON();
    }
    
    //Send back error
    //Dismiss dialog
    std::string message = "UpdateProperties('3D');";
    GetCraftMasterServers()->PushServerMessageToJavaScript(message);
#endif // HAVE_CM_SUPPORT_LIBS
    return "SUCCESS";
}
