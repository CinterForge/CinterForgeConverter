/* * -----------------------------------------------------------------------------
 * "THE BEER-WARE LICENSE" (Revision 42):
 * Lukas Niederbremer <webmaster@flippeh.de> and Clark Gaebel <cg.wowus.cg@gmail.com>
 * wrote this file. As long as you retain this notice you can do whatever you
 * want with this stuff. If we meet some day, and you think this stuff is worth
 * it, you can buy us a beer in return.
 * -----------------------------------------------------------------------------
 */

#ifndef MCNBT_H
#define MCNBT_H


#include "CraftMaster/Core/CraftMasterTypes.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBTTypes.h"
#include "CraftMaster/FormatSupport/minecraft/MCNBT.h"

#include <stdio.h>
#include <map>
#include <string>
#include <vector>

/*
 TYPE: 0  NAME: TAG_End
    Payload: None.
    Note:    This tag is used to mark the end of a list.
             Cannot be named! If type 0 appears where a Named Tag is expected, the name is assumed to be "".
             (In other words, this Tag is always just a single 0 byte when named, and nothing in all other cases)
*/


#define kNodeNameLen	256
struct nbt_node;

class MCNode {
public:
	MCNode();
	virtual ~MCNode();
	
	virtual	MCNode	*Copy() =0;

	void			SetName(const char *name);
	std::string		&GetName()		{ return nodeName; }
	
	void			SetType(nbt_type type)	{ nodeType = type; }
	nbt_type		GetType()				{ return nodeType; }
	
	void			SetOriginalNode(nbt_node *original)	{ originalNBTNode = original; }
	nbt_node		*GetOriginalNode()					{ return originalNBTNode; }
	
	virtual	void	UpdateOriginalNode() {}
	
	virtual void	WriteNode(FILE *file) {}

	virtual void	SetParentIsList(bool isList) { fParentIsList = isList; }
protected:
	virtual void	WriteHeader(FILE *file);
	
	nbt_type		nodeType;
	std::string		nodeName;
	nbt_node		*originalNBTNode;
	bool			fParentIsList;

} ;


typedef std::map<std::string, MCNode *> MCNodeMap;
typedef std::vector<MCNode *> MCNodeList;

//TYPE: 0  NAME: TAG_End/
//Payload: A single signed byte (8 bits)

class MCEndNode : public MCNode {
public:
	MCEndNode() { nodeType = TAG_INVALID; }
	~MCEndNode() {}
	static MCEndNode	*Make();
	virtual void		WriteNode(FILE *file) override;
	virtual MCNode		*Copy() override { return new MCEndNode();}

};	

//TYPE: 1  NAME: TAG_Byte/
//Payload: A single signed byte (8 bits)

class MCByteNode : public MCNode {
public:
	MCByteNode() { nodeType = TAG_BYTE; }
	~MCByteNode() {}
	
	static MCByteNode	*Make(char *name,unsigned char value);
	virtual void		WriteNode(FILE *file) override;

	char GetValue() { return data; }
	void SetValue(char value) { data = value; }
	
	MCByteNode(const MCByteNode &other) { nodeType = TAG_BYTE; data= other.data; nodeName=other.nodeName; fParentIsList=other.fParentIsList;}
	virtual MCNode		*Copy() override { return new MCByteNode(*this); }

protected:
	char	data;	
};	

//TYPE: 2  NAME: TAG_Short
//Payload: A signed short (16 bits, big endian)

class MCShortNode : public MCNode {
public:
	MCShortNode() { nodeType = TAG_SHORT; }
	~MCShortNode() {}
	
	static MCShortNode	*Make(char *name,short value);
	virtual void		WriteNode(FILE *file) override;

	short GetValue() { return data; }
	void SetValue(short value) { data = value; }
	
	MCShortNode(const MCShortNode &other) { nodeType = TAG_SHORT; data= other.data;nodeName=other.nodeName; fParentIsList=other.fParentIsList; }
	virtual MCNode		*Copy() override { return new MCShortNode(*this); }
protected:
	short	data;	
};	

//TYPE: 3  NAME: TAG_Int
//Payload: A signed short (32 bits, big endian)

class MCIntNode : public MCNode {
public:
	MCIntNode() { nodeType = TAG_INT; }
	~MCIntNode() {}
	
	static MCIntNode	*Make(char *name,int32 value);
	virtual void		WriteNode(FILE *file) override;

