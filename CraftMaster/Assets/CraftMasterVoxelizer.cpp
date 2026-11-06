/*

This file contains code for voxelizing a 3D model.  This includes:

CMVolume- holds a point cloud, the output of the operation
CMTriangle - holds a single triangle that can be split

Voxelization workds by splitting each triangle so no side is greater than
some threshold and then taking the resulting vertices and snapping
them to the nearest integer

This is not the most accurate voxelization technique but it is fast
and works well for Minecraft which has low resolution volumes

 */

#include "CraftMaster/Assets/CraftMasterVoxelizer.h"

#ifdef HAVE_CM_SUPPORT_LIBS
//assimp
#include "cimport.h"
#include "assimp_config.h"
#include "mesh.h"
#include "postprocess.h"
#include "Exporter.hpp"


CMTriangle::CMTriangle(aiMesh *mesh,int a, int b,int c)
{
	//This constructor is creating a triangle out of the original 3D scene

	fMesh = mesh;
	indexes[0]=a;
	indexes[1]=b;
	indexes[2]=c;
	
	//Look up the vertices, uvs and colors
	RetrieveVertexInfo(0);
	RetrieveVertexInfo(1);
	RetrieveVertexInfo(2);
	CalculateEdges();
}

CMTriangle::CMTriangle(CMTriangle &inTriangle, Magick::Image &image,int whichTriangle)
{
	//This constructor actually creates the new triangle and
	//moves the UV and vert to a new location - splitting the longest side
	//The whichTriangle parameter says which vertex/uv to move
	
	fMesh = inTriangle.fMesh;
	indexes[0] = inTriangle.indexes[0];
	indexes[1] = inTriangle.indexes[1];
	indexes[2] = inTriangle.indexes[2];
	
	//Look up the vertices, uvs and colors
	vertices[0] = inTriangle.vertices[0];
	vertices[1] = inTriangle.vertices[1];
	vertices[2] = inTriangle.vertices[2];
	
	uvs[0] = inTriangle.uvs[0];
	uvs[1] = inTriangle.uvs[1];
	uvs[2] = inTriangle.uvs[2];

	colors[0] = inTriangle.colors[0];
	colors[1] = inTriangle.colors[1];
	colors[2] = inTriangle.colors[2];
	
	
	longestEdge = inTriangle.longestEdge;
	longestEdgeLength = inTriangle.longestEdgeLength;
	
	edgeLengths[0] = inTriangle.edgeLengths[0];
	edgeLengths[1] = inTriangle.edgeLengths[1];
	edgeLengths[2] = inTriangle.edgeLengths[2];
	
	edgeSizes[0] = inTriangle.edgeSizes[0];
	edgeSizes[1] = inTriangle.edgeSizes[1];
	edgeSizes[2] = inTriangle.edgeSizes[2];
	
	SplitLongestEdge(image,whichTriangle);
	
	CalculateEdges();
}

CMTriangle::~CMTriangle()
{
	//Nothing to do yet
}

