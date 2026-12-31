#ifndef tamemH
#define tamemH

#include <dsound.h>
#include <ddraw.h>
#include <cstddef>	// offsetof, for the struct-layout static_asserts


struct _GAFFrame; 

#pragma pack(1)



enum PlayerType;
enum PlayerPropertyMask;
struct PlayerStruct;
struct PlayerInfoStruct;
struct UnitStruct;
struct SavedGameReader;	// the engine's HAPIBANK, a saved game being read or written: 0x4B4560, 0x4B48F0, 0x4B4800
struct UnitOrdersStruct;
struct WeaponStruct;
struct GameingState;
struct UnitDefStruct;
struct GafAnimStruct;
struct Model3DONode;
struct Model3DOFace;
struct Object3doStruct;
struct PrimitiveStruct;
struct PrimitiveInfoStruct;
struct ProjectileStruct;
struct FeatureDefStruct;
struct FXGafStruct;
struct FeatureStruct;
struct SortGridBucket;
struct WreckageInfoStruct;
struct DebrisStruct;
struct Unk1Struct;
struct Point3;
struct SmokeListNode;
struct ParticleSystemStruct;
struct SmokeListNode;
struct ParticleBase;
struct ParticleLayerStruct;
struct SmokeGraphics;
struct RadarPicStruct;
struct DSoundStruct;
struct _OFFSCREEN;
struct PlayerResourcesStruct;
struct _RaceSideData;
struct _Vertices;
struct _Shatte;
struct _TAProgramStruct;
struct _GUIInfo;
struct _GUIMEMSTRUCT;
struct _GUI1IDControl;
struct _GUI0IDControl;
struct _GUI2IDControl;
struct _GUI3_4IDControl;
struct _GUI5IDControl;
struct _GUI78IDControl;
struct _GUI6IDControl;
struct _GUI9IDControl;
struct _TAProgramStruct ;
struct _GAFSequence;
struct RadarUnit_ ;
struct _MOUSEEVENT ;
struct _Position_Dword  ;
struct _COBHandle;
struct MapStartPosStruct;

// A std::vector as the engine's compiler has it.
template <class T> struct EngineVector
{
	int unknown00;
	T* first;
	T* end;
	T* cap;
};

// A unit category, an entry of the sorted map at 0x51E6B0 (docs/engine-map/units.md, the
// unit-category map): 8 bytes, the stride of its lookup 0x488C50 (0x488C67..0x488C69).
struct UnitCategoryEntry
{
	const char* Name;                    // 0x00: the text of a refcounted string (_stricmp at 0x488C7E)
	unsigned* Mask;                      // 0x04: one bit a unit type by its row (0x488CB5)
};

struct Point3{
	int x;
	int y;
	int z;
};
typedef struct _Volume_Word
{
	unsigned short X;
	unsigned short Y;
	unsigned short Z;
}Volume_Word;

struct PlayerResourcesStruct
{
	float fCurrentEnergy;//here,  need to make sure, that float is 32 bit length
	float fEnergyProducton;
	float fEnergyExpense;
	float fCurrentMetal;
	float fMetalProduction ;
	float fMetalExpense  ;
	float fMaxEnergyStorage ;
	float fMaxMetalStorage ;
	double fTotalEnergyProduced ;
	double fTotalMetalProduced;
	double fTotalEnergyConsumed;
	double fTotalMetalConsumed ;
	double fEnergyWasted;
	double fMetalWasted;
	float fPlayerEnergyStorage ;
	float fPlayerMetalStorage ;
};

struct PlayerSharedResourcesStruct
{
	float fEnergyReceived;
	int field_4;
	int field_8;
	int field_c;
	int field_10;
	int field_14;
	float fMetalReceived;
	int field_1c;
	int field_20;
	int field_24;
};

struct PlayerStruct
{
	int PlayerActive;
	int DirectPlayID;
	int field_8;
	char PlayerNum;
	char field_D[3];
	int field_10;
	__int16 nPing;            // 0x14
	__int16 field_16;         // 0x16
	int LastUnitStateTick;    // 0x18: sender's GameTime from 0x2C (written by SendUnitStates @0x48b710 / ReceiveUnitStates @0x48b920)
	int LastMsgTimeStamp;     // 0x1C: written by Packet_Dispatcher on every received packet (IDA/Ghidra wrongly splits as dw+field_1E dw)
	char MultiLoadProgress;   // 0x20
	__int16 field_21;         // 0x21
	__int16 field_23;         // 0x23
	__int16 field_25;         // 0x25
	PlayerInfoStruct * PlayerInfo;
	char Name[30];
	char SecondName[30];
	UnitStruct * Units;
	UnitStruct * UnitsAry_End;
	__int16 UnitsIndex_Begin;
	__int16 UnitsIndex_End;
	char My_PlayerType;		// aka PlayerStruct.Controller.Controller
	int AiConfig;
	int SQUADS_p;             // 0x78: aka field_78 in Ghidra (PlayerControllerStruct.SQUADS_p)
	unsigned char * LOS_MEMORY_p;
	int LOS_Tilewidth;
	int LOS_Tileheight;
	int LOS_bitsNum;
	PlayerResourcesStruct PlayerRes;
	float ShareMetal;
	float ShareEnergy;
	PlayerSharedResourcesStruct* resourcesShared;
	int UpdateTime;
	int WinLoseTime;
	int DisplayTimer;
	__int16 Kills;
	__int16 Losses;
	int field_8D;             // PS+0x100 / Controller+0x8D
	__int16 Kills_Last;       // PS+0x104 / Controller+0x91
	__int16 Losses_Last;      // PS+0x106 / Controller+0x93
	char AllyFlagAry[10];
	char field_112;
	char field_113;
	char field_114[21];
	char field_129;
	char field_12A[21];
	char AllyTeam;
	int WholeUnitsCounters;
	__int16 UnitsNumber;
	char PlayerAryIndex;
	char mapStartPos;
	char cPlayerScoreboard;   // 0x148: aka field_148; named cPlayerScoreboard in IDA/Ghidra
	__int16 AddPlayerStorage_word;
};

struct WeaponStruct {
  char WeaponName[0x20];
  char WeaponDescription[0x40];
  int FireCallback;                // 0x60: the function that fires the weapon, one of four (0x49D580, 0x49D9C0, 0x49DB70, 0x49DD60)
  int pDamageArray;                // 0x64
  // 0x68: the divisor in UNITS_FireProjectile_Ballistic @0049CE6A. It is ZERO
  // for WeaponsTypedefArray[0], the "no weapon" entry that an unarmed unit's
  // UnitWeapons[n].p_Weapon points at -- which is how a unit-identity
  // divergence turns into an integer divide by zero. See UnitIdentity.cpp.
  unsigned int weaponvelocity;     // 0x68
  unsigned int startvelocity;      // 0x6C
  unsigned int weaponacceleration; // 0x70
  int ModelDebris;                 // 0x74
  GafAnimStruct *LandExplodeAsGFX;
  GafAnimStruct *WaterExplodeAsGFX;
  char ModelName[0x40];            // 0x80: the file of the model at ModelDebris; empty when shared (0x42F340)
  float energypershot;             // 0xC0: what a shot costs. AutoAim wants the owner to hold as much (0x49E3F9) and pays it through 0x4012A0
  float metalpershot;              // 0xC4: the same for metal (0x49E40C)
  float minbarrelangle;            // 0xC8: in radians (stored at 0x42E738); the lob solver 0x49A890's last argument
  char data4b[8];
  short Damage; //d4
  short AOE;
  float EdgeEffectivnes;
  short Range;
  short data5;
  unsigned int coverage;
  unsigned short reloadtime;       // 0xE4: in ticks
  union {
    unsigned short weapontimer;    // 0xE6: in ticks (0x42E5D8)
    unsigned short Lifetime;       // 0xE6: the same field
  };
  char data6[0x22];
  unsigned char ID;
  char data8[1];
  char RenderType;                 // 0x10C
  unsigned char Color1;            // 0x10D
  unsigned char Color2;            // 0x10E
  char data9_post[2];
  unsigned int WeaponTypeMask;     // 0x111
};  //0x115
static_assert(offsetof(WeaponStruct, ModelDebris)    == 0x74,  "WeaponStruct::ModelDebris moved");
static_assert(offsetof(WeaponStruct, Lifetime)       == 0xE6,  "WeaponStruct::Lifetime moved");
static_assert(offsetof(WeaponStruct, RenderType)     == 0x10C, "WeaponStruct::RenderType moved");
static_assert(offsetof(WeaponStruct, Color1)         == 0x10D, "WeaponStruct::Color1 moved");
static_assert(offsetof(WeaponStruct, Color2)         == 0x10E, "WeaponStruct::Color2 moved");
static_assert(offsetof(WeaponStruct, WeaponTypeMask) == 0x111, "WeaponStruct::WeaponTypeMask moved");
static_assert(sizeof(WeaponStruct)                   == 0x115, "WeaponStruct size changed");

struct ExplosionStruct{
	DebrisStruct *Debris;
	short Frame;
	char data2[6];
	FXGafStruct *FXGaf;
	char data3[12];
	int XPos;
	int ZPos;
	int YPos;
	char data4[36];
	short XTurn; //0x4c
	short ZTurn;
	short YTurn;
	char data5[2];
};//0x54

struct DebrisStruct{
	char data1[0x24];
	Point3 *Vertices;
	Unk1Struct *Unk;
	char data2[8];
};//0x34

struct Unk1Struct{
	char data1[0x18];
	FXGafStruct *Texture;
	char data2[0x4];
};//0x20

struct FXGafStruct{
	short Frames;
	char data1[6];
	char Name[0x20];
	int FramePointers[1];
};

struct DSoundStruct{
	char data1[0x24];
	LPDIRECTSOUND Directsound;
	LPDIRECTSOUNDBUFFER DirectsoundBuffer;
	char data2[0xC];
	LPDIRECTSOUNDBUFFER DirectsoundBuffer2;
};

struct StartPositionsStruct
{
	int isActive[10];
	int field_28;
	int positions[10];
};

typedef void(__stdcall* InternalCommandFunctionPtr)(char* argv[]);
enum InternalCommandRunLevel
{
	CMD_LEVEL_NULL = 0,
	CMD_LEVEL_NORMAL = 1,
	CMD_LEVEL_CHEATING = 2,
	CMD_LEVEL_DEBUG = 4
};

struct InternalCommandTableEntryStruct
{
	const char* name;
	InternalCommandFunctionPtr function;
	InternalCommandRunLevel runLevel;
};

typedef struct _GUIInfo
{
	int field_0;
	int commongui_GAF;
	char field_8[16];
	_GUIMEMSTRUCT * TheActive_GUIMEM;
	int Cursor_0;
	int Cursor_1;
	int Cursor_2;
	int field_28;
	int Cursor_3;
	__int16 field_30;
	__int16 field_32;
	int field_34;
	int field_38;
	char field_3C[24];
	int field_54;
	int field_58;
	int field_5C;
	int UIChange_f;  // index into TheActive_GUIMEM->ControlsAry that was fiddled, or -1
	// The gadget holding the GUI's input, or -1: the gadget the mouse handler captures (its store
	// at 0x4AA3CE; 0x4AA67B, 0x4AA7A9 and 0x4A9673 release it), and the text field being edited,
	// which 0x49FC50 sets beside EditCaret.
	int PressedGadgetIndex;
	int HoveredGadgetIndex;  // the gadget under the pointer, or -1 (the unit information bar's read: 0x46ABA3)
	int field_6C;
	int field_70;
	int EditCaret;   // the edited field's caret, a character offset (0x49FCD5, 0x4A0AB6, 0x4AB6E3)
	int SliderThumbDragging;
	char field_7C[0x36];
	unsigned char MenuPalette[0x400];    // 0xB2: the menus' palette, 256 RGBX (copied in at 0x4AC7DE)
	char field_4B2[0x400];               // 0x4B2..0x8B2
	union {
		unsigned char RadarObjecColor[16];
		unsigned char WeaponColorLut[256]; // 0x8B2..0x9B2 (TAdynmem + 0xDCB..0xECB): palette lookup table used by weapon/laser/radar draws
	};
	char field_9B2[4]; // 0x9B2..0x9B6
	char BuildMenuDirectory[256]; // 0x9B6: native per-mod GUI path
	char field_AB6[532]; // 0xAB6..0xCCA
	int GUIUpdated_b;
}GUIInfo;
// One GAF file TA has loaded from anims\ for its units: the name without its extension, and the file.
struct GafBank
{
	char name[0x40];
	void* data;
};

typedef struct _RaceSideData
{
	char name[30];
	char nameprefix[4];
	char commanderUnitName[32];
	RECT Logo_rect;
	RECT Energy_rect;
	RECT EnergyNum_rect;
	RECT METALBAR_rect;
	RECT METALNUM_rect;
	RECT TOTALUNITS_rect;
	RECT TOTALTIME_rect;
	RECT ENERGYMAX_rect;
	RECT METALMAX_rect;
	RECT ENERGY0_rect;
	RECT METAL0_rect;
	RECT ENERGYPRODUCED;
	RECT ENERGYCONSUMED;
	RECT METALPRODUCED;
	RECT METALCONSUMED;
	RECT LOGO2;
	RECT UNITNAME;
	RECT DAMAGEBAR;
	RECT UNITENERGYMAKE;
	RECT UNITENERGYUSE;
	RECT UNITMETALMAKE;
	RECT UNITMETALUSE;
	RECT MISSIONTEXT;
	RECT UNITNAME2;
	RECT field_1C2;
	RECT NAME;
	RECT DESCRIPTION;
	RECT RELOAD_RaceID;
	char field_202[32];
	int energycolor;
	int metalcolor;
	unsigned int  RaceAryIndex ;
	unsigned int  Font_File ;
}RaceSideData, *PRaceSideData;

typedef struct _Position_Dword  
{
	unsigned short x_;
	unsigned short X;
	unsigned short z_;
	unsigned short Z;
	unsigned short y_;
	unsigned short Y;
} Position_Dword ;
//settimer 4fb368

// A row of the multiplayer browser's list of games, filled at 0x4C9C50 and shown at 0x441460. The
// block at main+0x2AA7 holds 20 (0x690 bytes, allocated at 0x443CF7).
struct GameListRow {
	int data0;
	unsigned User[4];			// 0x04		DPSESSIONDESC2.dwUser1..4
	unsigned MaxPlayers;		// 0x14
	char Name[0x20];			// 0x18		16 characters of name, then the map's
	GUID Instance;				// 0x38
	int data48;
	int PlayerInfoSize;			// 0x4C		0xB9
	void* PlayerInfo;			// 0x50
};

struct HAPINETStruct {
	char data0[1205];			// 0x0000
	unsigned fromDpid;			// 0x04b5
	unsigned toDpid;			// 0x04b9
	GameListRow* GameList;		// 0x04bd
	char data4c1[4];			// 0x04c1
	void* directPlayInterface;	// 0x04c5
	char data4c9[0x20];			// 0x04c9
	int GameCount;				// 0x04e9	rows in GameList
};

struct SkirmishInfo
{
	char data0[268];
	unsigned mapping;
	unsigned lineOfSight;
	unsigned lineOfSightType;
	char location[260];
	char field_21c[16];
};

// 3DO model node — root and child pieces of a unit's 3D model. Verified
// against Ghidra (Model3DONode, 0x40 bytes). pVertexArray points at a
// flat int triple array (x, y, z, x, y, z, ...) in 16.16 fixed-point.
struct Model3DOFace
{
	int             pColorTable;
	int             VertexCount;
	int             pTextureName;
	unsigned short* pVertexIndices;
	int             TexState_a;          // GAFSpriteState (12 bytes total)
	int             TexState_b;
	int             TexState_c;
	int             flags;
};

struct Model3DONode
{
	int            field_0;
	int            VertexCount;
	int            FaceCount;
	int            MarkedFaceIdx;
	int            OffsetX;
	int            OffsetY;
	int            OffsetZ;
	const char*    pNameStr;
	void*          pTextureGAF;
	int*           pVertexArray;
	Model3DOFace*  pFaceArray;
	Model3DONode*  pSibling;
	Model3DONode*  pChild;
	int            scriptNo;
	int            unknown1_38;
	int            unknown2_3c;
};

struct CompositeBitmap
{
	unsigned char header[0x10];
	unsigned char* color;                // 0x10: color plane
	unsigned char* depth;                // 0x14: contiguous depth plane
};

struct ModelDrawContext
{
	DWORD CacheSize;                     // 0x00: the bytes of the sprite cache's arena (0x4379DD, from 0x42D473)
	unsigned char cache[0xC];            // 0x04: the rest of the arena's header (its block at 0x4379DA)
	CompositeBitmap* scratch;            // 0x10: composite scratch planes
};

struct TopResourceBarCache
{
	char  PlayerAryIndex;
	float fCurrentEnergy;
	float fEnergyProduction;
	float fEnergyExpense;
	float fCurrentMetal;
	float fMetalProduction;
	float fMetalExpense;
	float fMaxEnergyStorage;
	float fMaxMetalStorage;
};

// A download\*.tdf entry puts its unit on button `button` of build page `menu - 1` of its builder.
// 0x42DCF0 reads them into records of five.
#pragma pack(push, 1)
struct DownloadEntry
{
	unsigned short builder;           // the builder's type
	unsigned char menu, button;
	char unit[32];
	unsigned char rest;
};
struct DownloadRecord
{
	int count;                        // the entries read; the loader has no cap (0x42DE12), so a file with more than 5 overruns
	DownloadEntry entries[5];
};
#pragma pack(pop)
static_assert(sizeof(DownloadEntry) == 0x25 && sizeof(DownloadRecord) == 0xBD, "0x42DCF0's download records");

// TAdynmemStruct::DesktopGUIState
enum DesktopGUIStateMask
{
	DesktopGUI_ShowPageAgain = 0x10,  // the panel shows its unit's page again
};

struct TAdynmemStruct{
	char data1[12];				// 0x0000
	_TAProgramStruct * TAProgramStruct_Ptr;	// 0x000c
	DSoundStruct *DSound;		// 0x0010
	HAPINETStruct hapinet;		// 0x0014	..	0x0501
	char data2b[0x18];			// 0x0501   ..  0x0519
	_GUIInfo desktopGUI;		// 0x0519
	char data3[0x97C];
	PlayerStruct Players[10];	//0x1B63 , end at 0x2851
	char data4[331];			// 0x2851
	unsigned int data5;			// 0x299c
	SkirmishInfo* skirmishInfo;	// 0x29a0
	char data6[0x2c];			// 0x29a4
	StartPositionsStruct startPositions;// 0x29d0		// populated during multiplayer load
	char data6b[0x0c];				// 0x2a24
	void* RestrictUnitList;			// 0x2a30
	unsigned int PacketBufferSize;	// 0x2a34
	char* PacketBuffer_p;
	unsigned short PlayerCounters;
	unsigned int ChatTextIndex;
	char LocalHumanPlayer_PlayerID;
	char LOS_Sight_PlayerID;
	char WorkStatusMask ;// 02A44 
	char data7[0x231];  
	POINT CurtMousePostion;//0x2C76: the mouse record the game acts on, a MOUSEEVENT, which IdleTick copies here (0x4999C4)
	unsigned int MouseKeys;		//0x2C7E: its fwKeys
	unsigned int MousePressTime;	//0x2C82: its PressTime_sec
	unsigned int MouseMessage;	//0x2C86: its Msg, the WM_
	unsigned int MouseDblClick;	//0x2C8A: its DblClick
	short BuildPosX; //0x2C8E
	short BuildPosY;
	unsigned int CircleSelect_Pos1TAx;
	unsigned int CircleSelect_Pos1TAz;
	unsigned int CircleSelect_Pos1TAy;
	unsigned int CircleSelect_Pos2TAx;
	unsigned int CircleSelect_Pos2TAz;
	unsigned int CircleSelect_Pos2TAy;


	_Position_Dword  MouseMapPos; // 0x02CAA


	char data10[4];
	unsigned short MouseOverUnit; 
	unsigned short MouseOverFeature ;
	unsigned char CurrentCursora_Index;
	unsigned char field_2CBF;
	unsigned char field_2CC0;
	unsigned short field_2CC1;
	unsigned char PrepareOrder_Type;

	short BuildUnitID;  //0x2CC4,  unitindex for selected BeginUnitsArray_p  to build
	char BuildSpotState; //0x40 set = OK_TO_BUILD (green); cleared = blocked (red)
	char data12[0x2C];

