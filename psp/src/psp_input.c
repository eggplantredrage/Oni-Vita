/* Replaces BFW_LI_Platform_SDL.c: turns the PSP's buttons into the keys and mouse
   that the engine knows, so key_config.txt keeps working. */
#include "BFW.h"
#include "BFW_LocalInput.h"
#include "BFW_LI_Platform.h"
#include "BFW_LI_Private.h"
#include "BFW_WindowManager.h"
#include "psp_main.h"
#include "xb_menu.h"
#include "psp_sdl.h"
#include <pspctrl.h>

#define MOUSE(n) (0x1000 + (n))       /* a mouse button rather than a key */

typedef enum {
	P_CROSS, P_CIRCLE, P_SQUARE, P_TRIANGLE, P_R, P_START, P_SELECT,
	P_L_TAP,                          /* L was pressed and let go on its own */
	P_L_UP, P_L_DOWN, P_L_LEFT, P_L_RIGHT, P_L_R, P_L_SQUARE, P_L_CIRCLE,
	P_NUB_UP, P_NUB_DOWN, P_NUB_LEFT, P_NUB_RIGHT,
	P_COUNT
} PadInput;

/* While playing. The comments name the default action of the key. */
static const UUtUns16 game_map[P_COUNT] = {
	[P_CROSS]     = LIcKeyCode_Space,           /* jump           */
	[P_CIRCLE]    = LIcKeyCode_LeftShift,       /* crouch         */
	[P_SQUARE]    = LIcKeyCode_F,               /* punch          */
	[P_TRIANGLE]  = LIcKeyCode_C,               /* kick           */
	[P_R]         = MOUSE(LIcMouseCode_Button1),/* fire           */
	[P_START]     = LIcKeyCode_Escape,          /* menu           */
	[P_SELECT]    = LIcKeyCode_F1,              /* objectives     */
	[P_L_TAP]     = LIcKeyCode_LeftControl,     /* action         */
	[P_L_UP]      = LIcKeyCode_Q,               /* swap, pick up  */
	[P_L_DOWN]    = LIcKeyCode_E,               /* drop weapon    */
	[P_L_LEFT]    = LIcKeyCode_Tab,             /* hypo spray     */
	[P_L_RIGHT]   = LIcKeyCode_V,               /* look mode      */
	[P_L_R]       = MOUSE(LIcMouseCode_Button2),/* alternate fire */
	[P_L_SQUARE]  = LIcKeyCode_R,               /* reload         */
	[P_L_CIRCLE]  = LIcKeyCode_CapsLock,        /* walk           */
	[P_NUB_UP]    = LIcKeyCode_W,
	[P_NUB_DOWN]  = LIcKeyCode_S,
	[P_NUB_LEFT]  = LIcKeyCode_A,
	[P_NUB_RIGHT] = LIcKeyCode_D,
};

static SceCtrlData pad;
static float look_speed = 5.0f;
static float nub_turn = 0.35f;        /* the nub also turns the view: part of the d-pad's speed */
static float turn_x, turn_y;          /* the d-pad speeds up while it is held */
static UUtBool l_was, l_used = UUcTrue; /* no tap if L was used with something */
static int l_tap;                     /* how much longer the tap lasts */
static UUtUns32 menu_was_down;
static int nav_held = -1;
static UUtUns32 nav_repeat;

static void read_pad(void)
{
	sceCtrlPeekBufferPositive(&pad, 1);
#ifdef PSP_TEST
	extern void psp_test_pad(SceCtrlData *p);
	psp_test_pad(&pad);
#endif
}

