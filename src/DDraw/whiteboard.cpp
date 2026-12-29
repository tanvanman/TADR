#include "config.h"
#include "DisplayBackend/FrontendWinApi.h"
#if HARDWARE_RENDERER_ENABLE
#include "HardwareFrameBridge.h"
#endif
#include "oddraw.h"

#include "iddrawsurface.h"
#include "tamem.h"
#include "whiteboard.h"


#include "tafunctions.h"
#include "dialog.h"
#include "PlayerMute.h"
#include "PeerMessageChecks.h"
#include "CameraBounds.h"
#include "SmallMapViewport.h"

#include "pcxread.h"
#include "maprect.h"
#include <stdio.h>
#include <fstream>
#include <math.h>

#include "fullscreenminimap.h"
#include "GUIExpand.h"

#include <vector>

#include "TAConfig.h"
#include "hook\etc.h"

const double PI = 3.1415926535;

AlliesWhiteboard::AlliesWhiteboard(BOOL VidMem)
{
	lpInputBox = NULL;
	lpSmallCircle = NULL;

	LocalShare->Whiteboard = this;
	Disabled = false;
	VirtualKeyCode = 220;

	int *PTR = (int*)0x00511de8;

	MapX = (int*)(*PTR + 0x1431f);
	MapY = (int*)(*PTR + 0x14323);

	WBKeyDown = false;
	InputShown = false;
	Text[0] = '\0';
	enableTextInputChar = true;

	lpInputBox = CreateSurfPCXResource(13, VidMem);
	lpSmallCircle = CreateSurfPCXResource(14, VidMem);

	LocalPlayerColorAtLaunch = -1;

	SizeX = LocalShare->ScreenWidth;
	SizeY = LocalShare->ScreenHeight-32;
	MidX = SizeX/2;
	MidY = SizeY/2;

	max_clip_x = SizeX-1;
	max_clip_y = SizeY-1;

	GenerateLookupTables();


	DataShare->PlayerDotColors[0]= MyConfig->GetIniInt ( "Player1DotColors", 227);
	DataShare->PlayerDotColors[1]= MyConfig->GetIniInt ( "Player2DotColors", 212);
	DataShare->PlayerDotColors[2]= MyConfig->GetIniInt ( "Player3DotColors", 80);
	DataShare->PlayerDotColors[3]= MyConfig->GetIniInt ( "Player4DotColors", 235);
	DataShare->PlayerDotColors[4]= MyConfig->GetIniInt ( "Player5DotColors", 108);
	DataShare->PlayerDotColors[5]= MyConfig->GetIniInt ( "Player6DotColors", 219);
	DataShare->PlayerDotColors[6]= MyConfig->GetIniInt ( "Player7DotColors", 208);
	DataShare->PlayerDotColors[7]= MyConfig->GetIniInt ( "Player8DotColors", 93);
	DataShare->PlayerDotColors[8]= MyConfig->GetIniInt ( "Player9DotColors", 130);
	DataShare->PlayerDotColors[9]= MyConfig->GetIniInt ( "Player10DotColors", 67);

	PerPlayerMarkerWidth = MyConfig->GetIniInt ( "PerPlayerMarkerWidth", TextMarkerWidth);
	PerPlayerMarkerHeight = MyConfig->GetIniInt ( "PerPlayerMarkerHeight", TextMarkerHeight);

	char ConfigFileName[MAX_PATH]={0};

	MyConfig->GetIniStr ( "PlayerMarkerPcx", ConfigFileName, 256, NULL);
	PlayerMarkerPcx[0]= 0;
	char TAPath[MAX_PATH]= {0};
	if (0!=ConfigFileName[0])
	{
		clean_remark (  ConfigFileName, ';');
		GetCurrentDirectoryA  ( MAX_PATH, TAPath);
		wsprintfA ( PlayerMarkerPcx, "%s\\%s", TAPath, ConfigFileName);

		if (0xffffffff==GetFileAttributesA ( PlayerMarkerPcx))
		{
			PlayerMarkerPcx[0]= 0;
		}
	}

	PlayerMarkerBackground = MyConfig->GetIniInt ( "PlayerMarkerBackground", 9);

	if ( PlayerMarkerPcx[0])
	{
		RestoreFromPCXFile (  PlayerMarkerPcx, lpSmallCircle);
	}
	else
	{
		RestoreFromPCX(14, lpSmallCircle);
	}



	IDDrawSurface::OutptTxt ( "New AlliesWhiteboard");
}


AlliesWhiteboard::~AlliesWhiteboard()
{
	// Readers go through LocalShare->Whiteboard; don't leave it pointing at a freed object.
	if (LocalShare->Whiteboard == this)
		LocalShare->Whiteboard = NULL;

	if(lpInputBox)
		lpInputBox->Release();
	lpInputBox= NULL;
	if(lpSmallCircle)
		lpSmallCircle->Release();
	lpSmallCircle= NULL;

}

PlayerStruct* AlliesWhiteboard::GetPlayer(int n)
{
	if (n < 0 || n >= 10) {
		return NULL;
	}

	TAdynmemStruct* Ptr = *(TAdynmemStruct**)0x00511de8;
	if (Ptr) {
		return &Ptr->Players[n];
	}
	else {
		return NULL;
	}
}

char AlliesWhiteboard::GetLocalPlayerColor()
{
	TAdynmemStruct* Ptr = *TAmainStruct_PtrPtr;
	int localPlayerId = Ptr->LocalHumanPlayer_PlayerID;
	PlayerInfoStruct* playerInfo = Ptr->Players[localPlayerId % 10].PlayerInfo;
	if (playerInfo) {
		return playerInfo->PlayerLogoColor;
	}
	return -1;
}

char AlliesWhiteboard::LookupPlayerCurrentColor(char colorAtLaunch)
{
	GameingState* GameingState_P = (*TAmainStruct_PtrPtr)->GameingState_Ptr;
	if (GameingState_P && gameingstate::MULTI == GameingState_P->State) {
		if (colorAtLaunch >= 0 && colorAtLaunch < 10) {
			int playerNumber = PlayerNumbersByInitialColor[colorAtLaunch];
			PlayerStruct* player = GetPlayer(playerNumber);
			if (player && player->PlayerInfo) {
				return player->PlayerInfo->PlayerLogoColor;
			}
		}
		return colorAtLaunch;
	}
	else {
		return GetLocalPlayerColor();
	}
}

bool AlliesWhiteboard::IsSenderMuted(char colorAtLaunch, int category)
{
	if (unsigned(colorAtLaunch) >= 10)
		return false;					// unknown colour: never suppress

	const int slot = PlayerNumbersByInitialColor[colorAtLaunch];
	if (unsigned(slot) >= 10)
		return false;					// colour not resolvable to a player

	// Never suppress our own markers/lines. Compared in colour space, which
	// is the only identity this packet actually carries.
	if (colorAtLaunch == LocalPlayerColorAtLaunch)
		return false;

	return PlayerMute::IsMuted(slot, PlayerMute::Category(category));
}

