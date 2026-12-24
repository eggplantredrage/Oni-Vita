#ifndef XB_PROMPT_H
#define XB_PROMPT_H
/* Turns a text of the game that names keys or the mouse into one that names the
   buttons of the gamepad (see game_map in xb_input.c); any other text is
   returned as it is. `width` measures a text in the current font. It is needed
   for lines like "Kick.......C", whose dots are redone to end in the same place;
   without it they come back unchanged. The result stays valid. */
const char *xb_prompt(const char *text, int (*width)(const char *));
#endif
