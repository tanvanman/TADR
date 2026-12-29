#include "config.h"
#include "DisplayBackend/FrontendWinApi.h"
#include "oddraw.h"

#include "hook/etc.h"
#include "hook/hook.h"
#include "dialog.h"
#include "tamem.h"
#include "FactoryPrequeue.h"
#include "tafunctions.h"
#include "PCX.H"
#include "gameredrawer.h"
#include "UnitDrawer.h"
#include "MegamapControl.h"
#include "fullscreenminimap.h"
#include "dialog.h"
#include "cincome.h"
#include "gaf.h"
#include "iddrawsurface.h"
#include "ExternQuickKey.h "
#include "tahook.h"
#include "DrawnMove.h"
#include "Profiler.h"

#if LUA_WIDGETS_ENABLE
#include "FloatingHud.h"
#endif
#include <math.h>
#include <vector>
using namespace std;

#if USEMEGAMAP

using namespace ordertype;

int  __stdcall FindMouseUnitRounte (PInlineX86StackBuffer X86StrackBuffer)
{
	PROFILE_SCOPE("Hook.FindMouseUnit");
	if (((MegaMapControl *)(X86StrackBuffer->myInlineHookClass_Pish->ParamOfHook))->IsInControl ())
	{
		X86StrackBuffer->Eax= (*TAmainStruct_PtrPtr)->MouseOverUnit;
		X86StrackBuffer->rtnAddr_Pvoid= (LPVOID)0x48CDDC ;
		return X86STRACKBUFFERCHANGE;
	}

	return 0;
}

int  __stdcall  GetPosition_DwordRounte (PInlineX86StackBuffer X86StrackBuffer)
{
	PROFILE_SCOPE("Hook.GetPosition_Dword");
	if (((MegaMapControl *)(X86StrackBuffer->myInlineHookClass_Pish->ParamOfHook))->IsInControl ())
	{
		
		X86StrackBuffer->rtnAddr_Pvoid= (LPVOID)0x484CD4 ;
		return X86STRACKBUFFERCHANGE;
	}

	return 0;
}

int  __stdcall  GetGridPosFeatureRounte (PInlineX86StackBuffer X86StrackBuffer)
{
	PROFILE_SCOPE("Hook.GetGridPosFeature");
	if (((MegaMapControl *)(X86StrackBuffer->myInlineHookClass_Pish->ParamOfHook))->IsInControl ())
	{
		X86StrackBuffer->Eax= 0xffff;
		X86StrackBuffer->rtnAddr_Pvoid= (LPVOID)0x421EA0 ;
		return X86STRACKBUFFERCHANGE;
	}

	return 0;
}

MegaMapControl::MegaMapControl (FullScreenMinimap * parent_p, RECT * MegaMapScreen_p, RECT * TAMap_p, RECT * GameScreen_p,
	int MaxIconWidth, int MaxIconHeight, int MegaMapVirtulKey_arg, BOOL WheelMoveMegaMap_v, BOOL DoubleClickMoveMegamap_v, BOOL WheelZoom_v)
{
	FindMouseUnitHook= new InlineSingleHook ( (unsigned int)FindMouseUnit, 5, INLINE_5BYTESLAGGERJMP, FindMouseUnitRounte);
	FindMouseUnitHook->SetParamOfHook ( (LPVOID)this);


	GetPosition_DwordHook= new InlineSingleHook ( (unsigned int)GetPosition_Dword, 5, INLINE_5BYTESLAGGERJMP, GetPosition_DwordRounte);
	GetPosition_DwordHook->SetParamOfHook ( (LPVOID)this);


	GetGridPosFeatureHook= new InlineSingleHook ( (unsigned int)GetGridPosFeature, 5, INLINE_5BYTESLAGGERJMP, GetGridPosFeatureRounte);
	GetGridPosFeatureHook->SetParamOfHook ( (LPVOID)this);

	
	for (int i= 0; i<0x15; ++i)
	{
		Cursor_Surfc= NULL;
	}

	Init ( parent_p, MegaMapScreen_p, TAMap_p, GameScreen_p, MaxIconWidth, MaxIconHeight, MegaMapVirtulKey_arg, WheelMoveMegaMap_v, DoubleClickMoveMegamap_v, WheelZoom_v);
}


MegaMapControl::~MegaMapControl()
{
	if (FindMouseUnitHook)
	{
		delete FindMouseUnitHook;
	}
	if (GetPosition_DwordHook)
	{
		delete GetPosition_DwordHook;
	}

	if (GetGridPosFeatureHook)
	{
		delete GetGridPosFeatureHook;
	}
	return ;
}

void MegaMapControl::Init (FullScreenMinimap * parent_p, RECT * MegaMapScreen_p, RECT * TAMap_p, RECT * GameScreen_p,
	int MaxIconWidth, int MaxIconHeight, int MegaMapVirtulKey_arg, BOOL WheelMoveMegaMap_v, BOOL DoubleClickMoveMegamap_v, BOOL WheelZoom_v)
{
	parent= parent_p;
	
	MegaMapVirtulKey= MegaMapVirtulKey_arg;

	TAmainStruct_Ptr= *TAmainStruct_PtrPtr;

	SelectedCount= 0;
	OrderIssuedOnDown= FALSE;

	WheelMoveMegaMap= WheelMoveMegaMap_v;
	DoubleClickMoveMegamap= DoubleClickMoveMegamap_v;
	WheelZoom= WheelZoom_v;
	//OrderType= 
	memcpy ( &MegaMapScreen, MegaMapScreen_p, sizeof(RECT));
	MegaMapWidth= MegaMapScreen.right- MegaMapScreen.left;
	MegaMapHeight= MegaMapScreen.bottom- MegaMapScreen.top;

	memcpy ( &TAMap, TAMap_p, sizeof(RECT));
	TAMapWidth= TAMap.right- TAMap.left;
	TAMapHeight= TAMap.bottom- TAMap.top;

	Screen2MapWidthScale= static_cast<float>(MegaMapWidth)/ static_cast<float>(TAMapWidth);
	Screen2MapHeightScale= static_cast<float>(MegaMapHeight)/ static_cast<float>(TAMapHeight);
	PlayScaleFixed= FALSE;
	MaxIconWidth_Screen= MaxIconWidth;
	MaxIconHeight_Screen= MaxIconHeight;

	memcpy ( &TAGameScreen, GameScreen_p, sizeof(RECT));

	InControl= FALSE;
	InMap= FALSE;

	LastDblXPos= -1;
	LastDblYpos= -1;
}

