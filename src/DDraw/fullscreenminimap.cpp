// .text:00483638 0B4 8B D8                                                           mov     ebx, eax
// 	.text:0048363A 0B4 8B 03                                                           mov     eax, [ebx]
// .text:0048363C 0B4 3D 20 10 00 00                                                  cmp     eax, 4128
#include "config.h"
#if HARDWARE_RENDERER_ENABLE
#include "HardwareFrameBridge.h"
#include "ModelRenderer.h"
#endif
#include "oddraw.h"


#include "hook/hook.h"
#include "hook/etc.h"
#include "tamem.h"
#include "tafunctions.h"
#include "mapParse.h"
#include "gameredrawer.h"
#include "UnitDrawer.h"
#include "mappedmap.h"
#include "PCX.H"

#include "megamaptastuff.h "
#include "ProjectilesMap.h"
#include "MegamapControl.h"
#if LUA_ENABLE
#include "FloatingHud.h"
#endif
#include "fullscreenminimap.h"
#include "dialog.h"
#include "gaf.h"
#include "iddrawsurface.h"
#include "Profiler.h"

#include <vector>
using namespace std;
#include "TAConfig.h"

#if USEMEGAMAP

int __stdcall LoadMap_Routine (PInlineX86StackBuffer X86StrackBuffer)
{
	TNTHeaderStruct * TNTPtr= (TNTHeaderStruct *)X86StrackBuffer->Eax;
	FullScreenMinimap * thethis= (FullScreenMinimap * )(X86StrackBuffer->myInlineHookClass_Pish->ParamOfHook);

	
	thethis->InitMinimap ( TNTPtr);
	return 0;
}

int __stdcall BuiltInMinimapReady_Routine(PInlineX86StackBuffer X86StrackBuffer)
{
	FullScreenMinimap* thethis =
		(FullScreenMinimap*)(X86StrackBuffer->myInlineHookClass_Pish->ParamOfHook);

	__try
	{
		thethis->RefreshBuiltInMinimap();
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		// Keep TA's original minimap if the replacement cannot be generated.
	}

	return 0;
}

FullScreenMinimap::FullScreenMinimap(BOOL Doit, int FPSlimit)
{
	IDDrawSurface::OutptTxt ( "FullScreenMinimap init");
	LoadMap_hook= NULL;
	BuiltInMinimapReady_hook= NULL;
	Widget_p= NULL;
	MyMinimap_p= NULL;
	GameDrawer= NULL;
	UnitsMap= NULL;
	Mapped_p= NULL;
	ProjectilesMap_p= NULL;
	TAStuff= NULL;

	KeepActive= NULL;
	KeepActive1= NULL;
	DrawTAScreen_hok= NULL;
	DrawTAScreenEnd_hok= NULL;


	MegamapVirtualKey= VK_TAB;

	Blit_b= FALSE;
	Flipping= FALSE;



	Controler= NULL;


	VidMem= FALSE;

	DrawBackground=  TRUE;
	DrawMapped= TRUE;
	DrawProjectile=  TRUE;
	DrawUnits= TRUE;
	DrawMegamapRect=  TRUE;
	DrawMegamapBlit=  TRUE;
	DrawSelectAndOrder= TRUE;
	DrawMegamapCursor=  TRUE;
	DrawMegamapTAStuff= TRUE;

	DoubleClickMoveMegamap=  FALSE;
	WheelMoveMegaMap= TRUE;
	WheelZoom=  TRUE;

	UseSurfaceCursor= FALSE;

	MaxIconWidth= ICONMAXWIDTH;
	MaxIconHeight= ICONMAXHEIGHT;



	memset ( &MegamapRect, 0, sizeof(RECT) );
	memset ( &MegaMapInscren, 0, sizeof(RECT) );
	memset ( &TAMAPTAPos, 0, sizeof(RECT) );

	MegamapWidth= 0;
	MegamapHeight= 0;

	Do_b= Doit;

	megamapFps = FPSlimit;
	if (Doit)
	{
		
		LoadMap_hook= new InlineSingleHook ( LoadMap_Addr , 5, INLINE_5BYTESLAGGERJMP, LoadMap_Routine);
		
		LoadMap_hook->SetParamOfHook ( (LPVOID)this);
		GameDrawer= new TAGameAreaReDrawer;

		if (MyConfig->GetIniBool("EnhancedBuiltInMinimap", TRUE))
		{
			// TA has just created RadarPicture at this point. Replace only its
			// terrain image; TA continues to draw mapping, LOS and unit blips.
			BuiltInMinimapReady_hook = new InlineSingleHook(
				BuiltInMinimapReady_Addr,
				5,
				INLINE_5BYTESLAGGERJMP,
				BuiltInMinimapReady_Routine);
			BuiltInMinimapReady_hook->SetParamOfHook((LPVOID)this);
		}

	}



	
	DrawTAScreen_hok= new InlineSingleHook ( (unsigned int)DrawGameScreen_Addr, 5, 
		INLINE_5BYTESLAGGERJMP, BlockTADraw);

	DrawTAScreen_hok->SetParamOfHook ( reinterpret_cast<LPVOID>(this));


	DrawTAScreenBlit_hok= new InlineSingleHook ( (unsigned int)DrawTAScreenBlitAddr, 5, 
		INLINE_5BYTESLAGGERJMP, ForceTADrawBlit);

	DrawTAScreenBlit_hok->SetParamOfHook ( reinterpret_cast<LPVOID>(this));


	

	//DrawTAScreenEnd_hok= new InlineSingleHook ( (unsigned int)DrawGameScreenEnd_Addr, 5, 
	//	INLINE_5BYTESLAGGERJMP, DischargeTADraw);

	//DrawTAScreenEnd_hok->SetParamOfHook ( reinterpret_cast<LPVOID>(this));


}


