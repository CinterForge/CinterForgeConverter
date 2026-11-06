#ifndef __MC3D__
#define __MC3D__

#include <string>
#include "CraftMaster/Assets/CraftMasterAsset.h"
#include "CraftMaster/Assets/CraftMasterPalettes.h"


class MC3D : public MCAsset {
public:
	MC3D(const rapidjson::Value&jsonObject);
	MC3D();
	~MC3D();
	
	void CreatePalette();
	
	int										fFlipY;
	int										fImportHeight;
	int										fRotation;
	int										fExtrusionHeight;
	int										fNumColors;
	int										fBlurRadius;
	std::string								fOriginalExtension;
	CraftMasterPaletteList					fBlockList;
	std::string								fID;
	int										x;
	int										y;
	int										z;
	int										fRotationAngle;
};


#endif