void MegaMapControl::EnsurePlayableScale (void)
{
	if (PlayScaleFixed)
	{
		return;
	}

	int FeatureWidth= TAmainStruct_Ptr->FeatureMapSizeX;
	int FeatureHeight= TAmainStruct_Ptr->FeatureMapSizeY;
	int PlayableWidth= (FeatureWidth- 2)* 16;
	int PlayableHeight= (FeatureHeight- 8)* 16;
	if ((0<PlayableWidth)
		&&(0<PlayableHeight))
	{
		Screen2MapWidthScale= static_cast<float>(MegaMapWidth)/ static_cast<float>(PlayableWidth);
		Screen2MapHeightScale= static_cast<float>(MegaMapHeight)/ static_cast<float>(PlayableHeight);
		PlayScaleFixed= TRUE;
	}
}

/*

void MegaMapControl::InitSurface ( LPDIRECTDRAW TADD)
{
	if (!TADD)
	{
		return;// invalid
	}
	ReleaseSurface ( );

	LastCursor_GAFp= (*TAProgramStruct_PtrPtr)->Cursor;

	if (NULL==LastCursor_GAFp)
	{
		LastCursor_GAFp= TAmainStruct_Ptr->cursor_ary[cursornormal]->PtrFrameAry[0].PtrFrame;
	}

	if (LastCursor_GAFp)
	{

		POINT GafSize={0, 0};
		int Width= 0x30;
		int Height= 0x30;

		DDSURFACEDESC ddsd;
		DDRAW_INIT_STRUCT(ddsd);
		ddsd.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;

		ddsd.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;

		ddsd.dwWidth = Width;
		ddsd.dwHeight = Height;

		TADD->CreateSurface ( &ddsd, &Cursor_Surfc, NULL);

		DDRAW_INIT_STRUCT(ddsd);

		Cursor_Surfc->Lock(NULL, &ddsd, DDLOCK_SURFACEMEMORYPTR | DDLOCK_WAIT, NULL);


		GafSize.x= ddsd.lPitch;
		GafSize.y= ddsd.dwHeight;


		memset ( (ddsd.lpSurface), LastCursor_GAFp->Background, ddsd.lPitch* ddsd.dwHeight);
		CopyGafToBits ( (LPBYTE)(ddsd.lpSurface), &GafSize, 0, 0, LastCursor_GAFp);

		Cursor_Surfc->Unlock(NULL);
	}
}

void MegaMapControl::ReleaseSurface (void) 
{

	if (NULL!=Cursor_Surfc)
	{
		Cursor_Surfc->Release ( );
		Cursor_Surfc= NULL;

	}
	
}*/


POINT * MegaMapControl::TAPos2ScreenPos (POINT * ScreenPos, unsigned int TAX, unsigned int TAY, unsigned int TAZ)
{
	if (NULL==ScreenPos)
	{
		return NULL;
	}
	EnsurePlayableScale ( );
	int TAx= TAX; 
	int TAy= TAY- TAZ/ 2;


	ScreenPos->x= static_cast<int>(static_cast<float>(TAx)* Screen2MapWidthScale);
	ScreenPos->y= static_cast<int>(static_cast<float>(TAy)* Screen2MapHeightScale);

	return ScreenPos;
}

Position_Dword * MegaMapControl::ScreenPos2TAPos (Position_Dword * TAPos, int x, int y, BOOL UseTAHeight)
{
	if (NULL==TAPos)
	{
		return NULL;
	}
	EnsurePlayableScale ( );
	TAPos->x_= 0;
	TAPos->z_= 0;
	TAPos->y_= 0;
	// Choose the centre world coordinate represented by this screen pixel.
	// Using truncation here and again in TAPos2ScreenPos moved ground orders
	// one pixel up and left when their Shift marker was drawn, while choosing
	// the pixel edge made the zoomed-in destination visibly biased.
	if (UseTAHeight)
	{
		TAPos->X= static_cast<int>((static_cast<double>(x)+ 0.5)/ Screen2MapWidthScale);
		while (static_cast<int>(static_cast<float>(TAPos->X)* Screen2MapWidthScale)<x)
		{
			++TAPos->X;
		}
		while ((0<TAPos->X)
			&&(x<static_cast<int>(static_cast<float>(TAPos->X)* Screen2MapWidthScale)))
		{
			--TAPos->X;
		}
	}
	else
	{
		TAPos->X= static_cast<int>(static_cast<float>(x)/ Screen2MapWidthScale);
	}
	int ProjectedY= UseTAHeight
		?static_cast<int>((static_cast<double>(y)+ 0.5)/ Screen2MapHeightScale)
		:static_cast<int>(static_cast<float>(y)/ Screen2MapHeightScale);
	TAPos->Y= ProjectedY;
	TAPos->Z= 0;
	if (UseTAHeight&&
		TAmainStruct_Ptr->FeatureMap)
	{
		// Megamap drawing projects world Y as Y-Z/2.  Recover world Y here so
		// TA receives the same ground point that the cursor indicates.  Height
		// depends on Y, so refine the inverse a few times for sloped terrain.
		int MaxY= (TAmainStruct_Ptr->FeatureMapSizeY- 8)* 16- 1;
		int MinTriedY= TAPos->Y;
		int MaxTriedY= TAPos->Y;
		for (int i= 0; i<8; ++i)
		{
			int Height= GetPosHeight ( TAPos);
			if (Height<0)
			{
				Height= TAmainStruct_Ptr->SeaLevel;
			}
			int WorldY= ProjectedY+ Height/ 2;
			if (WorldY<0)
			{
				WorldY= 0;
			}
			else if ((0<MaxY)
				&&(MaxY<WorldY))
			{
				WorldY= MaxY;
			}
			if (WorldY<MinTriedY) MinTriedY= WorldY;
			if (MaxTriedY<WorldY) MaxTriedY= WorldY;
			if (WorldY==TAPos->Y)
			{
				break;
			}
			TAPos->Y= WorldY;
		}
		int Height= GetPosHeight ( TAPos);
		TAPos->Z= (Height<0)? TAmainStruct_Ptr->SeaLevel: Height;

		// At a sharp height boundary the inverse can alternate between two
		// terrain samples.  Search only that small interval and select the
		// ground point whose normal world-to-screen projection best matches
		// the cursor pixel.
		int DrawY= static_cast<int>(static_cast<float>(TAPos->Y- TAPos->Z/ 2)* Screen2MapHeightScale);
		if (DrawY!=y)
		{
			int SearchPad= static_cast<int>(ceil(1.0/ Screen2MapHeightScale))+ 2;
			int SearchFirst= MinTriedY- SearchPad;
			int SearchLast= MaxTriedY+ SearchPad;
			if (SearchFirst<0) SearchFirst= 0;
			if ((0<MaxY)
				&&(MaxY<SearchLast)) SearchLast= MaxY;

			int BestY= TAPos->Y;
			int BestZ= TAPos->Z;
			int BestScreenError= abs(DrawY- y);
			int BestWorldError= abs((TAPos->Y- TAPos->Z/ 2)- ProjectedY);
			for (int CandidateY= SearchFirst; CandidateY<=SearchLast; ++CandidateY)
			{
				TAPos->Y= CandidateY;
				int CandidateHeight= GetPosHeight ( TAPos);
				int CandidateZ= (CandidateHeight<0)? TAmainStruct_Ptr->SeaLevel: CandidateHeight;
				int CandidateDrawY= static_cast<int>(static_cast<float>(CandidateY- CandidateZ/ 2)* Screen2MapHeightScale);
				int ScreenError= abs(CandidateDrawY- y);
				int WorldError= abs((CandidateY- CandidateZ/ 2)- ProjectedY);
				if ((ScreenError<BestScreenError)
					||((ScreenError==BestScreenError)
						&&(WorldError<BestWorldError)))
				{
					BestY= CandidateY;
					BestZ= CandidateZ;
					BestScreenError= ScreenError;
					BestWorldError= WorldError;
				}
			}
			TAPos->Y= BestY;
			TAPos->Z= BestZ;
		}
	}
	else
	{
		TAPos->Z= TAmainStruct_Ptr->SeaLevel;
	}


	//GetPosition_Dword ( TAPos->X, TAPos->Y, TAPos);
	return TAPos;
}