void CMTriangle::SplitLongestEdge(Magick::Image &image,int whichTriangle)
{
	double edgeSize;
	int	longestEdge2 = LongestEdge(edgeSize);
	
	//Move the vertex and UV
	int secondIndex = (longestEdge2+1)%3;
	MC3DPoint newVertex;
	newVertex.x = (vertices[longestEdge2].x + vertices[secondIndex].x)/2;
	newVertex.y = (vertices[longestEdge2].y + vertices[secondIndex].y)/2;
	newVertex.z = (vertices[longestEdge2].z + vertices[secondIndex].z)/2;
	
	MCFloatPoint newUV;
	newUV.x = (uvs[longestEdge2].x + uvs[secondIndex].x)/2;
	newUV.y = (uvs[longestEdge2].y + uvs[secondIndex].y)/2;
	
	
	//whichTriangle = 0/1
	int vertIndex = longestEdge2;
	if(whichTriangle == 1)
		vertIndex = secondIndex;

	//Assign new stuff to proper location
	vertices[vertIndex] = newVertex;
	uvs[vertIndex] = newUV;
	
	if(fMesh->mTextureCoords[0] && image.size().width() > 0 && image.size().height() > 0)
	{
		//Look up new color
		if(newUV.x > 1)
			newUV.x = 1;
		if(newUV.y > 1)
			newUV.y = 1;
		if(newUV.x < 0) newUV.x = 0;
		if(newUV.y < 0) newUV.y = 0;
		
		ssize_t x = (ssize_t)(((double)image.size().width()-1)*newUV.x);
		ssize_t y = (ssize_t)(((double)image.size().height()-1)*(newUV.y));
		Magick::Color newColor = image.pixelColor(x,y);
		colors[vertIndex].red = newColor.quantumRed()/QuantumRange;
		colors[vertIndex].green = newColor.quantumGreen()/QuantumRange;
		colors[vertIndex].blue = newColor.quantumBlue()/QuantumRange;
	}
}

int	CMTriangle::LongestEdge(double &edgeSize)
{
	/*
	Here's what longest edge means:
	
	longestEdge = 0 is v[0]->v[1];
	longestEdge = 1 is v[1]->v[2];
	longestEdge = 2 is v[2]->v[0];
	
	*/
	
	edgeSize = longestEdgeLength;
	return longestEdge;
}

void CMTriangle::CalculateEdges()
{
	for(int i=0;i<3;i++)
	{
		edgeSizes[i].x = (vertices[i].x-vertices[(i+1)%3].x);
		edgeSizes[i].y = (vertices[i].y-vertices[(i+1)%3].y);
		edgeSizes[i].z = (vertices[i].z-vertices[(i+1)%3].z);
	}
	
	longestEdge = -1;
	longestEdgeLength=0;
	for(int i=0;i<3;i++)
	{
		edgeLengths[i] = sqrt(edgeSizes[i].x*edgeSizes[i].x + edgeSizes[i].y*edgeSizes[i].y + edgeSizes[i].z*edgeSizes[i].z);
		if(edgeLengths[i] > longestEdgeLength)
		{
			longestEdge = i;
			longestEdgeLength = edgeLengths[i];
		}
	}
	
}

void CMTriangle::RetrieveVertexInfo(int index)
{
	vertices[index].x = fMesh->mVertices[indexes[index]].x;
	vertices[index].y = fMesh->mVertices[indexes[index]].y;
	vertices[index].z = fMesh->mVertices[indexes[index]].z;
	
	if(fMesh->mTextureCoords[0])
	{
		uvs[index].x = fMesh->mTextureCoords[0][indexes[index]].x;
		uvs[index].y = fMesh->mTextureCoords[0][indexes[index]].y;
	}
	else
	{
		uvs[index].x=0.5;
		uvs[index].y=0.5;
	}
	
	//Assumes CMVolume::UpdateColors has been called
	if(!fMesh->mColors[0])
		return;
	
	colors[index].red = fMesh->mColors[0][indexes[index]].r;
	colors[index].green = fMesh->mColors[0][indexes[index]].g;
	colors[index].blue = fMesh->mColors[0][indexes[index]].b;
}



/******************************************

Volumes

******************************************/

CMVolume::CMVolume()
{
	
}

CMVolume::~CMVolume()
{

}


