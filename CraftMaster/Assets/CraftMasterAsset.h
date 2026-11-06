#ifndef __MCAsset__
#define __MCAsset__

#include <string>


class MCAsset {
public:
	MCAsset();
	~MCAsset();
	
	std::string								fName;
	std::string								fPath;
	std::string								fOriginalExtension;
	std::string								fViewerMode;
	
};


#endif