FullScreenMinimap::~FullScreenMinimap (void)
{
#if LUA_ENABLE
	FreeWidgetPicture ( );
#endif

	if (NULL!=LoadMap_hook)
	{
		delete LoadMap_hook;
	}
	if (NULL!=BuiltInMinimapReady_hook)
	{
		delete BuiltInMinimapReady_hook;
	}
	if (NULL!=MyMinimap_p)
	{
		delete MyMinimap_p;
	}
	if (NULL!=GameDrawer)
	{
		delete GameDrawer;
	}

	if (NULL!=Mapped_p)
	{
		delete Mapped_p;
	}

	if (NULL!=ProjectilesMap_p)
	{
		delete ProjectilesMap_p;
	}

	if (NULL!=Controler)
	{
		delete Controler;
	}

	if (TAStuff)
	{
		delete TAStuff;

	}
	if(DrawTAScreen_hok)
	{
		delete DrawTAScreen_hok;
		DrawTAScreen_hok= NULL;
	}
	if(DrawTAScreenBlit_hok)
	{
		delete DrawTAScreenBlit_hok;
		DrawTAScreenBlit_hok= NULL;
	}

	
// 
// 	if (DrawTAScreenEnd_hok)
// 	{
// 		delete DrawTAScreenEnd_hok;
// 		DrawTAScreenEnd_hok= NULL;
// 	}

	if (KeepActive)
	{
		delete KeepActive;
		KeepActive= NULL;

	}
	if (KeepActive1)
	{
		delete KeepActive1;
		KeepActive1= NULL;
	}
}

// The units' layer at a size, with the options of the megamap's own.
UnitsMinimap * FullScreenMinimap::NewUnitsMap (int Width, int Height)
{
	return new UnitsMinimap (  this, Width, Height,
		MyConfig->GetIniInt ( "MegamapRadarMinimum", -1),
		MyConfig->GetIniInt ( "MegamapSonarMinimum", -1),
		MyConfig->GetIniInt ( "MegamapSonarJamMinimum", -1),
		MyConfig->GetIniInt ( "MegamapRadarJamMinimum", -1),
		MyConfig->GetIniInt ( "MegamapAntiNukeMinimum", -1),
		MyConfig->GetIniInt ( "MegamapWeapon1Color", -1),
		MyConfig->GetIniInt ( "MegamapWeapon2Color", -1),
		MyConfig->GetIniInt ( "MegamapWeapon3Color", -1),
		MyConfig->GetIniInt ( "MegamapRadarColor", -1),
		MyConfig->GetIniInt ( "MegamapSonarColor", -1),
		MyConfig->GetIniInt ( "MegamapRadarJamColor", -1),
		MyConfig->GetIniInt ( "MegamapSonarJamColor", -1),
		MyConfig->GetIniInt ( "MegamapAntinukeColor", -1),
		MyConfig->GetIniBool ( "UnderAttackFlash", FALSE),
		DataShare->PlayerDotColors);
}