CMVolume::CMVolume(Magick::Image &image, int height)
{
	//Initialize volume using an image extruded by the given height
	//Don't forget flip and rotate
	Magick::Geometry imageSize = image.size();
	int z=0;
	
	for(int y=0;y< imageSize.height();y++)
	{
		for(int x=0;x< imageSize.width();x++)
		{
			Magick::Color newColor = image.pixelColor(x,y);
			Magick::Quantum alpha = newColor.quantumAlpha()/QuantumRange;
			if(alpha >= 0.1)
			{
				X.push_back(x);
				Y.push_back((int)(imageSize.height()-y-1));
				Z.push_back(z);
				R.push_back(newColor.quantumRed()/QuantumRange);
				G.push_back(newColor.quantumGreen()/QuantumRange);
				B.push_back(newColor.quantumBlue()/QuantumRange);
				if(height > 1)
				{
					X.push_back(x);
					Y.push_back((int)(imageSize.height()-y-1));
					Z.push_back(height-1);
					R.push_back(newColor.quantumRed()/QuantumRange);
					G.push_back(newColor.quantumGreen()/QuantumRange);
					B.push_back(newColor.quantumBlue()/QuantumRange);
				}
				if(height > 2 && CheckNeighbors(x,y,image))
					ExtrudeVoxel(height);
			}
		}
	}
	
}
bool CMVolume::GeneratePalette(CraftMasterPaletteList &currentPalette, bool forceReplace)
{
	std::string colorString;
	bool paletteUpdated = false;
	
	//Find nearest block & color for each color in model (create Volume Palette)
	fPalette.clear();
	CraftMasterPaletteList tempPalette = currentPalette;
	
	for(int i=0;i<X.size();i++)
	{
		CraftMasterPaletteEntry entry;
		entry.fModelColor.red=(int)(R[i]*255);
		entry.fModelColor.green=(int)(G[i]*255);
		entry.fModelColor.blue=(int)(B[i]*255);
		GetColorString(entry.fModelColor,colorString);
		
		//If we don't have this color already, add it
		if(fPalette.find(colorString) == fPalette.end())
		{
			MCBlock *nearestBlock = GetCraftMasterBlocks()->FindBlock(tempPalette, entry.fModelColor);
			entry.fBlockColor = nearestBlock->GetBlockColor();
			entry.fBlockName = nearestBlock->GetBlockName();
			fPalette[colorString] = entry;
		}
	}

	//If this was a new palette,
	if(!currentPalette.size())
		paletteUpdated = true;
	
	if(!forceReplace)
	{
		//If this is an update, we should map any existing blocks into here
		for(size_t c=0;c<currentPalette.size();c++)
		{
			GetColorString(currentPalette[c].fModelColor, colorString);
			
			//If color is in volume colors
			if(fPalette.find(colorString) != fPalette.end())
			{
				//Assign block & color to fPalette entry for that color
				fPalette[colorString].fBlockName = currentPalette[c].fBlockName;
				fPalette[colorString].fBlockColor = currentPalette[c].fBlockColor;
				paletteUpdated = true;
			}
		}
	}
	else
		paletteUpdated = true;
	
	//if(paletteUpdated)
	{
		currentPalette.clear();
		
		//Loop through fPalette and add to currentPalette
		std::map<std::string, CraftMasterPaletteEntry>::iterator iterator = fPalette.begin();
		while (iterator != fPalette.end())
		{
			CraftMasterPaletteEntry &entry = iterator->second;
			currentPalette.push_back(entry);
			++iterator;
		}
	}
	
	return paletteUpdated;
	
}
bool	CMVolume::CheckNeighbors(int x, int y, Magick::Image &image)
{
	
	if(x == 0 || y == 0 || y == image.size().height()-1 || x == image.size().width()-1)
	{
		return true;
	}
	for(int i=-1;i<=1;i++)
	{
		for(int j=-1;j<=1;j++)
		{
			Magick::Color neighborColor = image.pixelColor(x+i,y+j);
			Magick::Quantum alpha = neighborColor.quantumAlpha()/QuantumRange;
			if(alpha < 0.1)
				return true;
		}
	}
	
	
	return false;
}