	int32 GetValue() { return data; }
	void SetValue(int32 value) { data = value; }
	
	MCIntNode(const MCIntNode &other) { nodeType = TAG_INT; data= other.data;nodeName=other.nodeName; fParentIsList=other.fParentIsList; }
	virtual MCNode		*Copy() override { return new MCIntNode(*this); }
protected:
	int32	data;	
};	

//TYPE: 4  NAME: TAG_Long
//Payload: A signed long (64 bits, big endian)

class MCLongNode : public MCNode {
public:
	MCLongNode() { nodeType = TAG_LONG; }
	~MCLongNode() {}
	
	static MCLongNode	*Make(char *name,int64_t value);
	virtual void		WriteNode(FILE *file) override;

	int64_t GetValue() { return data; }
	void SetValue(int64_t value) { data = value; }
	
	MCLongNode(const MCLongNode &other) { nodeType = TAG_LONG; data= other.data; nodeName=other.nodeName; fParentIsList=other.fParentIsList;}
	virtual MCNode		*Copy() override { return new MCLongNode(*this); }
protected:
	int64_t	data;
};	

//TYPE: 5  NAME: TAG_Float
//Payload: A floating point value (32 bits, big endian, IEEE 754-2008, binary32)

class MCFloatNode : public MCNode {
public:
	MCFloatNode() { nodeType = TAG_FLOAT; }
	~MCFloatNode() {}
	
	static MCFloatNode	*Make(char *name,float value);
	virtual void		WriteNode(FILE *file) override;

	float GetValue() { return data; }
	void SetValue(float value) { data = value; }

	MCFloatNode(const MCFloatNode &other) { nodeType = TAG_FLOAT; data= other.data; nodeName=other.nodeName; fParentIsList=other.fParentIsList;}
	virtual MCNode		*Copy() override { return new MCFloatNode(*this); }
protected:
	float	data;	
};	

//TYPE: 6  NAME: TAG_Double
//Payload: A floating point value (64 bits, big endian, IEEE 754-2008, binary64)
    
class MCDoubleNode : public MCNode {
public:
	MCDoubleNode() { nodeType = TAG_DOUBLE; }
	~MCDoubleNode() {}
	
	static MCDoubleNode	*Make(char *name,double value);
	virtual void		WriteNode(FILE *file) override;

	double GetValue() { return data; }
	void SetValue(double value) { data = value; }
	
	MCDoubleNode(const MCDoubleNode &other) { nodeType = TAG_DOUBLE; data= other.data; nodeName=other.nodeName; fParentIsList=other.fParentIsList;}
	virtual MCNode		*Copy() override { return new MCDoubleNode(*this); }
protected:
	double	data;	
};	

//TYPE: 7  NAME: TAG_Byte_Array
//Payload: TAG_Int length 
//            An array of bytes of unspecified format. The length of this array is <length> bytes

class MCByteArrayNode : public MCNode {
public:
	MCByteArrayNode() { nodeType = TAG_BYTE_ARRAY; data = 0; }
	~MCByteArrayNode() { if(data) delete []data; }

	static	MCByteArrayNode	*Make(char *name, unsigned char * value, long length);
	virtual void			WriteNode(FILE *file) override;
	
	unsigned char *GetValue() { return data; }
	long GetDataSize() { return dataSize; }
	void SetValue(unsigned char *value, long size);
	
	
	MCByteArrayNode(const MCByteArrayNode &other) { nodeType = TAG_BYTE_ARRAY; dataSize= other.dataSize; memcpy(data,other.data,dataSize); nodeName=other.nodeName; fParentIsList=other.fParentIsList;}
	virtual MCNode		*Copy() override { return new MCByteArrayNode(*this); }
protected:
	unsigned char *data;	
	long dataSize; 
};	

//TYPE: 8  NAME: TAG_String
//Payload: TAG_Short length 
//             An array of bytes defining a string in UTF-8 format. The length of this array is <length> bytes

class MCStringNode : public MCNode {
public:
	MCStringNode() { nodeType = TAG_STRING; }
	~MCStringNode() { }
	
	static MCStringNode	*Make(char *name,char *value);
	virtual void		WriteNode(FILE *file) override;

	size_t GetStringLength() { return data.length(); }
	std::string GetValue() { return data; }
	void SetValue(std::string value) { data = value; }
	
