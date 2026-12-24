#include "xb_prompt.h"
#include <stdlib.h>
#include <string.h>

/* [x.text] is the engine's markup for coloured text: c is cyan, and g r b y are
   used here for A B X Y. A tab stands for dots, as many as the original had. */
#if ONI_PSP
#define B_JUMP    "CROSS"
#define B_CROUCH  "CIRCLE"
#define B_PUNCH   "SQUARE"
#define B_KICK    "TRIANGLE"
#define A   "[b." B_JUMP "]"
#define B   "[r." B_CROUCH "]"
#define X   "[o." B_PUNCH "]"
#define Y   "[g." B_KICK "]"
#define LOOK      "D-PAD"
#define MOVE      "ANALOG NUB"
#define SWAP      "L + UP"
#define DROP      "L + DOWN"
#define HYPO      "L + LEFT"
#define LOOKMODE  "L + RIGHT"
#define ACTION    "L"
#define HELP      "SELECT"
#define FIRE      "R"
#define ALTFIRE   "L + R"
#define RELOAD    "L + SQUARE"
#define WALK      "L + CIRCLE"
#define H_MOVE    "Analog Nub"
#define H_LOOK    "D-Pad"
#define H_PUNCH   "Square"
#define H_KICK    "Triangle"
#define H_CROUCH  "Circle"
#define H_JUMP    "Cross"
#define H_ACTION  "L"
#define H_SWAP    "L + Up"
#define H_DROP    "L + Down"
#define H_HYPO    "L + Left"
#define H_HELP    "Select"
#define W_LOOK    "d-pad"
#define W_TURN    "use the D-PAD"
#define W_FIRE    "pressing R"
#elif ONI_VITA
#define B_JUMP    "CROSS"
#define B_CROUCH  "CIRCLE"
#define B_PUNCH   "SQUARE"
#define B_KICK    "TRIANGLE"
#define A   "[b." B_JUMP "]"
#define B   "[r." B_CROUCH "]"
#define X   "[o." B_PUNCH "]"
#define Y   "[g." B_KICK "]"
#define LOOK      "RIGHT STICK"
#define MOVE      "LEFT STICK"
#define SWAP      "D-PAD UP"
#define DROP      "D-PAD DOWN"
#define HYPO      "D-PAD LEFT"
#define LOOKMODE  "D-PAD RIGHT"
#define ACTION    "L"
#define HELP      "SELECT"
#define FIRE      "R"
#define ALTFIRE   "L + R"
#define RELOAD    "L + SQUARE"
#define WALK      "L + CIRCLE"
#define H_MOVE    "Left Stick"
#define H_LOOK    "Right Stick"
#define H_PUNCH   "Square"
#define H_KICK    "Triangle"
#define H_CROUCH  "Circle"
#define H_JUMP    "Cross"
#define H_ACTION  "L"
#define H_SWAP    "D-Pad Up"
#define H_DROP    "D-Pad Down"
#define H_HYPO    "D-Pad Left"
#define H_HELP    "Select"
#define W_LOOK    "right stick"
#define W_TURN    "move the RIGHT STICK"
#define W_FIRE    "pressing R"
#else
#define B_JUMP    "A"
#define B_CROUCH  "B"
#define B_PUNCH   "X"
#define B_KICK    "Y"
#define A   "[g.A]"
#define B   "[r.B]"
#define X   "[b.X]"
#define Y   "[y.Y]"
#define LOOK      "RIGHT STICK"
#define MOVE      "LEFT STICK"
#define SWAP      "D-PAD UP"
#define DROP      "D-PAD DOWN"
#define HYPO      "D-PAD LEFT"
#define LOOKMODE  "D-PAD RIGHT"
#define ACTION    "WHITE"
#define HELP      "BACK"
#define FIRE      "RIGHT TRIGGER"
#define ALTFIRE   "LEFT TRIGGER"
#define RELOAD    "BLACK"
#define WALK      "CLICK LEFT STICK"
#define H_MOVE    "Left Stick"
#define H_LOOK    "Right Stick"
#define H_PUNCH   "X"
#define H_KICK    "Y"
#define H_CROUCH  "B"
#define H_JUMP    "A"
#define H_ACTION  "White"
#define H_SWAP    "D-Pad Up"
#define H_DROP    "D-Pad Down"
#define H_HYPO    "D-Pad Left"
#define H_HELP    "Back"
#define W_LOOK    "right stick"
#define W_TURN    "move the RIGHT STICK"
#define W_FIRE    "pulling the RIGHT TRIGGER"
#endif
#define C(s) "[c." s "]"