void	CMVolume::Flip(int axis)
{
	int max=0;
	
	switch(axis) {
		case 0:
			for(int i=0;i<X.size();i++)
				if(X[i]>max) max = X[i];
			for(int i=0;i<X.size();i++)
				X[i] = max-X[i];
			break;
		case 1:
			for(int i=0;i<Y.size();i++)
				if(Y[i]>max) max = Y[i];
			for(int i=0;i<Y.size();i++)
				Y[i] = max-Y[i];
			break;
		case 2:
			for(int i=0;i<Z.size();i++)
				if(Z[i]>max) max = Z[i];
			for(int i=0;i<Z.size();i++)
				Z[i] = max-Z[i];
			
			break;
		default:
			break;
	}
}

MC3DIntPoint	CMVolume::BBox()
{
	MC3DIntBBox tempBBox;
	tempBBox.min.x=9999;
	tempBBox.min.y=9999;
	tempBBox.min.z=9999;
	tempBBox.max.x=-9999;
	tempBBox.max.y=-9999;
	tempBBox.max.z=-9999;
	
	for(int i=0;i<X.size();i++)
	{
		if(X[i]<tempBBox.min.x)
			tempBBox.min.x = X[i];
	
		if(Y[i]<tempBBox.min.y)
			tempBBox.min.y = Y[i];
	
		if(Z[i]<tempBBox.min.z)
			tempBBox.min.z = Z[i];
	
	
		if(X[i]>tempBBox.max.x)
			tempBBox.max.x = X[i];
	
		if(Y[i]>tempBBox.max.y)
			tempBBox.max.y = Y[i];
	
		if(Z[i]>tempBBox.max.z)
			tempBBox.max.z = Z[i];
	}
	
	bbox.x = tempBBox.max.x - tempBBox.min.x+1;
	bbox.y = tempBBox.max.y - tempBBox.min.y+1;
	bbox.z = tempBBox.max.z - tempBBox.min.z+1;
	return bbox;
}

void	CMVolume::Rotate(int axis, int angle)
{
	int temp;
	if(axis == 0 && angle == 90)
	{
		for(int i=0;i<X.size();i++)
		{
			temp = Z[i];
			Z[i] = Y[i];
			Y[i] = temp;
		}
		Flip(2);
		temp = bbox.z;
		bbox.z = bbox.y;
		bbox.y = temp;
	}
}

void	CMVolume::ExtrudeVoxel(int height)
{
	int x = X[X.size()-1];
	int y = Y[Y.size()-1];
	//int z = Z[Z.size()-1];
	float r = R[R.size()-1];
	float g = G[G.size()-1];
	float b = B[B.size()-1];
	for(int h=1;h<height-1;h++)
	{
		X.push_back(x);
		Y.push_back(y);
		Z.push_back(h);
		R.push_back(r);
		G.push_back(g);
		B.push_back(b);
	}

}

void	CMVolume::AddTriangle(CMTriangle &inTriangle, MC3DBBox &bboxi, float sceneScale)
{
	//Don't forget flip and rotate
	for(int i=0;i<3;i++)
	{
		//Get vertices, round to nearest int
		int xLocal = round((inTriangle.vertices[i].x-bboxi.min.x)*sceneScale);
		int yLocal = round((inTriangle.vertices[i].y-bboxi.min.y)*sceneScale);
		int zLocal = round((inTriangle.vertices[i].z-bboxi.min.z)*sceneScale);
		
		//Construct key from vertices
		std::string key;
		key += std::to_string(xLocal);
		key += ":";
		key += std::to_string(yLocal);
		key += ":";
		key += std::to_string(zLocal);
		
		if(fOccupancyGrid.find(key) == fOccupancyGrid.end())
		{
			fOccupancyGrid[key] = true;
			X.push_back(xLocal);
			Y.push_back(yLocal);
			Z.push_back(zLocal);
			
			R.push_back(inTriangle.colors[i].red);
			G.push_back(inTriangle.colors[i].green);
			B.push_back(inTriangle.colors[i].blue);
		}
	}
}