void MegaMapControl::EnterMegaMap ()
{
	PlaySound_Effect ( "Options", 0);

	

	// init those megamap control's data
	InControl= FALSE;
	InMap= FALSE;

	SelectState= selectbuttom::none;
	SelectedCount= CountSelectedUnits ( );
	TAmainStruct_Ptr->MouseOverUnit= 0;
	LastDblXPos= 0;
	LastDblYpos= 0;
	TAmainStruct_Ptr->BuildSpotState&= !CIRCLESELECTING;

	POINT Pos;
	PubCursorX= -1;
	PubCursorY= -1;
#if LUA_WIDGETS_ENABLE
	if (FloatingHud::FramePointer ( &Pos))
#else
	if (DisplayFrontend::GetCursorPos ( &Pos))
#endif
	{
		int xPos = Pos.x;  // horizontal position of cursor 
		int yPos = Pos.y;  // vertical position of cursor 

		if (IsDrawCursor ( xPos, yPos))
		{
			PubCursorX= xPos;
			PubCursorY= yPos;
		}
	}
	UpdateSelectUnitEffect ();
	ApplySelectUnitMenu_Wapper ( );


	parent->EnterMegaMap ( );
}
                                    
void MegaMapControl::QuitMegaMap ( )
{
	PlaySound_Effect ( "Previous", 0);
	parent->QuitMegaMap ( );
	InControl= FALSE;
	InMap= FALSE;
	SelectState= selectbuttom::none;
	TAmainStruct_Ptr->MouseOverUnit= 0;

	PubCursorX= -1;
	PubCursorY= -1;

	UpdateSelectUnitEffect ();
	ApplySelectUnitMenu_Wapper ( );

}

void MegaMapControl::Set (int VirtualKey)
{
	MegaMapVirtulKey= VirtualKey;
}

#if MEGAMAP_DOUBLECLICK_ORDER_FIX_ENABLE
// The second press of a double-click arrives as WM_LBUTTONDBLCLK (TA's window class has
// CS_DBLCLKS). DoubleClick() deselected the units and kept the prepared order, so the megamap
// then ignored clicks and drags until Esc or a right click. Where a single press would issue
// the prepared order, handle the second press as one, unless Shift is held. The mouse interface
// option plays no part.
enum { DBLCLICK_NATIVE, DBLCLICK_PRESS, DBLCLICK_DROP };

static int RouteDoubleClick (LPARAM lParam, bool shift)
{
	// The line tool takes its presses before the megamap, but only WM_LBUTTONDOWN, so it
	// never sees this one. Placing a single building here would leave the row half laid:
	// drop the press, as the battlefield does (TA's battle input reads no WM_LBUTTONDBLCLK).
	CTAHook * lineTool= static_cast<CTAHook *>(LocalShare->TAHook);
	if (lineTool
		&&lineTool->LineToolTakesPress ( lParam))
	{
		return DBLCLICK_DROP;
	}

	// The same test SelectDown makes before it issues the order.
	if ((STOP!=(*TAmainStruct_PtrPtr)->PrepareOrder_Type)
		&&(0<CountSelectedUnits ( )))
	{
		// With Shift the first press queued the order and left it prepared. A second Shift order
		// on the same spot makes TA remove the matching queued order (a building site, above all),
		// so the quick second press would undo the first: drop it, as the line tool's is dropped.
		if (shift)
		{
			return DBLCLICK_DROP;
		}
		return DBLCLICK_PRESS;
	}

	return DBLCLICK_NATIVE;
}
#endif

