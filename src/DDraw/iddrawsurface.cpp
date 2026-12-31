//---------------------------------------------------------------------------
#pragma hdrstop

#include "config.h"
#include "DisplayBackend/FrontendWinApi.h"
#include "oddraw.h"
#include <mutex>
#include <vector>
#include <memoryapi.h>
using namespace std;

#include "tamem.h"
#include "ResourceBarAi.h"
#include "ChallengeResponse.h"
#include "tafunctions.h"

#include "HudNotifications.h"
#if HARDWARE_RENDERER_ENABLE
#include "HardwareFrameBridge.h"
#include "ModelOptions.h"
#include "ModelRenderer.h"
#include "NativeOverlaySurface.h"
#endif
#include "VoteReject.h"
#include "DebugPipeServer.h"
#include "PipeDriving.h"
#include "LagSwitchGuard.h"
#include "ConstructionKickout.h"
#include "TenPlayerReplay.h"
#include "whiteboard.h"
#include "MinimapHandler.h"
#include "tafstatusexporter.h"
#include "cincome.h"
#include "dialog.h"
#include "VoteDialog.h"
#include "tahook.h"
#include "DrawnMove.h"
#include "commanderwarp.h"
#include "maprect.h"

#include "unitrotate.h"
#include "buildghost.h"
#include "changequeue.h"
#include "ExternQuickKey.h"
#include "TAbugfix.h"
#include "fullscreenminimap.h"
#include "GUIExpand.h"
#include "GuiMouseWheel.h"

#include "iddrawsurface.h"


#include <stdio.h>
#include "font.h"
#include <time.h>
//#include <conio.h>
#include "pcx.h"
#include "hook/etc.h"
#include "hook/hook.h"
#include "UnicodeSupport.h"

#include "LimitCrack.h"
#include "TAConfig.h"
#include "Profiler.h"
#if LUA_ENABLE
#include "FloatingHud.h"
#endif

//---------------------------------------------------------------------------
//#pragma package(smart_init)

extern HINSTANCE HInstance;
short MouseX,MouseY;
bool StartedInRect;

// uncomment to synchronise some IDDrawSurface functions (mainly IDdrawSurface::lock) with the windows message queue WinProc
//#define SYNCHRONISE_THREADS
#ifdef SYNCHRONISE_THREADS
std::recursive_mutex WinProcMutex;
#endif

HANDLE IDDrawSurface::TDrawLogFile = 0;

#if HARDWARE_RENDERER_ENABLE
class ModelSurfaceTimer
{
    unsigned stage;LARGE_INTEGER begin={};
public:
    explicit ModelSurfaceTimer(unsigned value):stage(value){if(HardwareFrameBridge::SurfaceTimingActive())QueryPerformanceCounter(&begin);}
    ~ModelSurfaceTimer(){if(begin.QuadPart){LARGE_INTEGER end;QueryPerformanceCounter(&end);HardwareFrameBridge::RecordSurfaceCost(stage,end.QuadPart-begin.QuadPart);}}
};

static void CaptureModelFrame(LPDIRECTDRAWSURFACE surface)
{
    if(!HardwareFrameBridge::PrepareFinalFrame())return;
    DDSURFACEDESC desc={};desc.dwSize=sizeof(desc);
    HRESULT result;
    {ModelSurfaceTimer modelTimer(1);result=surface->Lock(nullptr,&desc,DDLOCK_WAIT|DDLOCK_READONLY,nullptr);}
    if(result!=DD_OK){HardwareFrameBridge::FinalSurfaceUnavailable(result);return;}
    HardwareFrameBridge::CaptureFinalFrame(desc.lpSurface,desc.dwWidth,desc.dwHeight,desc.lPitch);
    surface->Unlock(nullptr);
}
#endif

#if LUA_ENABLE
// The end of a frame with the Minimalistic Left Sidebar. The picture is composed on the display's own back buffer;
// there is nothing to copy back, as the frame TA draws on is never flipped away.
void IDDrawSurface::ShowFloatingHud(bool flip)
{
	{ PROFILE_SCOPE("Unlock.FloatingHud_Present"); FloatingHud::Present(lpBack); }
	PROFILE_SCOPE("Unlock.lpFrontFlip");
#if HARDWARE_RENDERER_ENABLE
	HardwareFrameBridge::NativeFrameCommit commit;
	CaptureModelFrame(FloatingHud::RealBack());
	if (ModelRenderer::ConsumeScreenshotFrame())
	{
		SaveScreenShotNow(false);
		ModelRenderer::GameFrame(DataShare->TAProgress == TAInGame);
	}
	ModelSurfaceTimer modelTimer(2);
#endif
	HRESULT shown = flip ? lpFront->Flip(NULL, DDFLIP_DONOTWAIT) : lpFront->Blt(NULL, FloatingHud::RealBack(), NULL, DDBLT_WAIT, NULL);
	if (flip && shown != DD_OK)
		shown = lpFront->Flip(NULL, DDFLIP_WAIT);
#if HARDWARE_RENDERER_ENABLE
	if (shown == DD_OK)
		ModelRenderer::FramePresented();
#endif
}
#endif

