//
//	ID Engine
//	ID_IN.h - Header file for Input Manager
//	v1.0d1
//	By Jason Blochowiak
//

#ifndef	__ID_IN__
#define	__ID_IN__

#ifdef	__DEBUG__
#define	__DEBUG_InputMgr__
#endif

typedef	int		ScanCode;
#define	sc_None			0
#define	sc_Bad			0xff
#define	sc_Return		((ScanCode)SDLK_RETURN)
#define	sc_Enter		sc_Return
#define	sc_Escape		((ScanCode)SDLK_ESCAPE)
#define	sc_Space		((ScanCode)SDLK_SPACE)
#define	sc_BackSpace	((ScanCode)SDLK_BACKSPACE)
#define	sc_Tab			((ScanCode)SDLK_TAB)
#define	sc_Alt			((ScanCode)SDLK_LALT)
#define	sc_Control		((ScanCode)SDLK_LCTRL)
#define	sc_CapsLock		((ScanCode)SDLK_CAPSLOCK)
#define	sc_LShift		((ScanCode)SDLK_LSHIFT)
#define	sc_RShift		((ScanCode)SDLK_RSHIFT)
#define	sc_UpArrow		((ScanCode)SDLK_UP)
#define	sc_DownArrow	((ScanCode)SDLK_DOWN)
#define	sc_LeftArrow	((ScanCode)SDLK_LEFT)
#define	sc_RightArrow	((ScanCode)SDLK_RIGHT)
#define	sc_Insert		((ScanCode)SDLK_INSERT)
#define	sc_Delete		((ScanCode)SDLK_DELETE)
#define	sc_Home			((ScanCode)SDLK_HOME)
#define	sc_End			((ScanCode)SDLK_END)
#define	sc_PgUp			((ScanCode)SDLK_PAGEUP)
#define	sc_PgDn			((ScanCode)SDLK_PAGEDOWN)
#define	sc_F1			((ScanCode)SDLK_F1)
#define	sc_F2			((ScanCode)SDLK_F2)
#define	sc_F3			((ScanCode)SDLK_F3)
#define	sc_F4			((ScanCode)SDLK_F4)
#define	sc_F5			((ScanCode)SDLK_F5)
#define	sc_F6			((ScanCode)SDLK_F6)
#define	sc_F7			((ScanCode)SDLK_F7)
#define	sc_F8			((ScanCode)SDLK_F8)
#define	sc_F9			((ScanCode)SDLK_F9)
#define	sc_F10			((ScanCode)SDLK_F10)
#define	sc_F11			((ScanCode)SDLK_F11)
#define	sc_F12			((ScanCode)SDLK_F12)
#define sc_ScrollLock		((ScanCode)SDLK_SCROLLLOCK)
#define sc_PrintScreen		((ScanCode)SDLK_PRINTSCREEN)
#define	sc_1			((ScanCode)SDLK_1)
#define	sc_2			((ScanCode)SDLK_2)
#define	sc_3			((ScanCode)SDLK_3)
#define	sc_4			((ScanCode)SDLK_4)
#define	sc_5			((ScanCode)SDLK_5)
#define	sc_6			((ScanCode)SDLK_6)
#define	sc_7			((ScanCode)SDLK_7)
#define	sc_8			((ScanCode)SDLK_8)
#define	sc_9			((ScanCode)SDLK_9)
#define	sc_0			((ScanCode)SDLK_0)
#define	sc_A			((ScanCode)SDLK_A)
#define	sc_B			((ScanCode)SDLK_B)
#define	sc_C			((ScanCode)SDLK_C)
#define	sc_D			((ScanCode)SDLK_D)
#define	sc_E			((ScanCode)SDLK_E)
#define	sc_F			((ScanCode)SDLK_F)
#define	sc_G			((ScanCode)SDLK_G)
#define	sc_H			((ScanCode)SDLK_H)
#define	sc_I			((ScanCode)SDLK_I)
#define	sc_J			((ScanCode)SDLK_J)
#define	sc_K			((ScanCode)SDLK_K)
#define	sc_L			((ScanCode)SDLK_L)
#define	sc_M			((ScanCode)SDLK_M)
#define	sc_N			((ScanCode)SDLK_N)
#define	sc_O			((ScanCode)SDLK_O)
#define	sc_P			((ScanCode)SDLK_P)
#define	sc_Q			((ScanCode)SDLK_Q)
#define	sc_R			((ScanCode)SDLK_R)
#define	sc_S			((ScanCode)SDLK_S)
#define	sc_T			((ScanCode)SDLK_T)
#define	sc_U			((ScanCode)SDLK_U)
#define	sc_V			((ScanCode)SDLK_V)
#define	sc_W			((ScanCode)SDLK_W)
#define	sc_X			((ScanCode)SDLK_X)
#define	sc_Y			((ScanCode)SDLK_Y)
#define	sc_Z			((ScanCode)SDLK_Z)
#define	key_None		0