bool MegaMapControl::Message(HWND WinProcWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
	bool LBMD;
	int zDelta;
	int xPos;
	int yPos;
	bool shift;
	switch(Msg)
	{
	case WM_KEYUP:
	case WM_KEYDOWN:
		if(wParam == MegaMapVirtulKey)
		{
			if (WM_KEYUP==Msg)
			{
				if (IsBliting())
				{
					QuitMegaMap ( );
				}
				else
				{
					EnterMegaMap ();
				}
			}
			return true;
		}

		break;
	case WM_MOUSEWHEEL:
		
		zDelta= (short) HIWORD(wParam);    // wheel rotation

		xPos= LOWORD(lParam);  // horizontal position of cursor 
		
		yPos= HIWORD(lParam);  // vertical position of cursor 
		if (zDelta<0)
		{
			WheelBack ( xPos, yPos);
		}
		else if (0<zDelta)
		{//
			WheelFont ( xPos, yPos);
		}
		break;

	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
	case WM_LBUTTONUP:
	case WM_RBUTTONDOWN:
	case WM_RBUTTONUP:
	case WM_RBUTTONDBLCLK: 
	case WM_MOUSEMOVE:

		if ( IsBliting ())
		{
			 xPos = LOWORD(lParam);  // horizontal position of cursor 
			 yPos = HIWORD(lParam);  // vertical position of cursor 

			 if (IsDrawCursor ( xPos, yPos))
			 {
				 PubCursorX= xPos;
				 PubCursorY= yPos;
			 }
			 else
			 {
				 PubCursorX= -1;
				 PubCursorY= -1;
			 }
			 

			 LBMD= MK_LBUTTON==(MK_LBUTTON& wParam);
			 shift= MK_SHIFT==(MK_SHIFT& wParam);

			if (CheckInControl ( xPos, yPos))
			{
				InControl= TRUE;
			}
			else
			{
				InControl= FALSE;
			}

			if (CheckInMap ( xPos, yPos))
			{// in map
				InMap= TRUE;
			}
			else
			{
				InMap= FALSE;
			}

			if (InControl
				&&InMap)
			{
				xPos= xPos- MegaMapScreen.left;
				yPos= yPos- MegaMapScreen.top;

#if DRAWN_MOVE_FORMATIONS_ENABLE
                // Offer a formation press before SelectDown acts on it, with hover refreshed
                // so unit icons keep their normal actions. Other presses stay native.
                if ((Msg == WM_LBUTTONDOWN || Msg == WM_RBUTTONDOWN
                    || Msg == WM_LBUTTONDBLCLK || Msg == WM_RBUTTONDBLCLK)
                    && DrawnMove::WantsPress())
                {
                    MouseMove(xPos,yPos);
                    if (DrawnMove::Message(WinProcWnd,Msg,wParam,lParam,
                        selectbuttom::none == SelectState,true)) return true;
                }
#endif
				switch (Msg)
				{
				case WM_LBUTTONDOWN:
					if (! SelectDown ( xPos, yPos, false, shift))
					{
						LeftDown ( xPos, yPos, shift);
					}


					break;
				case WM_LBUTTONDBLCLK:
#if MEGAMAP_DOUBLECLICK_ORDER_FIX_ENABLE
					{
						const int route= RouteDoubleClick ( lParam, shift);
						if (DBLCLICK_PRESS==route)
						{// the same as WM_LBUTTONDOWN above
							if (! SelectDown ( xPos, yPos, false, shift))
							{
								LeftDown ( xPos, yPos, shift);
							}
							break;
						}
						if (DBLCLICK_DROP==route)
						{
							break;
						}
					}
#endif
					DoubleClick ( xPos, yPos, shift);
					break;
				case WM_LBUTTONUP:
					SelectedCount= CountSelectedUnits ( );
					if (!SelectUp ( xPos, yPos, false, shift))
					{
						LeftUp ( xPos, yPos, shift);
					}
						
					break;
				case WM_RBUTTONDOWN:
					RightDown( xPos, yPos, shift);
					break;
				case WM_RBUTTONUP:
					SelectedCount= CountSelectedUnits ( );
					RightUp ( xPos, yPos, shift);
					break;
				case WM_RBUTTONDBLCLK: 
					//RightDoubleClick ( xPos, yPos, shift);
					break;
				case WM_MOUSEMOVE:
					if (! SelectMove ( xPos, yPos, false, LBMD))
					{
						MouseMove ( xPos, yPos);
					}
						
					break;
				}
				
			}
			else
			{// out of map
				xPos= xPos- MegaMapScreen.left;
				yPos= yPos- MegaMapScreen.top;
				switch (Msg)
				{
					case WM_LBUTTONDOWN:
						 SelectDown ( xPos, yPos, true, shift);
						break;
					case WM_LBUTTONUP:
						 SelectedCount= CountSelectedUnits ( );
						 SelectUp ( xPos, yPos, true, shift);
						break;
					case WM_MOUSEMOVE:
						 SelectMove ( xPos, yPos, true, LBMD);
						break;
				}
				
			}

			if (IsInControl ())
			{
				return TRUE;
			}
		}
		break;
	}

	

	return FALSE;
}

#if DRAWN_MOVE_FORMATIONS_ENABLE
bool MegaMapControl::FormationGroundPoint(Position_Dword* point, int x, int y)
{
    if (!point || !IsBliting() || !CheckInControl(x,y) || !CheckInMap(x,y)) return false;
    ScreenPos2TAPos(point,x-MegaMapScreen.left,y-MegaMapScreen.top,TRUE);
    if (point->X >= (TAmainStruct_Ptr->FeatureMapSizeX-2)*16
        || point->Y >= (TAmainStruct_Ptr->FeatureMapSizeY-8)*16) return false;
    PubCursorX=x;
    PubCursorY=y;
    return true;
}

bool MegaMapControl::FormationScreenPoint(POINT* screen, RECT* clip, const Position_Dword& point)
{
    if (!screen || !clip || !IsBliting()) return false;
    TAPos2ScreenPos(screen,point.X,point.Y,point.Z);
    screen->x+=MegaMapScreen.left;
    screen->y+=MegaMapScreen.top;
    *clip=MegaMapScreen;
    // OFFSCREEN clipping is inclusive; MegaMapScreen is half-open.
    --clip->right;
    --clip->bottom;
    return CheckInControl(screen->x,screen->y) && CheckInMap(screen->x,screen->y);
}
#endif

BOOL MegaMapControl::RightDown (int x, int y, bool shift)
{

	return TRUE;
}
BOOL MegaMapControl::RightUp (int x, int y, bool shift)
{


	BOOL Upt= FALSE;
	if (STOP!=TAmainStruct_Ptr->PrepareOrder_Type)
	{//
		TAmainStruct_Ptr->PrepareOrder_Type= STOP;
		Upt= TRUE;
	}
	else if (0!=TAmainStruct_Ptr->InterfaceType)
	{// R
		//STOP==PrepareOrder_Type
		if (0<SelectedCount)
		{//
			if (cursorselect==TAmainStruct_Ptr->CurrentCursora_Index)
			{// in cursorselect case will do guard 
				TAmainStruct_Ptr->PrepareOrder_Type= DEFEND;
				Upt= TRUE;
			}
			SendOrder ( TAmainStruct_Ptr->MouseMapPos.X, TAmainStruct_Ptr->MouseMapPos.Y, TAmainStruct_Ptr->MouseMapPos.Z, TAmainStruct_Ptr->PrepareOrder_Type, shift);
			Upt= TRUE;
		}
	}
	else
	{//L

// 		if (2& TAmainStruct_Ptr->BuildSpotState)
// 		{// we should back to unit GUI at this time.
// 			
// 			return TRUE;
// 		}
// 

		if (0<SelectedCount)// deselect unit when no prepare order 
		{
			DeselectUnits ();
			SelectedCount= 0;

			Upt= TRUE;
		}

		if (! IsGUIMem  ( &TAmainStruct_Ptr->desktopGUI, TAmainStruct_Ptr->CurtUnitGUIName))
		{
			Upt=TRUE;
		}
	}



	if (Upt)
	{

		if (0==SelectedCount)
		{
			IntoCurrentUnitGUI ( TRUE);
		}
		else
		{
			UpdateSelectUnitEffect ( ) ;
			ApplySelectUnitMenu_Wapper ( );
		}
	}

// 	else
// 	{
// 		TAmainStruct_Ptr->CameraToUnit= 0; 
// 		ScreenPos2TAPos ( &TAmainStruct_Ptr->MouseMapPos, x, y);
// 		MoveScreen ( TAmainStruct_Ptr->MouseMapPos.X, TAmainStruct_Ptr->MouseMapPos.Y, TAmainStruct_Ptr->MouseMapPos.Z);
// 		QuitMegaMap ( );
// 	}

	
	return TRUE;
}