void AlliesWhiteboard::DebugPlayerNumberFromInitialColor()
{
	char buff[128];
	for (int c = 0; c < 10; ++c)
	{
		int n = PlayerNumbersByInitialColor[c];
		PlayerStruct* player = GetPlayer(n);
		if (player) {
			sprintf(buff, "initialColor:%d, playerNumber:%d, playerName:%s, nowColor:%d\n",
				c, n, player->Name, int(player->PlayerInfo->PlayerLogoColor)
			);
			IDDrawSurface::OutptTxt(buff);
		}
	}
	sprintf(buff, "LocalPlayerColorAtLaunch:%d\n", int(LocalPlayerColorAtLaunch));
	IDDrawSurface::OutptTxt(buff);
}

void AlliesWhiteboard::Blit(LPDIRECTDRAWSURFACE DestSurf)
{
#if USEWHITEBOARD
	if(lpInputBox->IsLost() != DD_OK)
	{
		RestoreAll();
	}

	if (DataShare->TAProgress != TAInGame)
	{
		InitialisePlayerNumberFromInitialColor();
	}

	ReceiveMarkers();
	SendMarkers();

	DrawMarkers(DestSurf);

	if(InputShown)
		DrawTextInput(DestSurf);
#endif
}

void AlliesWhiteboard::InitialisePlayerNumberFromInitialColor()
{
	for (int c = 0; c < 10; ++c) {
		PlayerNumbersByInitialColor[c] = -1;
	}
	for (int n = 0; n < 10; ++n) {
		PlayerStruct* player = GetPlayer(n);
		if (player && player->PlayerInfo && player->PlayerActive) {
			int c = player->PlayerInfo->PlayerLogoColor;
			if (c >= 0 && c < 10) {
				PlayerNumbersByInitialColor[c] = n;
			}
		}
	}
	LocalPlayerColorAtLaunch = GetLocalPlayerColor();
}

void AlliesWhiteboard::LockBlit(char *VidBuf, int Pitch)
{
#if USEWHITEBOARD

	min_clip_y = 32;
	min_clip_x = 128;
	max_clip_x = SizeX-1;
	max_clip_y = SizeY-1;
	const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
#if LUA_WIDGETS_ENABLE
	if (ta && CameraSeesPastMap(ta))
#else
	if (ta && SmallMapCameraEnabled()
		&& SmallMapViewport::Small(ta->MapSizeX, ta->MapSizeY, ta->GameScreenWidth, ta->GameScreenHeight))
#endif
	{
		const RECT& r = ta->GameSreen_Rect;
		const auto clip = SmallMapViewport::MapClip({r.left,r.top,r.right+1,r.bottom+1},
			ta->EyeBallMapXPos, ta->EyeBallMapYPos, ta->MapSizeX, ta->MapSizeY);
		min_clip_x = clip.left; min_clip_y = clip.top;
		max_clip_x = clip.right-1; max_clip_y = clip.bottom-1;
	}

	std::vector<GraphicElement*> ElementPTR;
	int x1 = *MapX-75;
	if(x1<0)
		x1=0;
	int y1 = *MapY-75;
	if(y1<0)
		y1=0;

	ElementPTR = ElementHandler.GetArea(x1, y1, *MapX+SizeX+75, *MapY+SizeY+75);


	for(size_t i=0; i<ElementPTR.size(); i++)
	{
		GraphicLine *MarkerPTR = (GraphicLine*)ElementPTR[i];
		if(MarkerPTR->Type == ClassGraphicLine)
		{
            char color = this->LookupPlayerCurrentColor(MarkerPTR->Color);
			DrawLine(MarkerPTR->x1 + 128, MarkerPTR->y1 + 32, MarkerPTR->x2 + 128, MarkerPTR->y2 + 32, color, VidBuf, Pitch);
		}
	}

	if(!MinimapMarkerHandler.empty())
	{
		min_clip_y = 0;
		min_clip_x = 0;
		if(VidBuf!=NULL)
			DrawMinimapMarkers(VidBuf, Pitch, false);
	}
#endif
}

