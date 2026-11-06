//
//  CraftMaster
//
//  Copyright (c) 2015 falco. All rights reserved.
//



#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Assets/CraftMaster3D.h"
MC3D::MC3D()
{
	fImportHeight = 24;
	y = 0;
	x = 0;
	z = 0;
	fFlipY = 0;
	fRotation = 0;
	fExtrusionHeight = 1;
	fNumColors = 8;
	fBlurRadius = 0;
	fOriginalExtension = "obj";
	fRotation = 0;
	
	fViewerMode = "Minecraft Blocks";
	fID = std::to_string(GetTimeAsDouble());
	
}


MC3D::MC3D(const rapidjson::Value&modelObject)
{
	y = 0;
	x = 0;
	z = 0;
	fImportHeight = 24;
	fFlipY = 0;
	fRotation = 0;
	fExtrusionHeight = 1;
	fNumColors = 8;
	fBlurRadius = 0;
	fOriginalExtension = "obj";
	fViewerMode = "Minecraft Blocks";
	
	fID = std::to_string(GetTimeAsDouble());
	
	fName = modelObject["name"].GetString();
	fPath = modelObject["path"].GetString();

	fImportHeight = 24;
	
	//Older files - do we even need this?
	if(modelObject.HasMember("importHeight"))
		fImportHeight = modelObject["importHeight"].GetInt();
	
	if(modelObject.HasMember("x"))
		x = modelObject["x"].GetInt();
	if(modelObject.HasMember("y"))
		y = modelObject["y"].GetInt();
	if(modelObject.HasMember("z"))
		z = modelObject["z"].GetInt();
		
	fRotationAngle = 0;
	if(modelObject.HasMember("rotation"))
		fRotationAngle = modelObject["rotation"].GetInt();

	fFlipY = 0;
	if(modelObject.HasMember("flipY"))
		fFlipY = modelObject["flipY"].GetInt();

	fRotation = 0;
	if(modelObject.HasMember("rotate"))
		fRotation = modelObject["rotate"].GetInt();
	
	
	fOriginalExtension = "obj";
	if(modelObject.HasMember("originalExtension"))
		fOriginalExtension = modelObject["originalExtension"].GetString();
	
	fExtrusionHeight = 1;
	if(modelObject.HasMember("extrusionHeight"))
		fExtrusionHeight = modelObject["extrusionHeight"].GetInt();
	
	fNumColors=8;
	if(modelObject.HasMember("numColors"))
		fNumColors = modelObject["numColors"].GetInt();
		
	fBlurRadius=0;
	if(modelObject.HasMember("blurRadius"))
		fBlurRadius = modelObject["blurRadius"].GetInt();

	if(modelObject.HasMember("id"))
		fID = modelObject["id"].GetString();
	
	fViewerMode="Minecraft Blocks";
	if(modelObject.HasMember("viewerMode"))
		fViewerMode = modelObject["viewerMode"].GetString();
	
	if(modelObject.HasMember("blockList"))
	{
		const rapidjson::Value& blocks = modelObject["blockList"];	// Using a reference for consecutive access is handy and faster.
		for (rapidjson::SizeType b = 0; b < blocks.Size(); b++)
		{
			const rapidjson::Value& blockObject = blocks[b];
			
			CraftMasterPaletteEntry entry;
			
			entry.fBlockName = blockObject["block"].GetString();
			
			MCBlock *block = GetCraftMasterBlocks()->FindBlockByName(entry.fBlockName);
			if(block)
				entry.fBlockColor = block->GetBlockColor();
			else
				ParseColorString( blockObject["block_color"].GetString(), entry.fBlockColor);
			
			ParseColorString( blockObject["model_color"].GetString(), entry.fModelColor);
			
			fBlockList.push_back(entry);
		}
	}
}

MC3D::~MC3D()
{
        
}
void MC3D::CreatePalette()
{
	//We have an asset and there is no palette - make one
}