static UUtBool is_down(PadInput p)
{
	UUtUns32 b = pad.Buttons;
	UUtBool l = (b & PSP_CTRL_LTRIGGER) != 0;
	int x = pad.Lx - 128, y = pad.Ly - 128;
	switch (p) {
		case P_CROSS:    return (b & PSP_CTRL_CROSS) != 0;
		case P_CIRCLE:   return !l && (b & PSP_CTRL_CIRCLE);
		case P_SQUARE:   return !l && (b & PSP_CTRL_SQUARE);
		case P_TRIANGLE: return (b & PSP_CTRL_TRIANGLE) != 0;
		case P_R:        return !l && (b & PSP_CTRL_RTRIGGER);
		case P_START:    return (b & PSP_CTRL_START) != 0;
		case P_SELECT:   return (b & PSP_CTRL_SELECT) != 0;
		case P_L_TAP:    return l_tap > 0;
		case P_L_UP:     return l && (b & PSP_CTRL_UP);
		case P_L_DOWN:   return l && (b & PSP_CTRL_DOWN);
		case P_L_LEFT:   return l && (b & PSP_CTRL_LEFT);
		case P_L_RIGHT:  return l && (b & PSP_CTRL_RIGHT);
		case P_L_R:      return l && (b & PSP_CTRL_RTRIGGER);
		case P_L_SQUARE: return l && (b & PSP_CTRL_SQUARE);
		case P_L_CIRCLE: return l && (b & PSP_CTRL_CIRCLE);
		default: break;
	}
	/* eight directions: an axis counts once it is past 22.5 degrees */
	if (x * x + y * y < 48 * 48) return UUcFalse;
	switch (p) {
		case P_NUB_UP:    return -y > 0 && -y * 5 > abs(x) * 2;
		case P_NUB_DOWN:  return  y > 0 &&  y * 5 > abs(x) * 2;
		case P_NUB_LEFT:  return -x > 0 && -x * 5 > abs(y) * 2;
		case P_NUB_RIGHT: return  x > 0 &&  x * 5 > abs(y) * 2;
		default:          return UUcFalse;
	}
}

UUtError LIrPlatform_Initialize(UUtAppInstance inInstance, UUtWindow inWindow)
{
	const char *v = getenv("ONI_LOOK_SPEED");
	(void)inInstance; (void)inWindow;
	if (v && atof(v) > 0) look_speed = (float)atof(v);
	if ((v = getenv("ONI_NUB_TURN")) != NULL) nub_turn = (float)atof(v) / 100.0f;
	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
	read_pad();
	return UUcError_None;
}
void LIrPlatform_Terminate(void) {}

static int nav_direction(void)
{
	int x = pad.Lx - 128, y = pad.Ly - 128;
	/* once the nub points somewhere it has to come back further to let go */
	int need = (nav_held < 0) ? 70 : 45;
	if (pad.Buttons & PSP_CTRL_UP) return XB_NAV_UP;
	if (pad.Buttons & PSP_CTRL_DOWN) return XB_NAV_DOWN;
	if (pad.Buttons & PSP_CTRL_LEFT) return XB_NAV_LEFT;
	if (pad.Buttons & PSP_CTRL_RIGHT) return XB_NAV_RIGHT;
	if (abs(y) >= abs(x) && abs(y) > need) return y < 0 ? XB_NAV_UP : XB_NAV_DOWN;
	if (abs(x) > need) return x < 0 ? XB_NAV_LEFT : XB_NAV_RIGHT;
	return -1;
}

void LIrPlatform_Mode_Set(LItMode inMode)
{
	read_pad();
	if (inMode == LIcMode_Normal) {
		/* whatever is held right now must not count as a press in the menu */
		menu_was_down = pad.Buttons;
		nav_held = nav_direction();
		nav_repeat = SDL_GetTicks() + 400;
		xb_menu_clear();
	}
	l_used = UUcTrue;
	l_tap = 0;
	turn_x = turn_y = 0;
}

static float turn(float *speed, int direction)
{
	if (!direction) { *speed = 0; return 0; }
	/* a tap is a small correction; half a second is full speed */
	*speed = (*speed < 0.25f) ? 0.25f : *speed + 0.03f;
	if (*speed > 1.0f) *speed = 1.0f;
	return *speed * direction;
}

/* Pushing the nub to a side turns the view to that side as well, so that the
   camera follows the way she runs. -1 .. 1, gently at first. */
static float nub_steer(void)
{
	float x = (pad.Lx - 128) / 127.0f, f;
	f = (UUmFabs(x) - 0.3f) / 0.65f;
	if (f <= 0) return 0;
	if (f > 1) f = 1;
	f = f * (0.4f + 0.6f * f);
	return x < 0 ? -f : f;
}