	MCStringNode(const MCStringNode &other) { nodeType = TAG_STRING; data= other.data; nodeName=other.nodeName; fParentIsList=other.fParentIsList;}
	virtual MCNode		*Copy() override { return new MCStringNode(*this); }
protected:
	std::string data;	
};	

//TYPE: 9  NAME: TAG_List
//Payload: TAG_Byte tagId
//             TAG_Int length
//             A sequential list of Tags (not Named Tags), of type <typeId>. The length of this array is <length> Tags
//    Notes:   All tags share the same type.
			
class MCListNode : public MCNode {
public:
	MCListNode() { nodeType = TAG_LIST; listType=TAG_INVALID; }
	~MCListNode() { for(size_t i=0;i<data.size();i++) delete data[i];}
	virtual void	WriteNode(FILE *file) override;

	MCNodeList &GetValue() { return data; }
	MCNodeMap &GetNodeMap() { return nodeMap; }
	size_t GetNodeCount() { return data.size(); }
	void SetValue(const std::vector<MCNode*>  &value);
	void SetListType(nbt_type type) { listType = type; }
	nbt_type GetListType() { return listType; }
	
	MCListNode(const MCListNode &other);
	virtual MCNode		*Copy() override { return new MCListNode(*this); }
protected:
	nbt_type				listType;
	MCNodeList				data;	
	MCNodeMap				nodeMap;
};	

//TYPE: 10 NAME: TAG_Compound
//Payload: A sequential list of Named Tags. This array keeps going until a TAG_End is found.
//             TAG_End end
//    Notes:   If there's a nested TAG_Compound within this tag, that one will also have a TAG_End, so simply reading until the next TAG_End will not work.
//             The names of the named tags have to be unique within each TAG_Compound
//             The order of the tags is not guaranteed.
             
class MCCompoundNode : public MCListNode {
public:
	MCCompoundNode() { nodeType = TAG_COMPOUND; }
	~MCCompoundNode() { }
	virtual void	WriteNode(FILE *file)override;
	
	
	MCCompoundNode(const MCCompoundNode &other);
	virtual MCNode		*Copy() override { return new MCCompoundNode(*this); }
};	
	
//TYPE: 11  NAME: TAG_Int_Array
//Payload: TAG_Int length 
//            An array of ints of unspecified format. The length of this array is <length> bytes

class MCIntArrayNode : public MCNode {
public:
	MCIntArrayNode() { nodeType = TAG_INT_ARRAY; data = 0; }
	~MCIntArrayNode() { if(data) delete []data; }

	static	MCIntArrayNode	*Make(char *name, int * value, long length);
	virtual void			WriteNode(FILE *file) override;
	
	int *GetValue() { return data; }
	long GetDataSize() { return dataSize/4; }
	void SetValue(int *value, long length);
	
	
	
	MCIntArrayNode(const MCIntArrayNode &other) { nodeType = TAG_INT_ARRAY; dataSize= other.dataSize; memcpy(data,other.data,dataSize); nodeName=other.nodeName; fParentIsList=other.fParentIsList;}
	virtual MCNode		*Copy() override { return new MCIntArrayNode(*this); }
protected:
	int *data;	
	long dataSize; 
};	


class MCLongArrayNode : public MCNode {
public:
    MCLongArrayNode() { nodeType = TAG_LONG_ARRAY; data = 0; }
    ~MCLongArrayNode() { if(data) delete []data; }

    static    MCLongArrayNode    *Make(char *name, int64 * value, long length);
    virtual void            WriteNode(FILE *file) override;
    
    int64 *GetValue() { return data; }
    long GetDataSize() { return dataSize/8; }
    void SetValue(int64 *value, long length);
    
    
    
    MCLongArrayNode(const MCLongArrayNode &other) { nodeType = TAG_LONG_ARRAY; dataSize= other.dataSize; memcpy(data,other.data,dataSize); nodeName=other.nodeName; fParentIsList=other.fParentIsList;}
    virtual MCNode        *Copy() override { return new MCLongArrayNode(*this); }
protected:
    int64 *data;
    long dataSize;
};

class MCSlot {
public:
	MCSlot(std::string blockID, int slot, int count) {  fBlockName = blockID; fSlot = slot; fCount=count;}
	~MCSlot() {}
	std::string fBlockName;
	int fSlot;
	int fCount;
	
};
class MCTileEntity {
    public:
        MCTileEntity() {}
		MCTileEntity(MCNodeMap &entityNodeMap);
        ~MCTileEntity() {}
    
    std::string             entityID;
    int                     x,y,z;
	std::string				nameForSorting;
};

