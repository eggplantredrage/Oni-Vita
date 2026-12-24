#include "BFW.h"
#include "BFW_Motoko.h"
#include "BFW_LocalInput.h"
#include "BFW_Image.h"
#include "BFW_Timer.h"
#include "BFW_WindowManager.h"
#include "BFW_WindowManager_Private.h"
#include "WM_Button.h"
#include "WM_PopupMenu.h"
#include "xb_menu.h"

/* ids from Oni_OutGameUI.c and Oni_InGameUI.c */
#define DIALOG_MAIN_MENU   150
#define DIALOG_LOAD_GAME   151
#define DIALOG_QUIT        153
#define DIALOG_NEW_GAME    154
#define DIALOG_PAUSE       70
#define BUTTON_RESUME      104
#define FIRST_TAB          101
#define LAST_TAB           105

static XbNav queue[8];
static int queued;
static WMtWindow *dialog, *selected;

/* what was selected in dialogs that are open below the front one */
static struct { WMtWindow *dialog, *selected; } below[8];

void xb_menu_press(XbNav key) { if (queued < 8) queue[queued++] = key; }
/* called when the pad goes from the game to the menus: also forget the last
   selection, so that the menu opens on Resume every time */
void xb_menu_clear(void)
{
	queued = 0;
	dialog = selected = NULL;
	memset(below, 0, sizeof(below));
}
UUtBool xb_menu_take_accept(void)
{
	UUtBool found = UUcFalse;
	while (queued > 0) { queued--; if (queue[queued] == XB_NAV_ACCEPT || queue[queued] == XB_NAV_START) found = UUcTrue; }
	return found;
}
UUtBool xb_menu_is_selected(const WMtWindow *w) { return (w != NULL && w == selected) ? UUcTrue : UUcFalse; }

static int type_of(const WMtWindow *w) { return w->window_class ? w->window_class->type : WMcWindowType_None; }

static int usable(const WMtWindow *w)
{
	if (!(w->flags & WMcWindowFlag_Visible) || (w->flags & WMcWindowFlag_Disabled)) return 0;
	switch (type_of(w)) {
		case WMcWindowType_Button: case WMcWindowType_CheckBox: case WMcWindowType_ListBox:
		case WMcWindowType_PopupMenu: case WMcWindowType_RadioButton: case WMcWindowType_Slider: return 1;
	}
	return 0;
}

static int has_child(const WMtWindow *parent, const WMtWindow *w)
{
	const WMtWindow *c;
	for (c = parent->child; c; c = c->next) if (c == w) return 1;
	return 0;
}

static WMtWindow *front_dialog(void)
{
	WMtWindow *w = WMrGetDesktop();
	for (w = w ? w->child : NULL; w; w = w->next)
		if ((w->flags & WMcWindowFlag_Visible) && type_of(w) == WMcWindowType_Dialog) return w;
	return NULL;
}

static WMtWindow *default_choice(WMtWindow *d)
{
	WMtWindow *c, *best = NULL;
	UUtRect r, b;
	UUtUns16 want = 0;
	if (d->id == DIALOG_QUIT) want = WMcDialogItem_Cancel; /* "No" */
	if (d->id == DIALOG_MAIN_MENU) want = BUTTON_RESUME;
	for (c = d->child; c; c = c->next) {
		if (!usable(c)) continue;
		if (want && c->id == want) return c;
		WMrWindow_GetRect(c, &r);
		if (!best || r.top < b.top - 8 || (r.top <= b.top + 8 && r.left < b.left)) { best = c; b = r; }
	}
	return best;
}

static void select_window(WMtWindow *w)
{
	selected = w;
	if (w && type_of(w) == WMcWindowType_ListBox) {
		WMrWindow_SetFocus(w);
		if (WMrListBox_GetSelection(w) == LBcError && WMrListBox_GetNumLines(w) > 0)
			WMrListBox_SetSelection(w, LBcNotifyParent, 0);
	}
}