/* called 60 times a second from a timer thread while playing */
void LIrPlatform_PollInputForAction(LItAction *outAction)
{
	LItDeviceInput in;
	UUtUns32 b;
	int i;

	outAction->buttonBits = 0;
	for (i = 0; i < LIcNumAnalogValues; i++) outAction->analogValues[i] = 0.0f;

	read_pad();
	b = pad.Buttons;
	if (l_tap > 0) l_tap--;
	if (b & PSP_CTRL_LTRIGGER) {
		if (!l_was) l_used = UUcFalse;
		if (b & (PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_LEFT | PSP_CTRL_RIGHT | PSP_CTRL_RTRIGGER | PSP_CTRL_SQUARE | PSP_CTRL_CIRCLE)) l_used = UUcTrue;
	} else if (l_was && !l_used) l_tap = 6;
	l_was = (b & PSP_CTRL_LTRIGGER) != 0;

	for (i = 0; i < P_COUNT; i++) {
		if (game_map[i] && is_down(i)) {
			in.input = game_map[i] & 0xFFF;
			in.analogValue = 1.0f;
			LIrActionBuffer_Add(outAction, &in);
		}
	}
	if (b & PSP_CTRL_LTRIGGER) b = 0;
	in.input = LIcMouseCode_XAxis;
	in.analogValue = turn(&turn_x, (b & PSP_CTRL_RIGHT ? 1 : 0) - (b & PSP_CTRL_LEFT ? 1 : 0)) * look_speed;
	/* with the d-pad the view goes where the player wants it: no steering then */
	if (!(b & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) in.analogValue += nub_steer() * nub_turn * look_speed;
	LIrActionBuffer_Add(outAction, &in);
	in.input = LIcMouseCode_YAxis;
	in.analogValue = turn(&turn_y, (b & PSP_CTRL_UP ? 1 : 0) - (b & PSP_CTRL_DOWN ? 1 : 0)) * look_speed * 0.5f;
	if (LIgMouse_Invert) in.analogValue = -in.analogValue;
	LIrActionBuffer_Add(outAction, &in);
}

UUtBool LIrPlatform_Update(LItMode inMode)
{
	static const struct { UUtUns32 button; int nav; UUtUns16 key; } menu[] = {
		{ PSP_CTRL_CROSS, XB_NAV_ACCEPT, 0 }, { PSP_CTRL_START, XB_NAV_START, 0 },
		{ PSP_CTRL_LTRIGGER, XB_NAV_PREV_TAB, 0 }, { PSP_CTRL_RTRIGGER, XB_NAV_NEXT_TAB, 0 },
		{ PSP_CTRL_CIRCLE, -1, LIcKeyCode_Escape }, { PSP_CTRL_SELECT, -1, LIcKeyCode_F1 },
	};
	UUtUns32 now = SDL_GetTicks(), changed;
	int i, dir;

	if (inMode != LIcMode_Normal) return UUcFalse;
	read_pad();
	dir = nav_direction();
	if (dir != nav_held) {
		nav_held = dir;
		nav_repeat = now + 400;
		if (dir >= 0) xb_menu_press(dir);
	} else if (dir >= 0 && (UUtInt32)(now - nav_repeat) >= 0) {
		nav_repeat = now + 120;
		xb_menu_press(dir);
	}
	changed = pad.Buttons ^ menu_was_down;
	menu_was_down = pad.Buttons;
	for (i = 0; i < (int)(sizeof(menu) / sizeof(menu[0])); i++) {
		UUtBool down = (pad.Buttons & menu[i].button) != 0;
		if (!(changed & menu[i].button)) continue;
		if (menu[i].key) LIrInputEvent_Add(down ? LIcInputEvent_KeyDown : LIcInputEvent_KeyUp, NULL, menu[i].key, 0);
		else if (down) xb_menu_press(menu[i].nav);
	}
	return UUcFalse;
}

UUtBool LIrPlatform_TestKey(LItKeyCode inKeyCode, LItMode inMode)
{
	int i;
	if (inKeyCode == LIcKeyCode_None) return UUcFalse;
	if (inMode != LIcMode_Game)
		return (inKeyCode == LIcKeyCode_Escape && (pad.Buttons & PSP_CTRL_CIRCLE)) || (inKeyCode == LIcKeyCode_F1 && (pad.Buttons & PSP_CTRL_SELECT));
	for (i = 0; i < P_COUNT; i++) if (game_map[i] == inKeyCode && is_down(i)) return UUcTrue;
	return UUcFalse;
}
UUtUns32 LIrPlatform_InputEvent_InterpretModifiers(LItInputEventType inEventType, UUtUns32 inModifiers) { (void)inEventType; return inModifiers; }
void LIrPlatform_InputEvent_GetMouse(LItMode inMode, LItInputEvent *outInputEvent)
{
	(void)inMode;
	UUrMemory_Clear(outInputEvent, sizeof(*outInputEvent));
	outInputEvent->type = LIcInputEvent_None;
}