BOOL MegaMapControl::LeftDown (int x, int y, bool shift)
{			

	return TRUE;
}

BOOL MegaMapControl::LeftUp (int x, int y, bool shift)
{
	BOOL Upt= FALSE;

	UnitStruct * Begin= TAmainStruct_Ptr->BeginUnitsArray_p ;
	int MouseUnit= TAmainStruct_Ptr->MouseOverUnit;
	if ((x==LastDblXPos)
		&&(y==LastDblYpos))
	{// no double clicked
		return TRUE;
	}
	LastDblXPos= -1;
	LastDblYpos= -1;

	if (cursorselect==TAmainStruct_Ptr->CurrentCursora_Index)
	{
		if (MouseUnit)
		{
			if (TAmainStruct_Ptr->Players[TAmainStruct_Ptr->LocalHumanPlayer_PlayerID].PlayerAryIndex==(TAmainStruct_Ptr->BeginUnitsArray_p [MouseUnit].Owner_PlayerPtr0->PlayerAryIndex))
			{
				if (! shift)
				{
					DeselectUnits ( );
					SelectedCount= 0;
				}
				
				if (0!=(0x20& Begin[MouseUnit].UnitSelected))
				{
					if (0.0F==(Begin[MouseUnit].Nanoframe) || FactoryPrequeue::CanSelect(&Begin[MouseUnit]))
					{
						if (shift)
						{
							if (0x10&Begin[MouseUnit].UnitSelected)
							{
								Begin[MouseUnit].UnitSelected&= ~0x10;
								--SelectedCount;
							}
							else
							{
								Begin[MouseUnit].UnitSelected|= 0x10;
								++SelectedCount;
							}
						}
						else
						{
							Begin[MouseUnit].UnitSelected|= 0x10;
							++SelectedCount;
						}

					}
				}

				Upt= TRUE;
			}
		}
	}
	else if (0<SelectedCount)
	{
		if (0==TAmainStruct_Ptr->InterfaceType)
		{// L
				if (cursorselect!=TAmainStruct_Ptr->CurrentCursora_Index)
				{
					if (BUILD!=TAmainStruct_Ptr->PrepareOrder_Type)
					{
						SendOrder ( TAmainStruct_Ptr->MouseMapPos.X, TAmainStruct_Ptr->MouseMapPos.Y, TAmainStruct_Ptr->MouseMapPos.Z, TAmainStruct_Ptr->PrepareOrder_Type, shift);
					}

					UpdateSelectUnitEffect ( );
					ApplySelectUnitMenu_Wapper  ( );
				}
		}
		else
		{// R 

			
			DeselectUnits ();
			SelectedCount= 0;

			
			Upt= TRUE;
			
		}
	}

	if (0!=TAmainStruct_Ptr->InterfaceType
		&&! IsGUIMem  ( &TAmainStruct_Ptr->desktopGUI, TAmainStruct_Ptr->CurtUnitGUIName))
	{
		Upt=TRUE;
	}

	if (Upt)
	{

		if (0==SelectedCount)
		{
			IntoCurrentUnitGUI ( TRUE);
		}
		else
		{
			UpdateSelectUnitEffect ( ) ;
			ApplySelectUnitMenu_Wapper ( );
		}
	}

	return TRUE;
}

BOOL MegaMapControl::DoubleClick (int x, int y, bool shift)
{
	int SelectedUnit= TAmainStruct_Ptr->MouseOverUnit;
	LastDblXPos= x;
	LastDblYpos= y;


	if (0!= SelectedUnit)
	{
		if (myExternQuickKey->DoubleClick)
		{
// 			LastDblXPos= x;
// 			LastDblYpos= y;

			UnitStruct * Begin= TAmainStruct_Ptr->BeginUnitsArray_p ;

			DeselectUnits ( );
			SelectedCount= 0;

			if (TAmainStruct_Ptr->Players[TAmainStruct_Ptr->LocalHumanPlayer_PlayerID].PlayerAryIndex==(TAmainStruct_Ptr->BeginUnitsArray_p [SelectedUnit].Owner_PlayerPtr0->PlayerAryIndex))
			{
				UnitStruct * Unit= &Begin[SelectedUnit];
				Unit->UnitSelected|= UnitSelected_State;
				// The same-type selection takes finished units only, and drops an unfinished
				// factory. A double-click on one selects that factory alone, as a click does.
				if (! FactoryPrequeue::CanSelect ( Unit))
				{
					SelectAllSelectedUnits ( );
#if FACTORY_PREQUEUE_ENABLE
					// The flag was there to name the type. An unfinished unit, such as the one
					// inside a factory, must not keep it: only the unit's next tick would clear
					// it, and a paused game runs none.
					if (0.0F!=Unit->Nanoframe)
					{
						Unit->UnitSelected&= ~UnitSelected_State;
					}
#endif
				}
				SelectedCount= CountSelectedUnits ( );

				UpdateSelectUnitEffect ( );
				// Cancel a prepared order here too, as the same-type selection does.
				ApplySelectUnitMenu_Wapper ( false);

				return TRUE;
			}

			IntoCurrentUnitGUI ( TRUE);

			if (0==TAmainStruct_Ptr->InterfaceType)
			{//LEFT, in Left interface, double click on any units just  won't do the zoom thing.
				return TRUE;
			}
			// in right interface, double click in not local player unit, will zoom in.
		}

	} 
	
	if (DoubleClickMoveMegamap)
	{// move screen


		MegamapMoveSceen ( x+ MegaMapScreen.left, y+ MegaMapScreen.top);
		QuitMegaMap  ( );
	}

	return TRUE;
}



BOOL MegaMapControl::WheelFont (int xPos, int yPos)
{
	if (WheelZoom)
	{
		if (IsBliting())
		{
			TAmainStruct_Ptr->CameraToUnit= 0; 

			if (WheelMoveMegaMap)
			{
				MegamapMoveSceen ( xPos, yPos);
			}
			QuitMegaMap ( );
		}
	}

	return TRUE;
}