bool AlliesWhiteboard::Message(HWND WinProcWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
	bool Rtn_Bool= false;

    if (DataShare->TAProgress != TAInGame) {
        return Rtn_Bool;
    }

	static bool Move = false;
	static bool Paint = false;

#if USEMEGAMAP
	if (GUIExpander
		&&GUIExpander->myMinimap)
	{
		if (GUIExpander->myMinimap->IsBliting ( ))
		{
			Move= false;
			Paint= false;
			InputShown = false;
			if((DisplayFrontend::GetAsyncKeyState ( VirtualKeyCode)&0x8000)>0)
			{
				WBKeyDown = true;
			}
			else
			{
				WBKeyDown= false;
			}
			Paint = false;
			
			return Rtn_Bool;
		}
	}
#endif

	TAdynmemStruct * Ptr;
	Ptr= *(TAdynmemStruct* *)0x00511de8;

	if ((0!=(WATCH& (Ptr->Players[LocalShare->OrgLocalPlayerID].PlayerInfo->PropertyMask))))
	{//not work, when watching
		if (! (DataShare->PlayingDemo))
		{
			Move= false;
			Paint= false;
			InputShown = false;
			WBKeyDown= false;

			return Rtn_Bool;
		}
	}

	switch(Msg)
	{
	case WM_KEYUP:
		if(wParam == VirtualKeyCode)
		{
			enableTextInputChar = true;		// now enable TextInputChar
			WBKeyDown = false;
			Rtn_Bool= true;
			break;
		}
		if(InputShown)
		{
			if(wParam == 13 || wParam == 27)
				InputShown = false;
			Rtn_Bool= true;
			break;
		}
		break;

	case WM_LBUTTONDOWN:
		{
			if(WBKeyDown && IsInGameArea(lParam))
			{
				CurrentElement = GetTextElementAt(*MapX+LOWORD(lParam)-128, *MapY+HIWORD(lParam)-32, 5);
				if(Move)
				{
					Rtn_Bool= true;
					break;
				}
				else if(ElementHandler.IsElement(CurrentElement))
				{
					Move = true;
					Rtn_Bool= true;
					break;
				}
				Paint = true;
				LastMouseX = LOWORD(lParam);
				LastMouseY = HIWORD(lParam);
				MarkerX = *MapX;
				MarkerY = *MapY;
				Rtn_Bool= true;
				break;
			}
		}
	case WM_LBUTTONUP:
		Move = false;
		Paint = false;
		break;

	case WM_LBUTTONDBLCLK:
		if(WBKeyDown && IsInGameArea(lParam))
		{
			IDDrawSurface::OutptTxt ( "Get Mark Text");
			CurrentElement = GetTextElementAt(*MapX+LOWORD(lParam)-128, *MapY+HIWORD(lParam)-32, 5);
			if(ElementHandler.IsElement(CurrentElement))
				lstrcpyA(Text, ((GraphicText*)CurrentElement)->text);

			InputShown = true;
			enableTextInputChar = false;	// suppress whiteboard key from repeating into TextInputChar
			MarkerX = *MapX;
			MarkerY = *MapY;
			LastMouseX = LOWORD(lParam);
			LastMouseY = HIWORD(lParam);
			Rtn_Bool= true;
			break;
		}
		break;

	case WM_RBUTTONDBLCLK:
		if(WBKeyDown && IsInGameArea(lParam))
		{
			DeleteMarker(*MapX+LOWORD(lParam)-128, *MapY+HIWORD(lParam)-32);
			Rtn_Bool= true;
			break;
		}
		break;

	case WM_MBUTTONDOWN:
		if(WBKeyDown && IsInGameArea(lParam))
		{
			if(GetTextElementAt(*MapX+LOWORD(lParam)-128, *MapY+HIWORD(lParam)-32, 5)==0)
			{
				ElementHandler.AddElement(new GraphicText(*MapX + (LOWORD(lParam)-128), *MapY + (HIWORD(lParam)-32), "", LocalPlayerColorAtLaunch));
				PacketHandler.push_back(new GraphicText(*MapX + (LOWORD(lParam)-128), *MapY + (HIWORD(lParam)-32), "", LocalPlayerColorAtLaunch));
			}
		}
		break;

	case WM_CHAR:
		if(true==InputShown && enableTextInputChar)
		{
			TextInputChar((TCHAR)wParam);
			Rtn_Bool= true;
			break;
		}
		break;

	case WM_RBUTTONDOWN:
		if(WBKeyDown)
		{
			Rtn_Bool= true;
			break;
		}
		break;

	case WM_RBUTTONUP:
        if(WBKeyDown)
		{
			Rtn_Bool= true;
			break;
		}
		break;

	case WM_KEYDOWN:
		if(true==InputShown)
		{
			TextInputKeyDown(wParam);
			Rtn_Bool= true;
			break;
		}

		if(wParam == VirtualKeyCode)
		{

			WBKeyDown= true;
			if((DisplayFrontend::GetAsyncKeyState(17)&0x8000)>0) //ctrl
				ScrollToCenter(LastMarkerX, LastMarkerY);
			Rtn_Bool= true;
			break;
		}
		break;
	case WM_MOUSEMOVE:
		if (WBKeyDown && IsInGameArea(lParam))
		{
			if (Paint)
			{
				MouseMove(LastMouseX - 128, LOWORD(lParam) - 128, LastMouseY - 32, HIWORD(lParam) - 32);
				LastMouseX = LOWORD(lParam);
				LastMouseY = HIWORD(lParam);
				MarkerX = *MapX;
				MarkerY = *MapY;
			}
			else if ((wParam & MK_RBUTTON) > 0)
			{
				EreaseArea(LOWORD(lParam) - 128, HIWORD(lParam) - 32);
			}
			if (Move)
			{
				if (ElementHandler.IsElement(CurrentElement))
				{
					bool isNewMove = true;

					for (size_t i = 0; i < PacketHandler.size(); i++)
					{
						if (PacketHandler[i]->ID == CurrentElement->ID && PacketHandler[i]->Type == ClassTextMoved)
						{
							GraphicMoveText* gmt = (GraphicMoveText*)PacketHandler[i];

							gmt->x2 = *MapX + LOWORD(lParam) - 128;
							gmt->y2 = *MapY + HIWORD(lParam) - 32;

							isNewMove = false;
							break;
						}
					}

					if (isNewMove)
					{
						PacketHandler.push_back(new GraphicMoveText(CurrentElement->x1, CurrentElement->y1, *MapX + LOWORD(lParam) - 128, *MapY + HIWORD(lParam) - 32, LocalPlayerColorAtLaunch, CurrentElement->ID));
					}

					CurrentElement = ElementHandler.MoveTextElement(CurrentElement, *MapX + LOWORD(lParam) - 128, *MapY + HIWORD(lParam) - 32);
				}
			}
		}
		break;

	}

	return Rtn_Bool;
}

void AlliesWhiteboard::Set(int iKeyCode)
{
	VirtualKeyCode = iKeyCode;
}

int AlliesWhiteboard::GetMapX()
{
	return *MapX;
}

int AlliesWhiteboard::GetMapY()
{
	return *MapY;
}

void AlliesWhiteboard::InstantScrollTo(int x, int y)
{
	*MapX = x;
	*(MapX + 2) = x;
	*MapY = y;
	*(MapY + 2)= y;
}

void AlliesWhiteboard::DrawTextInput(LPDIRECTDRAWSURFACE DestSurf)
{
	Dialog *DialogPTR = (Dialog*)LocalShare->Dialog;
	int BFHalfX = (LocalShare->ScreenWidth-128)/2 + 128;
	int BFHalfY = (LocalShare->ScreenHeight-64)/2 + 32;

	if(ElementHandler.IsElement(CurrentElement))
		DialogPTR->DrawText(DestSurf, BFHalfX-InputBoxWidth/2+5, BFHalfY-InputBoxHeight/2-13, "Edit Textmarker");
	else
		DialogPTR->DrawText(DestSurf, BFHalfX-InputBoxWidth/2+5, BFHalfY-InputBoxHeight/2-13, "Add Textmarker");

	DDBLTFX ddbltfx;
	DDRAW_INIT_STRUCT(ddbltfx);
	ddbltfx.ddckSrcColorkey.dwColorSpaceLowValue = 102;
	ddbltfx.ddckSrcColorkey.dwColorSpaceHighValue = 102;
	RECT Dest;
	Dest.left = BFHalfX-InputBoxWidth/2;
	Dest.top = BFHalfY-InputBoxHeight/2;
	Dest.right = Dest.left+InputBoxWidth;
	Dest.bottom = Dest.top+InputBoxHeight;
	if(DestSurf->Blt(&Dest, lpInputBox, NULL, DDBLT_ASYNC | DDBLT_KEYSRCOVERRIDE, &ddbltfx)!=DD_OK)
	{
		DestSurf->Blt(&Dest, lpInputBox, NULL, DDBLT_WAIT | DDBLT_KEYSRCOVERRIDE, &ddbltfx);
	}

	DialogPTR->DrawSmallText(DestSurf, BFHalfX-(InputBoxWidth/2)+14, BFHalfY-5, Text);

	//draw cursor if textbox overlap
	if((MouseX-128)>Dest.left-10 && (MouseX-128)<Dest.right && (MouseY-32)>Dest.top-34 && (MouseY-32)<Dest.bottom)
		DialogPTR->BlitCursor(DestSurf, MouseX-128, MouseY-32);
}