	WeaponStruct Weapons[256];  //0x2CF3  size=0x11500	weapon types definitions
	//char data7[4];
	int NumProjectiles;
	ProjectileStruct *Projectiles;    //0x141F7
	// TNTMemStruct (0x141fb..0x1428f, size 0x94): Pass-A/B unit draw-row bucket table
	UnitStruct **DrawRowBuckets_p;    //0x141fb = 0x141fb + 0x00
	UnitStruct ***DrawRowWritePtrs_p; //0x141ff = 0x141fb + 0x04
	unsigned short *DrawRowCounts_p;  //0x14203 = 0x141fb + 0x08
	void *Pathfinder_p;               //0x14207: the pathfinder object, stored by the per-game init's caller (0x44F6BE)
	WreckageInfoStruct *WreckageInfo; //0x1420B = 0x141fb + 0x10
	unsigned int Feature_Unit;
	char data14[0x10];
	int  MapWidth ;
	int  MapHeight;

	int MapSizeX;
	int MapSizeY;
	int FeatureMapSizeX;              //0x14233 = 0x141fb + 0x38
	int FeatureMapSizeY;              //0x14237 = 0x141fb + 0x3c
	char data15_pre[0x10];
	int DrawRowWidth;                 //0x1424b
	int DrawRows;                     //0x1424f
	int NumFeatureDefs;               //0x14253 = 0x141fb + 0x58
	int field_5c;                     //0x14257 = 0x141fb + 0x5c
	int MinWindSpeed;                 //0x1425b = 0x141fb + 0x60
	int MaxWindSpeed;                 //0x1425f = 0x141fb + 0x64
	int Gravity;                      //0x14263 = 0x141fb + 0x68
	float TidalStrength;                //0x14267 = 0x141fb + 0x6c
	char data16[0x04];
	FeatureDefStruct *FeatureDef;     //0x1426F = 0x141fb + 0x74
	unsigned short * MAPPED_MEMORY_p;
	unsigned int LastZPos;
	unsigned short * MinimapMEMORY_p;
	unsigned char SeaLevel ;
	unsigned char mapDebugMode;       // 0x14280 = 0x141fb + 0x85;  render debug info.  values 0 to 4
	unsigned short LosType;           // 0x14281 = 0x141fb + 0x86
	unsigned int TILE_SET;
	FeatureStruct *FeatureMap;        // 0x14287 = 0x141fb + 0x8c
	char data20a[0x04];               // 0x1428B  TNTMemStruct ends in here near beginning
	unsigned char* LOS_GridBuf_p;     // 0x1428F
	int LOS_GridCols;                 // 0x14293
	int LOS_GridRows;                 // 0x14297
	int LOS_GridBucketCount;          // 0x1429B
	// Unit spatial hash, one bucket per 128x128 world units (pos >> 23). Walked by
	// CallbackForUnitsInDistance @0x47e890 for radar/sensor and proximity queries.
	SortGridBucket* SortGridBuckets_p;// 0x1429F
	int SortGridCols;                 // 0x142A3
	int SortGridRows;                 // 0x142A7
	int SortGridBucketCount;          // 0x142AB
	int SortGridMapW_fx;              // 0x142AF
	int SortGridMapH_fx;              // 0x142B3
	// 0x142B7: where UNITS_RebuildFootPrint @0x47cc30 parks any unit whose footprint does not
	// fit inside the map. Not in SortGridBuckets_p, so no area query visits it, and such units
	// stamp no map tile -- see OFFMAP_AIRCRAFT.md.
	SortGridBucket* OffMapBucket_p;   // 0x142B7
	tagRECT MinimapClickRect;         // 0x142BB: where a click means a place on the map (0x498DA9)
	tagRECT MinimapRect;//0x142CB
	RadarPicStruct *RadarFinal; //0x142DB
	RadarPicStruct *RadarMapped;  //0x142DF
	RadarPicStruct *RadarPicture;  //0x142E3
	char data21[4];
	short RadarPicSizeX;  //0x142EB
	short RadarPicSizeY;  //0x142ED
	char data22[2];
	char AntiWeaponDotte_b;
	char field_142F2;
	UnitStruct * CameraToUnit;//0x142F3 //used in drawcircle funktion
	void * CameraToProjectile;//0x142F7
	char data23_post[0x24];
	int EyeBallMapXPos;	//0x1431f
	int EyeBallMapYPos;   //0x14323
	int MapXScrollingTo; //0x14327
	int MapYScrollingTo; //0x1432B
	char data24_pre[0x1C];
	short CameraHold;    //0x1434B (2-byte countdown; +0x1434D is scroll speed)
	char data24_post[4];
	unsigned short UnitArraySlots; //0x14351: the unit array's slot count, stored at 0x4854EF
	unsigned int  UnitsCounter;
	UnitStruct *BeginUnitsArray_p ;//UnitStruct *
	UnitStruct *EndOfUnitsArray_p; //0x1435B UnitStruct *
	short int *HotUnits;//0x1435F
	RadarUnit_ * RadarUnits;
	int NumHotUnits; //0x14367
	int NumHotRadarUnits;
	char data25_pre[0x8];                // 0x1436F-0x14376
	Model3DONode** MODEL_PTRS;           // 0x14377: indexed by UnitINFOID
	ModelDrawContext* ModelMapBuffer;    // 0x1437B: renderer sprite-cache arena / draw context
	char data25_post_pre[4];             // 0x1437F-0x14382
	void* ModelCorners;                  // 0x14383
	char data25_post_tail[8];            // 0x14387-0x1438E
	unsigned int UNITINFOCount;
	unsigned int UNITINFOCount_SignificantBitsCount;
	unsigned int LoadedUNITINFOs;
	UnitDefStruct *UnitDef;  //0x1439b 
	char data26_pre_a[8];
	unsigned int WorldPalette[256];      // 0x143A7
	char data26_pre_b[4];
	int GafBankCount;                    // 0x147AB: the GAF files TA has loaded for its units (anims\)
	struct GafBank* GafBanks;            // 0x147AF
	char data26_pre_c[8];
	_GAFSequence * PlasmaGafSeqs[5];     // 0x147BB
	_GAFSequence * SmokeGrayGaf;         // 0x147CF
	_GAFSequence * SmokeDarkGaf;         // 0x147D3
	char data26_post[8];
	_GAFSequence * radlogo; //0147DF
	_GAFSequence * radlogohigh;
	_GAFSequence * nuclogo ;//00147E7
	char data26__pre[8];
	_GAFSequence * FlareFireGaf;         // 0x147F3
	char data26__mid[0x18];
	_GAFSequence * ProjectileShadowGaf;  // 0x1480F
	char data26__post[8];
	_GAFSequence * igpaused;
	// The pictures of each side's bars, loaded at 0x429F2B for the five of RaceSideDataAry.
	_GAFSequence * SideTopPictures[5];		//0x1481F
	_GAFSequence * SidePanelPictures[5];	//0x14833
	_GAFSequence * SideBottomPictures[5];	//0x14847
	char data26_[0x24];
	_GAFSequence * cursor_ary [0x15];//0x1487F
	_GAFSequence * pathicon;		//0x148d3

	//char data27[0x44];				//0x148d7
	void* logos_GAF;					//0x148d7: textures\logos.gaf as loaded (0x4318F4)
	_GAFSequence* _32xLogos;			//0x148db
	char data27b[0x3c];					//0x148df

	// Stock explosion storage. EngineLimits relocates the live count and array;
	// these fields are not maintained while the expansion is installed.
	int NumExplosions; //0x1491B
	//char data9[0x6270];
	ExplosionStruct Explosions[300]; //0x1491F
	LPVOID CalcedExplosion; //0x1AB8F
	char data29_pre[8];                     //0x1AB93
	void* LensGaf;                          //0x1AB9B
	char data29_mid[0x18E70];               //0x1AB9F
	unsigned int  GuiSoundCount;			//0x33A0F: the sounds of allsound.tdf in use, 256 at most (0x4294F0)
	void* GuiSounds[256];					//0x33A13
	char data29b[0x4000];					//0x33E13
	void* SoundCategories;					//0x37e13: gamedata\sound.tdf's, 0x160 bytes each
	unsigned int SoundCategoryCount;		//0x37e17
	char data29c[4];						//0x37e1b
	unsigned int  ScreenWidth;				//0x37e1f
	unsigned int  ScreenHeight ;			//0x37e23

	RECT GameSreen_Rect;					//0x37E27
	unsigned int  GameScreenWidth;			//0x37e37
	unsigned int  GameScreenHeight;			//0x37e3b
	TopResourceBarCache TopResBar;			//0x37e3f: cached native top resource HUD values (FUN_00468cf0)
	char data30[0x3c];						//0x37e60
	unsigned short ShowRangeUnitIndex;		//0x37e9c
	unsigned short  field_37E9E;			//0x37e9e
	char CurtUnitGUIName[0x1e];				//0x37ea0
	unsigned short  DesktopGUIState;		//0x37ebe

	unsigned short field_37EC0;
	unsigned short field_37EC2;
	unsigned int  WindSpeedGameTicksNextUpdate;// 0x37ec4
	unsigned int  WindSpeedHardLimit;		//0x37ec8
	unsigned int  field_37ECC;
	unsigned int  field_37ED0;
	unsigned int  field_37ED4;
	short int WindDirection;				//0x37ed8
	unsigned int WindSpeed;					//0x37eda
	float WindSpeedFractionOfLimit;			//0x37ede
	char field_37edc[4];					//0x37ee2
	unsigned short PlayerUnitsNumber_Skim ; //0x37ee6
	unsigned short field_37EE8;
	unsigned short ActualUnitLimit ;		//0x37eea
	unsigned short MaxUnitNumberPerPlayer ;	//0x37eec
	unsigned int  Difficulty;				//0x37eee
	unsigned int  side;						//0x37ef2
	// 0x37ef6: live "Commander Dies" game option. 0 = "Game continues after
	// Commander is destroyed", non-zero = "Game ends when commander is
	// destroyed". Read by UNITS_Send_UnitDeath_P0C (0x004864b0) to decide
	// whether a commander death triggers UNITS_KillAllForPlayer.
	unsigned int  ActiveCommanderDeath;		//0x37ef6

	int InterfaceType;						//0x37efa

	//char data31[0x31];					//0x37efe
	char data37efe[8];						//0x37efe
	char GameOptionMask;					//0x37f06		DrawScoreBoard:0x80
	char data37f07[0x14];					//0x37f07
	unsigned int DesiredWidth;				//0x37f1b: the display mode asked for
	unsigned int DesiredHeight;				//0x37f1f
	char data37f23[12];

	unsigned short SoftwareDebugMode;		//0x37f2f
	unsigned int  NetworkDropoutTimeoutSec;  // dropout timeout seconds; default 30, range [30,300], set via -T cmd-line flag
	unsigned int  Senderror;
	unsigned int  RaceCounter;
	RaceSideData RaceSideDataAry[5];
	unsigned int  RandNum_ ;
	unsigned int  DeltaTime;       // 0x38A3B: simulation ticks to execute this frame (0..5), computed by ApplyDeltaTime, consumed by InGameAsynchronousThread
	unsigned int  scrollLen_buf;   // 0x38A3F: raw elapsed time (current - previous GameRunSec())
	unsigned int  field_38A43;     // 0x38A43: fractional tick accumulator (used as float)

	int GameTime; //0x38A47
	short int GameSpeed;
	short int GameSpeed_Init;
	short int field_38A4F;
	unsigned char IsGamePaused; // 0x38A51: low byte of engine pause/throttle flag word (bit 0 = paused, bit 1 = lag catchup, bit 2 = GameSpeed < GameSpeed_Init)
	unsigned char field_38A52;

	char  Image_Output_Dir[256];  // 0x38a47+c= TA截图目录的字符串，即TA目录+当前用户名 
	char  Movie_Shot_Output_Dir[256];
	// data_33 originally spanned 0x38C53..0x391BF (0x56C bytes). Split it to expose
	// finishedgame_state at 0x39057 (a dword UI state machine driven by the result-screen
	// lifecycle: 0=ongoing, non-zero=engine has formally ended the game) and
	// ScoreDisplay_WinFlag at 0x391AF (read by EndMission_ShowResultScreen for the
	// post-game results panel: non-zero = VICTORY, zero = DEFEAT/draw).
	char data_33_pre[0x118];          // 0x38C53..0x38D6B
	SavedGameReader *SavedGame;       // 0x38D6B: the saved game being loaded, NULL without one (0x497AEF)
	char data_33_pre_a[0x1];          // 0x38D6F..0x38D70
	unsigned char LoadProgress;       // 0x38D70: the map load's share of the loading bar. The engine's own
	                                  // store is mov [eax+0x38D70],bl at 0x4296C5, writing 9..90 in nines;
	                                  // 0x483DB8 puts 100 there when the load is done. It is one of six
	                                  // stage bytes at 0x38D6F..0x38D74 (hence data_33_stages) that 0x456DE0
	                                  // averages into packet 0x2A, landing in PlayerStruct::MultiLoadProgress.
	char data_33_stages[0x4];         // 0x38D71..0x38D75
	unsigned short LoadFlags;         // 0x38D75: 0 in play (zeroed at 0x498480), non-zero while a game loads
	ParticleLayerStruct *ParticleLayers; // 0x38D77: the ten particle layers the walker at 0x471EB0 ticks
	char data_33_pre_b[0x2DC];        // 0x38D7B..0x39057
	unsigned int finishedgame_state;  // 0x39057..0x3905B
	char data_33_post_a[0x154];       // 0x3905B..0x391AF
	unsigned int ScoreDisplay_WinFlag;// 0x391AF..0x391B3
	char data_33_post_b[0x0C];        // 0x391B3..0x391BF
	unsigned int  Showranges;
	unsigned int  bps;
	unsigned int  DownloadRecordCount;     // 0x391C7
	DownloadRecord* DownloadRecords;       // 0x391CB
	char MissionResults[25];  //0x391CF: 'W', 'L' or 'U' for each mission of a campaign (0x41DC97)
	char field_391E8;
	GameingState *GameingState_Ptr; //0x391E9
	void *LevelObjective; //0x391ED: the level's objective (its +0x88 dword arms the end tests)
	int State_GUI_CallBack;//0x0391F1
	LPVOID GUI_CallBack;
	void* COMIXFontHandle;
	void* smalFontHandle;
	RECT field_39201     ;
	int DPLAY_CONNECTION_INFO;
	int field_39215    ;
	int SingleCommanderDeath;
	int SingleMapping  ;
	int SingleLineOfSight;
	int SingleLOSType_ ;
	int MultiCommanderDeath;
	int MultiMapping   ;
	int MultiLineOfSight;
	int LOSTypeOptions ;
	short victoryCountdown;	// 0x39239: 4-tick stability countdown for victory/defeat declaration.
							// Initialised to 4 by Game_PlayerPerTickUpdate (0x464F80) when
							// IsEnemyAnnihilated_Check (0x490080) first returns 1; decremented
							// once per 30-tick UpdateTime cycle; verdict bits in GameStateMask
							// are committed only when this drops below 0. Engine-side
							// draw-detection stability window — analogous to GameMonitor2's
							// m_drawGameTicks in gpgnet4ta. Was named "NetStateMask0" before.
	short GameStateMask;	// 0x3923B: & 0x0020 victory, & 0x0040 defeat (set after victoryCountdown<0)
							// Display logic at 0x46A174 reads these to draw VICTORY / DEFEAT sprites.
							// Bits 0x04, 0x10 are intermediate flags during victory evaluation.
							// Bit 0x02 is the debug mode (GameState_Debug).

};

struct WreckageInfoStruct{
	int unk1;
	LPVOID unk2;
	int XPos;
	int ZPos;
	int YPos;
	char data1[0xC];
	short ZTurn;
	short XTurn;
	short YTurn;
	char data2[0xA];
};

// Engine spatial-hash bucket (Ghidra: SortGridBucket): one per 128x128 world units of
// SortGridBuckets_p, plus OffMapBucket_p. The list head at +0x06 is confirmed, and the byte at +0x01
// by one reader; the rest of the first six bytes are unidentified (the IDA names for them matched no
// observed use).
struct SortGridBucket {
	unsigned char unk_00;			// 0x00
	unsigned char CruiseBase;		// 0x01: what an aircraft's cruisealt counts from over land, far from its goal (0x490763) [INFERRED: the cell's height]
	unsigned int  unk_02_dw;		// 0x02
	UnitStruct*   pUnitListHead;	// 0x06: chained through UnitStruct::pNextUnitInSortBucket
};									// 0x0A

struct FeatureStruct{
	// 0x00 (Ghidra: TileStateEntry.occupyingUnitIdx) — the ONE grounded mobile unit or
	// building occupying this tile. Index into TAdynmemStruct::BeginUnitsArray_p.
	unsigned short occupyingUnitNumber;
	// 0x02 (Ghidra: TileStateEntry.buildGridOccupant) — the ONE **airborne** unit on this
	// tile. Formerly named "deadspace" here, which is wrong.
	//
	// CAREFUL: TWO functions stamp this slot, and older notes here conflated them under
	// one name ("Unit_UpdateYardmap" / "UNITS_RebuildFootPrint" @0047c790). They are
	// distinct, they carry byte-identical contest logic in DIFFERENT registers, and only
	// the second one is on the path a moving unit takes:
	//   * Unit_ClaimFootprintCells @0047c790 — RE-CLAIM. Entry-gated on UnitStateMask
	//     bit 27 ("displaced"). Reached from Unit_SetYardOpen and from the vacated-rect
	//     sweep Unit_ClearFootprintFromMap runs via vftable 0x004FD660.
	//   * Unit_LinkToSpatialGrid @0047cc30 — STAMP. Ungated, called every tick a unit
	//     moves (UnitMotion_ApplyDeltaAndRelink @0043DA41). THIS is where a flying unit
	//     puts itself in this slot.
	// Both stamp first-come-first-served over SizeFootX x SizeFootZ, and a later aircraft
	// does NOT evict the holder unless the incumbent belongs to a remote human — see
	// GridClaimTieBreak.h, which patches all six contest sites across the two functions.
	// One index, no list. Off-map units are not written here at all.
	// AreaOfEffectDamage @0049a120 reads only these two slots per tile, so at most one
	// aircraft per tile is reachable by any explosion — the basis of "bomber stacking";
	// see BOMBER_STACKING.md. Released by Unit_ClearMapTileOccupancy @0047d0e0.
	unsigned short airborneUnitNumber;
	unsigned char height;
	unsigned char maxHeight2x2;  // maximum height of 2x2 patch starting at this coordinate. TA bug gives unpredictable values on right-hand edge of map?
	unsigned char minHeight2x2;  // minimum height of 2x2 patch starting at this coordinate  TA bug gives unpredictable values on right-hand edge of map?
	unsigned char MetalValue;
	unsigned short FeatureDefIndex;
	unsigned char FeatureDefDy;  // if FeatureDefIndex is 0xfffe, offset in map coordinates to the real FeatureDefIndex
	unsigned char FeatureDefDx;  // if FeatureDefIndex is 0xfffe, offset in map coordinates to the real FeatureDefIndex
	unsigned char field_0c;      // bit 0: wreck record, bit 1: yard mark, bit 2: draw mark, bits 3..6: owner nibble (0..9 player, 10 neutral, 11 ProTA DrawPlayer11DT map feature)
}; //0xD

struct FeatureDefStruct {
	char Name[0x80];
	char Description[20];
	short FootprintX;
	short FootprintZ;
	int objects3d;
	short unknownField_9C;
	void* unknownField_9E;
	char unknownFieldA2[6];
	void* Anims;
	char* SeqName;
	char* SeqNameShad;
	char* BurnName2Sequence;
	char* SeqNameBurnsShad;
	char* SeqNameDie;
	char* SeqNameDieShad;
	char* SeqNameReclamate;
	char* SeqNameReclamateShad;
	short unknownField_CC;
	short unknownField_CE;
	int equals0;
	int unknownField_D4;
	int unknownField_D8;
	int unknownField_DC;
	int unknownField_E0;
	WeaponStruct* BurnWeapon;
	short SparkTime;
	short Damage;
	float Energy;
	float Metal;
	unsigned short FeatureDead; // 0xF4: the index of the def FeatureDead names
	char unknownField_F6[4];
	char Height;
	char SpreadChance;
	char Reproduce;
	char ReproduceArea;
	short FeatureMask;
	//char Data2[108];
}; //0x100

