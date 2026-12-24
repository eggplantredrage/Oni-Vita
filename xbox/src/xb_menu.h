#ifndef XB_MENU_H
#define XB_MENU_H
#include "BFW_WindowManager.h"
/* Menus with the gamepad: one control is highlighted, the d-pad or a stick moves
   the highlight, A uses it. There is no cursor. */
typedef enum { XB_NAV_UP, XB_NAV_DOWN, XB_NAV_LEFT, XB_NAV_RIGHT, XB_NAV_ACCEPT, XB_NAV_START, XB_NAV_PREV_TAB, XB_NAV_NEXT_TAB } XbNav;
void xb_menu_press(XbNav key);           /* from the input code */
void xb_menu_clear(void);                /* forget presses that were not used */
void xb_menu_update(void);               /* once per frame */
void xb_menu_draw(void);                 /* after the windows were drawn */
UUtBool xb_menu_take_accept(void);       /* where there is no menu: was A or Start pressed? */
UUtBool xb_menu_is_selected(const WMtWindow *w);
#endif