IDDrawSurface::IDDrawSurface(LPDIRECTDRAW lpDD, LPDDSURFACEDESC lpTAddsc, LPDIRECTDRAWSURFACE FAR *arg2, IUnknown FAR *arg3,  HRESULT * rtn_p, 
	bool iWindowed, int iScreenWidth, int iScreenHeight)
{
	HRESULT result;

	HKEY hKey;
	DWORD dwDisposition;
	DWORD Size;

#if HARDWARE_RENDERER_ENABLE
	VerticalSync=false; // presentation sync belongs to the owned display thread
#endif
	lpFront = NULL;
	lpBack= NULL;
	lpDDClipper= NULL;

	Windowed = iWindowed;
	ScreenWidth = iScreenWidth;
	ScreenHeight = iScreenHeight;
	LocalShare->ScreenWidth = iScreenWidth;
	LocalShare->ScreenHeight = iScreenHeight;

	LocalShare->DDrawSurfClass = this;
	LocalShare->TADirectDrawFrontSurface = lpFront;

	//check if version is 3.1 standar
	if((*((unsigned char*)0x4ad494))==0x00 && (*((unsigned char*)0x4ad495))==0x55 && (*((unsigned char*)0x4ad496))==0xe8)
	{
		LocalShare->CompatibleVersion = true;
	}
	else
	{
		LocalShare->CompatibleVersion = false;
		DataShare->ehaOff = 1; //set the ehaofvariable
	}

	PlayingMovie = false;
	DisableDeInterlace = false;

	// TADRREGPATH
	std::string SubKey = CompanyName_CCSTR;
	SubKey += "\\Eye";

	RegCreateKeyEx(HKEY_CURRENT_USER, SubKey.c_str(), NULL, TADRCONFIGREGNAME, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &hKey, &dwDisposition);
	Size = sizeof(bool);
	if(RegQueryValueEx(hKey, "DisableDeInterlaceMovie", NULL, NULL, (unsigned char*)&DisableDeInterlace, &Size) != ERROR_SUCCESS)
	{
		//value does not exist.. create it
		DisableDeInterlace = true;
		RegSetValueEx(hKey, "DisableDeInterlaceMovie", NULL, REG_BINARY, (unsigned char*)&DisableDeInterlace, sizeof(bool));
	}
	RegCloseKey(hKey);

	LocalShare->OrgLocalPlayerID= (*TAmainStruct_PtrPtr)->LocalHumanPlayer_PlayerID;


	//---------
// 	RegCreateKeyEx(HKEY_CURRENT_USER, TADRREGPATH, NULL, TADRCONFIGREGNAME, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &hKey, &dwDisposition);
// 	Size = sizeof(bool);
// 	if(RegQueryValueEx(hKey, "VSync", NULL, NULL, (unsigned char*)&VerticalSync, &Size) != ERROR_SUCCESS)
// 	{
// 		VerticalSync = true;
// 	}
	VidMem= MyConfig->GetIniBool ( "UseVideoMemory", TRUE);


	if (VidMem)
	{
		lpTAddsc->ddsCaps.dwCaps&= ~(DDSCAPS_SYSTEMMEMORY);
		lpTAddsc->ddsCaps.dwCaps|= DDSCAPS_VIDEOMEMORY;
	}
	else
	{
		lpTAddsc->ddsCaps.dwCaps&= ~(DDSCAPS_VIDEOMEMORY);
		lpTAddsc->ddsCaps.dwCaps|= DDSCAPS_SYSTEMMEMORY;
	}

	result= lpDD->CreateSurface ( lpTAddsc, arg2, arg3);
	if (result!=DD_OK)
	{
		VidMem= ! VidMem;

		MyConfig->SetIniBool ( "UseVideoMemory", VidMem);

		if (VidMem)
		{
			lpTAddsc->ddsCaps.dwCaps&= ~(DDSCAPS_SYSTEMMEMORY);
			lpTAddsc->ddsCaps.dwCaps|= DDSCAPS_VIDEOMEMORY;
		}
		else
		{
			lpTAddsc->ddsCaps.dwCaps&= ~(DDSCAPS_VIDEOMEMORY);
			lpTAddsc->ddsCaps.dwCaps|= DDSCAPS_SYSTEMMEMORY;
		}
		result= lpDD->CreateSurface ( lpTAddsc, arg2, arg3);
	}
	*rtn_p= result;

	lpFront = *arg2;
	LocalShare->TADirectDrawFrontSurface = lpFront;


	SettingsDialog= new Dialog ( VidMem);
	VoteRejectDlg = new VoteDialog(VidMem);
	// Only a surface made while the interface upgrade is on makes the modules it owns (ehaOff is
	// set by .ehaoff, and for an exe other than 3.1), and the surface's own drawing tests each for
	// NULL. A surface made after .ehaon makes them.
	const bool interfaceUpgrade = DataShare->ehaOff != 1;
	WhiteBoard= interfaceUpgrade ? new AlliesWhiteboard ( VidMem) : NULL;
	Income= new CIncome ( VidMem);
	TAHook = nullptr;
#if TA_HOOK_ENABLE
	if (interfaceUpgrade)
		TAHook= new CTAHook ( VidMem);
#endif
	CommanderWarp= interfaceUpgrade ? new CWarp ( VidMem) : NULL;
	SharedRect= interfaceUpgrade ? new CMapRect ( VidMem) : NULL;
	ChangeQueue= new CChangeQueue ;
	LocalShare->DDDTA = NULL;
	TAFStatusExporter = new CTAFStatusExporter((TAdynmemStruct*)(*((int*)0x00511de8)));

#if CONSTRUCTION_KICKOUT_ENABLE
	ConstructionKickout::GetInstance();
#endif

	LocalShare->UnitRotate = new CUnitRotate;

#if USEMEGAMAP

	if (GUIExpander
		&&(GUIExpander->myMinimap))
	{
		GUIExpander->myMinimap->InitSurface ( reinterpret_cast<LPDIRECTDRAW>(LocalShare->TADirectDraw), VidMem);
	}
#endif


	DataShare->IsRunning = 10;
	SettingsDialog->SetAll  ( );

#if USEMEGAMAP
	if (GUIExpander
		&&GUIExpander->myMinimap)
	{
		GUIExpander->myMinimap->Set ( VidMem);
	}
#endif

	if (NowSupportUnicode)
	{
		NowSupportUnicode->Set ( VidMem);
	}



	lpBackLockOn= false;

	*arg2 = (IDirectDrawSurface*)this;

	OutptTxt("IDDrawSurface Created");
}

HRESULT __stdcall IDDrawSurface::QueryInterface(REFIID riid, LPVOID FAR * ppvObj)
{
	OutptTxt("QueryInterface");
	return lpFront->QueryInterface(riid, ppvObj);
}

ULONG __stdcall IDDrawSurface::AddRef()
{
	OutptTxt("AddRef");
	return lpFront->AddRef();
}

ULONG __stdcall IDDrawSurface::Release()
{
	OutptTxt("[DDrawSurface::Release] ...");
	// The window procedure's screenshot key and the settings dialog reach this surface through
	// LocalShare: nothing may find it, or the surfaces it releases, there once teardown starts.
	if (LocalShare->DDrawSurfClass == this)
		LocalShare->DDrawSurfClass = NULL;
	if (LocalShare->TADirectDrawFrontSurface == lpFront)
		LocalShare->TADirectDrawFrontSurface = NULL;
	if (LocalShare->TADirectDrawBackSurface == lpBack)
		LocalShare->TADirectDrawBackSurface = NULL;
	if(lpDDClipper)
	{
		lpDDClipper->Release();
		lpDDClipper = NULL;
	}
#if LUA_ENABLE
	FloatingHud::ReleaseRealBack();
#endif
	ULONG result; 
	if (lpFront)
	{
		result= lpFront->Release();
	}
	
#ifdef SYNCHRONISE_THREADS
    std::lock_guard<std::recursive_mutex> lock(WinProcMutex);
#endif

	if (ScreenRegion)
	{
		delete ScreenRegion;
		ScreenRegion= NULL;
	}
	if (BattleFieldRegion)
	{
		delete BattleFieldRegion;
		BattleFieldRegion= NULL;
	}
	


	delete WhiteBoard;
	WhiteBoard= NULL;
	delete Income;
	Income= NULL;
#if TA_HOOK_ENABLE
	delete TAHook;
	TAHook= NULL;
#endif
	delete CommanderWarp;
	CommanderWarp= NULL;
	delete SharedRect;
	SharedRect= NULL;
	delete SettingsDialog;
	SettingsDialog= NULL;
	delete VoteRejectDlg;
	VoteRejectDlg = nullptr;
	delete ChangeQueue;
	ChangeQueue= NULL;
	delete (CUnitRotate*)LocalShare->UnitRotate;
	LocalShare->UnitRotate = NULL;
	delete TAFStatusExporter;
	TAFStatusExporter= NULL;
#if USEMEGAMAP
	if (GUIExpander
		&&(GUIExpander->myMinimap))
	{
		GUIExpander->myMinimap->ReleaseSurface ( );
	}
#endif
	delete this;
	return result;
}

HRESULT __stdcall IDDrawSurface::AddOverlayDirtyRect(LPRECT arg1)
{
	OutptTxt("AddOverlayDirtyRect");
	return lpFront->AddOverlayDirtyRect(arg1);
}

HRESULT __stdcall IDDrawSurface::AddAttachedSurface(LPDIRECTDRAWSURFACE arg1)
{
	OutptTxt("AddAttachedSurface");
	return lpFront->AddAttachedSurface(arg1);
}

HRESULT __stdcall IDDrawSurface::Blt(LPRECT arg1, LPDIRECTDRAWSURFACE arg2, LPRECT arg3, DWORD arg4, LPDDBLTFX arg5)
{
	OutptTxt("Blt");
	PlayingMovie = true;
	return lpFront->Blt(arg1, arg2, arg3, arg4, arg5);
}

HRESULT __stdcall IDDrawSurface::BltBatch(LPDDBLTBATCH arg1, DWORD arg2, DWORD arg3)
{
	OutptTxt("BltBatch");
	return lpFront->BltBatch(arg1, arg2, arg3);
}

HRESULT __stdcall IDDrawSurface::BltFast(DWORD arg1, DWORD arg2, LPDIRECTDRAWSURFACE arg3, LPRECT arg4, DWORD arg5)
{
	OutptTxt("BltFast");
	return lpFront->BltFast(arg1, arg2, arg3, arg4, arg5);
}

HRESULT __stdcall IDDrawSurface::DeleteAttachedSurface(DWORD arg1, LPDIRECTDRAWSURFACE arg2)
{
	OutptTxt("DeleteAttachedSurface");
	return lpFront->DeleteAttachedSurface(arg1, arg2);
}

HRESULT __stdcall IDDrawSurface::EnumAttachedSurfaces(LPVOID arg1, LPDDENUMSURFACESCALLBACK arg2)
{
	OutptTxt("EnumAttachedSurfaces");
	return lpFront->EnumAttachedSurfaces(arg1, arg2);
}

