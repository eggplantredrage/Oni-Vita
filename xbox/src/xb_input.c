/* Replaces BFW_LI_Platform_SDL.c: turns the first gamepad into the keys and
   mouse that the engine knows, so key_config.txt keeps working. */
#include "BFW.h"
#include "BFW_LocalInput.h"
#include "BFW_LI_Platform.h"
#include "BFW_LI_Private.h"
#include "BFW_WindowManager.h"
#include "xb_main.h"
#include "xb_menu.h"
#include <SDL.h>
#include <math.h>

#define STICK_DEAD    8000
#define TRIGGER_DOWN  8000
#define MOUSE(n)      (0x1000 + (n))   /* a mouse button rather than a key */

typedef enum {
	P_A, P_B, P_X, P_Y, P_BLACK, P_WHITE, P_LT, P_RT, P_START, P_BACK, P_L3, P_R3,
	P_UP, P_DOWN, P_LEFT, P_RIGHT,
	P_LS_UP, P_LS_DOWN, P_LS_LEFT, P_LS_RIGHT,
	P_COUNT
} PadInput;

/* While playing. The comments name the default action of the key. */
static const UUtUns16 game_map[P_COUNT] = {
	[P_A]        = LIcKeyCode_Space,       /* jump            */
	[P_B]        = LIcKeyCode_LeftShift,   /* crouch          */
	[P_X]        = LIcKeyCode_F,           /* punch           */
	[P_Y]        = LIcKeyCode_C,           /* kick            */
	[P_RT]       = MOUSE(LIcMouseCode_Button1), /* fire       */
	[P_LT]       = MOUSE(LIcMouseCode_Button2), /* alt. fire  */
	[P_WHITE]    = LIcKeyCode_LeftControl, /* action          */
	[P_BLACK]    = LIcKeyCode_R,           /* reload          */
	[P_UP]       = LIcKeyCode_Q,           /* swap weapon     */
	[P_DOWN]     = LIcKeyCode_E,           /* drop weapon     */
	[P_LEFT]     = LIcKeyCode_Tab,         /* hypo spray      */
	[P_RIGHT]    = LIcKeyCode_V,           /* look mode       */
	[P_L3]       = LIcKeyCode_CapsLock,    /* walk            */
	[P_R3]       = MOUSE(LIcMouseCode_Button3),
	[P_START]    = LIcKeyCode_Escape,      /* menu            */
	[P_BACK]     = LIcKeyCode_F1,          /* objectives      */
	[P_LS_UP]    = LIcKeyCode_W,
	[P_LS_DOWN]  = LIcKeyCode_S,
	[P_LS_LEFT]  = LIcKeyCode_A,
	[P_LS_RIGHT] = LIcKeyCode_D,
};

/* In menus these act as keys; everything else goes to xb_menu.c. */
static const UUtUns16 menu_map[P_COUNT] = {
	[P_B]     = LIcKeyCode_Escape,
	[P_BACK]  = LIcKeyCode_F1,
};

static SDL_GameController *pad;
static UUtBool menu_was_down[P_COUNT];
static float look_speed = 7.0f;
static LItMode current_mode = LIcMode_Normal;

static void open_pad(void)
{
	int i;
	if (pad && SDL_GameControllerGetAttached(pad)) return;
	if (pad) { SDL_GameControllerClose(pad); pad = NULL; }
	for (i = 0; i < SDL_NumJoysticks(); i++) {
		if (SDL_IsGameController(i) && (pad = SDL_GameControllerOpen(i)) != NULL) {
			xb_log("[input] using %s", SDL_GameControllerName(pad));
			return;
		}
	}
}

static int axis(SDL_GameControllerAxis a) { return pad ? SDL_GameControllerGetAxis(pad, a) : 0; }
static UUtBool button(SDL_GameControllerButton b) { return (pad && SDL_GameControllerGetButton(pad, b)) ? UUcTrue : UUcFalse; }

