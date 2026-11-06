/*

This class manages the data for both Contours and Grid.  
Grid is currently not used.

 */



#ifndef __CraftMasterContours__
#define __CraftMasterContours__

#include <string>
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/FormatSupport/minecraft/MCWorld.h"
//#include "cmproxy.h"

#include <sys/stat.h>
#include <vector>
#include <unordered_map>

class CraftMasterContours {
public:
    CraftMasterContours();
    ~CraftMasterContours();
    void									Initialize(std::string version);
	bool                                    Initialized() { return fCraftMasterContoursInitialized; }
    void									Terminate();

	//Grid
    MCColor24                               GetOriginColor() { return fOriginColor; }
    MCColor24                               GetGridColor() { return fGridColor; }
    int                                     GetOriginSize() { return fOriginSize; }
    int                                     GetGridSpacing() { return fGridSpacing; }
    int                                     ReadGridJSON();
    int                                     WriteGridJSON();
	
	//Contour
    MCColor24                               GetContourColor(unsigned int gray);
    int                                     GetMinContour() { return fMinContour; }
    int                                     GetMaxContour() { return fMaxContour; }
    int                                     GetNumContourLevels() { return fNumContourLevels; }
    int                                     ReadContoursJSON();
    int                                     WriteContoursJSON();

private:
	
    //Grid
    std::string                             fGridJSONPath;
    MCColor24                               fOriginColor;
    int                                     fOriginSize;
    MCColor24                               fGridColor;
    int                                     fGridSpacing;
    
    //Contour
    std::string                             fContourJSONPath;
    int                                     fMinContour;
    int                                     fMaxContour;
    int                                     fNumContourLevels;
    std::vector<MCColor24>                  fContourColorMap;
	
	bool									fCraftMasterContoursInitialized;
	
};

#  ifdef __cplusplus
extern "C" {
#  endif /* __cplusplus */


#  ifdef __cplusplus
}
#  endif /* __cplusplus */

#endif