void FullScreenMinimap::InitMinimap (TNTHeaderStruct * TNTPtr, RECT * GameScreen)
{
	if (!(IDirectDraw*)LocalShare->TADirectDraw)
	{
		return ;
	}

	QuitMegaMap ( );
#if LUA_ENABLE
	FreeWidgetPicture ( );
#endif
	if (MyMinimap_p)
	{
		delete MyMinimap_p;
		MyMinimap_p= NULL;
	}

// 	if (NULL==GameDrawer->GameAreaSurfaceFront_ptr)
// 	{
// 		GameDrawer->InitOwnSurface ( (IDirectDraw*)LocalShare->TADirectDraw, ! VsyncOn);
// 	}
// 	
	if (NULL==GameScreen)
	{
		GameScreen= GameDrawer->TAWGameAreaRect ( NULL);
	}

	int GameWidth= GameScreen->right- GameScreen->left;
	int GameHeight= GameScreen->bottom- GameScreen->top;
#if LUA_ENABLE
	// The floating HUD's parts lie on the map's edges; the picture stays clear of them. The hidden
	// margin is as wide as the parts, so the visible map less that margin is what is left.
	const bool floating= FloatingHud::FrameIsLarger ( );
	if (floating)
	{
		GameWidth-= FloatingHud::MARGIN_LEFT;
		GameHeight-= FloatingHud::MARGIN_TOP+ FloatingHud::MARGIN_BOTTOM;
	}
#endif

	POINT MinimapAspect;

	MyMinimap_p= new TNTtoMiniMap ( GameWidth, GameHeight);

	if (MyMinimap_p)
	{
		MyMinimap_p->MapFromTNTInMem ( reinterpret_cast<LPVOID>(TNTPtr));

		MyMinimap_p->PictureInfo ( NULL, &MinimapAspect);

		GameDrawer->TAWGameAreaRect ( &MegaMapInscren);
#if LUA_ENABLE
		if (floating)
		{
			MegaMapInscren.left+= FloatingHud::MARGIN_LEFT;
			MegaMapInscren.top+= FloatingHud::MARGIN_TOP;
			MegaMapInscren.bottom-= FloatingHud::MARGIN_BOTTOM;
		}
#endif

		MegamapWidth= MinimapAspect.x;
		MegamapHeight= MinimapAspect.y;

		MegamapRect.right= MegaMapInscren.right- MegaMapInscren.left;
		MegamapRect.bottom= MegaMapInscren.bottom- MegaMapInscren.top;
		MegamapRect.top= 0;
		MegamapRect.left= 0;

		if ((MegamapWidth<MegamapRect.right)
			&&(2<(MegamapRect.right- MegamapWidth)))
		{
			MegamapRect.left= (MegamapRect.right- MegamapWidth)/ 2;
			MegamapRect.right= MegamapRect.left+ MegamapWidth;
		}

		if ((MegamapHeight<MegamapRect.bottom)
			&&(2<(MegamapRect.bottom- MegamapHeight)))
		{
			MegamapRect.top= (MegamapRect.bottom- MegamapHeight)/ 2;
			MegamapRect.bottom= MegamapRect.top+ MegamapHeight;
		}

		MegaMapInscren.top= MegaMapInscren.top+ MegamapRect.top;
		MegaMapInscren.bottom= MegaMapInscren.top+ MegamapHeight;
		MegaMapInscren.left= MegaMapInscren.left+ MegamapRect.left;
		MegaMapInscren.right= MegaMapInscren.left+ MegamapWidth;
#if LUA_ENABLE
		// MegamapRect is a place in the game area's picture, which starts under the hidden margin.
		if (floating)
		{
			OffsetRect ( &MegamapRect, FloatingHud::MARGIN_LEFT, FloatingHud::MARGIN_TOP);
		}
#endif

		TAMAPTAPos.left= 0;
		TAMAPTAPos.top= 0;
		TAMAPTAPos.right= (TNTPtr->Width- 1)* 16;
		TAMAPTAPos.bottom= (TNTPtr->Height- 4)* 16;


		if (UnitsMap)
		{
			delete UnitsMap;
			UnitsMap= NULL; 
		}

		DrawBackground= MyConfig->GetIniBool ( "DrawBackground", TRUE);
		DrawMapped= MyConfig->GetIniBool ( "DrawMapped", TRUE);
		DrawProjectile= MyConfig->GetIniBool ( "DrawProjectile", TRUE);
		DrawUnits= MyConfig->GetIniBool ( "DrawUnits", TRUE);
		DrawMegamapRect= MyConfig->GetIniBool ( "DrawMegamapRect", TRUE);
		DrawMegamapBlit= MyConfig->GetIniBool ( "DrawMegamapBlit", TRUE);
		DrawSelectAndOrder= MyConfig->GetIniBool ( "DrawSelectAndOrder", TRUE);
		DrawMegamapCursor= MyConfig->GetIniBool ( "DrawMegamapCursor", TRUE);

		DrawMegamapTAStuff= MyConfig->GetIniBool ( "DrawMegamapTAStuff", TRUE);

		DoubleClickMoveMegamap=  MyConfig->GetIniBool ( "DoubleClickMoveMegamap", FALSE);
		WheelMoveMegaMap= MyConfig->GetIniBool ( "WheelMoveMegaMap", TRUE);
		WheelZoom= MyConfig->GetIniBool ( "WheelZoom", TRUE);


		UseSurfaceCursor= MyConfig->GetIniBool ( "UseSurfaceCursor", FALSE);


		MaxIconWidth= MyConfig->GetIniInt ( "MaxIconWidth", ICONMAXWIDTH) ;
		MaxIconHeight=  MyConfig->GetIniInt ( "MaxIconHeight", ICONMAXHEIGHT) ;
		
		UnitsMap= NewUnitsMap ( MinimapAspect.x, MinimapAspect.y);
		//UnitsMap->InitSurface ( (IDirectDraw*)LocalShare->TADirectDraw, !VsyncOn);


		if (Mapped_p)
		{
			delete Mapped_p;
			Mapped_p= NULL;
		}
		const int tntFeatureDefCount = TNTPtr ? (TNTPtr->tileanims > 0 ? TNTPtr->tileanims : 0) : -1;
		Mapped_p= new MappedMap ( MinimapAspect.x, MinimapAspect.y, tntFeatureDefCount);

		if (NULL!=Controler)
		{
			Controler->Init ( this, &MegaMapInscren, &TAMAPTAPos, GameScreen, MaxIconWidth, MaxIconHeight, MegamapVirtualKey, WheelMoveMegaMap, DoubleClickMoveMegamap, WheelZoom);
		}
		else
		{
			Controler= new MegaMapControl ( this, &MegaMapInscren, &TAMAPTAPos, GameScreen, MaxIconWidth, MaxIconHeight, MegamapVirtualKey, WheelMoveMegaMap, DoubleClickMoveMegamap, WheelZoom);
		}

		if (TAStuff)
		{
			TAStuff->Init ( this, &MegaMapInscren, &TAMAPTAPos, GameScreen, MaxIconWidth, MaxIconHeight, UseSurfaceCursor);
		}
		else
		{
			TAStuff= new MegamapTAStuff ( this, &MegaMapInscren, &TAMAPTAPos, GameScreen, MaxIconWidth, MaxIconHeight, UseSurfaceCursor);
		}

		if (ProjectilesMap_p)
		{
			delete ProjectilesMap_p;
		}
		if (UnitsMap)
		{
			ProjectilesMap_p= new ProjectileMap ( this, UnitsMap);
		}

		//
		InitSurface ( (IDirectDraw*)LocalShare->TADirectDraw);
	}
}