typedef std::map<std::string, MCTileEntity *> MCTileEntityMap;
typedef std::vector<MCTileEntity *> MCTileEntityList;

class MCSign : public MCTileEntity {
    public:
        MCSign(MCSign &other);
        MCSign() {}
		MCSign(MCNodeMap &entityNodeMap);
        ~MCSign() {}
    
    std::string             text[4];
    std::string             villageName;
};

class MCChest : public MCTileEntity {
    public:
        MCChest(MCChest &other);
		MCChest(MCNodeMap &entityNodeMap);
        MCChest() {}
        ~MCChest() {}
    
    std::vector<MCSlot> contents;
    std::string             villageName;
	
};

class MCVillageInfo : public MCTileEntity {
public:
    MCVillageInfo(MCVillageInfo &other);
    MCVillageInfo(MCNodeMap &entityNodeMap);
    MCVillageInfo() {
        x = y = z = 0;
        entityID = "";
        nameForSorting = "";

        bellX = bellY = bellZ = 0;
        minX = minZ = maxX = maxZ = 0;
        villagerCount = 0;
        ironGolemCount = 0;
        bellCount = 0;

        chestCount = 0;
        signCount = 0;
        totalChestItems = 0;
    }
    ~MCVillageInfo() {}

    int bellX;
    int bellY;
    int bellZ;

    int minX;
    int minZ;
    int maxX;
    int maxZ;

    int villagerCount;
    int ironGolemCount;
    int bellCount;

    
    int chestCount;
    int signCount;
    int totalChestItems;
    std::string extra;
    
    // Villagers by profession
    std::map<std::string, int> villagersByProfession;

    bool Contains2D(int x_i, int z_i) const
    {
        return x_i >= minX && x_i <= maxX && z_i >= minZ && z_i <= maxZ;
    }
    void AddVillager(const std::string &profession)
    {
        villagerCount++;
        villagersByProfession[profession]++;
    }

    void AddChest(int itemCount)
    {
        chestCount++;
        totalChestItems += itemCount;
    }

    void AddSign()
    {
        signCount++;
    }
};



class MCCommand : public MCTileEntity {
    public:
		MCCommand(std::string command);
		~MCCommand();
	
		MCNodeList	&GetNodeList();
		void		FreeNodeList();
		MCNodeList	fNodeList;
	
		std::string command;
		bool		trackOutput;
		std::string mode;
		bool		conditional;
		bool		automatic;
	
};

class MCStructure : public MCTileEntity {
    public:
        MCStructure(MCStructure &other);
		MCStructure(MCNodeMap &entityNodeMap);
		
		MCStructure(std::string structureName,int x_i, int y_i, int z_i,int width, int height, int length, int rotation);

        MCStructure() {}
        ~MCStructure() {FreeNodeList();}

		
		void		SetRotation(int rotation_i);


		std::string GetVariantKey();
		MCNodeList	&GetNodeList();
	
		std::string name;//: Name of the structure.

		std::string author;//: Author of the structure; only set to "?" for normal structures

 		std::string metadata;//: Custom data for the structure

		int			posX;//: X-position of the structure

 		int			posY;//: Y-position of the structure

 		int			posZ;//: Z-position of the structure

		int			sizeX;//: X-size of the structure, its length

		int			sizeY;//: Y-size of the structure, its height

		int			sizeZ;//: Z-size of the structure, its depth

  		std::string rotation;//: Rotation of the structure, one of "NONE", "CLOCKWISE_90", "CLOCKWISE_180", or "COUNTERCLOCKWISE_90"

  		std::string mirror;//: How the structure is mirrored, one of "NONE", "LEFT_RIGHT", or "FRONT_BACK"

  		std::string mode;//: The current mode of this structure block, one of "SAVE", "LOAD", "CORNER", or "DATA"

		char		ignoreEntities;//: 1 or 0 (true/false): Whether entities should be ignored in the structure
	
		//Not in the format docs
		float		integrity;
		char		powered;
		char		showair;
		char		showboundingbox;
		long		seed;
	
		void		FreeNodeList();
		MCNodeList	fNodeList;
	
 };

#ifdef __cplusplus
#ifndef restrict
#define restrict __restrict__
#endif
extern "C" {
#endif

void MCSwap2(void *v);
void MCSwap4(void *v);
void MCSwap8(void *v);

#ifdef __cplusplus
}
#endif

#endif