void AlliesWhiteboard::TextInputKeyDown(int Key)
{
	int Length;
	// 	try
	// 	{
	switch(Key)
	{
	case 13: //enter
		if(ElementHandler.IsElement(CurrentElement))
		{
			if (NULL!=((GraphicText*)CurrentElement)->text)
			{
				delete ((GraphicText*)CurrentElement)->text;
			}
			((GraphicText*)CurrentElement)->text = new char[strlen(Text)+1];
			lstrcpyA(((GraphicText*)CurrentElement)->text, Text);

			PacketHandler.push_back(new GraphicTextEdited(CurrentElement->x1, CurrentElement->y1, Text, LocalPlayerColorAtLaunch));
		}
		else
			AddTextMarker();
		//InputShown = false;
		Text[0] = '\0';
		break;
	case 8: //backspace
		Length = strlen(Text);
		if(Length == 0)
			return;
		Text[Length-1] = '\0';
		break;
	case 27:    //esc
		//InputShown = false;
		Text[0] = '\0';
		break;
	}	
	//	}
	// 	catch(...)
	// 	{
	// 		;
	// 	}
}

void AlliesWhiteboard::TextInputChar(char C)
{
	unsigned char uC = C;
	if(uC==' ' || (uC<91 && uC>=33) || (uC<123 && uC>=97))
	{
		int Length = strlen(Text);
		if(Length >= 50)
			return;
		Text[Length] = C;
		Text[Length+1] = '\0';
	}
}

void AlliesWhiteboard::AddTextMarker()
{
	int PosX = MarkerX + (LastMouseX-128);
	int PosY = MarkerY + (LastMouseY-32);

	ElementHandler.AddElement(new GraphicText(PosX, PosY, Text, LocalPlayerColorAtLaunch));

	PacketHandler.push_back(new GraphicText(PosX, PosY, Text, LocalPlayerColorAtLaunch));
}

void AlliesWhiteboard::RestoreAll()
{
	lpInputBox->Restore();
	RestoreFromPCX(13, lpInputBox);
	lpSmallCircle->Restore();

	if ( PlayerMarkerPcx[0])
	{
		RestoreFromPCXFile (  PlayerMarkerPcx, lpSmallCircle);
	}
	else
	{
		RestoreFromPCX(14, lpSmallCircle);
	}
	//
}

void AlliesWhiteboard::DrawMarkers(LPDIRECTDRAWSURFACE DestSurf)
{
	std::vector<GraphicElement*> ElementPTR;
	int x1 = *MapX-75;
	if(x1<0)
		x1=0;
	int y1 = *MapY-75;
	if(y1<0)
		y1=0;

	ElementPTR = ElementHandler.GetArea(x1, y1, *MapX+SizeX+75, *MapY+SizeY+75);
	for(size_t i=0; i<ElementPTR.size(); i++)
	{
        GraphicText *MarkerPTR = (GraphicText*)ElementPTR[i];
		if (MarkerPTR->Type == ClassGraphicText) {
			char color = this->LookupPlayerCurrentColor(MarkerPTR->Color);
			DrawTextMarker(DestSurf, MarkerPTR->x1, MarkerPTR->y1, MarkerPTR->text, color);
		}
	}
}

void AlliesWhiteboard::DrawMinimapMarkers(char *VidBuf, int Pitch, bool Receive)
{
    if (Receive)
        ReceiveMarkers();

	if(MinimapMarkerHandler.empty())
		return;

	CMapRect *MapRect = (CMapRect*)LocalShare->MapRect;

	const unsigned rotatedRectMillis = 1000;
	const unsigned flashingCrossMillis = 2000;

	for (size_t i = 0; MapRect && i < MinimapMarkerHandler.size(); i++)
	{
		int XPos = MapRect->WorldToMiniX(MinimapMarkerHandler[i].XPos);
		int YPos = MapRect->WorldToMiniY(MinimapMarkerHandler[i].YPos);
		unsigned frameNumber = MinimapMarkerHandler[i].getFrameNumberMillisecs();
		if (frameNumber < rotatedRectMillis)
		{
			int rotation = 360 - 360 * frameNumber / rotatedRectMillis;
			DrawRotateRect(XPos, YPos, rotation, VidBuf, Pitch);
		}
		else if (frameNumber < flashingCrossMillis)
		{
			int color = frameNumber % 256;
			DrawFreeLine(XPos, YPos - 2, XPos, YPos + 2, color, VidBuf, Pitch);
			DrawFreeLine(XPos - 2, YPos, XPos + 2, YPos, color, VidBuf, Pitch);
		}
	}

	while (!MinimapMarkerHandler.empty() && MinimapMarkerHandler.back().getFrameNumberMillisecs() >= flashingCrossMillis)
	{
		MinimapMarkerHandler.pop_back();
	}
}

void AlliesWhiteboard::GetMarkers(MarkerArray *Markers)
{
	ReceiveMarkers();

	if(MinimapMarkerHandler.empty())
		return;

	for(size_t i=0; i<MinimapMarkerHandler.size(); i++)
	{
		for(int j=0; j<500; j++)
		{
			if(!Markers[j].IsNew)
			{
				Markers[j].x = MinimapMarkerHandler[i].XPos;
				Markers[j].y = MinimapMarkerHandler[i].YPos;
				Markers[j].IsNew = true;
				break;
			}
		}

	}


	MinimapMarkerHandler.clear();

}

void AlliesWhiteboard::DrawTextMarker(LPDIRECTDRAWSURFACE DestSurf, int X, int Y, char *cText, char C)
{
	int x = X - *MapX + 128;
	int y = Y - *MapY + 32;

	DDBLTFX ddbltfx;
	DDRAW_INIT_STRUCT(ddbltfx);
	ddbltfx.ddckSrcColorkey.dwColorSpaceLowValue = PlayerMarkerBackground;
	ddbltfx.ddckSrcColorkey.dwColorSpaceHighValue = PlayerMarkerBackground;
	RECT Dest;
	Dest.left = x-PerPlayerMarkerWidth/2;
	Dest.top = y-PerPlayerMarkerHeight/2;
	Dest.right = Dest.left+PerPlayerMarkerWidth;
	Dest.bottom = Dest.top+PerPlayerMarkerHeight;
	RECT Source;
	Source.left = C*PerPlayerMarkerWidth;
	Source.top = 0;
	Source.right = Source.left+PerPlayerMarkerWidth;
	Source.bottom = PerPlayerMarkerHeight;
	if (IsInGameArea(Dest.left, Dest.top)) {
		if (DestSurf->Blt(&Dest, lpSmallCircle, &Source, DDBLT_ASYNC | DDBLT_KEYSRCOVERRIDE, &ddbltfx) != DD_OK)
		{
			DestSurf->Blt(&Dest, lpSmallCircle, &Source, DDBLT_WAIT | DDBLT_KEYSRCOVERRIDE, &ddbltfx);
		}

		Dialog* pDialog = (Dialog*)LocalShare->Dialog;
		pDialog->DrawText(DestSurf, x + TextMarkerWidth, y - (PerPlayerMarkerHeight / 2), cText);
	}
}

void AlliesWhiteboard::DeleteMarker(int X, int Y)
{
	ElementHandler.DeleteOn(X, Y);

	PacketHandler.push_back(new DeleteGraphic(X, Y, PacketDeleteOn));
}

void AlliesWhiteboard::EreaseArea(int x, int y)
{
	x = *MapX + x;
	y = *MapY + y;
	ElementHandler.DeleteBetween(x-50, y-50, x+50, y+50);

	PacketHandler.push_back(new DeleteGraphic(x, y, PacketDeleteArea));
}

