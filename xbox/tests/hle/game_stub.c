/* Plays the whole game on the fake kernel: the test GPU of softgpu.h, a
   scripted controller; hle.c imitates the sound chip. E:\script.txt has lines of
     <frame> <a|b|x|y|start|back|up|down|left|right|white|black|l3|r3> <0|1>
     <frame> <lx|ly|rx|ry|lt|rt> <-32767..32767>
     <frame> goto <x> <y>        moves the menu cursor there
     <frame> shot                writes E:\shot<frame>.raw
     <frame> stall <ms>          holds every thread that needs the CPU, like a slow disk
     <frame> win | lose          runs that script command
     <frame> cmd <text>          runs any script command
     <frame> end                                                            */
#include "softgpu.h"
#include <stdio.h>
#include <SDL.h>
typedef struct { int frame, kind, id, v, v2; char text[64]; } Cmd;
static Cmd cmds[512]; static int ncmds, next, frame, buttons[32], axes[8], goto_state; static Uint32 goto_t; static float gx, gy;
static const char *bn[] = { "a", "b", "x", "y", "start", "back", "up", "down", "left", "right", "white", "black", "l3", "r3" };
static const int bi[] = { SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK };
static const char *an[] = { "lx", "ly", "rx", "ry", "lt", "rt" };

int SDL_Init(Uint32 f)
{
	FILE *fp = fopen("E:\\script.txt", "r"); char line[128], w[32]; int i, a, b, fr, n;
	while (fp && fgets(line, sizeof line, fp) && ncmds < 512) {
		a = b = 0; n = sscanf(line, "%d %31s %d %d", &fr, w, &a, &b); if (n < 2) continue;
		cmds[ncmds] = (Cmd){ fr, -1, 0, a, b };
		for (i = 0; i < 14; i++) if (!strcmp(w, bn[i])) cmds[ncmds].kind = 0, cmds[ncmds].id = bi[i];
		for (i = 0; i < 6; i++) if (!strcmp(w, an[i])) cmds[ncmds].kind = 1, cmds[ncmds].id = i;
		if (!strcmp(w, "goto")) cmds[ncmds].kind = 2; if (!strcmp(w, "shot")) cmds[ncmds].kind = 3; if (!strcmp(w, "end")) cmds[ncmds].kind = 4; if (!strcmp(w, "stall")) cmds[ncmds].kind = 7; if (!strcmp(w, "win")) cmds[ncmds].kind = 5; if (!strcmp(w, "lose")) cmds[ncmds].kind = 6;
		if (!strcmp(w, "cmd")) { cmds[ncmds].kind = 8; strncpy(cmds[ncmds].text, strstr(line, "cmd ") + 4, 63); cmds[ncmds].text[strcspn(cmds[ncmds].text, "\r\n")] = 0; }
		if (cmds[ncmds].kind < 0) xb_log("script: %s?", w); else ncmds++;
	}
	if (fp) fclose(fp);
	return SDL_InitSubSystem(SDL_INIT_TIMER);
}
/* script commands may open a dialog, so they run where the game reads its input */
static char pending[64];
void SDL_PumpEvents(void) { extern unsigned COrCommand_Execute(char *); char now[64]; if (!pending[0]) return; strcpy(now, pending); pending[0] = 0; COrCommand_Execute(now); }
static int shot_next(void) { int i; for (i = next; i < ncmds; i++) if (cmds[i].kind == 3 && cmds[i].frame == frame) return 1; return 0; }
static void step(void)
{
	static Uint32 t0; char name[40]; FILE *f;
	while (next < ncmds && cmds[next].frame <= frame) {
		Cmd *c = &cmds[next++];
		if (c->kind == 0) buttons[c->id] = c->v; else if (c->kind == 1) axes[c->id] = c->v;
		else if (c->kind == 2) { goto_state = 1; goto_t = SDL_GetTicks(); gx = c->v; gy = c->v2; }
		else if (c->kind == 3) { MM_STATISTICS s = { sizeof s }; MmQueryStatistics(&s); snprintf(name, sizeof name, "E:\\shot%05d.raw", c->frame); f = fopen(name, "wb"); if (f) { fwrite(XVideoGetFB(), 1, 640 * 480 * 4, f); fclose(f); }
			xb_log("GAME: shot at frame %d, %u ms, %u triangles, push buffer %u KB, %u GPU errors, %u draws without texture, %u KB free", frame, (unsigned)(SDL_GetTicks() - t0), tris, high / 1024, errors, tex_unbound, (unsigned)s.AvailablePages * 4); }
		else if (c->kind == 7) { extern void xb_ac97_lock(void), xb_ac97_unlock(void); Uint32 t = SDL_GetTicks(); xb_ac97_lock(); while (SDL_GetTicks() - t < (Uint32)c->v) Sleep(5); xb_ac97_unlock(); xb_log("GAME: stalled the sound for %d ms", c->v); }
		else if (c->kind == 8) strcpy(pending, c->text);
		else if (c->kind > 4) { extern unsigned COrCommand_Execute(char *); static char w[8]; strcpy(w, c->kind == 5 ? "win" : "lose"); COrCommand_Execute(w); xb_log("GAME: %s", w); }
		else { xb_log("GAME: end at frame %d, %u GPU errors", frame, errors); Sleep(5000); }
	}
	if (goto_state) { /* into the corner first, then out by time: 480 pixels a second */
		float t = (SDL_GetTicks() - goto_t) / 1000.f;
		if (goto_state == 1) { axes[0] = axes[1] = -32767; if (t > 1.6f) { goto_state = 2; goto_t = SDL_GetTicks(); t = 0; } }
		if (goto_state == 2) { axes[0] = t < gx / 480 ? 32767 : 0; axes[1] = t < gy / 480 ? 32767 : 0; if (!axes[0] && !axes[1]) goto_state = 0; }
	}
	frame++; tris = 0; tri_left = shot_next() ? 1000000 : 0;
	t0 = SDL_GetTicks();
}
int pb_finished(void) { static int in; if (!in) { in = 1; step(); in = 0; } return 0; }
DWORD pb_get_vbl_counter(void) { return SDL_GetTicks() * 60 / 1000; }
DWORD pb_wait_for_vbl(void) { DWORD a = pb_get_vbl_counter(); while (pb_get_vbl_counter() == a) Sleep(1); return a + 1; }

static int fake_pad;
SDL_bool SDL_GameControllerGetAttached(SDL_GameController *p) { return SDL_TRUE; }
int SDL_NumJoysticks(void) { return 1; }
SDL_bool SDL_IsGameController(int i) { return SDL_TRUE; }
SDL_GameController *SDL_GameControllerOpen(int i) { return (SDL_GameController *)&fake_pad; }
void SDL_GameControllerClose(SDL_GameController *p) {}
const char *SDL_GameControllerName(SDL_GameController *p) { return "scripted controller"; }
Sint16 SDL_GameControllerGetAxis(SDL_GameController *p, SDL_GameControllerAxis a) { return axes[a]; }
Uint8 SDL_GameControllerGetButton(SDL_GameController *p, SDL_GameControllerButton b) { return buttons[b]; }
int SDL_GameControllerEventState(int s) { return 0; } int SDL_JoystickEventState(int s) { return 0; } void SDL_GameControllerUpdate(void) {}