HRESULT __stdcall IDDrawSurface::EnumOverlayZOrders(DWORD arg1, LPVOID arg2, LPDDENUMSURFACESCALLBACK arg3)
{
	OutptTxt("EnumOverlayZOrders");
	return lpFront->EnumOverlayZOrders(arg1, arg2, arg3);
}

HRESULT __stdcall IDDrawSurface::Flip(LPDIRECTDRAWSURFACE arg1, DWORD arg2)
{
	OutptTxt("Flip");
	return lpFront->Flip(arg1, arg2);
}

HRESULT __stdcall IDDrawSurface::GetAttachedSurface(LPDDSCAPS arg1, LPDIRECTDRAWSURFACE FAR *arg2)
{
	OutptTxt("GetAttachedSurface");
	HRESULT result = lpFront->GetAttachedSurface(arg1, arg2);

#ifdef SYNCHRONISE_THREADS
    std::lock_guard<std::recursive_mutex> lock(WinProcMutex);
#endif
#if LUA_ENABLE
	if (FloatingHud::Active() && result == DD_OK)
	{	// TA and the overlays draw on the enlarged frame; the real back buffer is composed from it
		LPDIRECTDRAWSURFACE frame = FloatingHud::MakeFrame((LPDIRECTDRAW)LocalShare->TADirectDraw, *arg2);
		if (frame)
			*arg2 = frame;              // else MakeFrame has stopped the game
	}
#endif
    lpBack = *arg2;
	LocalShare->TADirectDrawBackSurface = *arg2;
	CreateClipplist ( );
	
	return result;
}

HRESULT __stdcall IDDrawSurface::GetBltStatus(DWORD arg1)
{
	OutptTxt("GetBltStatus");
	return lpFront->GetBltStatus(arg1);
}

HRESULT __stdcall IDDrawSurface::GetCaps(LPDDSCAPS arg1)
{
	OutptTxt("GetCaps");
	return lpFront->GetCaps(arg1);
}

HRESULT __stdcall IDDrawSurface::GetClipper(LPDIRECTDRAWCLIPPER FAR* arg1)
{
	OutptTxt("GetClipper");
	return lpFront->GetClipper(arg1);
}

HRESULT __stdcall IDDrawSurface::GetColorKey(DWORD arg1, LPDDCOLORKEY arg2)
{
	OutptTxt("GetColorKey");
	return lpFront->GetColorKey(arg1, arg2);
}

HRESULT __stdcall IDDrawSurface::GetDC(HDC FAR *arg1)
{
	OutptTxt("GetDC");
	return lpFront->GetDC(arg1);
}

HRESULT __stdcall IDDrawSurface::GetFlipStatus(DWORD arg1)
{
	OutptTxt("GetFlipStatus");
	return lpFront->GetFlipStatus(arg1);
}

HRESULT __stdcall IDDrawSurface::GetOverlayPosition(LPLONG arg1, LPLONG arg2)
{
	OutptTxt("GetOverlayPosition");
	return lpFront->GetOverlayPosition(arg1, arg2);
}

HRESULT __stdcall IDDrawSurface::GetPalette(LPDIRECTDRAWPALETTE FAR* arg1)
{
	OutptTxt("GetPalette");
	return lpFront->GetPalette(arg1);
}

HRESULT __stdcall IDDrawSurface::GetPixelFormat(LPDDPIXELFORMAT arg1)
{
	OutptTxt("GetPixelFormat");
	return lpFront->GetPixelFormat(arg1);
}

HRESULT __stdcall IDDrawSurface::GetSurfaceDesc(LPDDSURFACEDESC arg1)
{
	OutptTxt("GetSurfaceDesc");
	return lpFront->GetSurfaceDesc(arg1);
}

HRESULT __stdcall IDDrawSurface::Initialize(LPDIRECTDRAW arg1, LPDDSURFACEDESC arg2)
{
	OutptTxt("Initialize");
	return lpFront->Initialize(arg1, arg2);
}

HRESULT __stdcall IDDrawSurface::IsLost()
{
	OutptTxt("IsLost");

	return lpFront->IsLost();
}

HRESULT __stdcall IDDrawSurface::Lock(LPRECT arg1, LPDDSURFACEDESC arg2, DWORD arg3, HANDLE arg4)
{
#if HARDWARE_RENDERER_ENABLE
    HardwareFrameBridge::BeginDisplayLock();
#endif
#ifdef XPOYDEBG
	HRESULT result = lpFront->Lock(arg1, arg2, arg3, arg4);

	return result;
#endif


#ifndef XPOYDEBG

	PROFILE_SCOPE("Lock.total");
	lpBackLockOn= true;

	HRESULT result;
	{
		PROFILE_SCOPE("Lock.lpBackLock");
#if HARDWARE_RENDERER_ENABLE
		ModelSurfaceTimer modelTimer(0);
#endif
		result = lpBack->Lock ( arg1, arg2, arg3, arg4);
	}

#ifdef SYNCHRONISE_THREADS
    std::lock_guard<std::recursive_mutex> lock(WinProcMutex);
#endif

#if TA_HOOK_ENABLE
    if (GetCurrentThreadId() == LocalShare->GuiThreadId) {
        if (TAHook) { PROFILE_SCOPE("Lock.TAHook_TABlit"); TAHook->TABlit(); }
    }
#endif

	if(result == DD_OK)
		SurfaceMemory = arg2->lpSurface;
	else
		SurfaceMemory = NULL;

	lPitch = arg2->lPitch;
	dwHeight= arg2->dwHeight;
	dwWidth= arg2->dwWidth;
#if HARDWARE_RENDERER_ENABLE
	if(result!=DD_OK)HardwareFrameBridge::EndDisplayLock();
	else if(GetCurrentThreadId()!=LocalShare->GuiThreadId && !(arg3&DDLOCK_READONLY))HardwareFrameBridge::ExternalDisplayWrite();
	else if(GetCurrentThreadId()==LocalShare->GuiThreadId)HardwareFrameBridge::FrameLocked(SurfaceMemory,dwWidth,dwHeight,lPitch);
#endif
	return result;
#endif

}

HRESULT __stdcall IDDrawSurface::ReleaseDC(HDC arg1)
{
	OutptTxt("ReleaseDC");
	return lpFront->ReleaseDC(arg1);
}

HRESULT __stdcall IDDrawSurface::Restore()
{
	PROFILE_SCOPE("Restore.total");
	return lpFront->Restore();
}

HRESULT __stdcall IDDrawSurface::SetClipper(LPDIRECTDRAWCLIPPER arg1)
{
	OutptTxt("SetClipper");
	//lpDDClipper = arg1;
	return lpFront->SetClipper(arg1);
}

HRESULT __stdcall IDDrawSurface::SetColorKey(DWORD arg1, LPDDCOLORKEY arg2)
{
	OutptTxt("SetColorKey");
	return lpFront->SetColorKey(arg1, arg2);
}

HRESULT __stdcall IDDrawSurface::SetOverlayPosition(LONG arg1, LONG arg2)
{
	OutptTxt("SetOverlayPosition");
	return lpFront->SetOverlayPosition(arg1, arg2);
}

HRESULT __stdcall IDDrawSurface::SetPalette(LPDIRECTDRAWPALETTE arg1)
{
	OutptTxt("SetPalette");
	Palette = arg1;
	return lpFront->SetPalette(arg1);
}

