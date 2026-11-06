#ifndef __MCMarchingSquares__
#define __MCMarchingSquares__

#include "CraftMaster/Core/CraftMasterTypes.h"


#ifdef __cplusplus
extern "C" {
#endif
	
void DoMarchingSquaresExample();
void BakeContourLines(MCImageBuffer &depthImage);

#ifdef __cplusplus
}
#endif

#endif