/* the nearest control in a direction; wraps around the screen */
static WMtWindow *neighbour(XbNav dir)
{
	WMtWindow *c, *best = NULL;
	int best_cost = 0, wrap;
	UUtRect s, r;
	WMrWindow_GetRect(selected, &s);
	for (wrap = 0; wrap < 2 && !best; wrap++) {
		for (c = dialog->child; c; c = c->next) {
			int ahead, aside, middle, cost;
			if (c == selected || !usable(c)) continue;
			WMrWindow_GetRect(c, &r);
			if (dir == XB_NAV_UP || dir == XB_NAV_DOWN) {
				ahead = (dir == XB_NAV_DOWN) ? r.top - s.top : s.bottom - r.bottom;
				if (wrap) ahead += 480;
				aside = UUmMax(0, UUmMax(r.left - s.right, s.left - r.right));
				middle = abs((r.left + r.right) - (s.left + s.right)) / 2;
				if (ahead <= 6) continue;
				/* a row that overlaps this one is beside it, not above or below */
				if (!wrap && ((dir == XB_NAV_DOWN) ? r.top < s.bottom - 6 : r.bottom > s.top + 6)) continue;
			} else {
				ahead = (dir == XB_NAV_RIGHT) ? r.left - s.left : s.right - r.right;
				if (wrap) ahead += 640;
				aside = UUmMax(0, UUmMax(r.top - s.bottom, s.top - r.bottom));
				middle = abs((r.top + r.bottom) - (s.top + s.bottom)) / 2;
				if (ahead <= 6) continue;
				if (!wrap && ((dir == XB_NAV_RIGHT) ? r.left < s.right - 6 : r.right > s.left + 6)) continue;
				if (aside > 40) continue; /* left and right stay in the row */
			}
			cost = ahead * 4 + aside * 8 + middle;
			if (!best || cost < best_cost) { best = c; best_cost = cost; }
		}
	}
	return best;
}

static void click(WMtWindow *w)
{
	UUtRect r;
	UUtUns32 where;
	WMrWindow_GetRect(w, &r);
	where = UUmMakeLong((r.left + r.right) / 2, (r.top + r.bottom) / 2);
	WMrMessage_Post(w, WMcMessage_LMouseDown, where, LIcMouseState_LButtonDown);
	WMrMessage_Post(w, WMcMessage_LMouseUp, where, 0);
}

static void popup_step(WMtWindow *w, int step)
{
	UUtUns16 current, id;
	int i, at = 0, n = 0;
	if (!WMrPopupMenu_GetItemID(w, -1, &current)) return;
	for (i = 0; WMrPopupMenu_GetItemID(w, i, &id); i++, n++) if (id == current) at = i;
	if (n < 2) return;
	WMrPopupMenu_GetItemID(w, (at + step + n) % n, &id);
	WMrPopupMenu_SetSelection(w, id);
}

static void tab_step(int step)
{
	WMtWindow *w;
	int i, n = LAST_TAB - FIRST_TAB + 1, at = 0;
	static int tab;
	if (dialog->id != DIALOG_PAUSE) return;
	/* the open page is not stored anywhere but in the button that stays lit */
	for (i = 0; i < n; i++) {
		w = WMrDialog_GetItemByID(dialog, FIRST_TAB + i);
		if (w && WMrButton_IsToggled(w)) at = i;
	}
	tab = (at + step + n) % n;
	w = WMrDialog_GetItemByID(dialog, FIRST_TAB + tab);
	if (w && usable(w)) { select_window(w); click(w); }
}

static void press(XbNav key)
{
	WMtWindow *next;
	int type = type_of(selected);

	if (key == XB_NAV_START) {
		/* it opened the menu, so it closes it as well */
		if (dialog->id != DIALOG_NEW_GAME && dialog->id != DIALOG_LOAD_GAME) { WMrMessage_Post(dialog, WMcMessage_Close, 0, 0); return; }
		key = XB_NAV_ACCEPT;
	}
	if (key == XB_NAV_PREV_TAB || key == XB_NAV_NEXT_TAB) { tab_step(key == XB_NAV_NEXT_TAB ? 1 : -1); return; }
	if (key == XB_NAV_ACCEPT) {
		if (type == WMcWindowType_ListBox) {
			if (WMrListBox_GetNumLines(selected) > 0)
				WMrMessage_Post(WMrWindow_GetParent(selected), WMcMessage_Command, UUmMakeLong(WMcNotify_DoubleClick, selected->id), (uintptr_t)selected);
		}
		else if (type == WMcWindowType_PopupMenu) popup_step(selected, 1);
		else if (type != WMcWindowType_Slider) click(selected);
		return;
	}
	if (key == XB_NAV_LEFT || key == XB_NAV_RIGHT) {
		if (type == WMcWindowType_Slider) {
			WMrMessage_Send(selected, WMcMessage_KeyDown, key == XB_NAV_LEFT ? LIcKeyCode_PageUp : LIcKeyCode_PageDown, 0);
			return;
		}
		if (type == WMcWindowType_PopupMenu) { popup_step(selected, key == XB_NAV_LEFT ? -1 : 1); return; }
	} else if (type == WMcWindowType_ListBox) {
		UUtUns32 line = WMrListBox_GetSelection(selected), lines = WMrListBox_GetNumLines(selected);
		if (lines > 0 && line != LBcError && (key == XB_NAV_UP ? line > 0 : line + 1 < lines)) {
			WMrMessage_Send(selected, WMcMessage_KeyDown, key == XB_NAV_UP ? LIcKeyCode_UpArrow : LIcKeyCode_DownArrow, 0);
			return;
		}
	}
	next = neighbour(key);
	if (next) select_window(next);
}