HRESULT __stdcall IDDrawSurface::Unlock(LPVOID arg1)
{
#if HARDWARE_RENDERER_ENABLE
	HardwareFrameBridge::DisplayUnlockGuard modelUnlock;
#endif
#ifdef SYNCHRONISE_THREADS
    std::lock_guard<std::recursive_mutex> lock(WinProcMutex);
#endif

	HRESULT result;
	if (GetCurrentThreadId() != LocalShare->GuiThreadId)
	{
		// mouse update thread.  just unlock back surface and return.
		//
		// If we're not the "GuiThread", we don't want to access any resources
		// here that are also accessed by our WinProc.
		// At this point, TA should have already synchronised access to the backsurface,
		// but all our stuff (notably WhiteBoardMarker and its ElementHandler,
		// which is definitely accessed by our WinProc) are not synchronised!
		// In the extreme case we could enable the SYNCHRONISE_THREADS #define.
		// But if we can get away without it, so much the better.
		//
		// So therefore: just unlock back surface and return!
		PROFILE_SCOPE("Unlock.nonGui_total");
		lpDDClipper->SetClipList(ScreenRegion, 0);
		result = lpBack->Unlock(arg1);
		lpBackLockOn = false;
		return result;
	}

	PROFILE_SCOPE("Unlock.gui_total");
#ifdef TADR_DEBUG_PIPE
	PipeDriving::CountFrame();
#endif
	UpdateTAProcess ( );
#if HARDWARE_RENDERER_ENABLE
	ModelRenderer::GameFrame(DataShare->TAProgress==TAInGame);
	NativeOverlaySurface nativeOverlay(lpBack);
	LPDIRECTDRAWSURFACE overlaySurface=&nativeOverlay;
#else
	LPDIRECTDRAWSURFACE overlaySurface=lpBack;
#endif
	{
		PROFILE_SCOPE("Unlock.TAFExporter_FrameUpdate");
		TAFStatusExporter->FrameUpdate();
	}
	if (GetCurrentThreadId() == LocalShare->GuiThreadId && DataShare->PlayingDemo)
	{
		TenPlayerReplay::GetInstance();
	}

	GameingState * GameingState_P= (*TAmainStruct_PtrPtr)->GameingState_Ptr;

#if defined(TDRAW_DUMP_UNITS_ON_LOAD) && TDRAW_DUMP_UNITS_ON_LOAD
	// DEV-ONLY (implicit-default builds; any explicit TDRAW_CONFIG_* disables this
	// in CI — see config.h). Once units are loaded in a running game OR replay,
	// dump the live UnitDef table (UnitInfoID -> name, buildcostmetal,
	// buildcostenergy, ...) to a CSV so build-costs can be recovered offline for
	// per-player attrition metrics. Fires exactly once per TA process; works while
	// watching a replay (the challenge-response/LogAll path is skipped during demo
	// playback, so this is the only thing that dumps then).
	{
		static bool s_unitDumpDone = false;
		TAdynmemStruct* taDump = *TAmainStruct_PtrPtr;
		// Only dump once the UNITINFO array is FULLY loaded (post-launch
		// LoadUNITINFOs), not during the battleroom/replayer sync — at sync time
		// only name+costs are populated (footprint/energymake/hp = 0) and the
		// array is not yet sorted into its final UnitInfoID order, so it would
		// not match the demo's ids. Require GameTime running AND at least one
		// unit with a real footprint (FBI data actually parsed).
		bool unitsFullyLoaded = false;
		// Guard taDump->UnitDef explicitly: during game-end teardown TA frees the
		// UNITINFO array (nulls UnitDef) while GameTime is still >0 and UNITINFOCount
		// still holds its old value, so a render frame in that window would deref
		// NULL+offsetof(FootX) and AV (crashed all players closing game 999190). Also
		// gate on !s_unitDumpDone so this whole scan stops running once we've dumped.
		if (!s_unitDumpDone && taDump != nullptr && taDump->UnitDef != nullptr &&
		    taDump->UNITINFOCount > 0 && taDump->GameTime > 0)
		{
			for (unsigned n = 0; n < taDump->UNITINFOCount; ++n)
				if (taDump->UnitDef[n].FootX != 0) { unitsFullyLoaded = true; break; }
		}
		if (!s_unitDumpDone && unitsFullyLoaded)
		{
			std::string mapBase;
			if (GameingState_P != nullptr)
			{
				const char* base = GameingState_P->TNTFile;
				for (const char* p = GameingState_P->TNTFile; *p; ++p)
					if (*p == '\\' || *p == '/') base = p + 1;
				for (const char* p = base; *p && *p != '.'; ++p)
				{
					char c = *p;
					bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
					          (c >= 'a' && c <= 'z');
					mapBase += ok ? c : '_';
				}
			}
			if (mapBase.empty()) mapBase = "map";
			// Prefer the demo compiler's unitsHash: it is the key the dump has to
			// be filed under to join onto faf.game_stats.replay_meta, and unlike
			// the unit count it actually identifies a mod version. Falls back to
			// count+map when unit sync has not run (single player, or CRC_all not
			// yet computed) — see ComputeUnitDataHash.
			std::string unitsHash = ChallengeResponse::GetInstance()->ComputeUnitDataHash();
			std::string fname = unitsHash.empty()
				? "tdraw_unitdump_" + std::to_string(taDump->UNITINFOCount) + "u_" + mapBase + ".csv"
				: "tdraw_unitdump_" + unitsHash + ".csv";
			ChallengeResponse::GetInstance()->DumpUnitDefsForRecovery(fname);
			OutptTxt((std::string("[units-dump] wrote ") + fname).c_str());
			s_unitDumpDone = true;
		}
	}
#endif

	if(VerticalSync)
	{
		PROFILE_SCOPE("Unlock.vsyncArm");
		if(PlayingMovie) //deinterlace and flip directly
		{
			if(!DisableDeInterlace)
			{
				DeInterlace();
				result = lpBack->Unlock(arg1);

				if(lpFront->Blt(NULL, lpBack, NULL, DDBLT_ASYNC, NULL)!=DD_OK)
				{
					lpFront->Blt(NULL, lpBack, NULL, DDBLT_WAIT, NULL);
					OutptTxt("lpBack to lpFront Blit failed");
				}
				lpBackLockOn= false;
				PROFILE_FRAME();
				PROFILE_DUMP_IF_DUE();
				return result;
			}
			else
				PlayingMovie = false;
		}

		if(DataShare->ehaOff == 1 && !DataShare->PlayingDemo) //disable everything
		{//just unlock flip and return
			{ PROFILE_SCOPE("Unlock.SetClipScreen"); lpDDClipper->SetClipList ( ScreenRegion,0); }
			{ PROFILE_SCOPE("Unlock.lpBackUnlock"); result = lpBack->Unlock ( arg1); }
			if(result!=DD_OK)
			{
				lpBackLockOn= false;
				PROFILE_FRAME();
				PROFILE_DUMP_IF_DUE();
				return result;
			}

#if LUA_ENABLE
			if (FloatingHud::Active())
			{
				ShowFloatingHud(false);
				lpBackLockOn = false;
				PROFILE_FRAME();
				PROFILE_DUMP_IF_DUE();
				return result;
			}
#endif
			{
				PROFILE_SCOPE("Unlock.lpFrontFlip");
#if HARDWARE_RENDERER_ENABLE
				HardwareFrameBridge::NativeFrameCommit commit;
				CaptureModelFrame(lpBack);
				if (ModelRenderer::ConsumeScreenshotFrame())
				{
					SaveScreenShotNow(false);
					ModelRenderer::GameFrame(DataShare->TAProgress == TAInGame);
				}
				HRESULT modelResult;
				{ModelSurfaceTimer modelTimer(2);
					modelResult=lpFront->Flip(NULL,DDFLIP_DONOTWAIT);
					if(modelResult!=DD_OK)modelResult=lpFront->Flip(NULL,DDFLIP_WAIT);
				}
				if(modelResult==DD_OK)ModelRenderer::FramePresented();
#else
				if (lpFront->Flip(NULL, DDFLIP_DONOTWAIT) != DD_OK)
				{
					lpFront->Flip(NULL, DDFLIP_WAIT);
				}
#endif
			}

			{
				PROFILE_SCOPE("Unlock.lpBack_Blt_lpFront");
				if (lpBack->Blt(NULL, lpFront, NULL, DDBLT_ASYNC, NULL) != DD_OK)
				{
					lpBack->Blt(NULL, lpFront, NULL, DDBLT_WAIT, NULL);
					OutptTxt("lpFront to lpBack Blit failed");
				}
			}
		}
		else
		{
			if(SurfaceMemory!=NULL)
			{
				if (WhiteBoard) { PROFILE_SCOPE("Unlock.WhiteBoardLockBlit"); WhiteBoard->LockBlit ( (char*)SurfaceMemory, lPitch); }

				if (SharedRect && GameingState_P
					&&(gameingstate::MULTI==GameingState_P->State))
				{
					PROFILE_SCOPE("Unlock.SharedRectLockBlit");
					SharedRect->LockBlit ( (char*)SurfaceMemory, lPitch);
				}
#if USEMEGAMAP
				if ((GUIExpander)
					&&(GUIExpander->myMinimap))
				{
					PROFILE_SCOPE("Unlock.MinimapLockBlit");
					GUIExpander->myMinimap->LockBlit ( (char*)SurfaceMemory, dwWidth, dwHeight, lPitch);
				}
#endif

				// Direct-pixel overlays must write while lpBack is still locked
				// (i.e. before the lpBack->Unlock below).  Subsequent DDraw blits
				// (Income, dialogs, TAHook) deliberately paint on top.
#if WEATHER_REPORT
				{ PROFILE_SCOPE("Unlock.WeatherReport"); Income->BlitWeatherReport((char*)SurfaceMemory, dwWidth, dwHeight, lPitch); }
#endif
				{ PROFILE_SCOPE("Unlock.VoteReject_Tick"); VoteReject::GetInstance()->Tick(); }
#if LAG_SWITCH_GUARD_ENABLE
				{ PROFILE_SCOPE("Unlock.LagSwitchGuard_Tick"); LagSwitchGuard::GetInstance()->Tick(); }
#endif
				{ PROFILE_SCOPE("Unlock.HudNotifications_Blit"); HudNotifications::GetInstance()->Blit((char*)SurfaceMemory, dwWidth, dwHeight, lPitch); }
			}

			{ PROFILE_SCOPE("Unlock.lpBackUnlock"); result = lpBack->Unlock ( arg1); }
			if(result!=DD_OK)
			{
				lpBackLockOn= false;
				PROFILE_FRAME();
				PROFILE_DUMP_IF_DUE();
				return result;
			}
			{ PROFILE_SCOPE("Unlock.SetClipBattle"); lpDDClipper->SetClipList ( BattleFieldRegion,0); }
			if (WhiteBoard) { PROFILE_SCOPE("Unlock.WhiteBoard_Blit"); WhiteBoard->Blit(overlaySurface); }


			if (CommanderWarp && GameingState_P
				&&(gameingstate::MULTI==GameingState_P->State))
			{
				PROFILE_SCOPE("Unlock.CommanderWarp_Blit");
				CommanderWarp->Blit(overlaySurface);
			}


#if USEMEGAMAP
			if ((GUIExpander)
				&&(GUIExpander->myMinimap))
			{
				PROFILE_SCOPE("Unlock.Minimap_Blit");
				GUIExpander->myMinimap->Blit ( overlaySurface);
			}

#endif

			{ PROFILE_SCOPE("Unlock.SetClipScreen"); lpDDClipper->SetClipList(ScreenRegion,0); }
			if (GameingState_P && ResourceBarsGameState(GameingState_P->State))
			{
				PROFILE_SCOPE("Unlock.Income_Blit");
				Income->BlitIncome(overlaySurface);
			}

			{ PROFILE_SCOPE("Unlock.SettingsDialog_Blit"); SettingsDialog->BlitDialog(overlaySurface); }
			if (VoteRejectDlg) { PROFILE_SCOPE("Unlock.VoteRejectDlg_Blit"); VoteRejectDlg->BlitDialog(overlaySurface); }
#if TA_HOOK_ENABLE
			if (TAHook) { PROFILE_SCOPE("Unlock.TAHook_Blit"); TAHook->Blit(overlaySurface); }
#endif
#ifdef TADR_DEBUG_PIPE
			// Drain debug pipe every frame regardless of game phase.
			{ PROFILE_SCOPE("Unlock.DebugPipe_Drain"); DebugPipeServer::DrainQueue(); }
#endif

			//////////////////////////////////////////////////////////////////////////
			//unicode
			if (NULL!=NowSupportUnicode)
			{
				PROFILE_SCOPE("Unlock.Unicode_Blt");
				NowSupportUnicode->Blt ( overlaySurface);
			}

			{
				PROFILE_SCOPE("Unlock.lpFront_Blt_lpBack");
#if LUA_ENABLE
				if (FloatingHud::Active())
					ShowFloatingHud(false);
				else
#endif
				{
#if LUA_ENABLE
				{ PROFILE_SCOPE("Unlock.FloatingHud_Present"); FloatingHud::Present(lpBack); }
#endif
#if HARDWARE_RENDERER_ENABLE
				HardwareFrameBridge::NativeFrameCommit commit;
				CaptureModelFrame(lpBack);
				if (ModelRenderer::ConsumeScreenshotFrame())
				{
					SaveScreenShotNow(false);
					ModelRenderer::GameFrame(DataShare->TAProgress == TAInGame);
				}
				HRESULT modelResult;
				{ModelSurfaceTimer modelTimer(2);
					modelResult=lpFront->Blt(NULL,lpBack,NULL,DDBLT_ASYNC,NULL);
					if(modelResult!=DD_OK){modelResult=lpFront->Blt(NULL,lpBack,NULL,DDBLT_WAIT,NULL);OutptTxt("lpBack to lpFront Blit failed");}
				}
				if(modelResult==DD_OK)ModelRenderer::FramePresented();
#else
				if(lpFront->Blt(NULL, lpBack, NULL, DDBLT_ASYNC, NULL)!=DD_OK)
				{
					lpFront->Blt(NULL, lpBack, NULL, DDBLT_WAIT, NULL);
					OutptTxt("lpBack to lpFront Blit failed");
				}
#endif
				}
			}
		}
		lpBackLockOn= false;
		PROFILE_FRAME();
		PROFILE_DUMP_IF_DUE();
		return result;
	}
	else
	{
		PROFILE_SCOPE("Unlock.novsyncArm");
		if(PlayingMovie) //deinterlace and flip directly
		{
			if(!DisableDeInterlace)
			{
				DeInterlace();
				HRESULT result = lpBack->Unlock(arg1);
				if(lpFront->Flip(NULL, DDFLIP_DONOTWAIT | DDFLIP_NOVSYNC) != DD_OK)
				{
					if(lpFront->Flip(NULL, DDFLIP_NOVSYNC) != DD_OK)
						lpFront->Flip(NULL, DDFLIP_WAIT);
				}
				lpBackLockOn= false;
				PROFILE_FRAME();
				PROFILE_DUMP_IF_DUE();
				return result;
			}
			else
				PlayingMovie = false;
		}


		if(DataShare->ehaOff == 1 && !DataShare->PlayingDemo) //disable everything
		{//just unlock flip and return
			{ PROFILE_SCOPE("Unlock.SetClipScreen"); lpDDClipper->SetClipList ( ScreenRegion,0); }
			{ PROFILE_SCOPE("Unlock.lpBackUnlock"); result = lpBack->Unlock ( arg1); }
			if(result!=DD_OK)
			{
				lpBackLockOn= false;
				PROFILE_FRAME();
				PROFILE_DUMP_IF_DUE();
				return result;
			}
		}
		else
		{
			if(SurfaceMemory!=NULL)
			{
				if (WhiteBoard) { PROFILE_SCOPE("Unlock.WhiteBoardLockBlit"); WhiteBoard->LockBlit ( (char*)SurfaceMemory, lPitch); }

				if (SharedRect && GameingState_P
					&&(gameingstate::MULTI==GameingState_P->State))
				{
					PROFILE_SCOPE("Unlock.SharedRectLockBlit");
					SharedRect->LockBlit ( (char*)SurfaceMemory, lPitch);
				}

#if USEMEGAMAP
				if ((GUIExpander)
					&&(GUIExpander->myMinimap))
				{
					PROFILE_SCOPE("Unlock.MinimapLockBlit");
					GUIExpander->myMinimap->LockBlit ( (char*)SurfaceMemory, dwWidth, dwHeight, lPitch);
				}
#endif

				// Direct-pixel overlays must write while lpBack is still locked
				// (i.e. before the lpBack->Unlock below).  Subsequent DDraw blits
				// (Income, dialogs, TAHook) deliberately paint on top.
#if WEATHER_REPORT
				{ PROFILE_SCOPE("Unlock.WeatherReport"); Income->BlitWeatherReport((char*)SurfaceMemory, dwWidth, dwHeight, lPitch); }
#endif
				{ PROFILE_SCOPE("Unlock.VoteReject_Tick"); VoteReject::GetInstance()->Tick(); }
#if LAG_SWITCH_GUARD_ENABLE
				{ PROFILE_SCOPE("Unlock.LagSwitchGuard_Tick"); LagSwitchGuard::GetInstance()->Tick(); }
#endif
				{ PROFILE_SCOPE("Unlock.HudNotifications_Blit"); HudNotifications::GetInstance()->Blit((char*)SurfaceMemory, dwWidth, dwHeight, lPitch); }
			}

			{ PROFILE_SCOPE("Unlock.lpBackUnlock"); result = lpBack->Unlock ( arg1); }
			if(result!=DD_OK)
			{
				lpBackLockOn= false;
				PROFILE_FRAME();
				PROFILE_DUMP_IF_DUE();
				return result;
			}

			{ PROFILE_SCOPE("Unlock.SetClipBattle"); lpDDClipper->SetClipList ( BattleFieldRegion,0); }
			if (WhiteBoard) { PROFILE_SCOPE("Unlock.WhiteBoard_Blit"); WhiteBoard->Blit(overlaySurface); }



			if (CommanderWarp && GameingState_P
				&&(gameingstate::MULTI==GameingState_P->State))
			{
				PROFILE_SCOPE("Unlock.CommanderWarp_Blit");
				CommanderWarp->Blit(overlaySurface);
			}


#if USEMEGAMAP
			if ((GUIExpander)
				&&(GUIExpander->myMinimap))
			{
				PROFILE_SCOPE("Unlock.Minimap_Blit");
				GUIExpander->myMinimap->Blit ( overlaySurface);
			}
#endif

			{ PROFILE_SCOPE("Unlock.SetClipScreen"); lpDDClipper->SetClipList(ScreenRegion,0); }

			if (GameingState_P && ResourceBarsGameState(GameingState_P->State))
			{
				PROFILE_SCOPE("Unlock.Income_Blit");
				Income->BlitIncome(overlaySurface);
			}

			{ PROFILE_SCOPE("Unlock.SettingsDialog_Blit"); SettingsDialog->BlitDialog(overlaySurface); }
			if (VoteRejectDlg) { PROFILE_SCOPE("Unlock.VoteRejectDlg_Blit"); VoteRejectDlg->BlitDialog(overlaySurface); }
#if TA_HOOK_ENABLE
			if (TAHook) { PROFILE_SCOPE("Unlock.TAHook_Blit"); TAHook->Blit(overlaySurface); }
#endif
#ifdef TADR_DEBUG_PIPE
			// Drain debug pipe every frame regardless of game phase.
			{ PROFILE_SCOPE("Unlock.DebugPipe_Drain"); DebugPipeServer::DrainQueue(); }
#endif

			//////////////////////////////////////////////////////////////////////////
			//unicode
			if (NULL!=NowSupportUnicode)
			{
				PROFILE_SCOPE("Unlock.Unicode_Blt");
				NowSupportUnicode->Blt ( overlaySurface);
			}
		}

#if LUA_ENABLE
		if (FloatingHud::Active())
		{
			ShowFloatingHud(true);
			lpBackLockOn= false;
			PROFILE_FRAME();
			PROFILE_DUMP_IF_DUE();
			return result;
		}
		{ PROFILE_SCOPE("Unlock.FloatingHud_Present"); FloatingHud::Present(lpBack); }
#endif

		{
			PROFILE_SCOPE("Unlock.lpFrontFlip");
#if HARDWARE_RENDERER_ENABLE
			HardwareFrameBridge::NativeFrameCommit commit;
			CaptureModelFrame(lpBack);
			if (ModelRenderer::ConsumeScreenshotFrame())
			{
				SaveScreenShotNow(false);
				ModelRenderer::GameFrame(DataShare->TAProgress == TAInGame);
			}
			HRESULT modelResult;
			{ModelSurfaceTimer modelTimer(2);
				modelResult=lpFront->Flip(NULL,DDFLIP_DONOTWAIT);
				if(modelResult!=DD_OK)modelResult=lpFront->Flip(NULL,DDFLIP_WAIT);
			}
			if(modelResult==DD_OK)ModelRenderer::FramePresented();
#else
			if(lpFront->Flip(NULL, DDFLIP_DONOTWAIT) != DD_OK)
			{
				lpFront->Flip(NULL, DDFLIP_WAIT);
			}
#endif
		}


		{
			PROFILE_SCOPE("Unlock.lpBack_Blt_lpFront");
			if(lpBack->Blt(NULL, lpFront, NULL, DDBLT_ASYNC, NULL)!=DD_OK)
			{
				lpBack->Blt(NULL, lpFront, NULL, DDBLT_WAIT, NULL);
				OutptTxt("lpFront to lpBack Blit failed");
			}
		}
	}

	lpBackLockOn= false;
	PROFILE_FRAME();
	PROFILE_DUMP_IF_DUE();
	return result;
}