void AlliesWhiteboard::MouseMove(int XStart, int XEnd, int YStart, int YEnd)
{
	ElementHandler.AddElement(new GraphicLine(MarkerX+XStart, MarkerY+YStart, MarkerX+XEnd, MarkerY+YEnd, LocalPlayerColorAtLaunch));
	//ElementHandler.AddElement(new GraphicLine(10, 10, 100, 100, *PlayerColor));

	PacketHandler.push_back(new GraphicLine(MarkerX+XStart, MarkerY+YStart, MarkerX+XEnd, MarkerY+YEnd, LocalPlayerColorAtLaunch));
}

void AlliesWhiteboard::ReceiveMarkers()
{
    if (LocalShare->GuiThreadId != GetCurrentThreadId())
        return;

    if (DataShare->FromAlliesLength == 0)
        return;

	static_assert(sizeof(DataShare->FromAllies) == PeerMessage::MarkerReader::kCapacity, "FromAllies resized");
	PeerMessage::MarkerReader reader(DataShare->FromAllies, DataShare->FromAlliesLength);
	const int count = reader.Count();

	if(count == 100) //reserved for feature use
	{
		DataShare->FromAlliesLength = 0;
		return;
	}

	// Each record is taken whole or not at all: a message that ends inside one ends the walk.
	for(int i=0; i<count; i++)
	{
		const char Type = reader.Type();
		if(Type == PacketGraphicText)
		{
			PtC *ptc = (PtC*)reader.Take(sizeof(PtC));
			if(!ptc) break;
			char *Data = reader.Text();

			// Muting pings drops the marker, its minimap flash and its chat
			// echo together. Data is already advanced, so the walk stays in
			// step whether or not the element is added.
			if (!IsSenderMuted(ptc->Color, PlayerMute::CatPings))
			{
				ElementHandler.AddElement(new GraphicText(ptc->x, ptc->y, Data, ptc->Color));
				EchoMarker(Data, ptc->Color);
				LastMarkerX = ptc->x;
				LastMarkerY = ptc->y;

				MMHS mmhs(ptc->x, ptc->y);
				MinimapMarkerHandler.push_front(mmhs);
			}
		}
		else if(Type == PacketGraphicLine)
		{
			PtL *ptl = (PtL*)reader.Take(sizeof(PtL));
			if(!ptl) break;
			if (!IsSenderMuted(ptl->Color, PlayerMute::CatDraw))
			{
				ElementHandler.AddElement(new GraphicLine(ptl->x, ptl->y, ptl->x2, ptl->y2, ptl->Color));
			}
		}
		else if(Type == PacketDeleteOn)
		{
			Pts *pts = (Pts*)reader.Take(sizeof(Pts));
			if(!pts) break;
			ElementHandler.DeleteOn(pts->x, pts->y);
		}
		else if(Type == PacketDeleteArea)
		{
			Pts *pts = (Pts*)reader.Take(sizeof(Pts));
			if(!pts) break;
			ElementHandler.DeleteBetween(pts->x-50, pts->y-50, pts->x+50, pts->y+50);
		}
		else if(Type == PacketTextChanged)
		{
			Pts *pts = (Pts*)reader.Take(sizeof(Pts));
			if(!pts) break;
			char *Data = reader.Text();

			GraphicText *GT = (GraphicText*)GetTextElementAt(pts->x, pts->y, 1);
			if(ElementHandler.IsElement(GT))
			{
				delete[] GT->text;
				GT->text = new char[strlen(Data)+1];
				lstrcpyA(GT->text, Data);
			}
		}
		else if(Type == PacketTextMoved)
		{
			PtL *ptl = (PtL*)reader.Take(sizeof(PtL));
			if(!ptl) break;
			GraphicText *GT = (GraphicText*)GetTextElementAt(ptl->x, ptl->y, 1);
            if (ElementHandler.IsElement(GT)) {
                GT = (GraphicText*)ElementHandler.MoveTextElement(GT, ptl->x2, ptl->y2);
            }
		}
		else //unknown type skip packet
		{
			DataShare->FromAlliesLength = 0;
			return;
		}
	}
	DataShare->FromAlliesLength = 0;

}

void AlliesWhiteboard::SendMarkers()
{
    if (LocalShare->GuiThreadId != GetCurrentThreadId())
        return;

    if (DataShare->ToAlliesLength > 0 || PacketHandler.empty())
        return;

	char *NumPackets = DataShare->ToAllies;
	char *Data = DataShare->ToAllies + 1;
	if(PacketHandler.front()->Type == ClassGraphicText)
	{
		(*NumPackets) = 1;
		GraphicText *GT = (GraphicText*)PacketHandler.front();
		PtC ptc;
		ptc.Type = PacketGraphicText;
		ptc.x = GT->x1;
		ptc.y = GT->y1;
		ptc.Color = GT->Color;
		memcpy(Data, (char*)&ptc, sizeof(ptc));
		Data += sizeof(PtC);
		lstrcpyA(Data, GT->text);

		DataShare->ToAlliesLength = 1 + sizeof(PtC) + strlen(GT->text)+1;

		delete GT;
		PacketHandler.pop_front();
		return;
	}
	else if(PacketHandler.front()->Type == ClassTextEdited)
	{
		(*NumPackets) = 1;
		GraphicTextEdited *GTE = (GraphicTextEdited*)PacketHandler.front();
		Pts pts;
		pts.Type = PacketTextChanged;
		pts.x = GTE->x1;
		pts.y = GTE->y1;
		memcpy(Data, (char*)&pts, sizeof(Pts));
		Data += sizeof(pts);
		lstrcpyA(Data, GTE->text);

		DataShare->ToAlliesLength = 1 + sizeof(Pts) + strlen(GTE->text)+1;

		delete GTE;
		PacketHandler.pop_front();
		return;
	}
	else
	{
		(*NumPackets) = 0;
		DataShare->ToAlliesLength = 1;

		while(PacketHandler.size()>0 && (DataShare->ToAlliesLength+sizeof(PtL))<99)
		{
			if(PacketHandler.front()->Type==ClassGraphicText || PacketHandler.front()->Type==ClassTextEdited)
			{
				return;
			}
			else if(PacketHandler.front()->Type == ClassGraphicLine)
			{
				GraphicLine *GL = (GraphicLine*)PacketHandler.front();
				PtL ptl;
				ptl.Type = PacketGraphicLine;
				ptl.x = GL->x1;
				ptl.y = GL->y1;
				ptl.x2 = GL->x2;
				ptl.y2 = GL->y2;
				ptl.Color = GL->Color;

				memcpy(Data, (char*)&ptl, sizeof(PtL));
				(*NumPackets)++;
				Data += sizeof(PtL);
				DataShare->ToAlliesLength += sizeof(PtL);

				delete GL;
				PacketHandler.pop_front();
			}
			else if(PacketHandler.front()->Type == ClassDeleteMarker)
			{
				DeleteGraphic *DG = (DeleteGraphic*)PacketHandler.front();
				Pts pts;
				pts.Type = DG->Color;
				pts.x = DG->x1;
				pts.y = DG->y1;

				memcpy(Data, (char*)&pts, sizeof(Pts));
				(*NumPackets)++;
				Data += sizeof(Pts);
				DataShare->ToAlliesLength += sizeof(Pts);

				delete DG;
				PacketHandler.pop_front();
			}
			else if(PacketHandler.front()->Type == ClassTextMoved)
			{
				GraphicMoveText *GL = (GraphicMoveText*)PacketHandler.front();
				PtL ptl;
				ptl.Type = PacketTextMoved;
				ptl.x = GL->x1;
				ptl.y = GL->y1;
				ptl.x2 = GL->x2;
				ptl.y2 = GL->y2;
				ptl.Color = GL->Color;

				memcpy(Data, (char*)&ptl, sizeof(PtL));
				(*NumPackets)++;
				Data += sizeof(PtL);
				DataShare->ToAlliesLength += sizeof(PtL);

				delete GL;
				PacketHandler.pop_front();
			}
		}
	}
}