void FullScreenMinimap::RefreshBuiltInMinimap()
{
	if (MyMinimap_p == NULL || TAmainStruct_PtrPtr == NULL ||
		*TAmainStruct_PtrPtr == NULL)
	{
		return;
	}

	TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
	RadarPicStruct* radar = ta->RadarPicture;
	if (radar == NULL || radar->PixelPTR == NULL ||
		radar->XSize <= 0 || radar->YSize <= 0 ||
		radar->XSize > 126 || radar->YSize > 126)
	{
		return;
	}

	// TA has already imported the raw TNT by the time this hook runs. Use its
	// live minimap image descriptor rather than the megamap loader's pointers
	// into the temporary decompressed TNT buffer. The descriptor layout is the
	// one consumed by TA's 0x004B95A0 downscaler: WORD width/height at +0/+2
	// and the indexed pixel buffer at +0x10. The descriptor pointer itself is
	// at TAdynmem +0x1426B; the old reverse-engineered MinimapMEMORY_p member
	// is offset incorrectly, so use the verified executable offset directly.
	const BYTE* storedDescriptor = *reinterpret_cast<BYTE* const*>(
		reinterpret_cast<const BYTE*>(ta) + 0x1426B);
	if (storedDescriptor == NULL)
	{
		return;
	}

	const int storedWidth =
		*reinterpret_cast<const WORD*>(storedDescriptor);
	const int storedHeight =
		*reinterpret_cast<const WORD*>(storedDescriptor + 2);
	const BYTE* storedBits =
		*reinterpret_cast<BYTE* const*>(storedDescriptor + 0x10);

	MyMinimap_p->RenderStoredMinimapAtSize(
		reinterpret_cast<LPBYTE>(radar->PixelPTR),
		radar->XSize,
		radar->YSize,
		storedBits,
		storedWidth,
		storedHeight,
		storedWidth);
}

void FullScreenMinimap::Set (int VirtualKey)
{
	MegamapVirtualKey= VirtualKey;
	//VidMem= VidMem_a;

	if (Controler)
	{
		Controler->Set ( VirtualKey);
	}
}
void FullScreenMinimap::SetVid (BOOL VidMem_a)
{
	
	VidMem= VidMem_a;


}