void xb_menu_update(void)
{
	WMtWindow *front = front_dialog(), *desktop = WMrGetDesktop();
	int i, n;

	if (!front) { dialog = selected = NULL; queued = 0; UUrMemory_Clear(below, sizeof(below)); return; }

	/* forget dialogs that were closed: their memory is used again */
	for (i = 0; i < 8; i++) if (below[i].dialog && !has_child(desktop, below[i].dialog)) below[i].dialog = NULL;

	if (front != dialog) {
		if (dialog && has_child(desktop, dialog)) {
			for (i = 0; i < 7 && below[i].dialog && below[i].dialog != dialog; i++) {}
			below[i].dialog = dialog;
			below[i].selected = selected;
		}
		dialog = front;
		selected = NULL;
		queued = 0;
		for (i = 0; i < 8; i++) if (below[i].dialog == front) { selected = below[i].selected; below[i].dialog = NULL; }
	}
	if (selected && (!has_child(dialog, selected) || !usable(selected))) selected = NULL;
	if (!selected) select_window(default_choice(dialog));

	n = queued;
	for (i = 0; i < n && selected; i++) press(queue[i]);
	queued = 0;
}

static void bar(float x0, float y0, float x1, float y1)
{
	M3tPointScreen p[2];
	M3tTextureCoord uv[4];
	UUrMemory_Clear(uv, sizeof(uv));
	p[0].x = x0; p[0].y = y0; p[1].x = x1; p[1].y = y1;
	p[0].z = p[1].z = 0.5f;
	p[0].invW = p[1].invW = 2.0f;
	M3rDraw_Sprite(p, uv);
}

void xb_menu_draw(void)
{
	static M3tTextureMap *white;
	UUtRect r;
	float pulse, x0, y0, x1, y1;
	const float w = 2.0f;

	if (!selected || !dialog || front_dialog() != dialog || !has_child(dialog, selected) || !usable(selected)) return;
	if (!white) {
		IMtPixelType type;
		if (M3rDrawEngine_FindGrayscalePixelType(&type) != UUcError_None) return;
		if (M3rTextureMap_New(4, 4, type, M3cTexture_AllocMemory, M3cTextureFlags_None, "menu highlight", &white) != UUcError_None) { white = NULL; return; }
		M3rTextureMap_Fill_Shade(white, IMcShade_White, M3cFillEntireMap);
	}

	WMrWindow_GetRect(selected, &r);
	x0 = r.left - 4.0f; y0 = r.top - 3.0f; x1 = r.right + 4.0f; y1 = r.bottom + 3.0f;
	pulse = 0.75f + 0.25f * MUrSin((UUrMachineTime_Sixtieths() % 60) * (M3c2Pi / 60.0f));

	M3rDraw_State_Push();
	M3rDraw_State_SetInt(M3cDrawStateIntType_ConstantColor, 0xFFFFC020);
	M3rDraw_State_SetInt(M3cDrawStateIntType_Alpha, (UUtInt32)(M3cMaxAlpha * pulse));
	M3rDraw_State_SetInt(M3cDrawStateIntType_Interpolation, M3cDrawState_Interpolation_None);
	M3rDraw_State_SetPtr(M3cDrawStatePtrType_BaseTextureMap, white);
	M3rDraw_State_Commit();
	bar(x0, y0, x1, y0 + w);
	bar(x0, y1 - w, x1, y1);
	bar(x0, y0 + w, x0 + w, y1 - w);
	bar(x1 - w, y0 + w, x1, y1 - w);
	M3rDraw_State_Pop();
}