BOOL MegaMapControl::WheelBack (int xPos, int yPos)
{
	if (WheelZoom)
	{
		if (! IsBliting())
		{
			EnterMegaMap ();
		}
	}

	return TRUE;
}

BOOL MegaMapControl::CheckInControl (int xPos, int yPos)
{
	//04CCC129  53 4F 55 4E 44 53 52 54 2E 47 55 49              
	//04CCC129  4D 55 53 49 43 52 54 2E 47 55 49                  
	//061E5AF1  53 50 45 45 44 53 52 54 2E 47 55 49              
	
	//061E5AF1  56 49 53 55 41 4C 52 54 2E 47 55 49              

	RECT topControlRect;

	if (TAmainStruct_Ptr->desktopGUI.TheActive_GUIMEM
		&&(NULL!=TAmainStruct_Ptr->desktopGUI.TheActive_GUIMEM->per_active)
		&&TAmainStruct_Ptr->desktopGUI.TheActive_GUIMEM->ControlsAry)
	{
		topControlRect.left=  TAmainStruct_Ptr->desktopGUI.TheActive_GUIMEM->ControlsAry->xpos;
		topControlRect.right= topControlRect.left+ TAmainStruct_Ptr->desktopGUI.TheActive_GUIMEM->ControlsAry->width;
		topControlRect.top=  TAmainStruct_Ptr->desktopGUI.TheActive_GUIMEM->ControlsAry->ypos;
		topControlRect.bottom= topControlRect.top+ TAmainStruct_Ptr->desktopGUI.TheActive_GUIMEM->ControlsAry->height;

		if ((topControlRect.left<=xPos)
			&&(xPos<=topControlRect.right)
			&&(topControlRect.top<=yPos)
			&&(yPos<=topControlRect.bottom))
		{
			return FALSE;
		}
	}
	return (xPos<TAGameScreen.right)
		&&(TAGameScreen.left<=xPos)
		&&(yPos<TAGameScreen.bottom)
		&&(TAGameScreen.top<=yPos);
}

BOOL MegaMapControl::CheckInMap (int xPos, int yPos)
{
	return (xPos<(MegaMapScreen.right))
		&&(MegaMapScreen.left<=xPos)
		&&(yPos<(MegaMapScreen.bottom))
		&&(MegaMapScreen.top<=yPos);
}

BOOL MegaMapControl::IsInControl(void)
{
	return InControl;
}

BOOL MegaMapControl::IsInMap(void)
{
	return InMap;
}



BOOL MegaMapControl::IsDrawCursor (int xPos, int yPos)
{
	RECT topControlRect;
	if (((Dialog *)LocalShare->Dialog)->IsShow ( &topControlRect))
	{
		if ((topControlRect.left<=xPos)
			&&(xPos<=topControlRect.right)
			&&(topControlRect.top<=yPos)
			&&(yPos<=topControlRect.bottom))
		{
			return FALSE;
		}
	}

	if (LocalShare->Income && ((CIncome *)LocalShare->Income)->IsPointOver(xPos, yPos))
		return FALSE;

	if (TAmainStruct_Ptr->desktopGUI.TheActive_GUIMEM
		&&(NULL!=TAmainStruct_Ptr->desktopGUI.TheActive_GUIMEM->per_active)
		&&TAmainStruct_Ptr->desktopGUI.TheActive_GUIMEM->ControlsAry)
	{

		topControlRect.left=  TAmainStruct_Ptr->desktopGUI.TheActive_GUIMEM->ControlsAry->xpos;
		topControlRect.right= topControlRect.left+ TAmainStruct_Ptr->desktopGUI.TheActive_GUIMEM->ControlsAry->width;
		topControlRect.top=  TAmainStruct_Ptr->desktopGUI.TheActive_GUIMEM->ControlsAry->ypos;
		topControlRect.bottom= topControlRect.top+ TAmainStruct_Ptr->desktopGUI.TheActive_GUIMEM->ControlsAry->height;

		PGAFSequence CursorSequence= (*TAmainStruct_PtrPtr)->cursor_ary[cursornormal];
		if (NULL!=CursorSequence)
		{
			PGAFFrame GafFrame= CursorSequence->PtrFrameAry[0].PtrFrame;
			topControlRect.left-= GafFrame->Width;
			topControlRect.top-= GafFrame->Height;
		}

		if ((topControlRect.left<=xPos)
			&&(xPos<=topControlRect.right)
			&&(topControlRect.top<=yPos)
			&&(yPos<=topControlRect.bottom))
		{
			return TRUE;
		}
	}

	return (xPos<TAGameScreen.right)
		&&((TAGameScreen.left- MAXCURSORWIDTH/ 2)<xPos)
		&&(yPos<TAGameScreen.bottom)
		&&((TAGameScreen.top- MAXCURSORHEIGHT/ 2)<yPos);
}