// Per-draw SEH wrappers, one per function so MSVC will let us use
// PROFILE_SCOPE at each call site (it forbids __try alongside C++
// destructors). An AV in any one wrapper no longer aborts the rest of
// the sequence (was: single outer __try) — still best-effort drawing.
static bool MM_TryPictureInfo(TNTtoMiniMap* mm, LPBYTE* outBits, POINT* outAspect)
{
	__try { mm->PictureInfo(outBits, outAspect); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool MM_TryMappedPictureInfo(MappedMap* mm, LPBYTE* outBits, POINT* outAspect)
{
	__try { mm->PictureInfo(outBits, outAspect); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool MM_TryNowDrawMapped(MappedMap* mm, LPBYTE bits, POINT* aspect)
{
	__try { return mm->NowDrawMapped(bits, aspect); }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool MM_TryNowDrawProjectile(ProjectileMap* pm, LPBYTE bits, POINT* aspect)
{
	__try { pm->NowDrawProjectile(bits, aspect); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool MM_TryNowDrawUnits(UnitsMinimap* um, LPBYTE bits, POINT* aspect)
{
	__try { um->NowDrawUnits(bits, aspect); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void FullScreenMinimap::Blit(LPDIRECTDRAWSURFACE DestSurf)
{
	static DWORD LastTick= 0;
	static DWORD CurrentTick= 0;;

	if (Do_b
		&&Blit_b)
	{
		if (gameingstate::EXITGAME==(*TAmainStruct_PtrPtr)->GameStateMask)
		{
			return ;
		}
		if (TAInGame==DataShare->TAProgress)
		{
			//IDDrawSurface::OutptTxt ( "FullScreenMinimap blit");



			CurrentTick= GetTickCount ( );
			//i++;

			if (!megamapFps || (LastTick+ 1000/megamapFps)<CurrentTick)
			{//
				if (!Flipping)
				{
					PROFILE_SCOPE("MM.UpdateGate");
					Flipping= TRUE;

					LastTick= CurrentTick;
					//i= 0;
					POINT Aspect;
					LPBYTE PixelBits;

					if (MyMinimap_p)
					{
						bool stateOk = true;
						if (DrawBackground)
						{
							PROFILE_SCOPE("MM.PictureInfo_Bg");
							MM_TryPictureInfo(MyMinimap_p, &PixelBits, &Aspect);
						}

						UpdateTAProcess();
						if (TAInGame != DataShare->TAProgress) stateOk = false;

						if (stateOk && DrawMapped)
						{
							PROFILE_SCOPE("MM.NowDrawMapped");
							if (!MM_TryNowDrawMapped(Mapped_p, PixelBits, &Aspect)) stateOk = false;
						}
						if (stateOk)
						{
							PROFILE_SCOPE("MM.PictureInfo_Mapped");
							MM_TryMappedPictureInfo(Mapped_p, &PixelBits, &Aspect);
						}

						UpdateTAProcess();
						if (TAInGame != DataShare->TAProgress) stateOk = false;

						if (stateOk && DrawProjectile)
						{
							PROFILE_SCOPE("MM.NowDrawProjectile");
							MM_TryNowDrawProjectile(ProjectilesMap_p, PixelBits, &Aspect);
						}

						UpdateTAProcess();
						if (TAInGame != DataShare->TAProgress) stateOk = false;

						if (stateOk && DrawUnits)
						{
							PROFILE_SCOPE("MM.NowDrawUnits");
							Controler->RefreshMouseHover ( );
							MM_TryNowDrawUnits(UnitsMap, PixelBits, &Aspect);
						}

						if (DrawMegamapRect)
						{
							PROFILE_SCOPE("MM.MixBlit");
							if (DrawUnits)
							{
								GameDrawer->MixDSufInBlit ( &MegamapRect, UnitsMap->GetSurface ( ) , NULL);
							}
							else
							{
								GameDrawer->MixBitsInBlit ( &MegamapRect, PixelBits, &Aspect, NULL);
							}
						}

						{
							PROFILE_SCOPE("MM.GameDrawerFlip");
							GameDrawer->Flip ( );
						}
					}

					Flipping= FALSE;
				}
			}

			if (DrawMegamapBlit)
			{
				PROFILE_SCOPE("MM.BlitTAGameArea");
				GameDrawer->BlitTAGameArea ( DestSurf);
			}
			if (DrawMegamapTAStuff||DrawSelectAndOrder)
			{
				PROFILE_SCOPE("MM.BlitTAGameStuff");
				TAStuff->BlitTAGameStuff (DestSurf, DrawMegamapTAStuff, DrawSelectAndOrder);
			}

			if (DrawMegamapCursor)
			{
				PROFILE_SCOPE("MM.Cursor");
				DDSURFACEDESC ddsd;
				DDRAW_INIT_STRUCT(ddsd);

				if(UseSurfaceCursor)
				{
					BlitSurfaceCursor ( DestSurf);
				}
				else if (DD_OK==DestSurf->Lock ( NULL, &ddsd, DDLOCK_SURFACEMEMORYPTR | DDLOCK_WAIT, NULL))
				{
					unsigned int CursorX= Controler->PubCursorX;
					unsigned int CursorY= Controler->PubCursorY;

					if ((CursorY!=-1)
						&&(CursorX!=-1))
					{
						TAStuff->DrawCursor ( ddsd.lpSurface, ddsd.dwWidth, ddsd.dwHeight, ddsd.lPitch,
							CursorX, CursorY);
					}
				}
				DestSurf->Unlock ( NULL);
			}
		}
	}
}

#if LUA_ENABLE
// ---------------------------------------------------------------- the megamap for the Lua widgets

// A second set of the megamap's layers, at the size a widget draws it. The terrain is the
// megamap's own, made smaller once; the fog, the projectiles and the units are drawn anew at most
// as often as the megamap's own.
struct WidgetLayers
{
	WidgetLayers* next;             // another size, asked for longer ago
	int askW, askH;                 // the room it was asked for
	int w, h;                       // the map's proportions inside it
	std::vector<BYTE> terrain;
	std::vector<BYTE> picture;      // what the widget is given
	MappedMap* mapped;
	UnitsMinimap* units;
	ProjectileMap* projectiles;
	DWORD made;
	bool ready;
};

// Each pixel the average of the ones it stands for, then the nearest of the colours the terrain
// has, as the megamap's own downscaler does.
static void ShrinkTerrain(const BYTE* from, int fromW, int fromH, BYTE* to, int w, int h)
{
	const BYTE* pal = MegamapColormap();
	MegamapPaletteSubset subset;
	BuildMegamapPaletteSubsetFromImage(&subset, pal, from, fromW, fromH, fromW);
	int rgb[256][3];
	for (int i = 0; i < 256; ++i)
		MegamapIndexRGB(pal, (BYTE)i, &rgb[i][0], &rgb[i][1], &rgb[i][2]);
	for (int y = 0; y < h; ++y)
	{
		const int top = y * fromH / h, bottom = max(top + 1, (y + 1) * fromH / h);
		for (int x = 0; x < w; ++x)
		{
			const int left = x * fromW / w, right = max(left + 1, (x + 1) * fromW / w);
			int r = 0, g = 0, b = 0, n = 0;
			for (int sy = top; sy < bottom; ++sy)
				for (int sx = left; sx < right; ++sx)
				{
					const int* c = rgb[from[sy * fromW + sx]];
					r += c[0]; g += c[1]; b += c[2]; ++n;
				}
			to[y * w + x] = subset.count ? MegamapSnap(&subset, r / n, g / n, b / n) : MegamapNearestIndex(pal, r / n, g / n, b / n);
		}
	}
}

void FullScreenMinimap::FreeWidgetPicture (int Keep)
{
	WidgetLayers** link = &Widget_p;
	for (int n = 0; *link; ++n)
	{
		WidgetLayers* l = *link;
		if (n < Keep)
		{
			link = &l->next;
			continue;
		}
		*link = l->next;
		delete l->projectiles;
		if (l->units)
		{
			l->units->ReleaseSurface ( );
			delete l->units;
		}
		delete l->mapped;
		delete l;
	}
}

bool FullScreenMinimap::WidgetPicture (int Width, int Height, const BYTE ** Bits, int * Pitch, int * PicWidth, int * PicHeight)
{
	LPBYTE terrain = NULL;
	POINT size = { 0, 0 };
	if (!Do_b || !MyMinimap_p || !UnitsMap || TAInGame != DataShare->TAProgress
		|| gameingstate::EXITGAME == (*TAmainStruct_PtrPtr)->GameStateMask || !LocalShare->TADirectDraw
		|| Width < 8 || Height < 8 || Width > 2048 || Height > 2048)
		return false;
	MyMinimap_p->PictureInfo ( &terrain, &size);
	if (!terrain || size.x < 8 || size.y < 8)
		return false;

	// Each widget has its own size: the last few asked for are kept, the last one first
	WidgetLayers** link = &Widget_p;
	while (*link && ((*link)->askW != Width || (*link)->askH != Height))
		link = &(*link)->next;
	if (WidgetLayers* l = *link)
	{
		*link = l->next;
		l->next = Widget_p;
		Widget_p = l;
	}
	else
	{
		FreeWidgetPicture ( 3);
		l = new WidgetLayers ( );
		l->askW = Width;
		l->askH = Height;
		// the megamap's proportions; never larger than its own picture
		l->w = min(Width, size.x);
		l->h = max(1, l->w * size.y / size.x);
		if (l->h > Height)
		{
			l->h = Height;
			l->w = max(1, l->h * size.x / size.y);
		}
		l->terrain.resize ( l->w * l->h);
		l->picture.resize ( l->w * l->h);
		ShrinkTerrain ( terrain, size.x, size.y, &l->terrain[0], l->w, l->h);
		l->mapped = new MappedMap ( l->w, l->h);
		l->units = NewUnitsMap ( l->w, l->h);
		l->units->ReSet ( l->w, l->h);
		l->units->InitSurface ( (IDirectDraw*)LocalShare->TADirectDraw, FALSE);
		l->projectiles = new ProjectileMap ( this, l->units);
		l->made = 0;
		l->ready = false;
		l->next = Widget_p;
		Widget_p = l;
	}

	WidgetLayers* l = Widget_p;
	const DWORD now = GetTickCount ( );
	if (!l->ready || !megamapFps || now - l->made >= (DWORD)(1000 / megamapFps))
	{
		PROFILE_SCOPE("MM.Widget");
		POINT aspect = { l->w, l->h };
		LPBYTE bits = &l->terrain[0];
		if (DrawMapped && MM_TryNowDrawMapped ( l->mapped, bits, &aspect))
			MM_TryMappedPictureInfo ( l->mapped, &bits, &aspect);
		if (aspect.x != l->w || aspect.y != l->h)
			return false;
		// only on a copy: the terrain is kept for the next time
		if (DrawProjectile && bits != &l->terrain[0])
			MM_TryNowDrawProjectile ( l->projectiles, bits, &aspect);
		const BYTE* from = bits;
		int pitch = l->w;
		LPBYTE locked = NULL;
		POINT lockedSize = { 0, 0 };
		if (DrawUnits && MM_TryNowDrawUnits ( l->units, bits, &aspect) && l->units->LockOn ( &locked, &lockedSize) && locked)
		{
			from = locked;
			pitch = lockedSize.x;
		}
		for (int y = 0; y < l->h; ++y)
			memcpy ( &l->picture[y * l->w], from + y * pitch, l->w);
		if (locked)
			l->units->Unlock ( locked);
		l->made = now;
		l->ready = true;
	}
	*Bits = &l->picture[0];
	*Pitch = l->w;
	*PicWidth = l->w;
	*PicHeight = l->h;
	return true;
}
#endif

void FullScreenMinimap::LockBlit_MEGA (LPVOID lpSurfaceMem, int dwWidth,int dwHeight, int lPitch)
{
	if (Do_b
		&&Blit_b)
	{
		if (gameingstate::EXITGAME==(*TAmainStruct_PtrPtr)->GameStateMask)
		{
			return ;
		}

		if (TAInGame==DataShare->TAProgress)
		{
#if HARDWARE_RENDERER_ENABLE
			HardwareFrameBridge::RejectCandidate("active-megamap");
#endif
			TAStuff->LockBlit_MEGA ( lpSurfaceMem, dwWidth, dwHeight, lPitch);
		}
	}
}

void FullScreenMinimap::LockBlit_TA (LPVOID lpSurfaceMem, int dwWidth,int dwHeight, int lPitch)
{
	if (Do_b
		&&Blit_b
		&&DrawMegamapTAStuff)
	{
		if (gameingstate::EXITGAME==(*TAmainStruct_PtrPtr)->GameStateMask)
		{
			return ;
		}
		if (TAInGame==DataShare->TAProgress)
		{
#if HARDWARE_RENDERER_ENABLE
			HardwareFrameBridge::RejectCandidate("active-megamap");
#endif
			TAStuff->LockBlit_TA ( lpSurfaceMem, dwWidth, dwHeight, lPitch);
		}
	}
}




void FullScreenMinimap::LockBlit (LPVOID lpSurfaceMem, int dwWidth,int dwHeight, int lPitch)
{
	if (Do_b
		&&Blit_b
		&&DrawMegamapTAStuff)
	{
		if (TAInGame==DataShare->TAProgress)
		{
			TAStuff->LockBlit ( lpSurfaceMem, dwWidth, dwHeight, lPitch);
		}
	}
}

void FullScreenMinimap::BlitSurfaceCursor (LPDIRECTDRAWSURFACE DestSurf)
{
	if (! UseSurfaceCursor)
	{
		return ;
	}
	int CursorX= Controler->PubCursorX;
	int CursorY= Controler->PubCursorY;

	if (DrawMegamapCursor)
	{
		if ((CursorY!=-1)
			&&(CursorX!=-1))
		{
			if (Controler==NULL||(! Controler->IsDrawRect ( TRUE)))
			{
					TAStuff->DrawCursor ( DestSurf, CursorX,  CursorY);
			}
		}
	}
}
void FullScreenMinimap::InitSurface (LPDIRECTDRAW TADD, BOOL VidMem)
{
	if (Do_b
		&&(TALobby!=DataShare->TAProgress)
		&&MyMinimap_p)
	{
		if (UnitsMap)
		{
			POINT MinimapAspect;
			MyMinimap_p->PictureInfo ( NULL, &MinimapAspect);
			UnitsMap->ReSet ( MinimapAspect.x, MinimapAspect.y);

			UnitsMap->InitSurface ( TADD, VidMem);
		}

		if (GameDrawer)
		{
			GameDrawer->InitOwnSurface ( TADD, VidMem);
		}


		if (TAStuff)
		{
			TAStuff->InitSurface ( TADD, VidMem);
		}
	}
}
void FullScreenMinimap::InitSurface (LPDIRECTDRAW TADD)
{
	InitSurface ( TADD, VidMem);
}

void FullScreenMinimap::ReleaseSurface (void) 
{
#if LUA_ENABLE
	FreeWidgetPicture ( );
#endif
	if (GameDrawer)
	{
		GameDrawer->ReleaseSurface ( );
		
	}
	if (UnitsMap)
	{
		UnitsMap->ReleaseSurface ( );
	}

	if (TAStuff)
	{
		TAStuff->ReleaseSurface();
	}
}

bool FullScreenMinimap::Message(HWND WinProcWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
	if (Do_b)
	{
		if (TAInGame==DataShare->TAProgress)
		{

			if (Controler)
			{
				return Controler->Message ( WinProcWnd,  Msg,  wParam,  lParam);
			}
		}
	}
	return false;
}

void FullScreenMinimap::EnterMegaMap ()
{
#if HARDWARE_RENDERER_ENABLE
	ModelRenderer::ViewportCovered(true);
#endif
	Blit_b= TRUE;


}
void FullScreenMinimap::QuitMegaMap ( )
{
#if HARDWARE_RENDERER_ENABLE
	ModelRenderer::ViewportCovered(false);
#endif
	Blit_b= FALSE;
}

void FullScreenMinimap::BlockGUIState ( )
{
/*
	BYTE KeepActiveBits[]= {0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
	BYTE Rtn_buf[]= { 0xC2, 0x0C, 0x00 };
	KeepActive= new SingleHook ( (unsigned int)0x4AB0B0, sizeof(Rtn_buf), INLINE_UNPROTECTEVINMENT, Rtn_buf);
	KeepActive1= new SingleHook ( KeepActiveAddr1, sizeof(KeepActiveBits), INLINE_UNPROTECTEVINMENT, KeepActiveBits);*/
}
void FullScreenMinimap::DischargeGUIState ( )
{
/*
	if (KeepActive)
	{
		delete KeepActive;

	}
	if (KeepActive1)
	{
		delete KeepActive1;
	}*/
}

/*
.text:004699D3 224 8B 8C 24 28 02 00 00                                            mov     ecx, [esp+224h+IsDrawUnit_b]
.text:004699DA 224 85 C9                                                           test    ecx, ecx
	.text:004699DC 224 74 27                                                           jz      short loc_469A05


	.text:00469B02 224 8B 9C 24 28 02 00 00                                            mov     ebx, [esp+224h+IsDrawUnit_b]
.text:00469B09 224 85 DB                                                           test    ebx, ebx
	.text:00469B0B 224 0F 84 BF 00 00 00                                               jz      loc_469BD0



	01 224 85 DB                                                           test    ebx, ebx
	.text:00469C03 224 0F 84 2F 01 00 00                                               jz      loc_469D38


xt:00469D6D 224 85 DB                                                           test    ebx, ebx
   .text:00469D6F 224 74 22                                                           jz      short loc_469D93

xt:00469D85 224 85 DB                                                           test    ebx, ebx
   .text:00469D87 224 74 0A                                                           jz      short loc_469D93


ext:00469DB4 224 85 DB                                                           test    ebx, ebx
	.text:00469DB6 224 75 0A                                                           jnz     short loc_469DC2

	test    ebx, ebx
	.text:00469FC4 224 74 0F                                                           jz      short loc_469FD5


	test    ebx, ebx
	.text:00469FE4 224 0F 84 1D 01 00 00                                               jz      loc_46A107


	test    ebx, ebx
	.text:0046A31E 224 0F 84 99 00 00 00                                               jz      loc_46A3BD

	test    ebx, ebx
	.text:0046A3CE 224 74 10                                                           jz      short loc_46A3E0
*/

int __stdcall BlockTADraw (PInlineX86StackBuffer X86StrackBuffer)
{
	PROFILE_SCOPE("Hook.BlockTADraw");
	FullScreenMinimap * this_me= (FullScreenMinimap *)(X86StrackBuffer->myInlineHookClass_Pish->ParamOfHook);


	if (this_me->IsBliting ( ))
	{
		//()(X86StrackBuffer->Esp+ 4)
		//this_me->BlockGUIState ( );

		*(LPDWORD)(X86StrackBuffer->Esp+4 )= 0;
		//*(LPDWORD)(X86StrackBuffer->Esp+8 )= 0;
		X86StrackBuffer->Esp-= 0x214;
		return X86STRACKBUFFERCHANGE;
	}

	return 0;
}


int __stdcall ForceTADrawBlit (PInlineX86StackBuffer X86StrackBuffer)
{
	PROFILE_SCOPE("Hook.ForceTADrawBlit");
	FullScreenMinimap * this_me= (FullScreenMinimap *)(X86StrackBuffer->myInlineHookClass_Pish->ParamOfHook);


	if (this_me->IsBliting ( ))
	{
		

		X86StrackBuffer->Eax= *(LPDWORD)(X86StrackBuffer->Esp+ 0x22c);
		//X86StrackBuffer->rtnAddr_Pvoid= ;
		return X86STRACKBUFFERCHANGE;
	}

	return 0;
}

int __stdcall DischargeTADraw (PInlineX86StackBuffer X86StrackBuffer)
{
	FullScreenMinimap * this_me= (FullScreenMinimap *)(X86StrackBuffer->myInlineHookClass_Pish->ParamOfHook);


	if (this_me->IsBliting ( ))
	{
		this_me->DischargeGUIState ( );
		//return X86STRACKBUFFERCHANGE;
	}

	return 0;
}

BOOL FullScreenMinimap::IsBliting()
{
	return Blit_b;
}

#endif