void AlliesWhiteboard::DrawLine(int x1, int y1, int x2, int y2, char C, char *VidBuf, int Pitch)
{
	// a line's colour comes from its sender, and a player can have none (0xFF)
	const unsigned Colour = (unsigned char)C;
	C = Colour < _countof(DataShare->PlayerDotColors) ? DataShare->PlayerDotColors[Colour] : 0;

	x1 = x1 - *MapX;
	y1 = y1 - *MapY;
	x2 = x2 - *MapX;
	y2 = y2 - *MapY;

	if(Clip_Line(x1, y1, x2, y2))
	{
#if HARDWARE_RENDERER_ENABLE
		const RECT clip={min_clip_x,min_clip_y,max_clip_x+1,max_clip_y+1};
		if(!HardwareFrameBridge::CaptureDisplayLine(VidBuf,Pitch,clip,x1,y1,x2,y2,static_cast<BYTE>(C),false))
		{
			HardwareFrameBridge::ObserveLineWrite(VidBuf,Pitch,x1,y1,x2,y2);
			Draw_Line(x1, y1, x2, y2, C, (UCHAR*)VidBuf, Pitch);
		}
#else
		Draw_Line(x1, y1, x2, y2, C, (UCHAR*)VidBuf, Pitch);
#endif
	}

	//Line(x1-*MapX, y1-*MapY, x2-*MapX, y2-*MapY, C, VidBuf, Pitch);
}

void AlliesWhiteboard::DrawFreeLine(int x1, int y1, int x2, int y2, char C, char *VidBuf, int Pitch)
{
	if(Clip_Line(x1, y1, x2, y2))
	{
#if HARDWARE_RENDERER_ENABLE
		const RECT clip={min_clip_x,min_clip_y,max_clip_x+1,max_clip_y+1};
		if(!HardwareFrameBridge::CaptureDisplayLine(VidBuf,Pitch,clip,x1,y1,x2,y2,static_cast<BYTE>(C),true))
		{
			HardwareFrameBridge::ObserveLineWrite(VidBuf,Pitch,x1,y1,x2,y2);
			Draw_Line(x1, y1, x2, y2, C, (UCHAR*)VidBuf, Pitch);
		}
#else
		Draw_Line(x1, y1, x2, y2, C, (UCHAR*)VidBuf, Pitch);
#endif
	}
}

void AlliesWhiteboard::EchoMarker(char *cText, char color)
{
	char idxPlayer = 10;
	if (unsigned(color) < 10)
	{
		idxPlayer = PlayerNumbersByInitialColor[color];
	}

	if (unsigned(idxPlayer) >= 10)
	{
		std::ofstream fs("ErrorLog.txt", std::ios::app);
		fs << "[EchoMarker] unable to find idxPlayer for color " << int(color) << ".  See tdrawlog.txt" << std::endl;
		DebugPlayerNumberFromInitialColor();
		idxPlayer = 0;
	}

	char OutString[80];
	if (strlen(cText) > 0)
	{
		snprintf(OutString, sizeof(OutString), "*%s: %s", GetPlayer(idxPlayer)->Name, cText);
	}
	else
	{
		snprintf(OutString, sizeof(OutString), "*%s added a new marker", GetPlayer(idxPlayer)->Name);
	}
	OutString[79] = '\0';

	NewChatText(OutString, 1, 0, idxPlayer);
}

GraphicElement *AlliesWhiteboard::GetTextElementAt(int x, int y, int Area)
{
	GraphicElement *ReturnElement = NULL;

	std::vector<GraphicElement*> ElementPTR;
	ElementPTR = ElementHandler.GetArea(x-Area, y-Area, x+Area, y+Area);

	for(size_t i=0; i<ElementPTR.size(); i++)
	{
		if(ElementPTR[i]->Type == ClassGraphicText)
			ReturnElement = ElementPTR[i];
	}
	return ReturnElement;
}

void AlliesWhiteboard::ScrollToCenter(int x, int y)
{
	int *PTR = (int*)0x00511de8;
	int *XPointer = (int*)(*PTR + 0x1431f);
	int *YPointer = (int*)(*PTR + 0x14323);

	x -= (LocalShare->ScreenWidth-128)/2;
	y -= (LocalShare->ScreenHeight-64)/2;

	if(x<0)
		x = 0;
	if(y<0)
		y = 0;
	if(x>GetMaxScrollX())
		x = GetMaxScrollX();
	if(y>GetMaxScrollY())
		y = GetMaxScrollY();

	//*XPointer = x;
	*(XPointer + 2) = x;
	//*YPointer = y;
	*(YPointer + 2)= y;
}

void AlliesWhiteboard::DrawRotateRect(int x, int y, int Rotation, char *VidBuf, int Pitch)
{
	//Rotation = 20;

	int Length = 2+(Rotation/3);
	Length = static_cast<int>(Length*((float)Rotation/180));
	int x1,x2,x3,x4;
	int y1,y2,y3,y4;
	int V;

	V = Rotation+45;
	x1 = static_cast<int>(x-(cos_look[abs(V)%360]*Length));
	y1 =static_cast<int>( y+(sin_look[abs(V)%360]*Length));
	V = Rotation+135;
	x2 =static_cast<int>( x-(cos_look[abs(V)%360]*Length));
	y2 = static_cast<int>(y+(sin_look[abs(V)%360]*Length));
	V = Rotation+225;
	x3 = static_cast<int>(x-(cos_look[abs(V)%360]*Length));
	y3 = static_cast<int>(y+(sin_look[abs(V)%360]*Length));
	V = Rotation+315;
	x4 = static_cast<int>( x-(cos_look[abs(V)%360]*Length));
	y4 = static_cast<int>(y+(sin_look[abs(V)%360]*Length));

	int color = Rotation % 256;
	DrawFreeLine(x1, y1, x2, y2, color, VidBuf, Pitch);
	DrawFreeLine(x2, y2, x3, y3, color, VidBuf, Pitch);
	DrawFreeLine(x3, y3, x4, y4, color, VidBuf, Pitch);
	DrawFreeLine(x4, y4, x1, y1, color, VidBuf, Pitch);
}