void	CMVolume::Empty()
{
	//empty all vectors and maps
	fOccupancyGrid.clear();
	X.clear();
	Y.clear();
	Z.clear();
	R.clear();
	G.clear();
	B.clear();
}

void	CMVolume::WriteCPC(std::string path)
{
	//Dump to disk
	ResolvePath(path);
	
	FILE *f = fopen(path.c_str(),"wb");
	if(!f)
		return;
	fprintf(f, "#CraftMaster3D Colored Vertex Exporter\n");
	
	for(int i=0;i<X.size();i++)
	{
		//Change CPC writer to write out model_colors
		
		char colorString[256];
		sprintf(colorString,"#%02x%02x%02x",(int)(R[i]*255.0),(int)(G[i]*255.0),(int)(B[i]*255.0));
		
		if(fPalette.find(colorString) != fPalette.end() && fPalette[colorString].fBlockColor.alpha)
		{
			float red = ((float)fPalette[colorString].fBlockColor.red)/255.0;
			float green = ((float)fPalette[colorString].fBlockColor.green)/255.0;
			float blue = ((float)fPalette[colorString].fBlockColor.blue)/255.0;
			
			fprintf(f, "v %d %d %d %f %f %f 1\n",X[i],Y[i],Z[i],red,green,blue);
		}
	}
	fflush(f);
	fclose(f);

	
}

/******************************************

Voxelizer

******************************************/

CMVoxelizer::CMVoxelizer(aiScene *scene_i, Magick::Image &texture)
{
	fBlurRadius = 0;
	originalTexture = texture;
	texturePaletteSize=0;
	scene = scene_i;
	voxelBounds.min.x=99999;
	voxelBounds.min.y=99999;
	voxelBounds.min.z=99999;
	voxelBounds.max.x=-99999;
	voxelBounds.max.y=-99999;
	voxelBounds.max.z=-99999;
	
	for (unsigned int m = 0; m < scene->mNumMeshes; m++)
	{
		aiMesh *mesh = scene->mMeshes[m];
		for(int v=0;v<(int)mesh->mNumVertices;v++)
		{
			if(mesh->mVertices[v].x > voxelBounds.max.x)
				voxelBounds.max.x = mesh->mVertices[v].x;
			if(mesh->mVertices[v].x < voxelBounds.min.x)
				voxelBounds.min.x = mesh->mVertices[v].x;
			
			
			if(mesh->mVertices[v].y > voxelBounds.max.y)
				voxelBounds.max.y = mesh->mVertices[v].y;
			if(mesh->mVertices[v].y < voxelBounds.min.y)
				voxelBounds.min.y = mesh->mVertices[v].y;
			
			
			if(mesh->mVertices[v].z > voxelBounds.max.z)
				voxelBounds.max.z = mesh->mVertices[v].z;
			if(mesh->mVertices[v].z < voxelBounds.min.z)
				voxelBounds.min.z = mesh->mVertices[v].z;
		}
	}
}

CMVoxelizer::~CMVoxelizer()
{
	aiReleaseImport(scene);
}
		
CMVolume &CMVoxelizer::GetVolume()
{
	return volume;
}

