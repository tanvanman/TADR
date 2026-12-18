#ifndef tahookH
#define tahookH

#include "config.h"
#include "tamem.h"
#include <vector>
#include <memory>

#define ShareMacro 1
#define DTLine 2
#define ScrolledDTLine 3
#define DTRing 4
#define SCROLL 10000

class SingleHook;

struct QueMSG
  {
  UINT Message;
  WPARAM wParam;
  LPARAM lParam;
  };
class InlineSingleHook;

typedef struct tagInlineX86StackBuffer InlineX86StackBuffer, * PInlineX86StackBuffer;
typedef int  (__stdcall * InlineX86HookRouter) (PInlineX86StackBuffer X86StrackBuffer);

enum class DraggingOrderStateEnum
{
	IDLE,
	PRIMED_TO_DRAG,
	DRAG_COMMENCED,
	CLICK_NOT_DRAG
};

class CTAHook
{
  private:
	TAdynmemStruct *TAdynmem;
    int VirtualKeyCode;
    char ShareText[1000];
    bool OptimizeRows;
    bool FullRingsEnabled;
    
    QueMSG MessageQueue[1000];
    int QueuePos;
    int QueueLength;
    //void QueueMessage(UINT M, WPARAM W, LPARAM L);
    //void SendQueued();
    void WriteDTLine();
    void CalculateLine();
#if MEX_UPGRADE_ENABLE
    bool IsExtractorRowBuild() const;
    void RefreshExtractorRowPriority();
#endif
#if GRID_BUILDING_ENABLE
    // Grid building: with Alt held, the line tool lays a filled grid instead of a row.
    bool LineKeyIsAlt() const;
    void CalculateGrid();
    void PlaceGrid();
    bool GridKeyMessage(UINT Msg, WPARAM wParam);
    bool GridButtonReleased(LPARAM lParam);
    void EndLineTool();
    void EndLineToolIfBuildModeLost(UINT Msg, WPARAM wParam);
    bool GridShape;     // XMatrix currently holds a grid
    bool GridButtonDown; // the press that set the first corner has not been released
    bool LinePressOwned; // the row, grid or ring tool took this press; its button-up is consumed too
    int GridPressX, GridPressY;
#endif
    void OptimizeDTRows();
    void VisualizeRow();
    void WriteScrollDTLine();
    unsigned int SendMessage;
    int Delay;
	int MexSnapRadius;
	int WreckSnapRadius;
	int ClickSnapOverrideKey;
    bool WriteLine;
    int StartX, StartY;
    int EndX, EndY;
    int FootPrintX;
	int FootPrintY;
	int Spacing;
    int QueueStatus;
    void UpdateSpacing();
    short XMatrix[1000];
    short YMatrix[1000];
	int MouseOverUnit;

    int MatrixLength;
    int Direction;
    LPDIRECTDRAWSURFACE lpRectSurf;
    bool BuildRectHidden;   // this object wrote xor eax,eax at 0x469E0B and has not undone it
    bool ScrollEnabled;
    bool RingWrite;
    void CalculateRing();
	void CalculateRing(int posx, int posy, int footx, int footy);
	void FindConnectedSquare(int &x1, int &y1, int &x2, int &y2, char *unittested);
    //void VisualizeRing(LPDIRECTDRAWSURFACE DestSurf);

	void ClickBuilding(int Xpos, int Ypos, bool shiftBuild=true);
	short GetFootX();
	short GetFootY();
	const UnitDefStruct& GetBuildUnit() const;
	void DrawBuildRect(int posx, int posy, int sizex, int sizey, int color);
	void DrawBuildRectTwoTone(int posx, int posy, int sizex, int sizey, int outerColor, int innerColor);
	void EnableTABuildRect();
	void DisableTABuildRect();
	void PaintMinimapRect();

	UnitOrdersStruct* FindUnitOrdersUnderMouse();
	bool IsAnOrder(UnitOrdersStruct *unitOrders, UnitOrdersStruct *order);
#if ALLIED_BUILD_QUEUE_ENABLE
	void VisualizeAlliedQueuedBuilds();
#endif
	void VisualizeDraggingBuildRectangle();
	void VisualizeMexSnapPreview();
	void VisualizeWreckSnapPreview(LPDIRECTDRAWSURFACE DestSurf);
	void DragUnitOrders(UnitOrdersStruct *order);
	UnitOrdersStruct* DraggingUnitOrders;
	int DraggingUnitOrdersBuildRectangleColor;
	DraggingOrderStateEnum DraggingUnitOrdersState;

	bool ClickSnapPreviewBuild;
	bool ClickSnapPreviewWreck;
	int ClickSnapPreviewPosXY[2];
	double WreckSnapPreviewMouseMapPosXY[2];
	int ClickSnapPreviewFootXY[2];

    /**
     * @brief display text to local player only
     * @param Type 0: display as a chat line; 1: display as a popup dialog; and others?
     */
    int(__stdcall* SendText)(char* Text, int Type);

    /**
     * @brief display text to local and remote players
     */
    void (__stdcall *ShowText)(PlayerStruct *Player, char *Text, int Unk1, int Unk2);

	void (__stdcall *InterpretCommand)(char *Command, int Access);
	void (__stdcall *TAMapClick)(void *msgstruct);
	void (__stdcall *TestBuildSpot)(void);
	void (__stdcall *TADrawRect)(tagRECT *unk, tagRECT *rect, int color);
	unsigned short (__stdcall *FindMouseUnit)(void);



    //int StartMapX;
    //int StartMapY;
    //int EndMapX;
    //int EndMapY;
    //int *MapX;
    //int *MapY;

	struct msgstruct{
		int xpos;
		int ypos;
		int shiftstatus; //should be 5 for shiftclick
	};

	std::vector<std::unique_ptr <SingleHook> > m_hooks;

  public:
    CTAHook(BOOL VidMem);
    ~CTAHook();
    bool Message(HWND WinProcWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
    void Set(int KeyCodei, const char *ChatMacroi, bool OptimizeRowsi, bool FullRingsi, int iDelay, int iMexSnapRadius, int iWreckSnapRadius, int ClickSnapOverrideKey);
    void WriteShareMacro();
    void Blit(LPDIRECTDRAWSURFACE DestSurf);
	void TABlit();

	static int GetDefaultMexSnapRadius();
	static int GetMaxMexSnapRadius();
	static int GetDefaultWreckSnapRadius();
	static int GetMaxWreckSnapRadius();

	BOOL IsLineBuilding (void);
#if GRID_BUILDING_ENABLE
	// For ConstructionKickout, which sees the mouse first and also uses Alt by default.
	bool GridRequested() const;
#endif
#if GRID_BUILDING_ENABLE || MEGAMAP_DOUBLECLICK_ORDER_FIX_ENABLE
	// Also for the megamap, whose double-click press the line tool never sees.
	bool LineToolTakesPress(LPARAM lParam) const;
#endif

	// Called from CBuildGhost's inline hook inside DrawGameScreen, at the
	// join point past the native build-rect draw. Centralising the
	// drag-build / mex-snap rect renders here puts them at the same
	// pipeline stage as the native rect (and the cursor ghost), so GUI
	// dialogs / menus drawn after composite on top correctly.
	void DrawBuildOverlays();
	void VisualizeRow_ForME_megamap (OFFSCREEN * argc);
	bool IsWreckSnapping();
	bool IsMexSnapping();

//addtion
	public:
		HWND TAhWnd;
};

#endif