HRESULT __stdcall IDDrawSurface::UpdateOverlay(LPRECT arg1, LPDIRECTDRAWSURFACE arg2, LPRECT arg3, DWORD arg4, LPDDOVERLAYFX arg5)
{
	OutptTxt("UpdateOverlay");
	return lpFront->UpdateOverlay(arg1, arg2, arg3, arg4, arg5);
}

HRESULT __stdcall IDDrawSurface::UpdateOverlayDisplay(DWORD arg1)
{
	OutptTxt("UpdateOverlayDisplay");
	return lpFront->UpdateOverlayDisplay(arg1);
}

HRESULT __stdcall IDDrawSurface::UpdateOverlayZOrder(DWORD arg1, LPDIRECTDRAWSURFACE arg2)
{
	OutptTxt("UpdateOverlayZOrder");
	return lpFront->UpdateOverlayZOrder(arg1, arg2);
}

void IDDrawSurface::OutptFmtTxt(const char* format, ...)
{
	if (!format) {
		OutptTxt("");
		return;
	}

#if defined(DEBUG_INFO) || defined(DEBUG_INFO_2) || defined(_DEBUG)

	// Small stack buffer for the common case (short log lines). Falls back to
	// heap allocation if the formatted text is larger. We intentionally keep
	// the stack footprint tiny because OutptFmtTxt is called from hot paths
	// (e.g. CUnitRotate::RenderNanoframeGhost) on a thread whose stack reserve
	// is modest — the old `char buffer[16384]` crashed TA with
	// FAST_FAIL_INVALID_EXCEPTION_CHAIN (0xC0000409 subcode 0x15).
	char stackBuf[512];

	va_list args;
	va_start(args, format);
	// Duplicate args for the possible second pass — va_list may be consumed
	// by the first vsnprintf call (true on x64/MSVC; harmless on x86).
	va_list args2;
	va_copy(args2, args);
	int needed = vsnprintf(stackBuf, sizeof(stackBuf), format, args);
	va_end(args);

	if (needed < 0) {
		// Format error (e.g. mismatched %s). Emit the raw format string so
		// the reader at least sees which callsite failed.
		va_end(args2);
		OutptTxt(format);
		return;
	}

	if (static_cast<size_t>(needed) < sizeof(stackBuf)) {
		va_end(args2);
		OutptTxt(stackBuf);
		return;
	}

	// Overflowed stack buffer — retry on the heap at the exact size reported.
	std::vector<char> heapBuf(static_cast<size_t>(needed) + 1);
	int heapResult = vsnprintf(heapBuf.data(), heapBuf.size(), format, args2);
	va_end(args2);
	if (heapResult < 0) {
		OutptTxt(format);
		return;
	}
	OutptTxt(heapBuf.data());

#else
	// Non-debug: no varargs formatting — just emit the raw text.
	OutptTxt(format);
#endif
}