void CMVoxelizer::UpdateColors(int numColors, int blurRadius)
{
	
	if(numColors != texturePaletteSize)
	{
		
		ReduceTextureColors(numColors, blurRadius);
		
		texturePaletteSize = numColors;
		for (unsigned int m = 0; m < scene->mNumMeshes; m++)
		{
			aiMesh *mesh = scene->mMeshes[m];
			if(!mesh)
				continue;
			if(mesh->mColors[0])
				delete []mesh->mColors[0];
			mesh->mColors[0] = new aiColor4D[mesh->mNumVertices];
//Walk the faces instead of the]
			for(int f=0;f<(int)mesh->mNumFaces;f++)
			{
				for(int i=0;i<3;i++)
				{
					int v = mesh->mFaces[f].mIndices[i];
				
					Magick::Color newColor;
					if(mesh->mTextureCoords[0])
					{
						ssize_t x = (ssize_t)(((double)texture.size().width()-1)*mesh->mTextureCoords[0][v].x);
						ssize_t y = (ssize_t)(((double)texture.size().height()-1)*(mesh->mTextureCoords[0][v].y));
						newColor = texture.pixelColor(x,y);
					
						
						mesh->mColors[0][v].r = newColor.quantumRed()/QuantumRange;
						mesh->mColors[0][v].g = newColor.quantumGreen()/QuantumRange;
						mesh->mColors[0][v].b = newColor.quantumBlue()/QuantumRange;
					}
					else
					{
						
						aiMaterial *mtl = scene->mMaterials[mesh->mMaterialIndex];
						aiColor4D diffuse;
						if(AI_SUCCESS == aiGetMaterialColor(mtl, AI_MATKEY_COLOR_DIFFUSE, &diffuse))
						{
							mesh->mColors[0][v].r = diffuse.r;
							mesh->mColors[0][v].g = diffuse.g;
							mesh->mColors[0][v].b = diffuse.b;
						}
					}
					mesh->mColors[0][v].a = 1;
				}
			}
		}
	}
}

void CMVoxelizer::ReduceTextureColors(int numColors, int blurRadius )
{
	fBlurRadius = blurRadius;
	
	texture = originalTexture;
	
	if(fBlurRadius)
		texture.gaussianBlur(fBlurRadius,fBlurRadius);

		
	Magick::Color background(0,QuantumRange,QuantumRange);
	texture.strip();
	texture.backgroundColor(background);
	texture.compose(Magick::BlendCompositeOp);
	texture.quantizeDither(false);
	texture.quantizeColors(numColors+1);
	texture.quantize();
	
}

double CMVoxelizer::CalculateThreshold(MC3DIntBBox bbox)
{
	//How small does the edge have to be?
	double currentHeight = voxelBounds.max.y-voxelBounds.min.y;
	double desiredHeight = (double)(bbox.max.y-bbox.min.y);
	
	return ((double)currentHeight)/((double)desiredHeight);
}

void CMVoxelizer::Voxelize(MC3DIntBBox bbox_i)
{
	stackDepth = 0;
	maxStackDepth = 0;
	if(bbox_i.max.y-bbox_i.min.y != userBBox.max.y-userBBox.min.y)
	{
		double threshold = CalculateThreshold(bbox_i);
		userBBox = bbox_i;
		volume.Empty();
		for (unsigned int m = 0; m < scene->mNumMeshes; m++)
		{
			aiMesh *mesh = scene->mMeshes[m];
			
			for(int f=0;f<(int)mesh->mNumFaces;f++)
			{
				
				CMTriangle triangle(	mesh,
										mesh->mFaces[f].mIndices[0],
										mesh->mFaces[f].mIndices[1],
										mesh->mFaces[f].mIndices[2]);
				
				SplitTriangle(triangle,threshold);
			}
		}
	}
	printf("Voxelized to height %d with stack of depth %d\n", bbox_i.max.y-bbox_i.min.y, maxStackDepth);
}

void CMVoxelizer::SplitTriangle(CMTriangle &inTriangle,double threshold)
{
	stackDepth++;
	if(stackDepth > maxStackDepth)
		maxStackDepth = stackDepth;
	
	double edgeSize=0;
	inTriangle.LongestEdge(edgeSize);
//	double fudgeFactor = 0.5;
	if(edgeSize > threshold && stackDepth < 128)
	{
		CMTriangle tri1(inTriangle,texture,1);
		SplitTriangle(tri1, threshold);
		CMTriangle tri2(inTriangle,texture,2);
		SplitTriangle(tri2, threshold);
	}
	else
	{
		volume.AddTriangle(inTriangle,voxelBounds,1.0/threshold);
	}
	stackDepth--;
}

		
	

#endif //#ifdef HAVE_CM_SUPPORT_LIBS