struct ProjectileStruct {
	WeaponStruct *Weapon;       // 0x00
	union {
		Position_Dword Pos;     // 0x04: where it is, three 16.16 dwords, moved as dwords by the shot's tick 0x49B720 (0x49BD12..0x49BD2D)
		struct {
			short int data0_1;  // their low words
			short int XPos;     // and high words, whole map pixels
			short int data0_2;
			short int ZPos;
			short int data0_3;
			short int YPos;
		};
	};
	int XPosStart;
	int ZPosStart;
	int YPosStart;
	int XSpeed;
	int ZSpeed;
	int YSpeed;
	char data1[12];
	unsigned short PitchTurn;   // 0x34
	short XTurn;                // 0x36
	short ZTurn;
	short YTurn;
	char data2a_pre[6];         // 0x3C
	int SpawnTick;              // 0x42
	int DeathTick;              // 0x46
	char data2a_post[4];        // 0x4A
	UnitStruct *TargetUnitPtr;  // 0x4E: the unit it was fired at, or 0
	UnitStruct *AttackerUnitPtr;// 0x52  set by engine in WEAPONS_ProjectileDamage
	char data2b_pre[8];         // 0x56
	unsigned short GroundHeight;// 0x5E
	short InactiveFlag;         // 0x60
	unsigned short MuzzlePiece; // 0x62: the piece the shot left from (stored at 0x49C833); a burst's later rounds leave from it (0x49B7D6)
	unsigned short FlameTurn;   // 0x64
	char myLos_PlayerID;        // 0x66
	short int field_67;

	struct {
		bool unk1 : 1;
		bool Inactive : 1;
		char unk2 : 6;
	} Inactive;
	char data3[1];
}; //0x6B
static_assert(sizeof(ProjectileStruct)                    == 0x6B, "ProjectileStruct size changed");
static_assert(offsetof(ProjectileStruct, XPosStart)       == 0x10, "ProjectileStruct::XPosStart moved");
static_assert(offsetof(ProjectileStruct, PitchTurn)       == 0x34, "ProjectileStruct::PitchTurn moved");
static_assert(offsetof(ProjectileStruct, SpawnTick)       == 0x42, "ProjectileStruct::SpawnTick moved");
static_assert(offsetof(ProjectileStruct, DeathTick)       == 0x46, "ProjectileStruct::DeathTick moved");
static_assert(offsetof(ProjectileStruct, AttackerUnitPtr) == 0x52, "ProjectileStruct::AttackerUnitPtr moved");
static_assert(offsetof(ProjectileStruct, GroundHeight)    == 0x5E, "ProjectileStruct::GroundHeight moved");
static_assert(offsetof(ProjectileStruct, InactiveFlag)    == 0x60, "ProjectileStruct::InactiveFlag moved");
static_assert(offsetof(ProjectileStruct, FlameTurn)       == 0x64, "ProjectileStruct::FlameTurn moved");
static_assert(offsetof(TAdynmemStruct, LocalHumanPlayer_PlayerID) == 0x2A42, "TAdynmemStruct::LocalHumanPlayer_PlayerID moved");
static_assert(offsetof(TAdynmemStruct, LOS_Sight_PlayerID)  == 0x2A43,  "TAdynmemStruct::LOS_Sight_PlayerID moved");
static_assert(offsetof(TAdynmemStruct, DrawRowWidth)        == 0x1424B, "TAdynmemStruct::DrawRowWidth moved");
static_assert(offsetof(TAdynmemStruct, DrawRows)            == 0x1424F, "TAdynmemStruct::DrawRows moved");
static_assert(offsetof(TAdynmemStruct, CameraToProjectile)  == 0x142F7, "TAdynmemStruct::CameraToProjectile moved");
static_assert(offsetof(TAdynmemStruct, CameraHold)          == 0x1434B, "TAdynmemStruct::CameraHold moved");
static_assert(sizeof(TAdynmemStruct::CameraHold)            == 2,       "TAdynmemStruct::CameraHold must be 2 bytes");
static_assert(offsetof(TAdynmemStruct, ModelCorners)        == 0x14383, "TAdynmemStruct::ModelCorners moved");
static_assert(offsetof(TAdynmemStruct, WorldPalette)        == 0x143A7, "TAdynmemStruct::WorldPalette moved");
static_assert(offsetof(TAdynmemStruct, PlasmaGafSeqs)       == 0x147BB, "TAdynmemStruct::PlasmaGafSeqs moved");
static_assert(offsetof(TAdynmemStruct, SmokeGrayGaf)        == 0x147CF, "TAdynmemStruct::SmokeGrayGaf moved");
static_assert(offsetof(TAdynmemStruct, SmokeDarkGaf)        == 0x147D3, "TAdynmemStruct::SmokeDarkGaf moved");
static_assert(offsetof(TAdynmemStruct, FlareFireGaf)        == 0x147F3, "TAdynmemStruct::FlareFireGaf moved");
static_assert(offsetof(TAdynmemStruct, ProjectileShadowGaf) == 0x1480F, "TAdynmemStruct::ProjectileShadowGaf moved");
static_assert(offsetof(TAdynmemStruct, LensGaf)             == 0x1AB9B, "TAdynmemStruct::LensGaf moved");
static_assert(sizeof(Model3DONode)                          == 0x40,    "Model3DONode size changed");
static_assert(sizeof(Model3DOFace)                          == 0x20,    "Model3DOFace size changed");


struct MissionUnitsStruct {
	const char* Unitname;		// 0x0000
	const char* Ident;			// 0x0004
	const char* InitialMission;	// 0x0008
	int XPos;	// *65k			// 0x000e
	int YPos;	// elevation	// 0x0012
	int ZPos;	// *65k			// 0x0016
	short unk3;
	char HealthPercentage;		// 0x001a
	char data1b;				// 0x001b
	int creationCountdown;		// 0x001c
	char data20[2];				// 0x0020
	short Player;	// 1..10	// 0x0022
};								// 0x0024

// A feature a map's schema places (0x42318D reads them).
struct MapFeatureStruct {
	char Name[0x80];
	int X;
	int Y;
};								// 0x0088

struct GameingState{
	unsigned int  State;		// 0x0000
	char data[0x100];			// 0x0004
	// The paths of the files the map names, 0x100 bytes each, by the slot 0x435430 is given: TNTFile is 1.
	char MapFile0[0x100];		// 0x0104
	char TNTFile[0x100];		// 0x0204
	char MapFile2[7][0x100];	// 0x0304
	int TNTFileSize;			// 0x0a04
	char data2[0x0328];			// 0x0a08
	unsigned surfaceMetal;		// 0x0d30
	unsigned minWindSpeed;		// 0x0d34
	unsigned maxWindSpeed;		// 0x0d38
	unsigned gravity;			// 0x0d3c
	unsigned tidalStrength;		// 0x0d40
	unsigned isLavaMap;			// 0x0d44
	char schemaInfo[100];		// 0x0d48
	MissionUnitsStruct* uniqueIdentifiers;	// 0x0dac
	unsigned uniqueIdentifierCount;// 0x0db0
	MapStartPosStruct* mapStartPosAry_;// 0x0db4
	unsigned mapStartPosCount;	// 0x0db8
	MapFeatureStruct* mapFeatures;	// 0x0dbc: those the schema places, besides the TNT's
	int mapFeatureCount;		// 0x0dc0
};

struct MapStartPosStruct
{
	unsigned validStartMapPos;	// 0x0000
	unsigned playerId;			// 0x0004
	short X_Pos;				// 0x0008
	short Y_Pos;				// 0x000a
};

struct PlayerInfoStruct 
{
	char MapName[0x20];			// 0x0000
	char data_20[0x6b];			// 0x0020: up to 0x008b the rest of the map name
	unsigned short screenWidth; // 0x008b
	unsigned short screenHeight;// 0x008d
	char data_90[5];			// 0x008f
	char PlayerType;			// 0x0094 local/remote human/AI
	char RaceSide;				// 0x0095
	char PlayerLogoColor;		// 0x0096
	char SharedBits;			// 0x0097 enum SharedStates
	char data2[3];				// 0x0098
	unsigned short PropertyMask;// 0x009b // & 0x4000:location random(0)/fixed(1)
	char data_9d[0x08];			// 0x009d
	unsigned short UnitLimit;	// 0x00a5: the host's is the level's (0x4973AE)
	char data_a7[0x12];			// 0x00a7
};
static_assert(offsetof(PlayerInfoStruct, UnitLimit) == 0xA5, "PlayerInfoStruct::UnitLimit moved");
static_assert(sizeof(PlayerInfoStruct) == 0xB9, "PlayerInfoStruct is 185 bytes");

// The start of a movement class of gamedata's moveinfo.tdf (0x440340).
struct MovementClassStruct {
	int unknown00;
	short FootprintX;			// 0x0004
	short FootprintZ;			// 0x0006
};
static_assert(offsetof(MovementClassStruct, FootprintX) == 0x04, "MovementClassStruct::FootprintX moved");
static_assert(offsetof(MovementClassStruct, FootprintZ) == 0x06, "MovementClassStruct::FootprintZ moved");

// A console command or a line of an AI profile, cut into its words (0x4B7440).
struct CommandWords {
	char* Word[20];				// each in Text
	char Text[0x80];			// 0x0050
	int Count;					// 0x00D0
};
static_assert(offsetof(CommandWords, Text) == 0x50, "CommandWords::Text moved");
static_assert(offsetof(CommandWords, Count) == 0xD0, "CommandWords::Count moved");

// A COB script file's header. In the file each pointer is an offset from the header; the load 0x4B2450
// adds the file's address to each (0x4B24A7..0x4B2527), and to every entry of the three tables below.
struct CobHeader {
	int Version;
	int MethodCount;
	int PieceCount;
	int BytecodeLength;				// in words
	int StaticVariablesCount;
	int SoundCount;					// 0x14 [INFERRED name]: the 8-byte entries at Sounds (0x4B24FF)
	unsigned *MethodEntryPoints;	// array of ints
	char **MethodNameOffsets;		// array of pointers into the file, relocated (0x4B24BE)
	char **PieceNameOffsets;		// array of pointers into the file, relocated (0x4B24E4)
	unsigned char* ByteCodeStart;
	unsigned *Sounds;				// 0x28: SoundCount 8-byte entries, each one's second word relocated (0x4B2512)
};
static_assert(offsetof(CobHeader, Version) == 0x00, "CobHeader::Version moved");
static_assert(offsetof(CobHeader, MethodCount) == 0x04, "CobHeader::MethodCount moved");
static_assert(offsetof(CobHeader, PieceCount) == 0x08, "CobHeader::PieceCount moved");
static_assert(offsetof(CobHeader, BytecodeLength) == 0x0C, "CobHeader::BytecodeLength moved");
static_assert(offsetof(CobHeader, StaticVariablesCount) == 0x10, "CobHeader::StaticVariablesCount moved");
static_assert(offsetof(CobHeader, SoundCount) == 0x14, "CobHeader::SoundCount moved");
static_assert(offsetof(CobHeader, MethodEntryPoints) == 0x18, "CobHeader::MethodEntryPoints moved");
static_assert(offsetof(CobHeader, MethodNameOffsets) == 0x1C, "CobHeader::MethodNameOffsets moved");
static_assert(offsetof(CobHeader, PieceNameOffsets) == 0x20, "CobHeader::PieceNameOffsets moved");
static_assert(offsetof(CobHeader, ByteCodeStart) == 0x24, "CobHeader::ByteCodeStart moved");
static_assert(offsetof(CobHeader, Sounds) == 0x28, "CobHeader::Sounds moved");
static_assert(sizeof(CobHeader) == 0x2C, "a COB header is 44 bytes");

// A saved game in memory, being read or written: accounts by name, each with sections by name. The
// functions that move data work on the open section of the open account.
struct SavedGameSection {
	int Type;						// 0x00: 1 a block of bytes (0x4B4B2E)
	char* Name;						// 0x04: from the heap (0x4B4B27)
	int Size;						// 0x08: 0x4B4BF0
	int Position;					// 0x0C: where the next read or write starts (0x4B4C3E)
	char* Data;						// 0x10
};
static_assert(sizeof(SavedGameSection) == 0x14, "a saved game's section is 20 bytes (0x4B4AD4)");
struct SavedGameAccount {
	char* Name;						// 0x00: from the heap (0x4B45E8)
	char data04[4];
	int SectionCount;				// 0x08: 0x4B4AA8
	int OpenSection;				// 0x0C: an index, -1 for none (0x4B45F6)
	char data10[4];
	SavedGameSection* Sections;		// 0x14: 0x4B4AB2
};
static_assert(sizeof(SavedGameAccount) == 0x18, "a saved game's account is 24 bytes (0x4B458C)");
struct SavedGameBank {
	int AccountCount;				// 0x00: 0x4B456E
	SavedGameAccount* Accounts;		// 0x04
	int OpenAccount;				// 0x08: an index (0x4B460C)
};
struct SavedGameReader {
	SavedGameBank* Bank;			// 0x00: 0x4B456A
};

// A unit's COB script object (0x544 bytes in the stock exe, made at 0x485D73), its head only: the
// recorder's MaxScriptSlots resizes the thread records after it, and keeps these offsets. The unit
// points to it from UnitStruct::UnkPTR2 (+0x9A, stored at 0x485D9F).
struct CobScriptObject {
	void* const* Vtable;			// 0x00: its class's functions, which COB's runner calls (CobVm.h's VT_*): a unit's is 0x4FD698, stored at 0x485D8D over the base's 0x4FDB00 that the make 0x4B0610 sets (0x4B061A)
	int Rate;						// 0x04: what 0x4B6330 returns at the constructor (0x4B0641); script speeds are divided by it (0x4B0EDE)
	CobHeader* File;				// 0x08: the unit's loaded script, stored by the attach (0x4B072A)
	char data0C[4];
	int* StaticVariables;			// 0x10: CobHeader::StaticVariablesCount words, from the heap at 0x4B0769
	int* Animation;					// 0x14: 19 words a piece, from the heap at 0x4B074E (stored at 0x4B0756)
	int Animating;					// 0x18: set by a move or turn (0x4B0F1A, 0x4B1074), cleared by the piece stepper (0x4B1C21)
};
static_assert(offsetof(CobScriptObject, Vtable) == 0x00, "CobScriptObject::Vtable moved");
static_assert(offsetof(CobScriptObject, Rate) == 0x04, "CobScriptObject::Rate moved");
static_assert(offsetof(CobScriptObject, File) == 0x08, "CobScriptObject::File moved");
static_assert(offsetof(CobScriptObject, StaticVariables) == 0x10, "CobScriptObject::StaticVariables moved");
static_assert(offsetof(CobScriptObject, Animation) == 0x14, "CobScriptObject::Animation moved");
static_assert(offsetof(CobScriptObject, Animating) == 0x18, "CobScriptObject::Animating moved");

struct UnitDefStruct {
	/* 0x000 */ char Name[0x20];
	/* 0x020 */ char UnitName[0x20];
	/* 0x040 */ char UnitDescription[0x40];
	/* 0x080 */ char ObjectName[0x20];
	/* 0x0A0 */ char Side[8];
	/* 0x0A8 */ char data5[0x96];		// tile_uid 0xA8, side_ext 0xAA, szAIConfig 0xBE, szAILimit 0xFE
	// The two CRCs TA exchanges in the 0x1a UNIT_DATA sync packets. CRC_FBI is
	// the unit's identity on the wire (and the unitSyncMap key); CRC_all is the
	// script/COB/download CRC, XOR-folded with CRC_weapons and computed lazily by
	// UnitInfo_CalcScriptCRC (0x0042a610) before the first sub-2 packet is sent,
	// so it reads 0 until unit sync has run.
	/* 0x13E */ unsigned long CRC_FBI;
	/* 0x142 */ unsigned long CRC_all;
	/* 0x146 */ unsigned long CRC_weapons;
	/* 0x14A */ short FootX;
	/* 0x14C */ short FootY;
	/* 0x14E */ char* YardMap;
	/* 0x152 */ int canbuildCount;
	/* 0x156 */ short* CANBUILD_ptr;
	/* 0x15A */ int buildLimit;
	union {
		struct {
			/* 0x15E */ unsigned short __X_Width;
			/* 0x160 */ unsigned short X_Width;
			/* 0x162 */ unsigned long data_7;
			/* 0x166 */ unsigned short Y_Width;
			/* 0x168 */ unsigned short __Y_Width;
			/* 0x16A */ unsigned long data_8;
			/* 0x16E */ unsigned short __Z_Width;
			/* 0x170 */ unsigned short Z_Width;
			/* 0x172 */ unsigned long data_9;
		};
		// Axis-aligned model bounding box in 16.16 fixed point:
		// [0..2] = min x/y/z (+0x15E/+0x162/+0x166), [3..5] = max x/y/z (+0x16A/+0x16E/+0x172).
		int ModelBoundsFx[6];
	};
	/* 0x176 */ unsigned long data_10;
	/* 0x17A */ unsigned long data_11;
	/* 0x17E */ unsigned long data_12;
	/* 0x182 */ unsigned long data_13;
	/* 0x186 */ float buildcostenergy;
	/* 0x18A */ float buildcostmetal;
	/* 0x18E */ CobHeader* cobDataPtr;
	/* 0x192 */ unsigned long lRawSpeed_maxvelocity;
	/* 0x196 */ unsigned long data_15;
	/* 0x19A */ unsigned long brakerate;               // the ground step's -delta (0x43D02F, 0x43CD46)
	/* 0x19E */ unsigned long cceleration;
	/* 0x1A2 */ unsigned long bankscale;
	/* 0x1A6 */ unsigned long pitchscale;
	/* 0x1AA */ unsigned long damagemodifier;
	/* 0x1AE */ unsigned long moverate1;
	/* 0x1B2 */ unsigned long moverate2;
	/* 0x1B6 */ unsigned long movementclass;
	/* 0x1BA */ unsigned short turnrate;
	/* 0x1BC */ unsigned short corpse;
	/* 0x1BE */ unsigned short maxwaterdepth;
	/* 0x1C0 */ unsigned short minwaterdepth;
	/* 0x1C2 */ float energymake;
	/* 0x1C6 */ float energyuse;
	/* 0x1CA */ float metalmake;
	/* 0x1CE */ float extractsmetal;
	/* 0x1D2 */ float windgenerator;
	/* 0x1D6 */ float tidalgenerator;
	// NB float, not an integer: it sits in the run of floats at 0x1C2-0x1E6 and
	// holds e.g. 0x42C80000 (=100.0f) for ARMCOM. Was declared unsigned long,
	// which made every tdraw_unitdump CSV emit the raw float bits (1120403456).
	/* 0x1DA */ float cloakcost;
	/* 0x1DE */ float cloakcostmoving;
	/* 0x1E2 */ float energystorage;
	/* 0x1E6 */ float metalstorage;
	/* 0x1EA */ unsigned long buildtime;
	/* 0x1EE */ WeaponStruct* weapon1;
	/* 0x1F2 */ WeaponStruct* weapon2;
	/* 0x1F6 */ WeaponStruct* weapon3;
	union {
		/* 0x1FA */ unsigned int MaxHealth;   // the dword the engine compares a unit's health with (0x4024B6, 0x4043B0)
		struct {
			/* 0x1FA */ unsigned short nMaxHP;   // its low word: the health the create gives a unit (0x485B17)
			/* 0x1FC */ unsigned short data8;    // its high word
		};
	};
	/* 0x1FE */ unsigned short nWorkerTime;
	/* 0x200 */ unsigned short nHealTime;
	/* 0x202 */ unsigned short nSightDistance;
	/* 0x204 */ unsigned short nRadarDistance;
	/* 0x206 */ unsigned short nSonarDistance;
	/* 0x208 */ unsigned short mincloakdistance;
	/* 0x20A */ unsigned short radardistancejam;
	/* 0x20C */ unsigned short sonardistancejam;
	/* 0x20E */ unsigned short SoundClassIndex;
	/* 0x210 */ unsigned short nBuildDistance;
	/* 0x212 */ unsigned short builddistance;
	/* 0x214 */ unsigned short nManeuverLeashLength;
	/* 0x216 */ unsigned short attackrunlength;
	/* 0x218 */ unsigned short kamikazedistance;
	/* 0x21A */ unsigned short sortbias;
	/* 0x21C */ unsigned short cruisealt;
	/* 0x21E */ unsigned short UnitTypeID;
	/* 0x220 */ WeaponStruct* ExplodeAs;
	/* 0x224 */ WeaponStruct* SelfeDestructAs;
	/* 0x228 */ unsigned char maxslope;
	/* 0x229 */ unsigned char badslope;
	/* 0x22A */ unsigned char transportsize;
	/* 0x22B */ unsigned char transportcapacity;
	/* 0x22C */ unsigned char waterline;
	/* 0x22D */ unsigned char makesmetal;
	/* 0x22E */ unsigned char GUINum;
	/* 0x22F */ unsigned char bmcode;
	/* 0x230 */ unsigned char defaultmissiontypeIndex;
	/* 0x231 */ unsigned long* wpri_badTargetCategory_MaskAryPtr;
	/* 0x235 */ unsigned long* wsec_badTargetCategory_MaskAryPtr;
	/* 0x239 */ unsigned long* wspe_badTargetCategory_MaskAryPtr;
	/* 0x23D */ unsigned long* noChaseCategory_MaskAryPtr;
	/* 0x241 */ unsigned long UnitTypeMask_0;
	/* 0x245 */ unsigned long UnitTypeMask_1;
	// 0x249
};

