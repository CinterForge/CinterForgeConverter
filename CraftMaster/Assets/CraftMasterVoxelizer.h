/*
 */

#ifndef __CraftMasterVoxelizer__
#define __CraftMasterVoxelizer__


#include <string>

#include "CraftMaster/Core/CraftMaster.h"
#include "CraftMaster/Core/CraftMasterTypes.h"
#include "CraftMaster/Assets/CraftMasterDirectory.h"
#include "CraftMaster/Assets/CraftMasterPalettes.h"
#include "CraftMaster/Assets/CraftMaster3DAsset.h"
#include "CraftMaster/Assets/CraftMaster3D.h"


#include <sys/stat.h>
#include <vector>
#include <unordered_map>
#include <memory>


#ifdef HAVE_CM_SUPPORT_LIBS

class CMTriangle {
public:
	CMTriangle(CMTriangle &inTriangle, Magick::Image &image, int whichSide);
	CMTriangle(aiMesh *mesh,int a, int b,int c);
	~CMTriangle();
	
	int	LongestEdge(double &edgeSize);
	
//Lets just make these public
	int					indexes[3];
	MC3DPoint			vertices[3];
	MCFloatPoint		uvs[3];
	MCFloatColor24		colors[3];
	
private:
	void RetrieveVertexInfo(int index);
	void CalculateEdges();
	void SplitLongestEdge(Magick::Image &image,int whichTriangle);
	
	aiMesh			*fMesh;
	
	
	MC3DPoint		edgeSizes[3];
	float			edgeLengths[3];
	int				longestEdge;
	double			longestEdgeLength;
};


class CMVolume {
public:
	CMVolume();
	CMVolume(Magick::Image &image, int height);
	~CMVolume();

	bool	GeneratePalette(CraftMasterPaletteList &currentPalette, bool forceReaplace);
	void	AddTriangle(CMTriangle &inTriangle, MC3DBBox &bbox, float sceneScale);
	void	Empty();
	void	Flip(int axis);
	void	Rotate(int axis, int angle);
	void	WriteCPC(std::string path);
	MC3DIntPoint	BBox();
private:
	void						ExtrudeVoxel(int height);
	bool						CheckNeighbors(int x, int y, Magick::Image &image);

	std::map<std::string,bool>	fOccupancyGrid;
	std::vector<int>			X;
	std::vector<int>			Y;
	std::vector<int>			Z;
	std::vector<float>			R;
	std::vector<float>			G;
	std::vector<float>			B;
	MC3DIntPoint				bbox;
	
	std::map<std::string,CraftMasterPaletteEntry> fPalette;

};


class CMVoxelizer {
public:
	CMVoxelizer(aiScene *scene, Magick::Image &texture);
	~CMVoxelizer();

	void UpdateColors(int numColors, int blurRadius);
	void Voxelize(MC3DIntBBox bbox);
	CMVolume &GetVolume();
	Magick::Image &GetTexture() {return texture; }
private:
	void ReduceTextureColors(int numColors, int blurRadius  );

	void SplitTriangle(CMTriangle &triangle,double threshold);

	//Make sure we don't have it already - sort and prune?
	void AddTriangleToVolume(CMTriangle &triangle);

	double CalculateThreshold(MC3DIntBBox bbox);

	//Hold in memory
	aiScene						*scene;
	Magick::Image				originalTexture;

	Magick::Image				texture;
	int							texturePaletteSize;

	CMVolume					volume;
	MC3DBBox					voxelBounds;
	MC3DIntBBox					userBBox;
	int							fBlurRadius;
	int							stackDepth;
	int							maxStackDepth;
};

#  ifdef __cplusplus
extern "C" {
#  endif /* __cplusplus */

#  ifdef __cplusplus
}
#  endif /* __cplusplus */

#endif


#endif //#ifdef HAVE_CM_SUPPORT_LIBS