void AlliesWhiteboard::Line(int x1, int y1, int x2, int y2, byte Colour, char *VidBuf, int Pitch)
/*
Draw a line from (x1, y1) to (x2, y2).
It is assumed that x1 < x2 and the gradient is less than 1.
*/
{
	int x, G, DeltaG1, DeltaG2;

	int a = y2 - y1;
	int b = x2 - x1;
	G = 2 * a - b;
	DeltaG1 = 2 * (a - b);
	DeltaG2 = 2 * a;
	byte *Screen = (UCHAR*) VidBuf + x1 + y1 * Pitch;
	*Screen = Colour;
	for (x = x1; x <= x2; x++)
	{   if (G > 0)
	{   G += DeltaG1;
	Screen += Pitch + 1;	// Next column and row.
	}
	else
	{   G += DeltaG2;
	Screen += 1;			// Next column.
	}
	*Screen = Colour;
	}
}

int AlliesWhiteboard::Clip_Line(int &x1,int &y1,int &x2, int &y2)
{
	// this function clips the sent line using the globally defined clipping
	// region

	// internal clipping codes
#define CLIP_CODE_C  0x0000
#define CLIP_CODE_N  0x0008
#define CLIP_CODE_S  0x0004
#define CLIP_CODE_E  0x0002
#define CLIP_CODE_W  0x0001

#define CLIP_CODE_NE 0x000a
#define CLIP_CODE_SE 0x0006
#define CLIP_CODE_NW 0x0009 
#define CLIP_CODE_SW 0x0005

	/*#define min_clip_y 32
	#define min_clip_x 128
	#define max_clip_x (SizeX-1)
	#define max_clip_y (SizeY-1)  */

	int xc1=x1, 
		yc1=y1, 
		xc2=x2, 
		yc2=y2;

	int p1_code=0, 
		p2_code=0;

	// determine codes for p1 and p2
	if (y1 < min_clip_y)
		p1_code|=CLIP_CODE_N;
	else
		if (y1 > max_clip_y)
			p1_code|=CLIP_CODE_S;

	if (x1 < min_clip_x)
		p1_code|=CLIP_CODE_W;
	else
		if (x1 > max_clip_x)
			p1_code|=CLIP_CODE_E;

	if (y2 < min_clip_y)
		p2_code|=CLIP_CODE_N;
	else
		if (y2 > max_clip_y)
			p2_code|=CLIP_CODE_S;

	if (x2 < min_clip_x)
		p2_code|=CLIP_CODE_W;
	else
		if (x2 > max_clip_x)
			p2_code|=CLIP_CODE_E;

	// try and trivially reject
	if ((p1_code & p2_code)) 
		return(0);

	// test for totally visible, if so leave points untouched
	if (p1_code==0 && p2_code==0)
		return(1);

	// determine end clip point for p1
	switch(p1_code)
	{
	case CLIP_CODE_C: break;

	case CLIP_CODE_N:
		{
			yc1 = min_clip_y;
			xc1 = static_cast<int>(x1 + 0.5+(min_clip_y-y1)*(x2-x1)/(y2-y1));
		} break;
	case CLIP_CODE_S:
		{
			yc1 = max_clip_y;
			xc1 = static_cast<int>(x1 + 0.5+(max_clip_y-y1)*(x2-x1)/(y2-y1));
		} break;

	case CLIP_CODE_W:
		{
			xc1 = min_clip_x;
			yc1 = static_cast<int>(y1 + 0.5+(min_clip_x-x1)*(y2-y1)/(x2-x1));
		} break;

	case CLIP_CODE_E:
		{
			xc1 = max_clip_x;
			yc1 = static_cast<int>(y1 + 0.5+(max_clip_x-x1)*(y2-y1)/(x2-x1));
		} break;

		// these cases are more complex, must compute 2 intersections
	case CLIP_CODE_NE:
		{
			// north hline intersection
			yc1 = min_clip_y;
			xc1 = static_cast<int>(x1 + 0.5+(min_clip_y-y1)*(x2-x1)/(y2-y1));

			// test if intersection is valid, of so then done, else compute next
			if (xc1 < min_clip_x || xc1 > max_clip_x)
			{
				// east vline intersection
				xc1 = max_clip_x;
				yc1 = static_cast<int>(y1 + 0.5+(max_clip_x-x1)*(y2-y1)/(x2-x1));
			} // end if

		} break;

	case CLIP_CODE_SE:
		{
			// south hline intersection
			yc1 = max_clip_y;
			xc1 = static_cast<int>(x1 + 0.5+(max_clip_y-y1)*(x2-x1)/(y2-y1));	

			// test if intersection is valid, of so then done, else compute next
			if (xc1 < min_clip_x || xc1 > max_clip_x)
			{
				// east vline intersection
				xc1 = max_clip_x;
				yc1 = static_cast<int>(y1 + 0.5+(max_clip_x-x1)*(y2-y1)/(x2-x1));
			} // end if

		} break;

	case CLIP_CODE_NW: 
		{
			// north hline intersection
			yc1 = min_clip_y;
			xc1 = static_cast<int>(x1 + 0.5+(min_clip_y-y1)*(x2-x1)/(y2-y1));

			// test if intersection is valid, of so then done, else compute next
			if (xc1 < min_clip_x || xc1 > max_clip_x)
			{
				xc1 = min_clip_x;
				yc1 = static_cast<int>(y1 + 0.5+(min_clip_x-x1)*(y2-y1)/(x2-x1));	
			} // end if

		} break;

	case CLIP_CODE_SW:
		{
			// south hline intersection
			yc1 = max_clip_y;
			xc1 = static_cast<int>(x1 + 0.5+(max_clip_y-y1)*(x2-x1)/(y2-y1));	

			// test if intersection is valid, of so then done, else compute next
			if (xc1 < min_clip_x || xc1 > max_clip_x)
			{
				xc1 = min_clip_x;
				yc1 = static_cast<int>(y1 + 0.5+(min_clip_x-x1)*(y2-y1)/(x2-x1));	
			} // end if

		} break;

	default:break;

	} // end switch

	// determine clip point for p2
	switch(p2_code)
	{
	case CLIP_CODE_C: break;

	case CLIP_CODE_N:
		{
			yc2 = min_clip_y;
			xc2 = static_cast<int>(x2 + (min_clip_y-y2)*(x1-x2)/(y1-y2));
		} break;

	case CLIP_CODE_S:
		{
			yc2 = max_clip_y;
			xc2 = static_cast<int>(x2 + (max_clip_y-y2)*(x1-x2)/(y1-y2));
		} break;

	case CLIP_CODE_W:
		{
			xc2 = min_clip_x;
			yc2 = static_cast<int>(y2 + (min_clip_x-x2)*(y1-y2)/(x1-x2));
		} break;

	case CLIP_CODE_E:
		{
			xc2 = max_clip_x;
			yc2 = static_cast<int>(y2 + (max_clip_x-x2)*(y1-y2)/(x1-x2));
		} break;

		// these cases are more complex, must compute 2 intersections
	case CLIP_CODE_NE:
		{
			// north hline intersection
			yc2 = min_clip_y;
			xc2 = static_cast<int>(x2 + 0.5+(min_clip_y-y2)*(x1-x2)/(y1-y2));

			// test if intersection is valid, of so then done, else compute next
			if (xc2 < min_clip_x || xc2 > max_clip_x)
			{
				// east vline intersection
				xc2 = max_clip_x;
				yc2 = static_cast<int>(y2 + 0.5+(max_clip_x-x2)*(y1-y2)/(x1-x2));
			} // end if

		} break;

	case CLIP_CODE_SE:
		{
			// south hline intersection
			yc2 = max_clip_y;
			xc2 = static_cast<int>(x2 + 0.5+(max_clip_y-y2)*(x1-x2)/(y1-y2));	

			// test if intersection is valid, of so then done, else compute next
			if (xc2 < min_clip_x || xc2 > max_clip_x)
			{
				// east vline intersection
				xc2 = max_clip_x;
				yc2 = static_cast<int>(y2 + 0.5+(max_clip_x-x2)*(y1-y2)/(x1-x2));
			} // end if

		} break;

	case CLIP_CODE_NW: 
		{
			// north hline intersection
			yc2 = min_clip_y;
			xc2 = static_cast<int>(x2 + 0.5+(min_clip_y-y2)*(x1-x2)/(y1-y2));

			// test if intersection is valid, of so then done, else compute next
			if (xc2 < min_clip_x || xc2 > max_clip_x)
			{
				xc2 = min_clip_x;
				yc2 = static_cast<int>(y2 + 0.5+(min_clip_x-x2)*(y1-y2)/(x1-x2));	
			} // end if

		} break;

	case CLIP_CODE_SW:
		{
			// south hline intersection
			yc2 = max_clip_y;
			xc2 = static_cast<int>(x2 + 0.5+(max_clip_y-y2)*(x1-x2)/(y1-y2));	

			// test if intersection is valid, of so then done, else compute next
			if (xc2 < min_clip_x || xc2 > max_clip_x)
			{
				xc2 = min_clip_x;
				yc2 = static_cast<int>(y2 + 0.5+(min_clip_x-x2)*(y1-y2)/(x1-x2));	
			} // end if

		} break;

	default:break;

	} // end switch

	// do bounds check
	if ((xc1 < min_clip_x) || (xc1 > max_clip_x) ||
		(yc1 < min_clip_y) || (yc1 > max_clip_y) ||
		(xc2 < min_clip_x) || (xc2 > max_clip_x) ||
		(yc2 < min_clip_y) || (yc2 > max_clip_y) )
	{
		return(0);
	} // end if

	// store vars back
	x1 = xc1;
	y1 = yc1;
	x2 = xc2;
	y2 = yc2;

	return(1);

} // end Clip_Line