// Carving CRC_FBI/CRC_all/CRC_weapons out of the old data5[0xA2] blob must not
// shift anything after it. Pin the boundaries.
static_assert(offsetof(UnitDefStruct, CRC_FBI)     == 0x13E, "UnitDefStruct::CRC_FBI moved");
static_assert(offsetof(UnitDefStruct, CRC_all)     == 0x142, "UnitDefStruct::CRC_all moved");
static_assert(offsetof(UnitDefStruct, CRC_weapons) == 0x146, "UnitDefStruct::CRC_weapons moved");
static_assert(offsetof(UnitDefStruct, FootX)       == 0x14A, "UnitDefStruct::FootX moved");
static_assert(sizeof(UnitDefStruct)                == 0x249, "UnitDefStruct size changed");
// The engine treats nMaxHP + data8 as one dword (HealthBarColors, RepairRateFix read it that way).
static_assert(offsetof(UnitDefStruct, nMaxHP)      == 0x1FA, "UnitDefStruct::nMaxHP moved");
static_assert(offsetof(UnitDefStruct, MaxHealth)   == 0x1FA, "UnitDefStruct::MaxHealth moved");
static_assert(offsetof(UnitDefStruct, data8)       == 0x1FC, "UnitDefStruct::data8 moved");
// CobInterpreter finds a refused script's type by name and tests its script (0x485F50's definition).
static_assert(offsetof(UnitDefStruct, UnitName)    == 0x20,  "UnitDefStruct::UnitName moved");
static_assert(offsetof(UnitDefStruct, cobDataPtr)  == 0x18E, "UnitDefStruct::cobDataPtr moved");

// UnitStruct::cIsCloaked, the engine's second word of flags.
enum UnitState2
{
	UnitActivated_State2     = 0x01,        // set: Activate, cleared: Deactivate (0x48B090: 0x48B106, 0x48B12B)
	UnitBuilding_State2      = 0x08,        // set: StartBuilding, cleared: StopBuilding (0x48B14E, 0x48B169)
	UnitParalyzed_State2     = 0x10         // set by the Paralyze order 0x402D10
};

// TAdynmemStruct::GameStateMask's bits that have a name.
enum GameStateBits
{
	GameState_Debug          = 0x0002  // the frame's MODE DEBUG line (0x469FD5); another player's unit's details shown (0x46B121)
};

enum UnitSelectState
{
	UnitValid_State          = 0x4,
	UnitSelected_State       = 0x10,
	UnitValid2_State         = 0x20,
	UnitInSight_State        = 0x40,
	UnitCloakOn_State        = 0x00000800, // bit 11: cloak on, as asked (Cloak_On 0x403091, Cloak_Off 0x4030C1)
	UnitNanoDirty_State      = 0x00002000, // FUN_0048b3f0 (0x48B4E9): nanoframe changed
	UnitLayer_Mask           = 0x00000003, // bits 0 and 1: where the unit is
	UnitLayer_Ground         = 0x00000001, //   1: on the ground, the mover's from its constructor (the placement 0x43D6D0 copies it here, 0x43DA3B)
	UnitLayer_Air            = 0x00000002, //   2: in the air (docs/engine-map/units.md, the +0x110 bits)
	UnitDying_State          = 0x00004000, // bit 14: its death is pending (the damage receiver's write, 0x489EE2)
	UnitTerrainConform_State = 0x00010000, // FUN_0048b3f0 (0x48B6CF) / FUN_0048a870
	UnitInside_State         = 0x00020000, // carried with no piece to be on (attach point 0xFF), and not drawn: set and cleared by the attach 0x48AAC0
	UnitStanding_State       = 0x003C0000, // the move and fire states, bits 18 to 21: a plant gives them to what it builds (0x40294D..0x40298C)
	UnitOnBuildPage_State    = 0x00400000, // its panel shows a build page, not the orders; only TA's menus read it
	UnitFireAtWill_State     = 0x00200000, // the fire state, bits 20-21 (0x403123): 0 hold fire, 1 return fire, 2 fire at will
	UnitFireMask_State       = 0x00300000,
	UnitAlive_State          = 0x10000000, // FUN_00485a40 (0x485A70): live unit slot
	UnitStructure_State      = 0x20000000  // def bmcode 0 (0x485A9E), a building: one is never carried (0x48AAC0), and a finished one is not detached (0x41B95B)
};

// One of a unit's three weapon slots, at UnitStruct+0x04, stride 0x1C. The slot init 0x49E070
// copies the def's weapon to +0x0C (0x49E0B0) and sets bit 4 of +0x1B; Standing_FireOrder
// clears the targets of the slots with that bit (0x40313F) (engine/weapons.md, units.md).
struct UnitWeaponSlot {
  unsigned short Target;       // 0x00: the target unit's index, or a ground point's x in map pixels
  unsigned short TargetSpot;   // 0x02: 0x8000 when Target is a unit (with Target 0: no target); else the point's z, 0x8001 standing for -0x8000 (0x48A0A0)
  void *AimAnswer;             // 0x04: the vtable 0x4FD6F0 of the two-dword object an aim script answers through; AimComplete is its second dword
  unsigned int AimComplete;    // 0x08: non-zero once the aim script has finished
  WeaponStruct *Weapon;        // 0x0C: written only by the slot init
  int ZOffset;                 // 0x10: how far the muzzle lies from the aim-from piece along the map's z, times 1.25 (0x49E0FB..0x49E11B)
  unsigned short Reload;       // 0x14: ticks until the next shot
  unsigned short AimHeading;   // 0x16
  unsigned short AimPitch;     // 0x18
  unsigned char Stockpile;     // 0x1A: the stockpile count (Weapon1Dotte for slot 0)
  unsigned char Flags;         // 0x1B: Weapon1Valid for slot 0; UnitWeaponSlotFlags
};

// UnitWeaponSlot::Flags. The slot init 0x49E070 writes Present, the index and MayAcquire; AutoAim
// 0x49E1A0 sets Aiming when it starts the aim script (0x49E3AB) and clears it when the target is
// lost (0x49E1EA); 0x4898B0 and 0x489800 clear and set MayAcquire.
enum UnitWeaponSlotFlags
{
	UWS_Aiming     = 0x01,   // an aim script was started for the present target
	UWS_Present    = 0x02,   // the slot holds a weapon
	UWS_IndexMask  = 0x0C,   // the slot's number, 0 to 2
	UWS_MayAcquire = 0x10    // the slot may pick targets by itself
};

// Engine mover object pointed to by UnitStruct::Mover (+0x00), allocated as 0x2F bytes at 0x4862D8
// / 0x4860C4 and constructed by FUN_0043dc00. Serialized speed (+0x20) is read by FUN_0048b200 and
// written by FUN_0048b3f0; ClaimStamp (+0x26) is written by FUN_0047cc30; Flags (+0x2E) bit 2 (0x04)
// is the blocked flag written by FUN_0044f5c0.
struct UnitMoverStruct {
  void* MoveCourse;            // 0x00: MoveClass (Land / RemoteLand / Air / RemoteAir)
  void* MovementClass;         // 0x04: UnitDefStruct::movementclass
  int Velocity[3];             // 0x08: x, height and z, 65536 a map pixel, a tick
  char data14[0x0C];           // 0x14..0x1F
  unsigned int Speed;          // 0x20: current speed (synced by 0x48b200 / 0x48b3f0)
  short TurnStep;              // 0x24: how far the unit turns this tick, the ground step's clamp to the turn rate (0x43CF9D..0x43CFC9)
  unsigned int ClaimStamp;     // 0x26: spatial claim stamp (FUN_0047cc30; the unit rule's claim test 0x47E137, Pathfinder.cpp)
  char data2A[0x04];           // 0x2A..0x2D
  unsigned char Flags;         // 0x2E: bit 0 = init, bit 2 (0x04) = blocked
};                             // 0x2F

// The course of a local aircraft's mover (UnitMoverStruct::MoveCourse; the first 0x18 of its 0x28 bytes, vtable 0x4FD9B0,
// made at 0x4907E0): where the air step 0x43D290 steers to. The course step 0x490690 writes the
// point each tick the aircraft has a goal.
struct AirCourseStruct {
  void* vtable;                // 0x00
  void* Goal;                  // 0x04: 0 with none
  UnitStruct* Unit;            // 0x08
  int TargetX;                 // 0x0C: 65536 a map pixel
  int TargetHeight;            // 0x10: far from the goal, cruisealt over the highest ground or sea around (0x49074F, 0x49076B)
  int TargetZ;                 // 0x14
};

struct UnitStruct {
  union {
    int IsUnit;                // non-zero in a slot that holds a unit
    UnitMoverStruct *Mover;    // 0x00: the unit's mover object (0x2F bytes, FUN_0043dc00)
  };
  union {
    struct {
      char data1[12];
      WeaponStruct *Weapon1;
      char data2[6];
      short Weapon1Heading;      // 0x1A: slot+0x16, fired heading (recorder nAngle)
      short Weapon1Pitch;        // 0x1C: slot+0x18, fired pitch (recorder nTrajectoryResult)
      char Weapon1Dotte;
      char Weapon1Valid;
      char data3_[12];
      WeaponStruct *Weapon2;
      char data4[6];
      short Weapon2Heading;      // 0x36
      short Weapon2Pitch;        // 0x38
      char Weapon2Dotte;
      char Weapon2Valid;
      char data4_[12];
      WeaponStruct *Weapon3;
      char data5[6];
      short Weapon3Heading;      // 0x52
      short Weapon3Pitch;        // 0x54
      char Weapon3Dotte;
      char Weapon3Valid;
    };
    UnitWeaponSlot WeaponSlots[3]; // 0x04: the same bytes, one record a slot
  };
  char Data5_[4];
  UnitOrdersStruct *UnitOrders;			//0x5c
  UnitOrdersStruct *BackgroundOrder;	//0x60
  _Volume_Word Turn;
//   unsigned short ZTurn;
//   unsigned short XTurn;
//   unsigned short YTurn;
  // Position, 0x6A..0x75. THREE 16.16 fixed-point dwords; the *__ member is the
  // fractional low word and the bare member is the whole-world-unit high word, so
  // `unit->XPos` is world units and `*(int*)&unit->XPos__` is the raw fixed-point
  // dword the engine compares against.
  //
  // NAMING: these use TA's SCREEN convention (X right, Y map-depth, Z up). Ghidra's
  // UnitStruct.Pos @0x6A is a Position_Dword using the 3-D convention (x, y up, z
  // depth). Same bytes, transposed names — verified 2026-08-18, do not "fix" either:
  //     dword 0x6A  = tamem XPos__/XPos  = Ghidra Pos.x  -> horizontal, tile X axis
  //     dword 0x6E  = tamem ZPos__/ZPos  = Ghidra Pos.y  -> ALTITUDE / height
  //     dword 0x72  = tamem YPos__/YPos  = Ghidra Pos.z  -> horizontal, tile Z axis
  // Cross-checks: the tile grid is indexed by the 0x6A and 0x72 dwords
  // (AreaOfEffectDamage @0049a2aa vs Position_Dword +0/+8), and tdraw's own
  // isometric projection is `YPos - ZPos/2` = depth minus half height
  // (MegamapControl.cpp:907, ExternQuickKey.cpp:589).
  unsigned short XPos__ ;                    ; //0x6A
  unsigned short XPos;
  unsigned short ZPos__  ;                   //0x6E — altitude (Ghidra Pos.y)
  unsigned short ZPos  ;
  unsigned short YPos__ ;                    //0x72 — map depth (Ghidra Pos.z)
  unsigned short YPos ;
  short XGridPos;
  short YGridPos;
  // 0x7A/0x7C: the unit's cached sight cell (32-unit LOS grid), written only by the
  // LOS functions 0x4816A0..0x482C16, zeroed at spawn (0x485C0A) and saved/loaded with
  // games. Formerly named XLargeGridPos/YLargeGridPos.
  short LosCacheCellX;
  short LosCacheCellZ;
  // 0x7E/0x80 (Ghidra: SizeFootX / SizeFootZ). Footprint in TILES, baked from
  // UNITINFO.FootX/FootZ, used by Unit_ClaimFootprintCells @0047c790,
  // Unit_LinkToSpatialGrid @0047cc30 and Unit_ClearFootprintFromMap @0047d0e0 as the
  // extent of the tile block this unit claims/releases starting at XGridPos,YGridPos.
  // NOTE the exclusive-end test at 0047cc85/0047cca1: a unit is treated as OFF-MAP when
  // XGridPos + SizeFootX >= FeatureMapSizeX (or the Z equivalent), so the map's last
  // tile row and column are never stamped and their occupants land in OffMapBucket_p.
  short SizeFootX;              // 0x7E: footprint width in map tiles
  short SizeFootZ;              // 0x80: footprint depth in map tiles
  // 0x82: sort-grid bucket this unit is linked into (Ghidra: View_dw0, a placeholder name).
  // "pSortBucket == OffMapBucket_p" is the engine's own "unit is outside the map" test.
  SortGridBucket *pSortBucket;
  UnitStruct *TransporterUnit_p;        // 0x86: carrier transporting this unit (NULL if not carried)
  UnitStruct *FirstTransportedUnit_p;   // 0x8A: head of carried-units list (linked via pNextUnitInSortBucket)
  // 0x8E: next unit in the same bucket or carrier's transported list (Ghidra: PriorUnit_p is a misnomer).
  UnitStruct *pNextUnitInSortBucket;
  UnitDefStruct *UnitType; //0x92
  PlayerStruct  * Owner_PlayerPtr0; //?
  union {
    LPVOID UnkPTR2;
    CobScriptObject* Script;   // 0x9A: what it is (CobScriptObject's comment)
  };
  Object3doStruct *Object3do;
  void *TargetObserverList_p;           // 0xA2: head of TargetObserverNode list watching this unit
  short int UnitID;             // 0xA6: index into the UnitDef array, i.e. the unit TYPE
                                //       (Ghidra calls this UnitINFOID). NOT a per-unit id --
                                //       that is UnitInGameIndex below.
  short int UnitInGameIndex;    // 0xA8: this unit's slot; BeginUnitsArray_p[UnitInGameIndex].
                                //       Recycled when a unit dies, so never cache it bare.
  char data9[14];

  short Kills;
  // 0xBA..0xBB: 16-bit order-controller pending-event mask (read at 0x43B7FE, cleared at 0x43B831).
  union {
    struct {
      unsigned char data17_0;          // 0xBA: low byte of pending-event mask
      unsigned char BuildWorkFlags;    // 0xBB: high byte of pending-event mask; bit 0x80 set by Unit_BuildWork (0x41BA9D)
    };
    unsigned short PendingEvents;      // 0xBA: the same two bytes as the word the engine reads and writes
  };
  // 0xBC..0xEB: the unit's resource object (0x4010B0 makes it: two 0x18-byte blocks). It is `this`
  // of 0x4012A0, which pays a cost from the owner's stored energy and metal at once; its +0x30 is
  // Owner_PlayerPtr1.
  union {
    char ResourceObject[48];
    struct {
      char data17_2[16];               // 0xBC..0xCB
      // What the unit information bar shows of the unit (0x46AC1E..0x46AC3C reads, 0x46B19B.. draws).
      float EnergyMake;                // 0xCC
      float EnergyUse;                 // 0xD0
      float MetalRefund;               // 0xD4: metal back to the owner: a cancelled build's (0x4026DD..0x4026E3), an unbuilt frame's (0x41BBA1..)
      char data17_3[12];               // 0xD8..0xE3
      float MetalMake;                 // 0xE4
      float MetalUse;                  // 0xE8
    };
  };
  PlayerStruct * Owner_PlayerPtr1; //?
  UnitStruct *Attacker_p;       // 0xF0: last attacker (set by UnitTakeDamage_packet)
  unsigned char ThisPlayer_ID;  // 0xF4: cOwnerID mirror of Attacker_p->cOwnerID
  unsigned char LastDamageType; // 0xF5: 1=normal, 2=paralyze, 3=SD/resign, 10=heal, 11=net-pkt
  char HealthPerA;  //health in percent
  char HealthPerB;  //health in percent, changes slower (?)
  // 0xF8: LOS frame byte paired with LosCacheCellX/Z: the GAF circle frame in circular
  // LOS, the cached eye height in true LOS. Zeroed at spawn (0x485D04).
  unsigned char LosSightFrameIdx;
  union {
    char data19;                 // 0xF9
    signed char CarrierPiece;    // 0xF9: carrier attachment piece index (-1 when hidden/detached)
  };
  unsigned char RecentDamage;  //0xFA
  union {
    unsigned int TransferCooldown; // 0xFB: UNITS_GiveUnit sets this timer to 150
    struct {
      unsigned char Height;        // 0xFB: legacy byte alias
      short int OwnerIndex;        // 0xFC: legacy timer alias, not owner slot
      char data28;                 // 0xFE: legacy timer alias
    };
  };
  // 0xff: the slot of the player who OWNS this unit (Ghidra: cOwnerID). This is
  // what UNITS_KillAllForPlayer is passed on a commander death. Formerly named
  // myLos_PlayerID here, which misread it as a LOS field -- ownership is merely
  // what LOS is derived from. Do not confuse with ThisPlayer_ID (0xF4), which is
  // the KILLER's slot, not the owner's.
  unsigned char cOwnerID;	//0xff
  char data10[4];			//0x100
  float Nanoframe;			//0x104
  short Health;				//0x108
  char TerrainLevel[4];		//0x10a
  unsigned short cIsCloaked;//0x10e
  // 0x110: engine's UnitStateMask (legacy name "UnitSelected" kept because most
  // tdraw callers only touch selection bits). Bits:
  //   0x000c0000: hold pos / maneuvre / roam
  //   0x10:       selected
  //   0x20:       nanoframe / build completion
  //   0x100:      radar/los
  //   0x200:      sonar/los
  //   0x10000000: alive (Ghidra; tdraw previously documented 0x1000000 — off-by-nibble)
  unsigned int UnitSelected;
  unsigned char ZBufferFlag;        // 0x114: bit 0 = allocate 2-plane height-key image (from FBI ZBuffer)
  char data11[3];                   // 0x115..0x117
}; //0x118

// A unit's posed model: this header, then a PrimitiveStruct a piece (0x480C40 indexes them from +0x22).
// The piece setters 0x480C50..0x480E2B write TimeVisible, PoseChanged and BodyImage here, and a
// piece's DrawState and Flags; PoseChanged is named [INFERRED] from what sets it.
struct Object3doStruct {
	int NumParts;				// 0x00: a dword (0x45A9E3 reads it whole)
	int TimeVisible;			// 0x04: cleared when a cached piece's pose changes (0x480C7B..0x480CA7)
	int PoseChanged;			// 0x08: set to 1 by every pose change (0x480C7B..0x480CA7)
	UnitStruct *ThisUnit;		// 0x0C
	void* BodyImage;			// 0x10: renderer cache slot, cleared when a piece's cache or shade flag changes (0x480DB0, 0x480DF0)
	void* ShadowImage;			// 0x14: renderer cache slot
	_Volume_Word ModelTurn;		// 0x18: angles used to pose the model
	PrimitiveStruct *BaseObject;	// 0x1E
};
static_assert(offsetof(Object3doStruct, TimeVisible) == 0x04, "Object3doStruct::TimeVisible moved");
static_assert(offsetof(Object3doStruct, PoseChanged) == 0x08, "Object3doStruct::PoseChanged moved");
static_assert(offsetof(Object3doStruct, ThisUnit) == 0x0C, "Object3doStruct::ThisUnit moved");
static_assert(offsetof(Object3doStruct, BodyImage) == 0x10, "Object3doStruct::BodyImage moved");
static_assert(sizeof(Object3doStruct) == 0x22, "the pieces start at +0x22 (0x480C40)");

struct PrimitiveInfoStruct{
	char data1[28];
	char *Name;
};