void IDDrawSurface::OutptTxt(const char* buffer, bool newline)
{
#if defined(DEBUG_INFO_2) || defined(_DEBUG)
	OutputDebugStringA(buffer);
#endif

#ifdef DEBUG_INFO
	if (TDrawLogFile == 0) {
		// FILE_SHARE_READ, not 0. Opening the log exclusively locked it for the
		// whole life of TotalA.exe, so it could not be read while a game was
		// running - which is exactly when you want to read it. That was never
		// intentional (it is a diagnostic log, not a protected artifact), and
		// it is not a security control either: a share-mode lock is defeated by
		// a shadow-copy read on Windows and does nothing at all under Wine,
		// where a native Linux reader bypasses wineserver's share modes.
		// Still no FILE_SHARE_WRITE - nobody else should be writing it.
		TDrawLogFile = CreateFileA("tdrawlog.txt", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	}
	if (TDrawLogFile != INVALID_HANDLE_VALUE) {

		time_t rawtime;
		struct tm* timeinfo;
		char datetimestr[80];

		time(&rawtime);
		timeinfo = std::localtime(&rawtime);

		std::strftime(datetimestr, sizeof(buffer), "%d-%m-%Y %H:%M:%S", timeinfo);

		std::string s = std::string(datetimestr) + " " + std::to_string(GetCurrentThreadId()) + " --- " + buffer;
		DWORD tempWritten;
		WriteFile(TDrawLogFile, s.c_str(), s.size(), &tempWritten, NULL);
		if (newline)
		{
			WriteFile(TDrawLogFile, "\r\n", 2, &tempWritten, NULL);
		}
	}
#endif //DEBUG
}


void IDDrawSurface::OutptInt(int Int_I)
{
#ifdef DEBUG_INFO
	char Buffer_Int[0x10];
	wsprintf ( Buffer_Int, "%x", Int_I);
	OutptTxt( Buffer_Int);
#endif //DEBUG
}
void IDDrawSurface::FrontSurface (LPDIRECTDRAWSURFACE lpTASurf)
{
	lpFront= lpTASurf;
}

void IDDrawSurface::Set(bool EnableVSync)
{
	VerticalSync = EnableVSync;
}

void IDDrawSurface::CreateClipplist()
{
	LPDIRECTDRAW TADD = (IDirectDraw*)LocalShare->TADirectDraw;
	if (lpBack)
	{
		if (lpDDClipper)
		{
			lpDDClipper->Release ( );
		}
		TADD->CreateClipper ( 0,&lpDDClipper,NULL);

		ScreenRegion = (LPRGNDATA)new char[sizeof(RGNDATAHEADER)+sizeof(RECT)];
		BattleFieldRegion = (LPRGNDATA)new char[sizeof(RGNDATAHEADER)+sizeof(RECT)];

		RECT ScreenRect = {0,0,ScreenWidth,ScreenHeight};
		memcpy(ScreenRegion->Buffer, &ScreenRect,sizeof(RECT));
		ScreenRegion->rdh.dwSize = sizeof(RGNDATAHEADER);
		ScreenRegion->rdh.iType = RDH_RECTANGLES;
		ScreenRegion->rdh.nCount = 1;
		ScreenRegion->rdh.nRgnSize = sizeof(RECT);
		ScreenRegion->rdh.rcBound.left = 0;
		ScreenRegion->rdh.rcBound.top = 0;
		ScreenRegion->rdh.rcBound.right = ScreenWidth;
		ScreenRegion->rdh.rcBound.bottom = ScreenHeight;

		RECT BattleFieldRect = {128,32,ScreenWidth,ScreenHeight-32};
		memcpy(BattleFieldRegion->Buffer, &BattleFieldRect,sizeof(RECT));
		BattleFieldRegion->rdh.dwSize = sizeof(RGNDATAHEADER);
		BattleFieldRegion->rdh.iType = RDH_RECTANGLES;
		BattleFieldRegion->rdh.nCount = 1;
		BattleFieldRegion->rdh.nRgnSize = sizeof(RECT);
		BattleFieldRegion->rdh.rcBound.left = 128;
		BattleFieldRegion->rdh.rcBound.top = 32;
		BattleFieldRegion->rdh.rcBound.right = ScreenWidth;
		BattleFieldRegion->rdh.rcBound.bottom = ScreenHeight-32;


		lpBack->SetClipper ( lpDDClipper);
	}
}

void IDDrawSurface::ScreenShot()
{
#if HARDWARE_RENDERER_ENABLE
	// When the hardware renderer is active in-game, lpBack omits GPU-owned units,
	// shadows, explosions, particles, and projectiles. Render the very next frame
	// in software so the saved PCX captures the complete scene, then resume GPU.
	if (DataShare && DataShare->TAProgress == TAInGame &&
		ModelOptions::GPU() && ModelRenderer::HasParticlesHook() && lpBack)
	{
		ModelRenderer::BeginScreenshotFrame();
		return;
	}
#endif
	SaveScreenShotNow(true);
}

void IDDrawSurface::SaveScreenShotNow(bool waitUnlock)
{
	//create the creenshot
	char ScreenShotName[MAX_PATH*2];

	int i = 0;
	CreateFileName ( ScreenShotName, sizeof(ScreenShotName), i);

	WIN32_FIND_DATA fs;
	HANDLE File = FindFirstFile ( ScreenShotName, &fs);
	while(File!=INVALID_HANDLE_VALUE)
	{
		i++;
		CreateFileName(ScreenShotName, sizeof(ScreenShotName), i);
		FindClose(File);
		File = FindFirstFile(ScreenShotName, &fs);
	}
	//FindClose(Handle);

	OutptTxt(ScreenShotName);

	if (waitUnlock)
	{
		while (lpBackLockOn)
		{
			Sleep ( 1);
		}
	}
	PCX PCXScreen;

	// With the floating HUD lpBack is TA's larger frame; the picture is what the player sees.
	LPDIRECTDRAWSURFACE picture = lpBack;
	int width = LocalShare->ScreenWidth, height = LocalShare->ScreenHeight;
#if LUA_ENABLE
	if (FloatingHud::Active())
	{
		if (waitUnlock)                 // else at the end of a frame, where it has just been composed
			FloatingHud::Present(lpBack);
		picture = FloatingHud::RealBack();
		width = FloatingHud::DisplayWidth();
		height = FloatingHud::DisplayHeight();
	}
#endif

	DDSURFACEDESC ddsd;
	DDRAW_INIT_STRUCT(ddsd);
	if(picture->Lock(NULL, &ddsd, DDLOCK_WAIT | DDLOCK_SURFACEMEMORYPTR, NULL)==DD_OK)
	{
		char *Buff = new char[width*height];
		for(int j=0; j<height; j++)
		{
			memcpy(Buff+j*width, ((char*)ddsd.lpSurface)+j*ddsd.lPitch, width);
		}

		PCXScreen.NewBuffer(width, height);
		PCXScreen.SetBuffer((UCHAR*)Buff);
		PCXScreen.CopyPalette ( TAPalette);
		if(PCXScreen.Save(ScreenShotName) == false)
			OutptTxt("error writing screenshot");

		
		//PCXScreen.SetBuffer ( NULL);
		//delete Buff;
		picture->Unlock(NULL);
	}
	

}

// Appends a map's or player's name, which other players choose. A name that fills its FieldSize bytes has
// no terminator. Stops at Limit.
static void AppendName(char *Buff, size_t Limit, const char *Field, size_t FieldSize)
{
	size_t at = strlen(Buff);
	for(size_t i=0; i<FieldSize && Field[i]!='\0' && at+1<Limit; i++)
		Buff[at++] = Field[i];
	Buff[at] = '\0';
}

void IDDrawSurface::CreateFileName(char *Buff, size_t BuffSize, int Num)
{
	int *PTR = (int*)0x00511de8;
	char *RootDir = (char*)(*PTR + 0x38A53);
	lstrcpyA(Buff, RootDir);
	lstrcatA(Buff, "\\screenshots\\");
	CreateDir ( Buff ); //creates the dir so it exist
	char CNum[10];
	wsprintf ( CNum, "%.4i", Num);

	char Date[100];
	struct tm temp_time_now;
	struct tm *time_now= &temp_time_now;
	time_t timer;
	timer = time(NULL);
	localtime_s(&temp_time_now, &timer);
	strftime(Date, 100,"%x - ", time_now);
	CorrectName(Date);
	lstrcatA(Buff, Date);

	if(DataShare->TAProgress != TAInGame)
	{
		lstrcatA(Buff, "SHOT");
		lstrcatA(Buff, CNum);
		lstrcatA(Buff, ".pcx");
		return;
	}

	// Leaves room for the number and the extension, and for a separator past the limit.
	const size_t Limit = BuffSize - sizeof(" 0000000000.pcx") - sizeof(" - ");
	const size_t Names = strlen(Buff);
	if(Names < Limit)
	{
		AppendName(Buff, Limit, DataShare->MapName, sizeof(DataShare->MapName));
		lstrcatA(Buff, " - ");
		AppendName(Buff, Limit, DataShare->PlayerNames[0], sizeof(DataShare->PlayerNames[0]));
		for(int i=1; i<10; i++)
		{
			if(DataShare->PlayerNames[i][0]!='\0' && strlen(Buff)<Limit)
			{
				lstrcatA(Buff, ", ");
				AppendName(Buff, Limit, DataShare->PlayerNames[i], sizeof(DataShare->PlayerNames[i]));
			}
		}
		CorrectName(Buff + Names);
	}
	lstrcatA(Buff, " ");
	lstrcatA(Buff, CNum);
	lstrcatA(Buff, ".pcx");
}

void IDDrawSurface::CreateDir(char *Dir)
{
	char *ptr;
	ptr = strstr(Dir, "\\");
	ptr++;
	/*ptr = strstr(Dir, "\\");
	if(ptr!=NULL)
	ptr++;*/
	while(ptr!=NULL)
	{
		char CDir[MAX_PATH];
		memcpy(CDir, Dir, ptr-Dir);
		CDir[(ptr-Dir)] = '\0';
		CreateDirectory(CDir, NULL);
		ptr = strstr(ptr, "\\");
		if(ptr!=NULL)
			ptr++;
	}
	CreateDirectory(Dir, NULL);
}

void IDDrawSurface::CorrectName(char *Name)
{
	for(size_t i=0; i<strlen(Name); i++)
	{
		char C = Name[i];
		/*    if((C<'a' || C>'z') && (C<'A' || C>'Z') && (C<'1' || C>'0') && (C<'!' || C>'&') && C!='(' && C!=')'
		&& C!='[' && C!=']' && C!='\0')
		Name[i] = '_';        */
		if( strchr( "\\/:*?\"<>|", C ) )
			Name[i] = '_';
	}
}

void IDDrawSurface::DeInterlace()
{
	int PaletteEntry = 0;

	Palette->GetEntries(NULL, 1, 1, (PALETTEENTRY*)&PaletteEntry);
	if(PaletteEntry != 83886208)
	{
		if(SurfaceMemory != NULL)
		{
			char *SurfMem = (char*)SurfaceMemory;
			for(int i=1; i<(LocalShare->ScreenHeight); i+=2)
			{
				memcpy(&SurfMem[i*lPitch], &SurfMem[(i+1)*lPitch], LocalShare->ScreenWidth);
			}
		}  
	}
	else
		PlayingMovie = false;
}

LRESULT CALLBACK _WinProc(HWND WinProcWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    __try
	{
#ifdef TADR_DEBUG_PIPE
		{
			LRESULT piped;
			if (PipeDriving::WindowMessage(WinProcWnd, Msg, wParam, lParam, &piped))
				return piped;
		}
#endif
		UpdateTAProcess ( );
#if LUA_ENABLE
		if (FloatingHud::Message(WinProcWnd, Msg, wParam, &lParam))
			return 0;
#endif
#if DRAWN_MOVE_FORMATIONS_ENABLE
        // An active formation drag gets input before any overlay can consume it.
        if (DrawnMove::OwnsInput() && DrawnMove::Message(WinProcWnd, Msg, wParam, lParam, false))
            return 0;
#endif
		if (NULL!=FixTABug)
		{
			FixTABug->AntiCheat ( );
		}

		if(DataShare->ehaOff == 1 && !DataShare->PlayingDemo)
		{
			return LocalShare->TAWndProc ( WinProcWnd, Msg, wParam, lParam);
		}

		//////////////////////////////////////////////////////////////////////////
		if (NULL!=NowCrackLimit)
		{
			if(myExternQuickKey->Message ( WinProcWnd, Msg, wParam, lParam))
				return 0;

		}
		if ((NULL!=NowSupportUnicode)
			&&NowSupportUnicode->Message ( WinProcWnd, Msg, wParam, lParam))
		{
			return 0;
		}

		if((Msg == WM_KEYUP)||(WM_KEYDOWN==Msg))
		{
			if((wParam == 120&&(DisplayFrontend::GetAsyncKeyState ( 17) &0x8000)>0)
				||wParam == VK_SNAPSHOT)
			{
				IDDrawSurface* surface = (IDDrawSurface*)LocalShare->DDrawSurfClass;
				if (Msg == WM_KEYUP && surface)
				{
					surface->ScreenShot();
				}

				return 0;
			}
		}
		//////////////////////////////////////////////////////////////////////////

		if (NULL != (LocalShare->Dialog))
		{
			if (((Dialog*)LocalShare->Dialog)->Message(WinProcWnd, Msg, wParam, lParam))
				return 0;  //message handled by the dialog
		}

		if (g_VoteDialog && g_VoteDialog->Message(WinProcWnd, Msg, wParam, lParam))
			return 0;

		if (GuiMouseWheel::Message(WinProcWnd, Msg, wParam, lParam))
			return 0;

		if((NULL!=LocalShare->Whiteboard)
			&&(((AlliesWhiteboard*)LocalShare->Whiteboard)->Message(WinProcWnd, Msg, wParam, lParam)))
			return 0;

		if((NULL!=LocalShare->Income)
			&&(((CIncome*)LocalShare->Income)->Message(WinProcWnd, Msg, wParam, lParam)))
			return 0;  //message handled by the income class

		if((LocalShare->CommanderWarp)
			&&(((CWarp*)LocalShare->CommanderWarp)->Message(WinProcWnd, Msg, wParam, lParam)))
			return 0;

#if CONSTRUCTION_KICKOUT_ENABLE
		if (ConstructionKickout::GetInstance()->Message(WinProcWnd, Msg, wParam, lParam))
		{
			return 0;
		}
#endif

#if TA_HOOK_ENABLE
		if((NULL!=LocalShare->TAHook)
			&&(((CTAHook*)LocalShare->TAHook)->Message(WinProcWnd, Msg, wParam, lParam)))
			return 0;  //message handled by tahook class
#endif

		//   if(((CChangeQueue*)LocalShare->ChangeQueue)->Message(WinProcWnd, Msg, wParam, lParam))
		//     return 0;

		if((NULL!=LocalShare->UnitRotate)
			&&(((CUnitRotate*)LocalShare->UnitRotate)->Message(WinProcWnd, Msg, wParam, lParam)))
			return 0;

		if(DataShare->F1Disable)
			if(Msg == WM_KEYDOWN && wParam == 112)
				return 0;
#if USEMEGAMAP
		if (GUIExpander
			&&(GUIExpander->myMinimap))
		{
			if (GUIExpander->myMinimap->Message ( WinProcWnd, Msg, wParam, lParam))
			{
				return 0;
			}
		}
#endif
	}
	__except(EXCEPTION_EXECUTE_HANDLER)
	{
		;// return LocalShare->TAWndProc(WinProcWnd, Msg, wParam, lParam);
	}
	return LocalShare->TAWndProc(WinProcWnd, Msg, wParam, lParam);
}

LRESULT CALLBACK WinProc(HWND WinProcWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
#ifdef SYNCHRONISE_THREADS
    std::lock_guard<std::recursive_mutex> lock(WinProcMutex);
#endif
    return _WinProc(WinProcWnd, Msg, wParam, lParam);
}