static UUtBool is_down(PadInput p)
{
	/* eight directions: an axis counts once it is past 22.5 degrees */
	int lx, ly;
	switch (p) {
		case P_A:     return button(SDL_CONTROLLER_BUTTON_A);
		case P_B:     return button(SDL_CONTROLLER_BUTTON_B);
		case P_X:     return button(SDL_CONTROLLER_BUTTON_X);
		case P_Y:     return button(SDL_CONTROLLER_BUTTON_Y);
		case P_WHITE: return button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
		case P_BLACK: return button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
		case P_START: return button(SDL_CONTROLLER_BUTTON_START);
		case P_BACK:  return button(SDL_CONTROLLER_BUTTON_BACK);
		case P_L3:    return button(SDL_CONTROLLER_BUTTON_LEFTSTICK);
		case P_R3:    return button(SDL_CONTROLLER_BUTTON_RIGHTSTICK);
		case P_UP:    return button(SDL_CONTROLLER_BUTTON_DPAD_UP);
		case P_DOWN:  return button(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
		case P_LEFT:  return button(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
		case P_RIGHT: return button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
		case P_LT:    return axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT) > TRIGGER_DOWN;
		case P_RT:    return axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > TRIGGER_DOWN;
		default: break;
	}
	lx = axis(SDL_CONTROLLER_AXIS_LEFTX);
	ly = axis(SDL_CONTROLLER_AXIS_LEFTY);
	if ((float)lx * lx + (float)ly * ly < (float)STICK_DEAD * STICK_DEAD) return UUcFalse;
	switch (p) {
		case P_LS_UP:    return -ly > 0 && -ly * 5 > abs(lx) * 2;
		case P_LS_DOWN:  return  ly > 0 &&  ly * 5 > abs(lx) * 2;
		case P_LS_LEFT:  return -lx > 0 && -lx * 5 > abs(ly) * 2;
		case P_LS_RIGHT: return  lx > 0 &&  lx * 5 > abs(ly) * 2;
		default:         return UUcFalse;
	}
}

/* -1..1 with a dead zone, and finer control near the centre */
static float curve(int v)
{
	float f = (abs(v) - STICK_DEAD) / (32767.0f - STICK_DEAD);
	if (f <= 0) return 0;
	if (f > 1) f = 1;
	f = f * (0.35f + 0.65f * f);
	return v < 0 ? -f : f;
}

UUtError LIrPlatform_Initialize(UUtAppInstance inInstance, UUtWindow inWindow)
{
	const char *v = getenv("ONI_LOOK_SPEED");
	(void)inInstance; (void)inWindow;
	if (v && atof(v) > 0) look_speed = (float)atof(v);
	SDL_GameControllerEventState(SDL_IGNORE); /* the state is polled */
	SDL_JoystickEventState(SDL_IGNORE);
	SDL_GameControllerUpdate();
	open_pad();
	if (!pad) xb_log("[input] no controller found yet");
	return UUcError_None;
}

void LIrPlatform_Terminate(void)
{
	if (pad) SDL_GameControllerClose(pad);
	pad = NULL;
}

/* which way the d-pad or either stick points in a menu; -1 is nowhere */
static int nav_held = -1;
static Uint32 nav_repeat;

static int nav_direction(void)
{
	int x = axis(SDL_CONTROLLER_AXIS_LEFTX), y = axis(SDL_CONTROLLER_AXIS_LEFTY);
	int x2 = axis(SDL_CONTROLLER_AXIS_RIGHTX), y2 = axis(SDL_CONTROLLER_AXIS_RIGHTY);
	/* once a stick points somewhere it has to come back further to let go */
	int need = (nav_held < 0) ? 18000 : 12000;
	if (is_down(P_UP)) return XB_NAV_UP;
	if (is_down(P_DOWN)) return XB_NAV_DOWN;
	if (is_down(P_LEFT)) return XB_NAV_LEFT;
	if (is_down(P_RIGHT)) return XB_NAV_RIGHT;
	if (abs(x2) + abs(y2) > abs(x) + abs(y)) { x = x2; y = y2; }
	if (abs(y) >= abs(x) && abs(y) > need) return y < 0 ? XB_NAV_UP : XB_NAV_DOWN;
	if (abs(x) > need) return x < 0 ? XB_NAV_LEFT : XB_NAV_RIGHT;
	return -1;
}

void LIrPlatform_Mode_Set(LItMode inMode)
{
	int i;
	if (inMode == LIcMode_Normal) {
		/* whatever is held right now must not count as a press in the menu */
		for (i = 0; i < P_COUNT; i++) menu_was_down[i] = is_down(i);
		nav_held = nav_direction();
		nav_repeat = SDL_GetTicks() + 400;
		xb_menu_clear();
	}
	current_mode = inMode;
}

/* called 60 times a second from a timer thread while playing */
void LIrPlatform_PollInputForAction(LItAction *outAction)
{
	LItDeviceInput in;
	int i;

	outAction->buttonBits = 0;
	for (i = 0; i < LIcNumAnalogValues; i++) outAction->analogValues[i] = 0.0f;

	SDL_GameControllerUpdate();
	for (i = 0; i < P_COUNT; i++) {
		if (game_map[i] && is_down(i)) {
			in.input = game_map[i] & 0xFFF;
			in.analogValue = 1.0f;
			LIrActionBuffer_Add(outAction, &in);
		}
	}
	in.input = LIcMouseCode_XAxis;
	in.analogValue = curve(axis(SDL_CONTROLLER_AXIS_RIGHTX)) * look_speed;
	LIrActionBuffer_Add(outAction, &in);
	in.input = LIcMouseCode_YAxis;
	in.analogValue = -curve(axis(SDL_CONTROLLER_AXIS_RIGHTY)) * look_speed * 0.6f;
	if (LIgMouse_Invert) in.analogValue = -in.analogValue;
	LIrActionBuffer_Add(outAction, &in);
}

UUtBool LIrPlatform_Update(LItMode inMode)
{
	Uint32 now = SDL_GetTicks();
	int i, dir;

	SDL_PumpEvents();
	SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
	SDL_GameControllerUpdate();
	open_pad();
	if (inMode != LIcMode_Normal) return UUcFalse;

	dir = nav_direction();
	if (dir != nav_held) {
		nav_held = dir;
		nav_repeat = now + 400;
		if (dir >= 0) xb_menu_press(dir);
	} else if (dir >= 0 && (Sint32)(now - nav_repeat) >= 0) {
		nav_repeat = now + 120;
		xb_menu_press(dir);
	}

	for (i = 0; i < P_COUNT; i++) {
		UUtBool down = is_down(i);
		if (down == menu_was_down[i]) continue;
		menu_was_down[i] = down;
		if (down && i == P_A) xb_menu_press(XB_NAV_ACCEPT);
		if (down && i == P_START) xb_menu_press(XB_NAV_START);
		if (down && i == P_LT) xb_menu_press(XB_NAV_PREV_TAB);
		if (down && i == P_RT) xb_menu_press(XB_NAV_NEXT_TAB);
		if (menu_map[i])
			LIrInputEvent_Add(down ? LIcInputEvent_KeyDown : LIcInputEvent_KeyUp, NULL, menu_map[i], 0);
	}
	return UUcFalse;
}

UUtBool LIrPlatform_TestKey(LItKeyCode inKeyCode, LItMode inMode)
{
	const UUtUns16 *map = (inMode == LIcMode_Game) ? game_map : menu_map;
	int i;
	if (inKeyCode == LIcKeyCode_None) return UUcFalse;
	for (i = 0; i < P_COUNT; i++)
		if (map[i] == inKeyCode && is_down(i)) return UUcTrue;
	return UUcFalse;
}

UUtUns32 LIrPlatform_InputEvent_InterpretModifiers(LItInputEventType inEventType, UUtUns32 inModifiers)
{
	(void)inEventType;
	return inModifiers;
}

void LIrPlatform_InputEvent_GetMouse(LItMode inMode, LItInputEvent *outInputEvent)
{
	UUrMemory_Clear(outInputEvent, sizeof(*outInputEvent));
	outInputEvent->type = LIcInputEvent_None;
	(void)inMode;
}