struct PrimitiveStruct{
	Model3DONode *PrimitiveInfo;         // 0x00: 3DO piece node (same object as MODEL_PTRS)
	int XPos;
	int ZPos;
	int YPos;
	unsigned short XTurn;
	unsigned short ZTurn;
	unsigned short YTurn;
	int DrawCenter[3];        // 0x16: posed origin
	int* DrawVertices;        // 0x22: mutable posed vertices
	unsigned short DrawState; // 0x26: pose cache state, cleared by every pose and visibility change (0x480C7B..0x480CA7)
	union {
		struct {
		bool Visible: 1;
		bool unk1 : 7;
		} Visible;
		unsigned short Flags;	// 0x28: bit 0 visible (SHOW/HIDE), 1 cached (CACHE), 2 shaded (SHADE)
	};
	PrimitiveStruct *SiblingObject;
	PrimitiveStruct *ChildObject;
	PrimitiveStruct *ParrentObject;
}; //0x36
static_assert(offsetof(PrimitiveStruct, XPos) == 0x04, "PrimitiveStruct::XPos moved");
static_assert(offsetof(PrimitiveStruct, YPos) == 0x0C, "PrimitiveStruct::YPos moved");
static_assert(offsetof(PrimitiveStruct, XTurn) == 0x10, "PrimitiveStruct::XTurn moved");
static_assert(offsetof(PrimitiveStruct, YTurn) == 0x14, "PrimitiveStruct::YTurn moved");
static_assert(offsetof(PrimitiveStruct, DrawState) == 0x26, "PrimitiveStruct::DrawState moved");
static_assert(offsetof(PrimitiveStruct, Flags) == 0x28, "PrimitiveStruct::Flags moved");
// PrimitiveStruct::Flags, as the COB object's setters write them (docs/engine-map/cob.md).
enum PrimitiveFlags
{
	PrimitiveShown  = 1,                // SHOW and HIDE (0x480D50)
	PrimitiveCached = 2,                // CACHE and DONT_CACHE (0x480DB0)
	PrimitiveShaded = 4                 // SHADE and DONT_SHADE (0x480DF0)
};
static_assert(sizeof(PrimitiveStruct) == 0x36, "a piece is 0x36 bytes (0x480C40)");


struct UnitOrdersStruct {
  void* functionPtrPtr;              // 0x00
  unsigned char COBHandler_index;    // 0x04
  unsigned char State;               // 0x05
  unsigned int WakeMask;             // 0x06: event bits that wake this order in MainOrderStateController
  unsigned int unknow_0;             // 0x0A
  UnitStruct* Unit_ptr;              // 0x0E
  unsigned int field_12;             // 0x12
  UnitStruct* AttackTargat;          // 0x16
  unsigned int field_1A;             // 0x1A
  UnitOrdersStruct* ThisPTR;         // 0x1E
  Position_Dword Pos;                // 0x22
  short LeashOriginX;                // 0x2E: Maneuver leash origin X (whole world units, set by 0x43B1F0 / 0x43B400)
  short LeashOriginZ;                // 0x30: Maneuver leash origin Z (whole world units, set by 0x43B1F0 / 0x43B400)
  short RemeberX;                    // 0x32: the order maker 0x43A0C0 zeroes 0x2E..0x35 (0x43A108, 0x43A10F); 0x43A970
  short RemeberY;                    // 0x34: copies them with the rest of an order (0x43AA4B, 0x43AA5F)
  unsigned int BuildUnitID;          // 0x36
  int BuildCount;                    // 0x3A
  int OrderParam3;                   // 0x3E
  unsigned int Order_State;          // 0x42: 0x4000 = auto-spawned DefaultMissionType order (0x43B7C0/0x43ADC0); 0x40000 = background order
  unsigned int StartTime;            // 0x46
  UnitOrdersStruct* NextOrder;       // 0x4A
  unsigned int mask;                 // 0x4E
  unsigned int Order_CallBack;       // 0x52
};


struct RadarPicStruct{
	int XSize;
	int YSize;
	int Unk1;
	LPVOID *PixelPTR;
};

struct ParticleSystemStruct{
	LPVOID DrawFunc; //4FD5F8 wake or smoke?; 4FD638 - Smoke1, 4FD618 - Smoke2; 4FD5B8, 4FD5A8 - Nanolath; 4FD5D8 - fire; //?
	char data1[8];
	int Type; //1 smoke, 2 wake, 6 nano, 7 fire
	SmokeGraphics* firstDraw;		//0 om denna partikel ej 鋜 aktiv (?)
	SmokeGraphics* lastDraw;			//rita alla fram till men inte denna ?
	LPVOID *Unk;				//? inte f鰎 sista ?
	char data2[48];
};//76

struct ParticleBase{
	char data[8];
	ParticleSystemStruct **particles;		
	char data2[8];
	ParticleSystemStruct **ParticlePTRArray;
	int SmokeParticleStructSize; //? 76
	int maxParticles; //? 1000
	int curParticles;			//antalet aktiva i arrayen men de 鋜 inte n鰀v鋘digtvis i ordning
};

// One particle layer (smoke, trails, debris): a vector of object pointers. TAdynmemStruct::ParticleLayers
// points at ten of them; 0x471EB0 walks each from begin to end once a tick.
struct ParticleLayerStruct{
	unsigned int unused;
	void** begin;
	void** end;
	void** capacity;
};//0x10

struct SmokeGraphics{
	FXGafStruct* gaf;
	int XPos,ZPos,YPos;
	int unknown;
	int frame;
	int unknown2;
	int MoreSubs;  //0 ifall inga fler subparticles efter denna
};//0x20

/*struct SmokeListNode{
	SmokeParticleStruct* next;
	SmokeParticleStruct* me;
};*///?

// The C library's FILE, as the engine's own runtime has it (0x4E4990 opens one).
struct TAStdioFile
{
	char field_0[0x10];
	int Handle;                          // 0x10: what _filelength (0x4E79D0) takes (0x4BBC70)
};

// A file's record in an archive's directory, 9 bytes.
struct HPIStoredFile
{
	int DataOffset;                      // 0x00: where its data starts in the archive (0x4BB45C)
	int Size;                            // 0x04: its unpacked size (0x4BB417)
	unsigned char Packed;                // 0x08: 0 for a file stored whole (0x4BB40C)
};

// An open archive, 0x118 bytes (0x4BDD9D).
struct HPIArchive
{
	TAStdioFile* Stream;                 // 0x00 (0x4BDDBC); null while it is shut (0x4BB3A7, 0x4BB607)
	DWORD Position;                      // 0x04: where in it the stream is, -1 unknown (0x4BDDC7, 0x4BB487)
	union {
		unsigned char* Directory;        // 0x08: the header and the directory, read whole (0x4BDF06)
		const struct HPIDirectoryBlock* DirectoryBlock;    // the same, as the open leaves it
	};
	int OpenFiles;                       // 0x0C: the files open in it (0x4BB3EE, 0x4BB5E3)
	int KeepOpen;                        // 0x10: its stream stays open with no file open (0x4BDDD5, 0x4BB5F0)
	char Path[0x104];                    // 0x14 (0x4BDDB9)
};

// An open archive's directory as the open leaves it in HPIArchive::Directory: the file's header and directory
// read whole, every offset in it made a pointer (0x4BDF85..0x4BDFDB and 0x4BE010; docs/engine-map/process.md,
// "The directory in memory"). HpiFile.h has the same layout as the file holds it, offsets for the pointers.
struct HPIDirectoryEntry
{
	const char* Name;                    // 0x00
	const void* Child;                   // 0x04: a folder's HPIDirectory, a file's HPIStoredFile
	unsigned char Flag;                  // 0x08: HPIEntry_Folder
};
enum HPIEntryFlags { HPIEntry_Folder = 1 };     // the folder search tests it (0x4BC87B)

struct HPIDirectory
{
	int Count;                           // 0x00: taken afresh at each lookup (0x4BB4E0)
	const HPIDirectoryEntry* First;      // 0x04
};
struct HPIDirectoryBlock
{
	char Header[0x10];                   // 0x00: "HAPI", the version, the directory's size, the key
	const HPIDirectory* Root;            // 0x10: made a pointer at 0x4BDF85..0x4BDF8D
};

// An open file, in an archive or on the disk, 0x118 bytes (0x4BB2E9).
typedef struct _OPENTAFILE 
{
	TAStdioFile* Loose;                  // 0x00: a file on the disk, outside any archive (0x4BB339)
	HPIArchive* Archive;                 // 0x04: null for a loose file (0x4BB33E, 0x4BB402)
	const HPIStoredFile* Stored;         // 0x08 (0x4BB3F4)
	int Position;                        // 0x0C: the place in the file (0x4BB405, 0x4BB7DF)
	DWORD* PieceSizes;                   // 0x10: the packed size of each piece; null for a file stored whole (0x4BB453)
	unsigned char* Piece;                // 0x14: the piece Position is in, unpacked; null until it is read (0x4BB8DA, 0x4BB62C)
	char FilePath[256];                  // 0x18 (0x4BB313)
} OPENTAFILE, * POPENTAFILE;



typedef struct _Shatte
{
	int field_0;
	int field_4;
	int field_8;
	int field_C;
	int GafFramePtr;
	int field_14;
	int field_18;
	int Mask_B;
}Shatte, * PShatte;

typedef struct _Vertices
{
	int field_0;
	int field_4;
	int field_8;
}Vertices, * PVertices;

typedef struct _OFFSCREEN
{
	//_OFFSCREEN()
	//{ }

	//_OFFSCREEN(
	//	int width, int height, int pitch, LPVOID surface, int surfaceSize,
	//	int windowLeft, int windowTop, int windowRight, int windowBottom) :
	//	Width(width),
	//	Height(height),
	//	lPitch(pitch),
	//	lpSurface(surface),
	//	field_10(10000),
	//	field_14(0),
	//	field_18(0),
	//	field_1A(0),
	//	field_2C(1)
	//{
	//	ScreenRect.left = windowLeft;
	//	ScreenRect.top = windowTop;
	//	ScreenRect.right = windowRight;
	//	ScreenRect.bottom = windowBottom;
	//}

	//_OFFSCREEN(const DDSURFACEDESC& ddsd) :
	//	Width(ddsd.dwWidth),
	//	Height(ddsd.dwHeight),
	//	lPitch(ddsd.lPitch < ddsd.dwWidth ? ddsd.dwWidth : ddsd.lPitch),
	//	lpSurface(ddsd.lpSurface),
	//	field_10(10000),
	//	field_14(0),
	//	field_18(0),
	//	field_1A(0),
	//	field_2C(1)
	//{
	//	ScreenRect.left = 0;
	//	ScreenRect.top = 0;
	//	ScreenRect.right = ddsd.dwWidth - 1;
	//	ScreenRect.bottom = ddsd.dwHeight - 1;
	//}

	int  Width;
	int  Height ;
	int  lPitch  ;
	LPVOID  lpSurface ;
	unsigned int  field_10 ;
	unsigned int  field_14 ;
	unsigned  short field_18 ;
	unsigned short field_1A;
	RECT ScreenRect;
	unsigned int field_2C ;
} OFFSCREEN;
static_assert(offsetof(OFFSCREEN, ScreenRect) == 28, "OFFSCREEN::ScreenRect moved");
static_assert(sizeof(OFFSCREEN) == 48, "OFFSCREEN size changed");

// The restriction screen's row of one unit, 0x62 bytes, one a unit in the block at 0x5129B4 (0x44C95E).
struct UnitLimitRow
{
	char field_0[0x52];
	int UnitIndex;                       // 0x52: the unit's index (0x44B1E1, 0x44C98A)
	char field_56[4];
	int Limit;                           // 0x5A: the most a player may build, -1 for no limit (0x44B1FE, 0x44B2E0)
	char field_5E[4];
};

/*  105 */


/*  126 */

typedef struct _GUIMEMSTRUCT
{
	_GUIMEMSTRUCT * per_active;
	_GUI0IDControl * ControlsAry;
	unsigned int  OnCommand;
	int TAMainStructPtr;
	int field_10;
	int Active_b;
	int ActiveUp;
	int Update_proc;
	int field_20;
	OFFSCREEN * Background;   // the picture behind it, or null (0x425B8F)
	char field_28[19];
	int field_3B;
	char field_3F[2];
	char GUIName[16];
	char field_51[101];
	__int16 SubGUICount;
	int field_B8;
	int field_BC;
	int field_C0;
	char field_C4[153];
	char field_15D[2137];
	char HPIPath[256];
	char field_AB6[66660];
	char field_10F1A[61];
}GUIMEMSTRUCT, * LPGUIMEMSTRUCT;


/*  134 */

typedef struct _GUI1IDControl
{
	char id;
	char assoc;
	char name[16];
	char gap_12[1];
	__int16 xpos;
	__int16 ypos;
	__int16 width;
	__int16 height;
	int attribs;
	int colorf;
	int colorb;
	char texturenumber;
	char fontnumber;
	char active;
	char commonattribs;
	char gap_2B[4];
	_GAFSequence * gafSequence;  // 0x2F
	char help[128];
	char gap_B3[1];
	__int16 gaffile;
	char text[128];
	char stages;
	char status_curnt;
	__int16 status_init;
	unsigned char quickkey;      // 0x13A
	unsigned char frameIndex;    // 0x13B
	int grayedout;
	__int16 field_140;
	__int16 field_142;
	int unk_proc;
	__int16 field_148;
	int TAMainPtr;
	char field_14E[13];
}GUI1IDControl;


/*  151 */

typedef struct _GUI0IDControl
{
	char id;
	char assoc;
	char name[16];
	char gap_12[1];
	__int16 xpos;
	__int16 ypos;
	__int16 width;
	__int16 height;
	int attribs;
	int colorf;
	int colorb;
	char texturenumber;
	char fontnumber;
	char active;
	char commonattribs;
	char field_2B[8];
	char help[128];
	char gap_B3[1];
	__int16 gaffile;
	__int16 totalgadgets;
	__int16 field_B8;
	__int16 field_BA;
	int OFFSCREEN_p;
	char field_C0[8];
	char field_C8;
	char major;
	char minor;
	char revision;
	char crdefault[16];
	char escdefault[16];
	char defaultfocus[16];
	char panel[16];
	char field_10C[42];
	__int16 field_136;
	__int16 status;
	__int16 field_13A;
	int field_13C;
	__int16 field_140;
	__int16 field_142;
	int unk_proc;
	__int16 field_148;
	int TAMainPtr;
	char field_14E[13];
}GUI0IDControl;


/*  152 */

typedef struct _GUI2IDControl
{
	char id;
	char assoc;
	char name[16];
	char gap_12[1];
	__int16 xpos;
	__int16 ypos;
	__int16 width;
	__int16 height;
	int attribs;
	int colorf;
	int colorb;
	char texturenumber;
	char fontnumber;
	char active;
	char commonattribs;
	char field_2B[8];
	char help[128];
	char field_B3[7];
	__int16 selected_i;
	__int16 top_i;
	__int16 maxtop;          // 0xBE: the largest top_i, count less the rows shown
	__int16 count;
	char* itemtext;          // 0xC2: the items, one blob separated by '\0' or '\n' (0x4B6AF0), when attribs bit 0x10
	char field_C6[12];
	int unk_3;
	unsigned char* itemflags; // 0xD6: a byte per item, grey rows (0x4A1DFF); see PipeGui.cpp
	__int16 itemheight;
	char field_DC[2];
	int unk_1;
	char field_E2[98];
	int unk_proc;
	__int16 field_148;
	int TAMainPtr;
	char field_14E[13];
}GUI2IDControl;


/*  154 */
typedef void (__stdcall * _PosProc)(GUIInfo * , int);
typedef struct _GUI3_4IDControl
{
	char id;
	char assoc;
	char name[16];
	char gap_12[1];
	__int16 xpos;
	__int16 ypos;
	__int16 width;
	__int16 height;
	int attribs;
	int colorf;
	int colorb;
	char texturenumber;
	char fontnumber;
	char active;
	char commonattribs;
	char field_2B[8];
	char help[128];
	char field_B3[3];
	char text[128];          // 0xB6: a field's text, inline (0x4A0A61 copies into it, 0x49FCC5 measures it)
	__int16 range;
	__int16 maxchars;        // 0x138: a field's length limit, a word at every access (0x4A0ACC, 0x4A60D9)
	char gap_13A[2];
	int thick;
	__int16 knobpos;
	__int16 knobsize;
	_PosProc pos_proc;
	__int16 field_148;
	int TAMainPtr;
	char field_14E[9];
	int scrollbarDisabled;
}GUI3_4IDControl;


/*  155 */

typedef struct _GUI5IDControl
{
	char id;
	char assoc;
	char name[16];
	char gap_12[1];
	__int16 xpos;
	__int16 ypos;
	__int16 width;
	__int16 height;
	int attribs;
	int colorf;
	int colorb;
	char texturenumber;
	char fontnumber;
	char active;
	char commonattribs;
	char field_2B[8];
	char help[128];
	char field_B3[3];
	char text[128];          // 0xB6: the label's text, at the same place as a field's and a button's
	char link[16];
	char gap_146[1];
	char unk_0;
	char gap_148[2];
	int TAMainPtr;
	char field_14E[13];
}GUI5IDControl;


/*  156 */

typedef struct _GUI78IDControl
{
	char id;
	char assoc;
	char name[16];
	char gap_12[1];
	__int16 xpos;
	__int16 ypos;
	__int16 width;
	__int16 height;
	int attribs;
	int colorf;
	int colorb;
	char texturenumber;
	char fontnumber;
	char active;
	char commonattribs;
	char field_2B[8];
	char help[128];
	char field_B3[67];
	char filename[32];
	char field_116[52];
	int TAMainPtr;
	char field_14E[13];
}GUI78IDControl;


/*  157 */

typedef struct _GUI6IDControl
{
	char id;
	char assoc;
	char name[16];
	char gap_12[1];
	__int16 xpos;
	__int16 ypos;
	__int16 width;
	__int16 height;
	int attribs;
	int colorf;
	int colorb;
	char texturenumber;
	char fontnumber;
	char active;
	char commonattribs;
	char field_2B[8];
	char help[128];
	char field_B3[15];
	_GAFFrame * picture;     // 0xC2: shown in the box, freed by whoever replaces it (0x444AE9)
	char field_C6[30];
	int hotornot;
	char field_E8[98];
	int TAMainPtr;
	char field_14E[13];
}GUI6IDControl;


/*  158 */

typedef struct _GUI9IDControl
{
	char id;
	char assoc;
	char name[16];
	char gap_12[1];
	__int16 xpos;
	__int16 ypos;
	__int16 width;
	__int16 height;
	int attribs;
	int colorf;
	int colorb;
	char texturenumber;
	char fontnumber;
	char active;
	char commonattribs;
	char field_2B[8];
	char help[128];
	char field_B3[67];
	int nuttin;
	char field_FA[80];
	int TAMainPtr;
	char field_14E[13];
}GUI9IDControl;


typedef struct RadarUnit_ 
{
	short int ID ;
	unsigned int x;
	unsigned int y;
}RadarUnit; 


typedef struct _TAProgramStruct 
{
	int HInstance;
	int CmdShow;
	int WindowsClassName;
	int WindowsName;
	int field_10;
	__int16 MenuResID;
	char field_16[2];
	WNDCLASS WndClass;
	HWND TAClass_Hwnd;
	int Screen_DIBSECTION;
	int WndMemHDC;
	int Palette_H;
	OFFSCREEN * DIB_OFFSCREEN;
	int BackMemHDC;
	char field_58[40];
	int field_80;
	int lpDD_DDraw;
	int lpDD_BackSurface;
	int lpDD_AttachedSurface;
	int field_90;
	int field_94;
	int field_98;
	int field_9C;
	RECT DDrawSurfaceRect;
	int field_B0;
	int lpDD_BackSurface_1;
	int field_B8;
	OFFSCREEN * CurrentOFFSCREEN;
	LPBYTE ALPHA_TABLE;
	LPBYTE SHADE_TABLE;
	LPBYTE LIGHT_TABLE;
	LPBYTE GRAY_TABLE;
	LPBYTE BLUE_TABLE;
	int ScreenWidth;
	int ScreenHeight;
	int NewOFFSCREEN_Notify;
	int minimized_b;
	int field_E4;
	int srandTick;
	int OrgMOUSETRAILS;
	char IsFullScreen_mask;
	char field_F1;
	int Max_InputBuffer;
	int InputBuffer[30];
	int Total_InputBuffer;
	int ReadCount_InputBuffer;
	char field_176[16];
	// The mouse ring 0x4C2BD0 sets up: MouseEvents_Max entries of 24 bytes at MOUSE_EVENTS. The
	// window procedure's push (0x4C2E3A..0x4C2E82) writes at MouseEvents_Write and advances it;
	// the frame's pop (0x4C2DA6..0x4C2DBF) reads at MouseEvents_Read.
	int MouseEvents_Max;
	int MOUSE_EVENTS;
	int MouseEvents_Write;
	int MouseEvents_Read;
	POINT CursorPos_Buf[3];
	char field_1AE;
	char field_1AF[3];
	_GAFFrame * Cursor;
	int CursorX;
	int CursorY;
	OFFSCREEN * SAVEMOUSE_1;
	OFFSCREEN *  SAVEMOUSE_2;
	OFFSCREEN *  SAVEMOUSE_3;
	int field_1CA;
	int PointerByFlip;	// 1: the mouse thread runs (0x4C2CA0), and the flip (0x4C67C0) draws the pointer, not 0x4C2870
	int PointerShown;	// for the first
	int MouseThreadRunning;
	int field_1DA;
	int field_1DE;
	int field_1E2;
	int field_1E6;
	int field_1EA;
	int field_1EE;
	int field_1F2;
	int field_1F6;
	int MainMenuWidth;
	int MainMenuHeight;
	__int16 IsFullScreen;
	unsigned char* fontHandle;	// fontHandle[0] == font height
	int fontFrontColour;
	int fontBackColour;
	int fontAlpha;
	char field_214;
	char field_215[111];
	int field_284;
	char field_288[908];
	int field_614;
	HPIArchive** HAPIFILE_array;         // 0x618: the open archives
	int HAPIFILECount;                   // 0x61C
	int dwTotalPhys;
	int field_624;
	char TAPath[256];
	char field_728;
}TAProgramStruct;