int AlliesWhiteboard::Draw_Line(int x0, int y0, // starting position
								int x1, int y1, // ending position
								UCHAR color,    // color index
								UCHAR *vb_start, int lpitch) // video buffer and memory pitch
{
	// this function draws a line from xo,yo to x1,y1 using differential error
	// terms (based on Bresenahams work)

	int dx,             // difference in x's
		dy,             // difference in y's
		dx2,            // dx,dy * 2
		dy2, 
		x_inc,          // amount in pixel space to move during drawing
		y_inc,          // amount in pixel space to move during drawing
		error,          // the discriminant i.e. error i.e. decision variable
		index;          // used for looping

	// pre-compute first pixel address in video buffer
	vb_start = vb_start + x0 + y0*lpitch;

	// compute horizontal and vertical deltas
	dx = x1-x0;
	dy = y1-y0;

	// test which direction the line is going in i.e. slope angle
	if (dx>=0)
	{
		x_inc = 1;

	} // end if line is moving right
	else
	{
		x_inc = -1;
		dx    = -dx;  // need absolute value

	} // end else moving left

	// test y component of slope

	if (dy>=0)
	{
		y_inc = lpitch;
	} // end if line is moving down
	else
	{
		y_inc = -lpitch;
		dy    = -dy;  // need absolute value

	} // end else moving up

	// compute (dx,dy) * 2
	dx2 = dx << 1;
	dy2 = dy << 1;

	// now based on which delta is greater we can draw the line
	if (dx > dy)
	{
		// initialize error term
		error = dy2 - dx; 

		// draw the line
		for (index=0; index <= dx; index++)
		{
			// set the pixel
			*vb_start = color;

			// test if error has overflowed
			if (error >= 0) 
			{
				error-=dx2;

				// move to next line
				vb_start+=y_inc;

			} // end if error overflowed

			// adjust the error term
			error+=dy2;

			// move to the next pixel
			vb_start+=x_inc;

		} // end for

	} // end if |slope| <= 1
	else
	{
		// initialize error term
		error = dx2 - dy; 

		// draw the line
		for (index=0; index <= dy; index++)
		{
			// set the pixel
			*vb_start = color;

			// test if error overflowed
			if (error >= 0)
			{
				error-=dy2;

				// move to next line
				vb_start+=x_inc;

			} // end if error overflowed

			// adjust the error term
			error+=dx2;

			// move to the next pixel
			vb_start+=y_inc;

		} // end for

	} // end else |slope| > 1

	// return success
	return(1);

} // end Draw_Line

void AlliesWhiteboard::GenerateLookupTables()
{
	for (int ang = 0; ang < 360; ang++)
	{
		float theta = static_cast<float>(ang)*static_cast<float>(PI)/static_cast<float>(180);
		cos_look[ang] = cos(theta);
		sin_look[ang] = sin(theta);
	}
}

bool AlliesWhiteboard::IsInGameArea(LPARAM lParam)
{
	return IsInGameArea(LOWORD(lParam), HIWORD(lParam));
}

bool AlliesWhiteboard::IsInGameArea(LONG x, LONG y)
{
	TAdynmemStruct *Ptr = *(TAdynmemStruct**)0x00511de8;
#if LUA_WIDGETS_ENABLE
	if (CameraSeesPastMap(Ptr))
#else
	if (SmallMapCameraEnabled()
		&& SmallMapViewport::Small(Ptr->MapSizeX, Ptr->MapSizeY, Ptr->GameScreenWidth, Ptr->GameScreenHeight))
#endif
	{
		const RECT& r = Ptr->GameSreen_Rect;
		return SmallMapViewport::ContainsScreen({r.left,r.top,r.right+1,r.bottom+1},
			Ptr->EyeBallMapXPos, Ptr->EyeBallMapYPos, Ptr->MapSizeX, Ptr->MapSizeY, x, y);
	}
	return x >= Ptr->GameSreen_Rect.left && y >= Ptr->GameSreen_Rect.top && y < Ptr->GameSreen_Rect.bottom;
}

