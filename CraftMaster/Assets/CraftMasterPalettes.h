/*
 */

#ifndef __CraftMasterPalettes__
#define __CraftMasterPalettes__


#include <string>
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/FormatSupport/minecraft/MCSchematic.h"

#include <sys/stat.h>
#include <vector>
#include <unordered_map>
#include <memory>




class CraftMasterPalettes {
public:
	CraftMasterPalettes() {}
	~CraftMasterPalettes() {}
	
	CraftMasterPaletteList	&GetCurrentPaletteList() { return fPalettes[fCurrent]; }
	CraftMasterPaletteList	&GetPaletteList(std::string name) { return fPalettes[name]; }

	void									Initialize();
    void									Terminate() {}
	
	int										ReadPalettesJSON();
	int										WritePalettesJSON();
	void									ScanPalettesFiles();

	MCBlock									*FindBlock(CraftMasterPaletteList	&palette,MCColor24 &colorToFind);
	
private:
	std::map<std::string,CraftMasterPaletteList>	fPalettes;
	std::string										fCurrent;
	std::string										fPalettesJSONPath;
	
};



#  ifdef __cplusplus
extern "C" {
#  endif /* __cplusplus */

void ParseColorString(std::string colorString, MCColor24 &outputColor);
void GetColorString( MCColor24 outputColor, std::string &colorString);

#  ifdef __cplusplus
}
#  endif /* __cplusplus */

#endif