typedef struct _MOUSEEVENT 
{
	unsigned int   X ;
	unsigned int  Y ;
	unsigned int  fwKeys ;
	unsigned int  PressTime_sec ;
	unsigned int  Msg  ;
	unsigned int  DblClick ;
}MOUSEEVENT ;



typedef struct _COBHandle
{
	const char* displayName;
	void* orderFunctionPointer;
	void* drawFunctionPointer;
	unsigned char COBScripMask;
	unsigned char field_d;
	unsigned char field_e;
	unsigned char field_f;
	unsigned char cursorIndex;
	unsigned char field_11;
	unsigned char field_12;
	unsigned char field_13;
	unsigned char field_14;
	const char* technicalName;
}COBHandle;

typedef struct _SerialBitArrayStruct {
	unsigned char* data;
	unsigned dword_ofs;
	unsigned bit_ofs;
} SerialBitArrayStruct;

typedef struct _PacketBuilderStruct {
	unsigned dword_count;
	unsigned bit_count;
	unsigned buffer_size;
	unsigned char* buffer_ptr;
	unsigned char initial_buffer[0x100];
} PacketBuilderStruct;

enum PlayerPropertyMask
{
	WATCH= 0x40,
	HUMANPLAYER= 0x80,
	PLAYERCHEATING= 0x2000,
	FIXEDSTARTPOS= 0x4000
};

enum PlayerType
{
	Player_none      = 0,
	Player_LocalHuman  = 1,
	Player_LocalAI   = 2,
	Player_RemoteHuman  = 3,
	Player_RemoteAI  = 4  //
};      

enum LOSTYPE
{
	 NOMAPPING        = 1,
	 Permanent        = 2,
	 LOSTYPE          = 4,
	 Updated         = 8
};

// WeaponTypedef::WeaponTypeMask bits
enum WeaponTypeMask
{
	WTM_LineOfSight = 1u << 0,   // lineofsight
	WTM_Ballistic = 1u << 1,   // ballistic
	WTM_ShellWeapon = 1u << 2,   // shellweapon
	WTM_BeamWeapon = 1u << 3,   // beamweapon
	WTM_VLaunch = 1u << 4,   // vlaunch
	WTM_Meteor = 1u << 5,   // meteor
	WTM_NoRadar = 1u << 6,   // noradar
	WTM_Paralyzer = 1u << 7,   // paralyzer

	WTM_Dropped = 1u << 8,   // dropped
	WTM_StartSmoke = 1u << 9,   // startsmoke
	WTM_EndSmoke = 1u << 10,  // endsmoke
	WTM_SoundTrigger = 1u << 11,  // soundtrigger
	WTM_Guidance = 1u << 12,  // guidance
	WTM_Tracks = 1u << 13,  // tracks
	WTM_UnitsOnly = 1u << 14,  // unitsonly
	WTM_GroundBounce = 1u << 15,  // groundbounce

	WTM_WaterWeapon = 1u << 16,  // waterweapon
	WTM_ToAirWeapon = 1u << 17,  // toairweapon
	WTM_SmokeTrail = 1u << 18,  // smoketrail
	WTM_Turret = 1u << 19,  // turret
	WTM_SelfPropelled = 1u << 20,  // selfprop
	WTM_Propeller = 1u << 21,  // propeller
	WTM_NoExplode = 1u << 22,  // noexplode
	WTM_BurnBlow = 1u << 23,  // burnblow

	WTM_TwoPhase = 1u << 24,  // twophase
	WTM_Cruise = 1u << 25,  // cruise
	WTM_CommandFire = 1u << 26,  // commandfire
	WTM_NoAutoRange = 1u << 27,  // noautorange
	WTM_Stockpile = 1u << 28,  // stockpile

	WTM_Targetable = 1u << 29,  // targetable
	WTM_Interceptor = 1u << 30,  // interceptor
	WTM_NotToAir    = 1u << 31,  // nottoair: weapon cannot target flying units
};

enum SharedStates
{
	 IsHost           = 1,
	 SharedMetal      = 2,
	 SharedEnergy     = 4,
	 SharedLOS        = 8,
	 SharedMappings   = 0x20,
	 SharedRadar      = 0x40
};

enum UNITINFOMASK_0
{
	canmove          = 1,
	canfire          = 2,
	downloadable     = 0x20,
	builder          = 0x40,
	zbuffer          = 0x80,      // ZBuffer=1: the create sets UnitStruct::ZBufferFlag bit 0 from it (0x485ACB..0x485AE1)
	isairbase        = 0x200,
	canfly           = 0x800,
	canhover         = 0x1000,
	hidedamage		 = 0x4000,
	floater          = 0x80000,   // Floater=1: a landed or standing unit is put at the sea's level less its waterline (0x48A938)
	activatewhenbuilt = 0x40000,
	available        = 0x800000,  // [INFERRED name] the create makes no unit of a type without it (0x485FA0..0x485FAA)
	antiweapons      = 0x20000000,
	ownorderspage    = 0x80000000,  // page 0 of its build menu is its own, not the orders
};
enum UNITINFOMASK_1
{
	 onoffable     = 0x4,     // the orders Activate and Deactivate test it (0x403020, 0x403050)
	 canattack     = 0x10,    // the attack order's test (0x43F154; docs/engine-map/orders.md, the order resolver)
	 canload       = 0x100,
	 cancloak      = 0x2000,  // tested by Cloak_On 0x403070 and Cloak_Off 0x4030A0
	 showplayername= 0x20000,
	 cantbetransported = 0x80000,  // the FBI tag, read at 0x42CBA6..0x42CBCF; Escalation's hurt aircraft with it seek no pad (0x41052B)
	 // 0x40000 was labelled "commander" in IDA but the engine identifies commanders
	 // by name comparison (see UnitIsCommander in tafstatusexporter.cpp). The bit
	 // false-positives on unrelated units like ProTA's ARMTHOVR — do not use.
};
	

namespace ordertype
{
	enum ORDERTYPE
	{
		STOP             = 1,
		MOVE             = 2,
		ATTACK           = 3,
		BLAST            = 4,
		UNLOAD           = 5,
		LOAD             = 6,
		DEFEND           = 7,
		REPAIR           = 8,
		PATROL           = 9,
		RECLAIM          = 0xC,
		CAPTURE          = 0xD,
		BUILD         = 0xE
	};
}

// Bits of UnitOrdersStruct::Order_State.
namespace orderstate
{
	enum ORDERSTATE
	{
		DEFAULT_MISSION  = 0x4000,    // the order the unit controller makes for a unit with none (0x43BA08)
		OWN_POINTS       = 0x8000,    // a patrol has added the point where its unit began (0x43A020, 0x43A0A9..0x43A0B0)
		NOT_HEAD         = 0x10000    // ended while not first: its end leaves the unit's weapon slots alone (0x43B068; tested at 0x43A2AB)
	};
}

namespace softwaredebugmode
{
	enum SOFTWAREDEBUGMODE
	{
		Drop             = 1,
		CheatsEnabled    = 2,
		SelectionBoxes   = 4,
		InvulnerableFeatures = 8,
		Noshake          = 0x10,
		Clock            = 0x40,
		Doubleshot       = 0x80,
		Halfshot         = 0x100,
		Radar            = 0x200,
		Shootall         = 0x400
	};
};

enum CURSORINDEX
{
	cursorattack = 1   ,
	cursorairstrike ,
	cursortoofar    ,
	cursorcapture   ,
	cursordefend    ,
	cursorrepair    ,
	cursorpatrol    ,
	cursorpickup    ,
	cursorteleport  ,
	cursorrevive    ,
	cursorreclamate ,
	cursorload      ,
	cursorunload    ,
	cursormove      ,
	cursorselect    ,
	cursorfindsite  ,
	cursorred       ,
	cursorgrn       ,
	cursornormal    ,
	cursorhourglass ,
};

enum MOUSESPOTSTATE
{
	IS_MOUSE_IN_GAME_UI = 2,
	 CIRCLESELECTING  = 8,
	 OK_TO_BUILD = 0x40	// set = OK to build at this spot
};
namespace gameingstate
{
	enum GAMINGTYPE
	{
		MENU,
		CAMPAIGN,
		SKIRMISH,
		MULTI,
		EXITGAME
	};
}

enum class FeatureMasks
{
	animating = 0x0002,
	animtrans = 0x0004,
	shadtrans = 0x0008,
	flamable = 0x0010,
	geothermal = 0x0020,
	blocking = 0x0040,
	reclaimable = 0x0080,
	autoreclaimable = 0x0100,
	indestructible = 0x0200,
	nodisplayinfo = 0x0400,
	nodrawundergray = 0x0800
};

#define PLAYERNUM (10)

// Read by the guards against damaged files, some of it from their inline assembly.
static_assert(offsetof(WeaponStruct, ModelName)               == 0x80,   "WeaponTypedef.ModelName");
static_assert(offsetof(WeaponStruct, Damage)                  == 0xD4,   "WeaponTypedef.Damage");
static_assert(offsetof(WeaponStruct, weapontimer)             == 0xE6,   "WeaponTypedef.weapontimer");
static_assert(offsetof(UnitDefStruct, YardMap)                == 0x14E,  "UnitDefStruct.YardMap");
static_assert(offsetof(TAdynmemStruct, WreckageInfo)          == 0x1420B,"TAdynmemStruct.WreckageInfo");
static_assert(offsetof(TAdynmemStruct, SoundCategories)       == 0x37E13,"TAdynmemStruct.SoundCategories");
static_assert(offsetof(TAdynmemStruct, RaceCounter)           == 0x37F39,"TAdynmemStruct.RaceCounter");
static_assert(offsetof(TAdynmemStruct, MissionResults)        == 0x391CF,"TAdynmemStruct.MissionResults");
static_assert(offsetof(WeaponStruct, ID)                      == 0x10A,  "WeaponTypedef.ID");
static_assert(offsetof(TAdynmemStruct, SideTopPictures)       == 0x1481F,"TAdynmemStruct.SideTopPictures");
static_assert(offsetof(TAdynmemStruct, cursor_ary)            == 0x1487F,"TAdynmemStruct.cursor_ary");
static_assert(offsetof(TAdynmemStruct, ScreenWidth)           == 0x37E1F,"TAdynmemStruct.ScreenWidth");
static_assert(offsetof(TAdynmemStruct, GameingState_Ptr)      == 0x391E9,"TAdynmemStruct.GameingState_Ptr");
static_assert(offsetof(GameingState, TNTFile)                 == 0x204,  "GameingState.TNTFile");
static_assert(offsetof(GameingState, TNTFileSize)             == 0xA04,  "GameingState.TNTFileSize");
static_assert(offsetof(GameingState, surfaceMetal)            == 0xD30,  "GameingState.surfaceMetal");
static_assert(offsetof(GameingState, mapStartPosAry_)         == 0xDB4,  "GameingState.mapStartPosAry_");
static_assert(offsetof(GameingState, mapFeatures)             == 0xDBC,  "GameingState.mapFeatures");
static_assert(offsetof(GameingState, mapFeatureCount)         == 0xDC0,  "GameingState.mapFeatureCount");
static_assert(sizeof(MapFeatureStruct)                        == 0x88,   "MapFeatureStruct stride");
static_assert(offsetof(GUI6IDControl, picture)                == 0xC2,   "GUI6IDControl.picture");

// Layout guards for the fields OffMapAircraft.cpp depends on: a shift here is a build error
// rather than a silently wrong hook.
static_assert(sizeof(SortGridBucket)                          == 0x0A,   "SortGridBucket stride");
static_assert(offsetof(SortGridBucket, CruiseBase)            == 0x01,   "SortGridBucket.CruiseBase");
static_assert(offsetof(SortGridBucket, pUnitListHead)         == 0x06,   "SortGridBucket list head");
static_assert(sizeof(FeatureStruct)                           == 0x0D,   "map tile stride");
static_assert(offsetof(FeatureStruct, airborneUnitNumber)     == 0x02,   "tile airborne slot");
static_assert(offsetof(FeatureStruct, FeatureDefIndex)        == 0x08,   "FeatureStruct.FeatureDefIndex");
static_assert(offsetof(FeatureStruct, field_0c)               == 0x0C,   "FeatureStruct.field_0c");
static_assert(sizeof(UnitStruct)                              == 0x118,  "UnitStruct stride");
static_assert(sizeof(PlayerStruct)                            == 0x14B,  "PlayerStruct stride");
static_assert(offsetof(PlayerStruct, PlayerActive)            == 0x00,   "PlayerStruct.PlayerActive");
static_assert(offsetof(PlayerStruct, LastUnitStateTick)       == 0x18,   "PlayerStruct.LastUnitStateTick");
static_assert(offsetof(PlayerStruct, My_PlayerType)           == 0x73,   "PlayerStruct.My_PlayerType");
static_assert(offsetof(PlayerStruct, PlayerRes)               == 0x8C,   "PlayerStruct.PlayerRes");
static_assert(offsetof(PlayerStruct, DisplayTimer)            == 0xF8,   "PlayerStruct.DisplayTimer");
static_assert(offsetof(PlayerStruct, WholeUnitsCounters)      == 0x140,  "PlayerStruct.WholeUnitsCounters");
static_assert(offsetof(PlayerStruct, UnitsNumber)             == 0x144,  "PlayerStruct.UnitsNumber");
static_assert(offsetof(PlayerStruct, PlayerAryIndex)          == 0x146,  "PlayerStruct.PlayerAryIndex");
static_assert(sizeof(TopResourceBarCache)                     == 0x21,   "TopResourceBarCache size");
static_assert(offsetof(TopResourceBarCache, fEnergyProduction)== 0x05,   "TopResourceBarCache.fEnergyProduction");
static_assert(offsetof(TopResourceBarCache, fEnergyExpense)   == 0x09,   "TopResourceBarCache.fEnergyExpense");
static_assert(offsetof(TopResourceBarCache, fMetalProduction) == 0x11,   "TopResourceBarCache.fMetalProduction");
static_assert(offsetof(TopResourceBarCache, fMetalExpense)    == 0x15,   "TopResourceBarCache.fMetalExpense");
static_assert(offsetof(TAdynmemStruct, TopResBar)             == 0x37E3F,"TAdynmemStruct.TopResBar");
static_assert(offsetof(CompositeBitmap, color)                == 0x10,   "CompositeBitmap.color");
static_assert(offsetof(CompositeBitmap, depth)                == 0x14,   "CompositeBitmap.depth");
static_assert(offsetof(ModelDrawContext, CacheSize)           == 0x00,   "ModelDrawContext.CacheSize");
static_assert(offsetof(ModelDrawContext, cache)               == 0x04,   "ModelDrawContext.cache");
static_assert(offsetof(ModelDrawContext, scratch)             == 0x10,   "ModelDrawContext.scratch");
static_assert(offsetof(TAdynmemStruct, ModelMapBuffer)        == 0x1437B,"TAdynmemStruct.ModelMapBuffer");
static_assert(offsetof(UnitStruct, CarrierPiece)              == 0xF9,   "UnitStruct.CarrierPiece");
static_assert(sizeof(Object3doStruct)                         == 0x22,   "Object3doStruct size");
static_assert(offsetof(Object3doStruct, BodyImage)            == 0x10,   "Object3doStruct.BodyImage");
static_assert(offsetof(Object3doStruct, ShadowImage)          == 0x14,   "Object3doStruct.ShadowImage");
static_assert(offsetof(Object3doStruct, ModelTurn)            == 0x18,   "Object3doStruct.ModelTurn");
static_assert(sizeof(Model3DONode)                            == 0x40,   "Model3DONode size");
static_assert(offsetof(Model3DONode, VertexCount)             == 0x04,   "Model3DONode.VertexCount");
static_assert(offsetof(Model3DONode, pNameStr)                == 0x1C,   "Model3DONode.pNameStr");
static_assert(offsetof(Model3DONode, pVertexArray)            == 0x24,   "Model3DONode.pVertexArray");
static_assert(offsetof(Model3DONode, pSibling)                == 0x2C,   "Model3DONode.pSibling");
static_assert(offsetof(Model3DONode, pChild)                  == 0x30,   "Model3DONode.pChild");
static_assert(sizeof(PrimitiveStruct)                         == 0x36,   "PrimitiveStruct size");
static_assert(offsetof(PrimitiveStruct, DrawCenter)           == 0x16,   "PrimitiveStruct.DrawCenter");
static_assert(offsetof(PrimitiveStruct, DrawVertices)         == 0x22,   "PrimitiveStruct.DrawVertices");
static_assert(offsetof(PrimitiveStruct, DrawState)            == 0x26,   "PrimitiveStruct.DrawState");
static_assert(offsetof(PrimitiveStruct, Visible)              == 0x28,   "PrimitiveStruct.Visible");
static_assert(offsetof(UnitStruct, XPos__)                    == 0x6A,   "UnitStruct.Pos.x");
static_assert(offsetof(UnitStruct, Turn)                      == 0x64,   "UnitStruct.Turn");
static_assert(offsetof(_Volume_Word, X)                       == 0x00,   "Volume_Word.X (pitch @+0x64)");
static_assert(offsetof(_Volume_Word, Y)                       == 0x02,   "Volume_Word.Y (yaw @+0x66)");
static_assert(offsetof(_Volume_Word, Z)                       == 0x04,   "Volume_Word.Z (roll @+0x68)");
static_assert(offsetof(UnitStruct, ZPos__)                    == 0x6E,   "UnitStruct.Pos.y (altitude)");
static_assert(offsetof(UnitStruct, YPos__)                    == 0x72,   "UnitStruct.Pos.z (map depth)");
static_assert(offsetof(UnitStruct, XGridPos)                  == 0x76,   "UnitStruct.XZGridPos");
static_assert(offsetof(UnitStruct, LosCacheCellX)             == 0x7A,   "UnitStruct LOS cache cell x");
static_assert(offsetof(UnitStruct, LosCacheCellZ)             == 0x7C,   "UnitStruct LOS cache cell z");
static_assert(offsetof(UnitStruct, UnitID)                    == 0xA6,   "UnitStruct.UnitID (type index)");
static_assert(offsetof(UnitStruct, LosSightFrameIdx)          == 0xF8,   "UnitStruct LOS frame byte");
static_assert(offsetof(UnitStruct, Nanoframe)                 == 0x104,  "UnitStruct build fraction remaining");
static_assert(offsetof(UnitStruct, SizeFootX)                 == 0x7E,   "UnitStruct.SizeFootX");
static_assert(offsetof(UnitStruct, SizeFootZ)                 == 0x80,   "UnitStruct.SizeFootZ");
static_assert(offsetof(UnitStruct, pSortBucket)               == 0x82,   "UnitStruct.pSortBucket");
static_assert(offsetof(UnitStruct, TransporterUnit_p)         == 0x86,   "UnitStruct.TransporterUnit_p");
static_assert(offsetof(UnitStruct, FirstTransportedUnit_p)    == 0x8A,   "UnitStruct.FirstTransportedUnit_p");
static_assert(offsetof(UnitStruct, pNextUnitInSortBucket)     == 0x8E,   "UnitStruct sort-bucket link");
static_assert(offsetof(UnitDefStruct, transportcapacity)      == 0x22B,  "UnitDefStruct.transportcapacity");
static_assert(sizeof(UnitOrdersStruct)                        == 0x56,   "UnitOrdersStruct stride");
static_assert(offsetof(UnitOrdersStruct, Pos)                 == 0x22,   "UnitOrdersStruct.Pos");
static_assert(offsetof(UnitOrdersStruct, NextOrder)           == 0x4A,   "UnitOrdersStruct.NextOrder");
static_assert(offsetof(UnitStruct, UnitInGameIndex)           == 0xA8,   "UnitStruct.UnitInGameIndex");
static_assert(offsetof(UnitDefStruct, UnitTypeMask_1)         == 0x245,  "UnitDefStruct.UnitTypeMask_1");
static_assert(offsetof(UnitDefStruct, weapon1)                == 0x1EE,  "UnitDefStruct.weapon1");
static_assert(offsetof(UnitOrdersStruct, Order_State)         == 0x42,   "UnitOrdersStruct.Order_State");
static_assert(offsetof(UnitOrdersStruct, StartTime)           == 0x46,   "UnitOrdersStruct.StartTime");
static_assert(offsetof(TAdynmemStruct, MouseMessage)          == 0x2C86, "TAdynmemStruct.MouseMessage");
static_assert(offsetof(TAdynmemStruct, MouseKeys) - offsetof(TAdynmemStruct, CurtMousePostion) == offsetof(MOUSEEVENT, fwKeys)
	&& offsetof(TAdynmemStruct, MousePressTime) - offsetof(TAdynmemStruct, CurtMousePostion) == offsetof(MOUSEEVENT, PressTime_sec)
	&& offsetof(TAdynmemStruct, MouseMessage) - offsetof(TAdynmemStruct, CurtMousePostion) == offsetof(MOUSEEVENT, Msg)
	&& offsetof(TAdynmemStruct, MouseDblClick) - offsetof(TAdynmemStruct, CurtMousePostion) == offsetof(MOUSEEVENT, DblClick)
	&& sizeof(MOUSEEVENT) == 0x18, "the mouse record at 0x2C76 is a MOUSEEVENT");