static const char *const table[][2] = {
	/* messages (level0_Final.raw) */
	{ "To change your orientation, [c.move the mouse].", "To change your orientation, " C(W_TURN) "." },
	{ "To begin moving, [c.use the directional keys (W,A,D,S)].", "To begin moving, " C("use the " MOVE "") "." },
	{ "To move diagonally, [c.use key combinations like (W+A) or (S+D)].", "To move diagonally, " C("push the " MOVE " diagonally") "." },
	{ "Face the center of the room and [c.tap the forward key just before pressing and holding it down again (tap W then press and hold W)].  ", "Face the center of the room and " C("tap the " MOVE " forward, then push it forward again and hold it") ".  " },
	{ "That's not quite it.  Think of it as a \"double-tap\" dash.  [c.Don't pause between keystrokes (tap W then press and hold W)].", "That's not quite it.  Think of it as a \"double-tap\" dash.  " C("Don't pause between the two pushes (tap " MOVE " forward, then push and hold)") "." },
	{ "Track run unsuccessful.  Be sure to dash [c.(tap W then press and hold W)] and stay in the middle of the track.", "Track run unsuccessful.  Be sure to dash " C("(tap " MOVE " forward, then push and hold)") " and stay in the middle of the track." },
	{ "To pick up an item, stand over it and then [c.press the (Q) key].", "To pick up an item, stand over it and then " C("press " SWAP "") "." },
	{ "To open it, [c.face the door and press the (CTRL) key].", "To open it, " C("face the door and press the " ACTION " button") "." },
	{ "To jump vertically, [c.press the (SPACE BAR)].", "To jump vertically, press " A "." },
	{ "Holding down the jump key will result in a higher jump.", "Holding down " A " will result in a higher jump." },
	{ "To jump forward, backward, or laterally, [c.start moving and then press (SPACE BAR)].", "To jump forward, backward, or laterally, " C("start moving") " and then press " A "." },
	{ "To CROUCH, [c.press (SHIFT) while standing].", "To CROUCH, press " B " while standing." },
	{ "To CREEP, [c.press (SHIFT) and then a directional key (W,A,D,S)].", "To CREEP, hold " B " and then " C("move the " MOVE "") "." },
	{ "The (SHIFT) key also allows you to perform ESCAPE MOVES.", "The " B " button also allows you to perform ESCAPE MOVES." },
	{ "To perform a somersault escape move, [c.begin running (W,A,D,S) and then press (SHIFT)].", "To perform a somersault escape move, " C("begin running (" MOVE ")") " and then press " B "." },
	{ "To perform a backwards cartwheel escape, [c.tap the backward key (S) and (SHIFT) simultaneously].", "To perform a backwards cartwheel escape, " C("tap the " MOVE " backward") " and " B " simultaneously." },
	{ "To perform a slide escape move, [c.begin dashing (tap W then press and hold W) and then press (SHIFT)].", "To perform a slide escape move, " C("begin dashing (tap " MOVE " forward, then push and hold)") " and then press " B "." },
	{ "The (SHIFT) key is also used for one more important maneuver: the JUMP-FLIP.", "The " B " button is also used for one more important maneuver: the JUMP-FLIP." },
	{ "[c.Press (SHIFT) while in mid jump (SPACE BAR)] to perform one.", "Press " B " while in mid jump (" A ") to perform one." },
	{ "Keep the jump key (SPACE BAR) pressed to get the most height.", "Keep " A " pressed to get the most height." },
	{ "PUNCH with the [c.(LEFT MOUSE)] button or the [c.(F)] key. ", "PUNCH with the " X " button. " },
	{ "KICK with the [c.(RIGHT MOUSE)] button or the [c.(C)] key.", "KICK with the " Y " button." },
	{ "[c.Throw two punches quickly (LEFT MOUSE, F)].  Start the second punch just before the first finishes.", C("Throw two punches quickly") " (" X " " X ").  Start the second punch just before the first finishes." },
	{ "[c.Now press the punch button twice quickly followed by the kick button (RIGHT MOUSE, C)].", C("Now press the punch button twice quickly followed by the kick button") " (" X " " X " " Y ")." },
	{ "To perform a throw, [c. hit the punch or kick button as you press forward (W) into your opponent].", "To perform a throw, hit punch (" X ") or kick (" Y ") as you " C("push the " MOVE " forward") " into your opponent." },
	{ "[c.Pressing the (F1)] key will pause the game and allow you to access your DATA COMLINK.  In it you will find your DIGITAL DIARY. ", C("Pressing " HELP "") " will pause the game and allow you to access your DATA COMLINK.  In it you will find your DIGITAL DIARY. " },
	{ "When properly armed, [c.clicking the (LEFT MOUSE)] button will fire the weapon.", "When properly armed, " C(W_FIRE) " will fire the weapon." },
	{ "If you are already holding a weapon, [c.pressing (Q)] will holster it, or switch it with any weapons lying near you].", "If you are already holding a weapon, " C("pressing " SWAP "") " will holster it, or switch it with any weapons lying near you." },
	{ "Drop the weapon in your hands by [c.pressing the (E) key].", "Drop the weapon in your hands by " C("pressing " DROP "") "." },
	{ "Activate it by using the action key [c.(CTRL)].", "Activate it by using the action button " C("(" ACTION ")") "." },
	{ "Each HYPO SPRAY will gradually refill a portion of your Health Bar.  Press the [c.(TAB)] key to use one. ", "Each HYPO SPRAY will gradually refill a portion of your Health Bar.  Press " C("" HYPO "") " to use one. " },
	{ "When an area is safe, approach them and press the [c.(CTRL)] key to see if they will help you during your mission.", "When an area is safe, approach them and press the " C("" ACTION "") " button to see if they will help you during your mission." },
	{ "Press [c.(R) or fire your empty weapon] to reload.", "Press " C("" RELOAD ", or fire your empty weapon,") " to reload." },
	{ "Press [c.(TAB)] to use a hypo.", "Press " C("" HYPO "") " to use a hypo." },

	/* the diary and the consoles, where text has no markup */
	{ "Hit the PUNCH key three times in a row to perform this combo!", "Hit the PUNCH button (" B_PUNCH ") three times in a row to perform this combo!" },
	{ "Hit the KICK key three times in a row to perform this combo!", "Hit the KICK button (" B_KICK ") three times in a row to perform this combo!" },
	{ "The flashing yellow arc on your lower-left tactical display indicates that you have a NEW OBJECTIVE (F1) and corresponding compass point.", "The flashing yellow arc on your lower-left tactical display indicates that you have a NEW OBJECTIVE (" HELP " button) and corresponding compass point." },
	{ "Some weapons deliver a recoil when fired.  The mouse can be used to compensate for this.", "Some weapons deliver a recoil when fired.  The " W_LOOK " can be used to compensate for this." },
	{ "Hold down the SPACE BAR during your jump to increase its height.", "Hold down the " B_JUMP " button during your jump to increase its height." },

	/* the help page */
	{ "Movement....................................W,A,S,D", "Movement\t" H_MOVE },
	{ "Look..............................................Mouse", "Look\t" H_LOOK },
	{ "Punch................................Left Mouse or F", "Punch\t" H_PUNCH },
	{ "Kick................................Right Mouse or C", "Kick\t" H_KICK },
	{ "Crouch.............................................Shift", "Crouch\t" H_CROUCH },
	{ "Jump........................................Space Bar", "Jump\t" H_JUMP },
	{ "Action (consoles, doors, talk)...............Ctrl", "Action (consoles, doors, talk)\t" H_ACTION },
	{ "Pickup..................................................Q", "Pickup, Swap Weapon\t" H_SWAP },
	{ "Drop Weapon........................................E", "Drop Weapon\t" H_DROP },
	{ "Use Hypo...........................................Tab", "Use Hypo\t" H_HYPO },
	{ "Dash...........................tap W then W+Hold", "Dash\t" H_MOVE ", tap then hold" },
	{ "Help/Pause..........................................F1", "Help/Pause\t" H_HELP },

	/* training consoles; the left-handed layout makes room for the rest */
	{ "ALTERNATE LEFT-HAND CONTROLS", "MORE CONTROLS" },
	{ "Forward.....................................................W", "Forward\t" MOVE " UP" },
	{ "Back..........................................................S", "Back\t" MOVE " DOWN" },
	{ "Left...........................................................A", "Left\t" MOVE " LEFT" },
	{ "Right.........................................................D", "Right\t" MOVE " RIGHT" },
	{ "Dash.................................tap W then hold W", "Dash\ttap UP then hold UP" },
	{ "Activate................................................CTRL", "Activate\t" ACTION },
	{ "Forward.....................................................P", "Look\t" LOOK "" },
	{ "Back..........................................................;", "Walk\t" WALK "" },
	{ "Left...........................................................L", "Use Hypo\t" HYPO "" },
	{ "Right.........................................................'", "Objectives and Help\t" HELP },
	{ "Dash..................................tap P then hold P", "Main Menu\tSTART" },
	{ "Pick Up................................................................Q", "Pick Up\t" SWAP "" },
	{ "Fire.........................................LEFT MOUSE BUTTON", "Fire\t" FIRE "" },
	{ "Reload............................R (or LEFT MOUSE BUTTON)", "Reload\t" RELOAD " (or " FIRE ")" },
	{ "Holster/Draw Weapon..........................................Q", "Holster/Draw Weapon\t" SWAP "" },
	{ "Drop Weapon.......................................................E", "Drop Weapon\t" DROP "" },
	{ "Pick Up................................................................O", "Alternate Fire\t" ALTFIRE "" },
	{ "Holster/Draw Weapon..........................................O", "Swap Weapon\t" SWAP "" },
	{ "Drop Weapon.......................................................[", "Look Mode\t" LOOKMODE "" },
	{ "Vertical jump............................SPACE BAR", "Vertical jump\t" B_JUMP },
	{ "Forward jump................W then SPACE BAR", "Forward jump\t" MOVE " UP then " B_JUMP },
	{ "Backward jump...............S then SPACE BAR", "Backward jump\t" MOVE " DOWN then " B_JUMP },
	{ "Left jump.......................A then SPACE BAR", "Left jump\t" MOVE " LEFT then " B_JUMP },
	{ "Right jump.....................D then SPACE BAR", "Right jump\t" MOVE " RIGHT then " B_JUMP },
	{ "Crouch..............................................................SHIFT", "Crouch\t" B_CROUCH },
	{ "Creep............................................SHIFT then W,A,D,S", "Creep\t" B_CROUCH " then " MOVE "" },
	{ "Somersault....................................W,A,D,S then SHIFT", "Somersault\t" MOVE " then " B_CROUCH },
	{ "Cartwheel back..............tap S and SHIFT simultaneously", "Cartwheel back\t" MOVE " DOWN and " B_CROUCH " together" },
	{ "Slide............................................SHIFT while dashing", "Slide\t" B_CROUCH " while dashing" },
	{ "Flip-jump.....................................SHIFT while jumping", "Flip-jump\t" B_CROUCH " while jumping" },
	{ "Punch...........................F, K, or LEFT MOUSE BUTTON", "Punch\t" B_PUNCH },
	{ "Kick..................C, COMMA, or RIGHT MOUSE BUTTON", "Kick\t" B_KICK },

	/* dialogs */
	{ "Invert Mouse:", "Invert Look:" },
	{ "Press Start to begin a new game.", "Begin a new game?" },
};