// [FG] map mouse wheel to key presses
const int KEYD_MWHEELUP = (0x80 + 0x6b), KEYD_MWHEELDOWN = (0x80 + 0x6c);

typedef	enum		{
						demo_Off,demo_Record,demo_Playback,demo_PlayDone
					} Demo;
typedef	enum		{
						ctrl_Keyboard,
						ctrl_Keyboard1 = ctrl_Keyboard,ctrl_Keyboard2,
						ctrl_Joystick,
						ctrl_Joystick1 = ctrl_Joystick,ctrl_Joystick2,
						ctrl_Mouse
					} ControlType;
typedef	enum		{
						motion_Left = -1,motion_Up = -1,
						motion_None = 0,
						motion_Right = 1,motion_Down = 1
					} Motion;
typedef	enum		{
						dir_North,dir_NorthEast,
						dir_East,dir_SouthEast,
						dir_South,dir_SouthWest,
						dir_West,dir_NorthWest,
						dir_None
					} Direction;
typedef	struct		{
						boolean		button0,button1,button2,button3;
						short		x,y;
						Motion		xaxis,yaxis;
						Direction	dir;
					} CursorInfo;
typedef	CursorInfo	ControlInfo;
typedef	struct		{
						ScanCode	button0,button1,
									upleft,		up,		upright,
									left,				right,
									downleft,	down,	downright;
					} KeyboardDef;
typedef	struct		{
						word		joyMinX,joyMinY,
									threshMinX,threshMinY,
									threshMaxX,threshMaxY,
									joyMaxX,joyMaxY,
									joyMultXL,joyMultYL,
									joyMultXH,joyMultYH;
					} JoystickDef;
// Global variables
extern std::unordered_map<ScanCode, boolean> Keyboard;
extern           boolean    MousePresent;
extern  volatile boolean    Paused;
extern  volatile char       LastASCII;
extern           ScanCode   LastScan;
extern           int        JoyNumButtons;
extern           boolean    grabmouse;


// Function prototypes
#define	IN_KeyDown(code)	(Keyboard[(code)])
#define	IN_ClearKey(code)	{Keyboard[code] = false;\
							if (code == LastScan) LastScan = sc_None;}

// DEBUG - put names in prototypes
extern	void		IN_Startup(void),IN_Shutdown(void);
extern	void		IN_ClearKeysDown(void);
extern	void		IN_ReadControl(int,ControlInfo *);
extern	void		IN_GetJoyAbs(word joy,word *xp,word *yp);
extern	void		IN_SetupJoy(word joy,word minx,word maxx,
								word miny,word maxy);
extern	void		IN_StopDemo(void),IN_FreeDemoBuffer(void),
					IN_Ack(void);
extern	boolean		IN_UserInput(longword delay);
extern	char		IN_WaitForASCII(void);
extern	ScanCode	IN_WaitForKey(void);
extern	Uint32		GetRelativeMouseState(int *x, int *y);
extern	word		IN_GetJoyButtonsDB(word joy);
extern	const char *IN_GetScanName(ScanCode);

void    IN_WaitAndProcessEvents();
void    IN_ProcessEvents();

int     IN_MouseButtons (void);

boolean IN_JoyPresent();
void    IN_SetJoyCurrent(int joyIndex);
int     IN_JoyButtons (void);
void    IN_GetJoyDelta(int *dx,int *dy);
void    IN_GetJoyFineDelta(int *dx, int *dy);

void    IN_StartAck(void);
boolean IN_CheckAck (void);
void    IN_UpdateGrab(void);

#endif