static_assert(offsetof(TAdynmemStruct, MouseOverUnit)         == 0x2CBA, "TAdynmemStruct.MouseOverUnit");
static_assert(offsetof(TAdynmemStruct, PrepareOrder_Type)     == 0x2CC3, "TAdynmemStruct.PrepareOrder_Type");
static_assert(offsetof(TAdynmemStruct, BuildSpotState)        == 0x2CC6, "TAdynmemStruct.BuildSpotState");
static_assert(offsetof(MOUSEEVENT, fwKeys)                    == 0x08,   "MOUSEEVENT.fwKeys");
static_assert(offsetof(UnitStruct, UnitType)                  == 0x92,   "UnitStruct.UNITINFO_p");
static_assert(offsetof(UnitStruct, Owner_PlayerPtr0)          == 0x96,   "UnitStruct.Owner_PlayerPtr0");
static_assert(offsetof(UnitStruct, EnergyMake) == 0xCC && offsetof(UnitStruct, EnergyUse) == 0xD0 && offsetof(UnitStruct, MetalRefund) == 0xD4
	&& offsetof(UnitStruct, MetalMake) == 0xE4 && offsetof(UnitStruct, MetalUse) == 0xE8, "UnitStruct economy (data17_2 split)");
static_assert(offsetof(UnitStruct, TargetObserverList_p)      == 0xA2,   "UnitStruct.TargetObserverList_p");
static_assert(sizeof(UnitOrdersStruct)                        == 0x56,   "UnitOrdersStruct stride");
static_assert(offsetof(UnitOrdersStruct, WakeMask)            == 0x06,   "UnitOrdersStruct.WakeMask");
static_assert(offsetof(UnitOrdersStruct, NextOrder)           == 0x4A,   "UnitOrdersStruct.NextOrder");
static_assert(offsetof(UnitOrdersStruct, mask)                == 0x4E,   "UnitOrdersStruct.mask");
static_assert(offsetof(UnitStruct, cOwnerID)                  == 0xFF,   "UnitStruct.cOwnerID");
static_assert(offsetof(UnitStruct, cIsCloaked)                == 0x10E,  "UnitStruct.nShortUnitStateMask");
static_assert(offsetof(UnitStruct, UnitSelected)              == 0x110,  "UnitStruct.UnitStateMask");
static_assert(offsetof(PlayerStruct, LOS_MEMORY_p)            == 0x7C,   "PlayerStruct LOS buffer");
static_assert(offsetof(PlayerStruct, LOS_Tilewidth)           == 0x80,   "PlayerStruct LOS width");
static_assert(offsetof(PlayerStruct, LOS_Tileheight)          == 0x84,   "PlayerStruct LOS height");
static_assert(offsetof(UnitDefStruct, buildLimit)             == 0x15A,  "UNITINFO bbox anchor");
static_assert(offsetof(WeaponStruct, weaponvelocity)          == 0x68,   "WeaponTypedef.weaponvelocity");
static_assert(offsetof(WeaponStruct, LandExplodeAsGFX)        == 0x78,   "WeaponTypedef.LandExplodeAsGFX");
static_assert(offsetof(WeaponStruct, AOE)                     == 0xD6,   "WeaponTypedef.areaofeffect");
static_assert(offsetof(WeaponStruct, WeaponTypeMask)          == 0x111,  "WeaponTypedef.WeaponTypeMask");
static_assert(sizeof(WeaponStruct)                            == 0x115,  "WeaponTypedef size changed");
// UnitStruct weapon slots: bases unit+0x04/0x20/0x3C, stride 0x1C, so the
// WeaponStruct* member of each sits 0x0C into the slot. UnitIdentity.cpp walks
// them by that arithmetic, so pin it here.
static_assert(offsetof(UnitStruct, Weapon1)                   == 0x10,   "UnitWeapons[0].p_Weapon");
static_assert(offsetof(UnitStruct, Weapon2)                   == 0x2C,   "UnitWeapons[1].p_Weapon");
static_assert(offsetof(UnitStruct, Weapon3)                   == 0x48,   "UnitWeapons[2].p_Weapon");
static_assert(offsetof(UnitStruct, Weapon1Pitch)              == 0x1C,   "UnitWeapons[0].nTrajectoryResult");
static_assert(offsetof(UnitStruct, Weapon2Pitch)              == 0x38,   "UnitWeapons[1].nTrajectoryResult");
static_assert(offsetof(UnitStruct, Weapon3Pitch)              == 0x54,   "UnitWeapons[2].nTrajectoryResult");
static_assert(offsetof(UnitStruct, Weapon1Dotte)              == 0x1E,   "UnitWeapons[0] flags byte");
static_assert(offsetof(UnitStruct, Weapon3Valid)              == 0x57,   "UnitWeapons[2] last byte");
static_assert(sizeof(UnitWeaponSlot)                          == 0x1C,   "UnitWeaponSlot stride");
static_assert(offsetof(UnitWeaponSlot, AimComplete)           == 0x08,   "UnitWeaponSlot.AimComplete");
static_assert(offsetof(UnitWeaponSlot, Weapon)                == 0x0C,   "UnitWeaponSlot.Weapon");
static_assert(offsetof(UnitWeaponSlot, AimHeading)            == 0x16,   "UnitWeaponSlot.AimHeading");
static_assert(offsetof(UnitWeaponSlot, AimPitch)              == 0x18,   "UnitWeaponSlot.AimPitch");
static_assert(offsetof(UnitWeaponSlot, Stockpile)             == 0x1A,   "UnitWeaponSlot.Stockpile");
static_assert(offsetof(UnitWeaponSlot, Flags)                 == 0x1B,   "UnitWeaponSlot.Flags");
static_assert(offsetof(UnitStruct, WeaponSlots)               == 0x04,   "UnitStruct.WeaponSlots");
static_assert(offsetof(UnitStruct, Weapon1Dotte)              == 0x1E,   "UnitWeapons[0].Stockpile");
static_assert(offsetof(UnitStruct, Data5_)                    == 0x58,   "UnitStruct weapon slots end");
static_assert(offsetof(UnitStruct, UnitOrders)                == 0x5C,   "UnitStruct.UnitOrders");
// ExtraWeapons.cpp runs the engine's weapon code for slots past the third from these.
static_assert(offsetof(UnitWeaponSlot, Target)                == 0x00,   "UnitWeaponSlot.Target");
static_assert(offsetof(UnitWeaponSlot, TargetSpot)            == 0x02,   "UnitWeaponSlot.TargetSpot");
static_assert(offsetof(UnitWeaponSlot, AimAnswer)             == 0x04,   "UnitWeaponSlot.AimAnswer");
static_assert(offsetof(UnitWeaponSlot, ZOffset)               == 0x10,   "UnitWeaponSlot.ZOffset");
static_assert(offsetof(UnitWeaponSlot, Reload)                == 0x14,   "UnitWeaponSlot.Reload");
static_assert(offsetof(UnitStruct, UnkPTR2)                   == 0x9A,   "UnitStruct script object");
static_assert(offsetof(UnitStruct, PendingEvents)             == 0xBA,   "UnitStruct.PendingEvents");
static_assert(offsetof(UnitStruct, ResourceObject)            == 0xBC,   "UnitStruct.ResourceObject");
static_assert(offsetof(UnitStruct, Owner_PlayerPtr1)          == 0xEC,   "UnitStruct.Owner_PlayerPtr1");
static_assert(offsetof(UnitStruct, ThisPlayer_ID)             == 0xF4,   "UnitStruct.ThisPlayer_ID");
static_assert(offsetof(UnitStruct, LastDamageType)            == 0xF5,   "UnitStruct.LastDamageType");
static_assert(offsetof(UnitDefStruct, weapon1)                == 0x1EE,  "UnitDefStruct.weapon1");
static_assert(offsetof(UnitDefStruct, weapon3)                == 0x1F6,  "UnitDefStruct.weapon3");
static_assert(offsetof(UnitDefStruct, wpri_badTargetCategory_MaskAryPtr) == 0x231, "UnitDefStruct bad-target masks");
static_assert(offsetof(UnitDefStruct, wspe_badTargetCategory_MaskAryPtr) == 0x239, "UnitDefStruct bad-target masks end");
static_assert(offsetof(UnitDefStruct, noChaseCategory_MaskAryPtr)        == 0x23D, "UnitDefStruct.noChaseCategory");
static_assert(offsetof(UnitDefStruct, UnitTypeMask_0)         == 0x241,  "UnitDefStruct.UnitTypeMask_0");
static_assert(offsetof(WeaponStruct, FireCallback)            == 0x60,   "WeaponTypedef fire function");
static_assert(offsetof(WeaponStruct, energypershot)           == 0xC0,   "WeaponTypedef.energypershot");
static_assert(offsetof(WeaponStruct, metalpershot)            == 0xC4,   "WeaponTypedef.metalpershot");
static_assert(offsetof(WeaponStruct, minbarrelangle)          == 0xC8,   "WeaponTypedef.minbarrelangle");
static_assert(offsetof(WeaponStruct, Range)                   == 0xDC,   "WeaponTypedef.range");
static_assert(offsetof(WeaponStruct, reloadtime)              == 0xE4,   "WeaponTypedef.reloadtime");
static_assert(offsetof(WeaponStruct, ID)                      == 0x10A,  "WeaponTypedef.ID");
static_assert(offsetof(PlayerStruct, Units)                   == 0x67,   "PlayerStruct.Units");
static_assert(offsetof(PlayerStruct, UnitsAry_End)            == 0x6B,   "PlayerStruct.UnitsAry_End");
static_assert(offsetof(PlayerStruct, AiConfig)                == 0x74,   "PlayerStruct.AiConfig");
static_assert(offsetof(PlayerStruct, AllyFlagAry)             == 0x108,  "PlayerStruct.AllyFlagAry");
static_assert(offsetof(ProjectileStruct, MuzzlePiece)         == 0x62,   "ProjectileStruct.MuzzlePiece");
static_assert(offsetof(ProjectileStruct, Inactive)            == 0x69,   "ProjectileStruct.Inactive");
static_assert(offsetof(ProjectileStruct, TargetUnitPtr)       == 0x4E,   "ProjectileStruct.TargetUnitPtr");
static_assert(offsetof(UnitDefStruct, brakerate)              == 0x19A,  "UnitDefStruct.brakerate");
static_assert(offsetof(ProjectileStruct, data0_1)             == 0x04,   "ProjectileStruct position (three 16.16 dwords)");
static_assert(offsetof(ProjectileStruct, XSpeed)              == 0x1C,   "ProjectileStruct.XSpeed");
static_assert(offsetof(ProjectileStruct, ZSpeed)              == 0x20,   "ProjectileStruct.ZSpeed");
static_assert(offsetof(ProjectileStruct, YSpeed)              == 0x24,   "ProjectileStruct.YSpeed");
static_assert(sizeof(Position_Dword)                          == 12,     "Position_Dword: three 16.16 dwords");
static_assert(offsetof(Position_Dword, z_)                    == 4,      "Position_Dword.z_");
static_assert(offsetof(Position_Dword, y_)                    == 8,      "Position_Dword.y_");
static_assert(offsetof(TAdynmemStruct, EndOfUnitsArray_p)     == 0x1435B,"TAdynmemStruct.EndOfUnitsArray_p");
static_assert(offsetof(TAdynmemStruct, Weapons)               == 0x2CF3, "TAdynmemStruct.Weapons");
static_assert(offsetof(TAdynmemStruct, UnitArraySlots)        == 0x14351,"TAdynmemStruct.UnitArraySlots");
static_assert(offsetof(TAdynmemStruct, BeginUnitsArray_p)     == 0x14357,"TAdynmemStruct.BeginUnitsArray_p");
static_assert(offsetof(TAdynmemStruct, LevelObjective)        == 0x391ED,"TAdynmemStruct.LevelObjective");
static_assert(offsetof(TAdynmemStruct, UNITINFOCount)         == 0x1438F,"TAdynmemStruct.UNITINFOCount");
static_assert(offsetof(TAdynmemStruct, UnitDef)               == 0x1439B,"TAdynmemStruct.UnitDef");
static_assert(offsetof(TAdynmemStruct, State_GUI_CallBack)    == 0x391F1,"TAdynmemStruct.State_GUI_CallBack");
static_assert(sizeof(FeatureDefStruct)                        == 0x100,  "FeatureDefStruct stride");
static_assert(sizeof(FeatureDefStruct::Name)                  == 0x80,   "FeatureDefStruct.Name");
static_assert(offsetof(FeatureDefStruct, Description)         == 0x80,   "FeatureDefStruct.Description");
static_assert(offsetof(FeatureDefStruct, FootprintX)          == 0x94,   "FeatureDefStruct.FootprintX");
static_assert(offsetof(FeatureDefStruct, FootprintZ)          == 0x96,   "FeatureDefStruct.FootprintZ");
static_assert(offsetof(FeatureDefStruct, Metal)               == 0xF0,   "FeatureDefStruct.Metal");
static_assert(offsetof(FeatureDefStruct, FeatureDead)         == 0xF4,   "FeatureDefStruct.FeatureDead");
static_assert(offsetof(FeatureDefStruct, FeatureMask)         == 0xFE,   "FeatureDefStruct.FeatureMask");
static_assert(offsetof(TAdynmemStruct, desktopGUI)            == 0x519,  "TAdynmemStruct.desktopGUI");
static_assert(offsetof(GUIInfo, TheActive_GUIMEM)             == 0x18,   "GUIInfo.TheActive_GUIMEM");
static_assert(offsetof(GUIInfo, UIChange_f)                   == 0x60,   "GUIInfo.UIChange_f");
static_assert(offsetof(GUIInfo, PressedGadgetIndex)           == 0x64,   "GUIInfo.PressedGadgetIndex");
static_assert(offsetof(GUIInfo, EditCaret)                    == 0x74,   "GUIInfo.EditCaret");
static_assert(offsetof(GUIInfo, HoveredGadgetIndex)           == 0x68,   "GUIInfo.HoveredGadgetIndex");
static_assert(offsetof(GUIInfo, MenuPalette)                  == 0xB2,   "GUIInfo.MenuPalette");
static_assert(offsetof(GUIInfo, field_4B2)                    == 0x4B2,  "GUIInfo.field_4B2");
static_assert(offsetof(GUIInfo, RadarObjecColor)              == 0x8B2,  "GUIInfo.RadarObjecColor");
static_assert(offsetof(TAdynmemStruct, WorldPalette)          == 0x143A7,"TAdynmemStruct.WorldPalette");
static_assert(offsetof(TAdynmemStruct, radlogo)               == 0x147DF,"TAdynmemStruct.radlogo");
static_assert(offsetof(TAStdioFile, Handle)                   == 0x10,   "TAStdioFile.Handle");
static_assert(sizeof(HPIStoredFile)                           == 0x09,   "HPIStoredFile size");
static_assert(offsetof(HPIStoredFile, Size)                   == 0x04,   "HPIStoredFile.Size");
static_assert(offsetof(HPIStoredFile, Packed)                 == 0x08,   "HPIStoredFile.Packed");
static_assert(sizeof(HPIArchive)                              == 0x118,  "HPIArchive size");
static_assert(offsetof(HPIArchive, Position)                  == 0x04,   "HPIArchive.Position");
static_assert(offsetof(HPIArchive, Directory)                 == 0x08,   "HPIArchive.Directory");
static_assert(offsetof(HPIArchive, OpenFiles)                 == 0x0C,   "HPIArchive.OpenFiles");
static_assert(offsetof(HPIArchive, KeepOpen)                  == 0x10,   "HPIArchive.KeepOpen");
static_assert(offsetof(HPIArchive, Path)                      == 0x14,   "HPIArchive.Path");
static_assert(sizeof(HPIDirectoryEntry)                       == 9,      "HPIDirectoryEntry size");
static_assert(offsetof(HPIDirectoryEntry, Child)              == 0x04,   "HPIDirectoryEntry.Child");
static_assert(offsetof(HPIDirectoryEntry, Flag)               == 0x08,   "HPIDirectoryEntry.Flag");
static_assert(sizeof(HPIDirectory)                            == 8,      "HPIDirectory size");
static_assert(sizeof(UnitCategoryEntry)                       == 8,      "UnitCategoryEntry size (0x488C67)");
static_assert(offsetof(UnitCategoryEntry, Name)               == 0x00,   "UnitCategoryEntry.Name (0x488C7E)");
static_assert(offsetof(HPIDirectoryEntry, Name)               == 0x00,   "HPIDirectoryEntry.Name");
static_assert(offsetof(HPIDirectory, Count)                   == 0x00,   "HPIDirectory.Count");
static_assert(offsetof(HPIArchive, DirectoryBlock)            == 0x08,   "HPIArchive.DirectoryBlock");
static_assert(offsetof(ProjectileStruct, Pos)                 == 0x04,   "ProjectileStruct.Pos");
static_assert(offsetof(UnitStruct, Script)                    == 0x9A,   "UnitStruct.Script");
static_assert(offsetof(UnitCategoryEntry, Mask)               == 0x04,   "UnitCategoryEntry.Mask (0x488CB5)");
static_assert(offsetof(EngineVector<UnitCategoryEntry>, first) == 0x04,  "the category map's begin (0x51E6B4)");
static_assert(offsetof(EngineVector<UnitCategoryEntry>, end)  == 0x08,   "the category map's end (0x51E6B8)");
static_assert(offsetof(HPIDirectory, First)                   == 0x04,   "HPIDirectory.First");
static_assert(offsetof(HPIDirectoryBlock, Root)               == 0x10,   "HPIDirectoryBlock.Root");
static_assert(sizeof(OPENTAFILE)                              == 0x118,  "OPENTAFILE size");
static_assert(offsetof(OPENTAFILE, Archive)                   == 0x04,   "OPENTAFILE.Archive");
static_assert(offsetof(OPENTAFILE, Stored)                    == 0x08,   "OPENTAFILE.Stored");
static_assert(offsetof(OPENTAFILE, Position)                  == 0x0C,   "OPENTAFILE.Position");
static_assert(offsetof(OPENTAFILE, PieceSizes)                == 0x10,   "OPENTAFILE.PieceSizes");
static_assert(offsetof(OPENTAFILE, Piece)                     == 0x14,   "OPENTAFILE.Piece");
static_assert(offsetof(OPENTAFILE, FilePath)                  == 0x18,   "OPENTAFILE.FilePath");
static_assert(sizeof(UnitLimitRow)                            == 0x62,   "UnitLimitRow stride");
static_assert(offsetof(UnitLimitRow, UnitIndex)               == 0x52,   "UnitLimitRow.UnitIndex");
static_assert(offsetof(UnitLimitRow, Limit)                   == 0x5A,   "UnitLimitRow.Limit");
static_assert(offsetof(GUIMEMSTRUCT, per_active)              == 0x00,   "GUIMEMSTRUCT.per_active");
static_assert(offsetof(GUIMEMSTRUCT, ControlsAry)             == 0x04,   "GUIMEMSTRUCT.ControlsAry");
static_assert(offsetof(GUIMEMSTRUCT, Background)              == 0x24,   "GUIMEMSTRUCT.Background");
static_assert(offsetof(_GUI0IDControl, OFFSCREEN_p)           == 0xBC,   "_GUI0IDControl.OFFSCREEN_p");
static_assert(sizeof(GUI0IDControl)                           == 0x15B,  "gadget record stride");
static_assert(sizeof(GUI1IDControl)                           == 0x15B,  "GUI1IDControl stride");
static_assert(sizeof(GUI2IDControl)                           == 0x15B,  "GUI2IDControl stride");
static_assert(sizeof(GUI3_4IDControl)                         == 0x15B,  "GUI3_4IDControl stride");
static_assert(sizeof(GUI5IDControl)                           == 0x15B,  "GUI5IDControl stride");
static_assert(offsetof(GUI0IDControl, xpos)                   == 0x13,   "GUI0IDControl.xpos");
static_assert(offsetof(GUI0IDControl, attribs)                == 0x1B,   "GUI0IDControl.attribs");
static_assert(offsetof(GUI0IDControl, active)                 == 0x29,   "GUI0IDControl.active");
static_assert(offsetof(GUI0IDControl, help)                   == 0x33,   "GUI0IDControl.help");
static_assert(offsetof(GUI0IDControl, totalgadgets)           == 0xB6,   "GUI0IDControl.totalgadgets");
static_assert(offsetof(GUI0IDControl, crdefault)              == 0xCC,   "GUI0IDControl.crdefault");
static_assert(offsetof(GUI0IDControl, escdefault)             == 0xDC,   "GUI0IDControl.escdefault");
static_assert(offsetof(GUI0IDControl, defaultfocus)           == 0xEC,   "GUI0IDControl.defaultfocus");
static_assert(offsetof(GUI1IDControl, text)                   == 0xB6,   "GUI1IDControl.text");
static_assert(offsetof(GUI1IDControl, stages)                 == 0x136,  "GUI1IDControl.stages");
static_assert(offsetof(GUI1IDControl, status_curnt)           == 0x137,  "GUI1IDControl.status_curnt");
static_assert(offsetof(GUI1IDControl, quickkey)               == 0x13A,  "GUI1IDControl.quickkey");
static_assert(offsetof(GUI1IDControl, grayedout)              == 0x13C,  "GUI1IDControl.grayedout");
static_assert(offsetof(GUI2IDControl, selected_i)             == 0xBA,   "GUI2IDControl.selected_i");
static_assert(offsetof(GUI2IDControl, maxtop)                 == 0xBE,   "GUI2IDControl.maxtop");
static_assert(offsetof(GUI2IDControl, count)                  == 0xC0,   "GUI2IDControl.count");
static_assert(offsetof(GUI2IDControl, itemtext)               == 0xC2,   "GUI2IDControl.itemtext");
static_assert(offsetof(GUI2IDControl, itemflags)              == 0xD6,   "GUI2IDControl.itemflags");
static_assert(offsetof(GUI2IDControl, itemheight)             == 0xDA,   "GUI2IDControl.itemheight");
static_assert(offsetof(GUI3_4IDControl, text)                 == 0xB6,   "GUI3_4IDControl.text");
static_assert(offsetof(GUI3_4IDControl, range)                == 0x136,  "GUI3_4IDControl.range");
static_assert(offsetof(GUI3_4IDControl, maxchars)             == 0x138,  "GUI3_4IDControl.maxchars");
static_assert(offsetof(GUI3_4IDControl, thick)                == 0x13C,  "GUI3_4IDControl.thick");
static_assert(offsetof(GUI3_4IDControl, knobpos)              == 0x140,  "GUI3_4IDControl.knobpos");
static_assert(offsetof(GUI3_4IDControl, knobsize)             == 0x142,  "GUI3_4IDControl.knobsize");
static_assert(offsetof(GUI3_4IDControl, scrollbarDisabled)    == 0x157,  "GUI3_4IDControl.scrollbarDisabled");
static_assert(offsetof(GUI5IDControl, text)                   == 0xB6,   "GUI5IDControl.text");
static_assert(offsetof(GUI5IDControl, link)                   == 0x136,  "GUI5IDControl.link");
static_assert(offsetof(TAProgramStruct, TAClass_Hwnd)         == 0x40,   "TAProgramStruct.TAClass_Hwnd");
static_assert(offsetof(TAProgramStruct, HAPIFILE_array)       == 0x618,  "TAProgramStruct.HAPIFILE_array");
static_assert(offsetof(TAProgramStruct, HAPIFILECount)        == 0x61C,  "TAProgramStruct.HAPIFILECount");
static_assert(offsetof(TAProgramStruct, Max_InputBuffer)      == 0xF2,   "TAProgramStruct.Max_InputBuffer");
static_assert(offsetof(TAProgramStruct, Total_InputBuffer)    == 0x16E,  "TAProgramStruct.Total_InputBuffer");
static_assert(offsetof(TAProgramStruct, ReadCount_InputBuffer) == 0x172, "TAProgramStruct.ReadCount_InputBuffer");
static_assert(offsetof(TAProgramStruct, MouseEvents_Max)      == 0x186,  "TAProgramStruct.MouseEvents_Max");
static_assert(offsetof(TAProgramStruct, MOUSE_EVENTS)         == 0x18A,  "TAProgramStruct.MOUSE_EVENTS");
static_assert(offsetof(TAProgramStruct, MouseEvents_Write)    == 0x18E,  "TAProgramStruct.MouseEvents_Write");
static_assert(offsetof(TAProgramStruct, MouseEvents_Read)     == 0x192,  "TAProgramStruct.MouseEvents_Read");
static_assert(offsetof(TAProgramStruct, PointerByFlip) == 0x1CE && offsetof(TAProgramStruct, PointerShown) == 0x1D2, "TAProgramStruct.PointerByFlip");
static_assert(offsetof(WeaponStruct, EdgeEffectivnes)         == 0xD8,   "WeaponTypedef.edgeeffectiveness");
static_assert(offsetof(TAdynmemStruct, NumProjectiles)        == 0x141F3, "PROJECTILES_ARRAY_Count");
static_assert(offsetof(TAdynmemStruct, FeatureMapSizeX)       == 0x14233, "TNTMemStruct.TilesWidth");
static_assert(offsetof(TAdynmemStruct, FeatureMapSizeY)       == 0x14237, "TNTMemStruct.TilesHeight");
static_assert(offsetof(TAdynmemStruct, MAPPED_MEMORY_p)       == 0x14273, "TNTMemStruct.MAPPED_MEMORY");
static_assert(offsetof(TAdynmemStruct, LosType)               == 0x14281, "TNTMemStruct.SightType");
static_assert(offsetof(TAdynmemStruct, FeatureMap)            == 0x14287, "TNTMemStruct.MAP_STATE_ARRAY_2D");
static_assert(offsetof(TAdynmemStruct, SortGridBuckets_p)     == 0x1429F, "sort grid buckets");
static_assert(offsetof(TAdynmemStruct, SortGridCols)          == 0x142A3, "sort grid cols");
static_assert(offsetof(TAdynmemStruct, OffMapBucket_p)        == 0x142B7, "off-map bucket");
static_assert(offsetof(TAdynmemStruct, MinimapRect)           == 0x142CB, "MinimapRect (data20 split)");
static_assert(offsetof(TAdynmemStruct, MinimapClickRect)      == 0x142BB, "MinimapClickRect (data20b)");
static_assert(offsetof(TAdynmemStruct, GafBankCount) == 0x147AB && offsetof(TAdynmemStruct, GafBanks) == 0x147AF, "TAdynmemStruct.GafBanks");
static_assert(offsetof(TAdynmemStruct, radlogo)               == 0x147DF, "TAdynmemStruct.radlogo");
static_assert(offsetof(TAdynmemStruct, logos_GAF)             == 0x148D7, "TAdynmemStruct.logos_GAF");
static_assert(offsetof(TAdynmemStruct, DesiredWidth) == 0x37F1B && offsetof(TAdynmemStruct, DesiredHeight) == 0x37F1F, "TAdynmemStruct.DesiredWidth");
static_assert(offsetof(TAdynmemStruct, SoftwareDebugMode)     == 0x37F2F, "TAdynmemStruct.SoftwareDebugMode");
static_assert(offsetof(TAdynmemStruct, DownloadRecordCount) == 0x391C7 && offsetof(TAdynmemStruct, DownloadRecords) == 0x391CB, "TAdynmemStruct.DownloadRecords");
static_assert(offsetof(TAdynmemStruct, ShowRangeUnitIndex)    == 0x37E9C, "TAdynmemStruct.ShowRangeUnitIndex");
static_assert(offsetof(TAdynmemStruct, DesktopGUIState)       == 0x37EBE, "TAdynmemStruct.DesktopGUIState");
static_assert(offsetof(TAdynmemStruct, BuildUnitID)           == 0x2CC4, "TAdynmemStruct.BuildUnitID");
static_assert(offsetof(TAdynmemStruct, GameSreen_Rect)        == 0x37E27, "TAdynmemStruct.GameSreen_Rect");
static_assert(offsetof(TAdynmemStruct, ScreenWidth) == 0x37E1F && offsetof(TAdynmemStruct, ScreenHeight) == 0x37E23, "TAdynmemStruct.ScreenWidth");
static_assert(offsetof(GUIInfo, field_AB6)                    == 0xAB6, "GUIInfo.field_AB6");
static_assert(offsetof(UnitDefStruct, GUINum) == 0x22E && offsetof(UnitDefStruct, bmcode) == 0x22F, "UnitDefStruct.GUINum");
static_assert(offsetof(TAProgramStruct, Cursor)               == 0x1B2, "TAProgramStruct.Cursor");
static_assert(offsetof(TAdynmemStruct, RaceSideDataAry)       == 0x37F5B - offsetof(RaceSideData, nameprefix), "TAdynmemStruct.RaceSideDataAry");
static_assert(offsetof(UnitStruct, EnergyMake) == 0xCC && offsetof(UnitStruct, EnergyUse) == 0xD0
	&& offsetof(UnitStruct, MetalMake) == 0xE4 && offsetof(UnitStruct, MetalUse) == 0xE8, "UnitStruct economy (data17_2 split)");