/* the many messages that only differ in the thing they talk about */
static const char *const parts[][2] = {
	{ "[c.F1]", C("" HELP "") },
	{ "[c.Q]", C("" SWAP "") },
	{ "[c.CTRL]", C("" ACTION "") },
	{ "[c.TAB]", C("" HYPO "") },
};

/* texts that were put together here, kept for as long as the game runs */
typedef struct Made { struct Made *next; const char *result; char from[1]; } Made;
static Made *made;

static const char *remember(const char *from, const char *result)
{
	size_t a = strlen(from) + 1, b = strlen(result) + 1;
	Made *m = malloc(sizeof(*m) + a + b);
	if (!m) return from;
	memcpy(m->from, from, a);
	memcpy(m->from + a, result, b);
	m->result = m->from + a;
	m->next = made;
	made = m;
	return m->result;
}

static const char *with_dots(const char *from, const char *to, int (*width)(const char *))
{
	char line[256];
	const char *tab = strchr(to, '\t');
	size_t left = tab - to, right = strlen(tab + 1), dots;
	int goal = width(from);
	for (dots = 3; left + dots + right + 2 < sizeof(line); dots++) {
		memcpy(line, to, left);
		memset(line + left, '.', dots + 1);
		memcpy(line + left + dots + 1, tab + 1, right + 1);
		if (width(line) > goal) break;
	}
	memset(line + left, '.', dots);
	memcpy(line + left + dots, tab + 1, right + 1);
	return remember(from, line);
}

const char *xb_prompt(const char *text, int (*width)(const char *))
{
	unsigned i;
	const Made *m;
	const char *p;

	if (!text || !text[0]) return text;
	for (m = made; m; m = m->next) if (strcmp(m->from, text) == 0) return m->result;
	for (i = 0; i < sizeof(table) / sizeof(table[0]); i++) {
		if (strcmp(table[i][0], text) != 0) continue;
		if (!strchr(table[i][1], '\t')) return table[i][1];
		return width ? with_dots(text, table[i][1], width) : text;
	}
	for (i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
		char line[384];
		size_t head, from = strlen(parts[i][0]), to = strlen(parts[i][1]);
		if ((p = strstr(text, parts[i][0])) == NULL) continue;
		head = p - text;
		if (strlen(text) + to >= sizeof(line)) return text;
		memcpy(line, text, head);
		memcpy(line + head, parts[i][1], to);
		strcpy(line + head + to, p + from);
		return remember(text, line);
	}
	return text;
}