BOOL MegaMapControl::MouseMove (int x, int y)
{

	if (IsInMap ( ))
	{
		ScreenPos2TAPos ( &TAmainStruct_Ptr->MouseMapPos, x, y, TRUE);

		int Count= TAmainStruct_Ptr->NumHotRadarUnits;

		RadarUnit_ * RadarUnits_v= (*TAmainStruct_PtrPtr)->RadarUnits;
		UnitStruct * Begin= TAmainStruct_Ptr->BeginUnitsArray_p ;

		UnitStruct * unitPtr;

		BOOL UnitUnderMouse= FALSE;
		for (int i= 0; i<Count; ++i)
		{
			unitPtr=  &Begin[RadarUnits_v[i].ID];
			if ((NULL==unitPtr->UnitType)
				||(NULL==unitPtr->Owner_PlayerPtr0))
			{
				continue;
			}
			int TAx= static_cast<int>(unitPtr->XPos- unitPtr->UnitType->FootX/ 2);
			int TAy= static_cast<int>(unitPtr->YPos- unitPtr->UnitType->FootY/ 2- unitPtr->ZPos/ 2);
			int UnitScreenX= static_cast<int>(static_cast<float>(TAx)* Screen2MapWidthScale);
			int UnitScreenY= static_cast<int>(static_cast<float>(TAy)* Screen2MapHeightScale);
			if (((UnitScreenX- MaxIconWidth_Screen/ 2- 1)<=x)
				&&(x<=(UnitScreenX+ MaxIconWidth_Screen/ 2+ 1))
				&&((UnitScreenY- MaxIconHeight_Screen/ 2- 1)<=y)
				&&(y<=(UnitScreenY+ MaxIconHeight_Screen/ 2+ 1)))
			{
				LPBYTE GafPixelBits= NULL;
				POINT GafAspect;
				int PlayerID= unitPtr->Owner_PlayerPtr0->PlayerAryIndex;
				parent->UnitsMap->UnitPicture ( unitPtr, PlayerID, &GafPixelBits, &GafAspect);
				if ((NULL==GafPixelBits)
					||(GafAspect.x<=0)
					||(GafAspect.y<=0))
				{
					continue;
				}
				int LocalX= x- (UnitScreenX- GafAspect.x/ 2);
				int LocalY= y- (UnitScreenY- GafAspect.y/ 2);
				int MinX= GafAspect.x;
				int MinY= GafAspect.y;
				int MaxX= -1;
				int MaxY= -1;
				int TransparentColor= parent->UnitsMap->GetTransparentColor ( );
				for (int PixelY= 0; PixelY<GafAspect.y; ++PixelY)
				{
					for (int PixelX= 0; PixelX<GafAspect.x; ++PixelX)
					{
						if (GafPixelBits[PixelY* GafAspect.x+ PixelX]!=TransparentColor)
						{
							if (PixelX<MinX) MinX= PixelX;
							if (MaxX<PixelX) MaxX= PixelX;
							if (PixelY<MinY) MinY= PixelY;
							if (MaxY<PixelY) MaxY= PixelY;
						}
					}
				}
				if (((MinX- 1)<=LocalX)
					&&(LocalX<=(MaxX+ 1))
					&&((MinY- 1)<=LocalY)
					&&(LocalY<=(MaxY+ 1)))
				{
					TAmainStruct_Ptr->MouseOverUnit= RadarUnits_v[i].ID;
					UnitUnderMouse= TRUE;
					break;
				}
			}
		}

		if (!UnitUnderMouse)
		{
			TAmainStruct_Ptr->MouseOverUnit= 0;
		}
/*
		if (0!=TAmainStruct_Ptr->MouseOverUnit)
		{
			if (STOP==TAmainStruct_Ptr->PrepareOrder_Type)
			{
				int NewCursorIndex= CorretCursor_InGame ( TAmainStruct_Ptr->PrepareOrder_Type);

				if (NewCursorIndex!=TAmainStruct_Ptr->CurrentCursora_Index)
				{
					TAmainStruct_Ptr->CurrentCursora_Index= NewCursorIndex;
					SetUICursor ( &(TAmainStruct_Ptr->desktopGUI), TAmainStruct_Ptr->cursor_ary[NewCursorIndex]);
				}
			}
		}*/
	}

	return TRUE;
}

void MegaMapControl::RefreshMouseHover (void)
{
	if (IsBliting ( )
		&&InControl
		&&InMap
		&&(-1!=PubCursorX)
		&&(-1!=PubCursorY))
	{
		if (selectbuttom::none==SelectState)
		{
			MouseMove ( PubCursorX- MegaMapScreen.left, PubCursorY- MegaMapScreen.top);
		}
		else if ((selectbuttom::down==SelectState)
			&&(0!=TAmainStruct_Ptr->MouseOverUnit))
		{
			BOOL StillVisible= FALSE;
			for (int i= 0; i<TAmainStruct_Ptr->NumHotRadarUnits; ++i)
			{
				if (TAmainStruct_Ptr->RadarUnits[i].ID==TAmainStruct_Ptr->MouseOverUnit)
				{
					StillVisible= TRUE;
					break;
				}
			}
			if (! StillVisible)
			{
				TAmainStruct_Ptr->MouseOverUnit= 0;
			}
		}
	}
}

BOOL MegaMapControl::SelectDown (int x, int y, bool out, bool shift)
{
	if (false==out)
	{
		SelectState= selectbuttom::down;

		SelectScreenRect.left= x;
		SelectScreenRect.top= y;

		// Issue a prepared order (build placement, move, attack, ...) on
		// button-DOWN rather than waiting for button-UP, so a megamap click
		// fires the order exactly once, on the press. A selection-box drag
		// only happens when no order is prepared (PrepareOrder_Type==STOP, see
		// SelectMove), so acting on the press here never steals a drag.
		// MouseMapPos was already set to the cursor by the preceding mouse
		// move, matching what SelectUp previously relied on.
		SelectedCount= CountSelectedUnits ( );
		if ((0<SelectedCount)
			&&(STOP!=TAmainStruct_Ptr->PrepareOrder_Type))
		{
			MOUSEEVENT MEvent;
			memset ( &MEvent, 0, sizeof(MOUSEEVENT));
			MEvent.fwKeys= shift? 4: 0;

			TAMapClick ( &MEvent);

			OrderIssuedOnDown= TRUE;
			return TRUE;
		}
	}
	return FALSE;
}