static_assert(offsetof(TAdynmemStruct, LOS_Sight_PlayerID)    == 0x2A43, "cViewPlayerID");
static_assert(offsetof(TAdynmemStruct, Pathfinder_p)          == 0x14207, "the pathfinder object (data13b split)");
static_assert(offsetof(TAdynmemStruct, DrawRowBuckets_p)      == 0x141FB, "TNTMemStruct.DrawRowBuckets_p");
static_assert(offsetof(TAdynmemStruct, DrawRowWritePtrs_p)    == 0x141FF, "TNTMemStruct.DrawRowWritePtrs_p");
static_assert(offsetof(TAdynmemStruct, DrawRowCounts_p)       == 0x14203, "TNTMemStruct.DrawRowCounts_p");
static_assert(offsetof(TAdynmemStruct, DrawRowWidth)          == 0x1424B, "TNTMemStruct.DrawRowWidth");
static_assert(offsetof(TAdynmemStruct, DrawRows)              == 0x1424F, "TNTMemStruct.DrawRows");
static_assert(offsetof(UnitDefStruct, ModelBoundsFx)          == 0x15E,   "UNITINFO ModelBoundsFx");
static_assert(offsetof(UnitStruct, ZBufferFlag)               == 0x114,   "UnitStruct.ZBufferFlag");
static_assert(sizeof(UnitStruct)                              == 0x118,   "UnitStruct size changed");
static_assert(offsetof(_GUI0IDControl, width)                 == 0x17,    "a gadget's width (0x444B47)");
static_assert(offsetof(_GUI0IDControl, height)                == 0x19,    "a gadget's height (0x444B43)");
static_assert(offsetof(TAdynmemStruct, LoadProgress)          == 0x38D70, "the loading bar (data_33_pre split)");
static_assert(offsetof(TAdynmemStruct, SavedGame)             == 0x38D6B, "the saved game (data_33_pre split)");
static_assert(offsetof(TAdynmemStruct, LoadFlags)             == 0x38D75, "the load word (data_33_pre split)");
static_assert(offsetof(TAdynmemStruct, ParticleLayers)        == 0x38D77, "particle layer table");
static_assert(offsetof(UnitStruct, Mover)                     == 0x00,    "UnitStruct mover");
static_assert(offsetof(UnitStruct, BuildWorkFlags)            == 0xBB,    "UnitStruct.BuildWorkFlags");
static_assert(offsetof(UnitOrdersStruct, LeashOriginX)        == 0x2E,    "UnitOrdersStruct.LeashOriginX");
static_assert(offsetof(UnitOrdersStruct, LeashOriginZ)        == 0x30,    "UnitOrdersStruct.LeashOriginZ");
static_assert(offsetof(UnitOrdersStruct, RemeberX)            == 0x32,    "UnitOrdersStruct.RemeberX (0x43A10F)");
static_assert(offsetof(UnitOrdersStruct, RemeberY)            == 0x34,    "UnitOrdersStruct.RemeberY (0x43A10F)");
static_assert(offsetof(UnitOrdersStruct, BuildCount)          == 0x3A,    "UnitOrdersStruct.BuildCount");
static_assert(offsetof(UnitOrdersStruct, OrderParam3)         == 0x3E,    "UnitOrdersStruct.OrderParam3");
static_assert(sizeof(GUI1IDControl)                           == 0x15B,   "GUI1IDControl stride");
static_assert(offsetof(GUI1IDControl, gafSequence)            == 0x2F,    "GUI1IDControl.gafSequence");
static_assert(offsetof(GUI1IDControl, quickkey)               == 0x13A,   "GUI1IDControl.quickkey");
static_assert(offsetof(GUI1IDControl, frameIndex)             == 0x13B,   "GUI1IDControl.frameIndex");
static_assert(sizeof(COBHandle)                               == 0x19,    "COBHandle stride");
static_assert(offsetof(COBHandle, orderFunctionPointer)       == 0x04,    "COBHandle.orderFunctionPointer");
static_assert(sizeof(ParticleLayerStruct)                     == 0x10,    "particle layer stride");

static_assert(offsetof(GUIInfo, BuildMenuDirectory) == 0x9B6, "Native build-menu directory moved");
static_assert(offsetof(TAdynmemStruct, desktopGUI) + offsetof(GUIInfo, WeaponColorLut) == 0xDCB, "GUIInfo::WeaponColorLut moved");
static_assert(offsetof(GUIInfo, GUIUpdated_b) == 0xCCA, "Native GUI redraw flag moved");
static_assert(sizeof(GUIInfo) == 0xCCE, "Native GUI context size changed");
static_assert(offsetof(UnitDefStruct, Side) == 0xA0, "Native constructor faction moved");

static_assert(sizeof(UnitMoverStruct)                            == 0x2F,    "UnitMoverStruct size");
static_assert(offsetof(UnitMoverStruct, MoveCourse)              == 0x00,    "UnitMoverStruct.MoveCourse");
static_assert(offsetof(UnitMoverStruct, MovementClass)           == 0x04,    "UnitMoverStruct.MovementClass");
static_assert(offsetof(UnitMoverStruct, Speed)                   == 0x20,    "UnitMoverStruct.Speed");
static_assert(offsetof(UnitMoverStruct, TurnStep)                == 0x24,    "UnitMoverStruct.TurnStep");
static_assert(offsetof(UnitMoverStruct, Velocity)                == 0x08,    "UnitMoverStruct.Velocity");
static_assert(offsetof(AirCourseStruct, vtable)                  == 0x00,    "AirCourseStruct.vtable");
static_assert(offsetof(AirCourseStruct, Goal)                    == 0x04,    "AirCourseStruct.Goal");
static_assert(offsetof(AirCourseStruct, Unit)                    == 0x08,    "AirCourseStruct.Unit");
static_assert(offsetof(AirCourseStruct, TargetX)                 == 0x0C,    "AirCourseStruct.TargetX");
static_assert(offsetof(AirCourseStruct, TargetHeight)            == 0x10,    "AirCourseStruct.TargetHeight");
static_assert(offsetof(AirCourseStruct, TargetZ)                 == 0x14,    "AirCourseStruct.TargetZ");
static_assert(sizeof(AirCourseStruct)                            == 0x18,    "AirCourseStruct: the first 0x18 bytes");
static_assert(offsetof(UnitMoverStruct, ClaimStamp)              == 0x26,    "UnitMoverStruct.ClaimStamp");
static_assert(offsetof(UnitMoverStruct, Flags)                   == 0x2E,    "UnitMoverStruct.Flags");
static_assert(offsetof(HAPINETStruct, fromDpid)                  == 0x4B5,   "HAPINETStruct.fromDpid");
static_assert(offsetof(HAPINETStruct, toDpid)                    == 0x4B9,   "HAPINETStruct.toDpid");
static_assert(offsetof(TAdynmemStruct, hapinet)                  == 0x14,    "TAdynmemStruct.hapinet");
static_assert(offsetof(TAdynmemStruct, PacketBufferSize)         == 0x2A34,  "TAdynmemStruct.PacketBufferSize");
static_assert(offsetof(TAdynmemStruct, PacketBuffer_p)           == 0x2A38,  "TAdynmemStruct.PacketBuffer_p");
static_assert(offsetof(TAdynmemStruct, MapSizeX)                 == 0x1422B, "TAdynmemStruct.MapSizeX");
static_assert(offsetof(TAdynmemStruct, MapSizeY)                 == 0x1422F, "TAdynmemStruct.MapSizeY");
static_assert(offsetof(TAdynmemStruct, UNITINFOCount_SignificantBitsCount) == 0x14393, "TAdynmemStruct.UNITINFOCount_SignificantBitsCount");
static_assert(offsetof(TAdynmemStruct, PlayerUnitsNumber_Skim)   == 0x37EE6, "TAdynmemStruct.PlayerUnitsNumber_Skim");
static_assert(offsetof(TAdynmemStruct, RaceCounter)              == 0x37F39, "TAdynmemStruct.RaceCounter");
static_assert(offsetof(TAdynmemStruct, _32xLogos)                == 0x148DB, "TAdynmemStruct._32xLogos");
static_assert(offsetof(TAdynmemStruct, GuiSoundCount)            == 0x33A0F, "TAdynmemStruct.GuiSoundCount");
static_assert(offsetof(TAdynmemStruct, ScreenWidth)              == 0x37E1F, "TAdynmemStruct.ScreenWidth");
static_assert(offsetof(TAdynmemStruct, RaceSideDataAry)          == 0x37F3D, "TAdynmemStruct.RaceSideDataAry");
static_assert(sizeof(RaceSideData)                               == 0x232,   "RaceSideData stride");
static_assert(offsetof(RaceSideData, commanderUnitName)          == 0x22,    "RaceSideData.commanderUnitName");
static_assert(offsetof(TAdynmemStruct, GameTime)                 == 0x38A47, "TAdynmemStruct.GameTime");
static_assert(sizeof(GameListRow) == 0x54, "GameListRow's size");
static_assert(offsetof(GameListRow, Name) == 0x18, "GameListRow::Name moved");
static_assert(offsetof(GameListRow, Instance) == 0x38, "GameListRow::Instance moved");
static_assert(offsetof(HAPINETStruct, GameList) == 0x4BD, "HAPINETStruct::GameList moved");
static_assert(offsetof(HAPINETStruct, GameCount) == 0x4E9, "HAPINETStruct::GameCount moved");
static_assert(offsetof(TAdynmemStruct, IsGamePaused)             == 0x38A51, "TAdynmemStruct.IsGamePaused");
static_assert(offsetof(PlayerStruct, WholeUnitsCounters)         == 0x140,   "PlayerStruct.WholeUnitsCounters");
static_assert(offsetof(PlayerStruct, UnitsNumber)                == 0x144,   "PlayerStruct.UnitsNumber");
static_assert(offsetof(PlayerStruct, PlayerAryIndex)             == 0x146,   "PlayerStruct.PlayerAryIndex");
static_assert(offsetof(UnitStruct, Health)                       == 0x108,   "UnitStruct.Health");

#pragma pack()


#endif