BOOL MegaMapControl::SelectUp (int x, int y, bool out, bool shift)
{
	BOOL Rtn_b= FALSE;

	UnitStruct * Begin= TAmainStruct_Ptr->BeginUnitsArray_p ;


	if (selectbuttom::select==SelectState)
	{
		SelectState= selectbuttom::up;
		// do select
		LONG Tmp;
		Position_Dword TmpPos;
		if (SelectScreenRect.right<SelectScreenRect.left)
		{
			Tmp= SelectScreenRect.left;
			SelectScreenRect.left= SelectScreenRect.right;
			SelectScreenRect.right= Tmp;
		}

		if (SelectScreenRect.bottom<SelectScreenRect.top)
		{
			Tmp= SelectScreenRect.top;
			SelectScreenRect.top= SelectScreenRect.bottom;
			SelectScreenRect.bottom= Tmp;
		}


		if ((SelectScreenRect.left!=SelectScreenRect.right)
			||(SelectScreenRect.top!=SelectScreenRect.bottom))
		{
			ExpandThinSelectRect ( &SelectScreenRect);

			ScreenPos2TAPos ( &TmpPos, SelectScreenRect.left, SelectScreenRect.top);
			SelectScreenRect.left= TmpPos.X;
			SelectScreenRect.top= TmpPos.Y;

			ScreenPos2TAPos ( &TmpPos, SelectScreenRect.right, SelectScreenRect.bottom);
			SelectScreenRect.right= TmpPos.X;
			SelectScreenRect.bottom= TmpPos.Y;
			myExternQuickKey->SelectUnitInRect ( ALL, &SelectScreenRect, shift);
			SelectedCount= myExternQuickKey->FilterSelectedUnit ( );
			//
			UpdateSelectUnitEffect ();
			ApplySelectUnitMenu_Wapper ( );

			Rtn_b= TRUE;
		}
	}
	// Prepared orders are now issued on button-DOWN (see SelectDown); the
	// button-UP path no longer re-fires them, which previously caused a
	// megamap build to be placed twice (once on press, once on release).
	//
	// We still SWALLOW the matching button-UP whenever an order was issued on
	// this press (OrderIssuedOnDown) OR an order is currently prepared with
	// units selected -- exactly the gate the old SelectUp used to consume the
	// up. The second clause matters for TAHook line-building: its DOWN clicks
	// are consumed upstream by CTAHook (so OrderIssuedOnDown is never set here),
	// and if we let the up fall through to LeftUp, ApplySelectUnitMenu_Wapper
	// re-applies the unit menu and drops the build cursor, aborting the line
	// build before its orders are queued. OrderIssuedOnDown additionally covers
	// a single (non-queued) build where TA has already cleared the prepared
	// order back to STOP by the time the up arrives.
	else if (OrderIssuedOnDown
		|| ((! out)
			&&(0<SelectedCount)
			&&(STOP!=TAmainStruct_Ptr->PrepareOrder_Type)))
	{
		Rtn_b= TRUE;
	}

	OrderIssuedOnDown= FALSE;


	SelectState= selectbuttom::none;
	return Rtn_b;
}
BOOL MegaMapControl::SelectMove (int x, int y, bool Out_b, bool LBMD)
{
	if (STOP==TAmainStruct_Ptr->PrepareOrder_Type)
	{
		if ((selectbuttom::down==SelectState
			||selectbuttom::select==SelectState)
			)
		{
			if ((selectbuttom::down==SelectState)
				&&(abs ( x- SelectScreenRect.left)<DisplayFrontend::GetSystemMetrics ( SM_CXDRAG))
				&&(abs ( y- SelectScreenRect.top)<DisplayFrontend::GetSystemMetrics ( SM_CYDRAG)))
			{
				return TRUE;
			}
			SelectState= selectbuttom::select;

			if (Out_b)
			{
				if (x<0)
				{
					x= 0;
				}
				if ((MegaMapWidth- 1)<x)
				{
					x= MegaMapWidth- 1;
				}

				if (y<0)
				{
					y= 0;
				}
				if ((MegaMapHeight- 1)<y)
				{
					y= MegaMapHeight- 1;
				}
			}
			SelectScreenRect.right= x;
			SelectScreenRect.bottom= y;
			return TRUE;
		}
	}
	else
	{
		SelectState= selectbuttom::none;
	}


	return FALSE;
}

selectbuttom::SELECTBUTTOM MegaMapControl::ReadSelectState (void)
{
	return SelectState;
}

void MegaMapControl::ExpandThinSelectRect (RECT * rect_p)
{
	if (rect_p->left==rect_p->right)
	{
		if (rect_p->right<(MegaMapWidth- 1))
		{
			++rect_p->right;
		}
		else if (0<rect_p->left)
		{
			--rect_p->left;
		}
	}
	if (rect_p->top==rect_p->bottom)
	{
		if (rect_p->bottom<(MegaMapHeight- 1))
		{
			++rect_p->bottom;
		}
		else if (0<rect_p->top)
		{
			--rect_p->top;
		}
	}
}

RECT * MegaMapControl::ReadSelectRect (RECT * rect_p)
{
	if (rect_p)
	{
		memcpy ( rect_p, &SelectScreenRect, sizeof(RECT));
		ExpandThinSelectRect ( rect_p);
	}

	return &SelectScreenRect;
}

BOOL MegaMapControl::IsDrawOrder (void)
{
	return (0!= DisplayFrontend::GetAsyncKeyState ( VK_SHIFT));
}

BOOL MegaMapControl::IsDrawRect (BOOL Build_b)
{
	if (Build_b)
	{
		return (BUILD==TAmainStruct_Ptr->PrepareOrder_Type);
	}
	return (selectbuttom::select==SelectState
		&&((SelectScreenRect.left!=SelectScreenRect.right)
			||(SelectScreenRect.top!=SelectScreenRect.bottom)))
		||(BUILD==TAmainStruct_Ptr->PrepareOrder_Type);
}


void MegaMapControl::MegamapMoveSceen (int xPos, int yPos)
{
	if (MegaMapScreen.right<xPos)
	{
		xPos=MegaMapScreen.right;
	}
	if (xPos<MegaMapScreen.left)
	{
		xPos= MegaMapScreen.left;
	}
	if (MegaMapScreen.bottom<yPos)
	{
		yPos=MegaMapScreen.bottom;
	}
	if (yPos<MegaMapScreen.top)
	{
		yPos= MegaMapScreen.top;
	}


	xPos= xPos- MegaMapScreen.left;
	yPos= yPos- MegaMapScreen.top;



	ScreenPos2TAPos ( &TAmainStruct_Ptr->MouseMapPos, xPos, yPos);


	MoveScreen ( TAmainStruct_Ptr->MouseMapPos.X+ (MegaMapWidth/ 2- xPos), TAmainStruct_Ptr->MouseMapPos.Y+ ( MegaMapHeight/ 2- yPos), TAmainStruct_Ptr->MouseMapPos.Z);

}

void MegaMapControl::MoveScreen ( int TAX,  int TAY,  int TAZ)
{
	//ScrollToCenter ( TAX, TAY- TAZ/ 2);

	int *PTR = (int*)TAmainStruct_PtrPtr;
	int *XPointer = (int*)(*PTR + 0x1431f);
	int *YPointer = (int*)(*PTR + 0x14323);
	
 	TAX -= (((*TAProgramStruct_PtrPtr)->ScreenWidth)-(*TAmainStruct_PtrPtr)->GameSreen_Rect.left)/2;
 	TAY -= (((*TAProgramStruct_PtrPtr)->ScreenHeight)-(*TAmainStruct_PtrPtr)->GameSreen_Rect.top)/2;

	if(TAX<0)
		TAX = 0;
	if(TAY<0)
		TAY = 0;
	if(TAX>(GetMaxScrollX()))
		TAX = (GetMaxScrollX());
	if(TAY>(GetMaxScrollY()))
		TAY = (GetMaxScrollY());

	(*TAmainStruct_PtrPtr)->EyeBallMapXPos= TAX;
	(*TAmainStruct_PtrPtr)->EyeBallMapYPos= TAY;
	(*TAmainStruct_PtrPtr)->MapXScrollingTo= TAX;
	(*TAmainStruct_PtrPtr)->MapYScrollingTo= TAY;

	UpdateLosState ( 0);
	//ScrollMinimap ( );
	//041C3C0
}

BOOL MegaMapControl::IsBliting(void)
{
	return parent->IsBliting();
}

#endif
