# Oni for the PS Vita

A native port for a PS Vita or PlayStation TV that can run homebrew (HENkaku, h-encore or the
like). It draws at the full 960x544.

It has been run through the opening of all 14 levels in the Vita3K emulator. On a real Vita,
the first version did not get past the loading screen; whether the fix for that is enough has **not
been confirmed yet**. The intro and ending movies are not played.

## Installing

1. Install `Oni.vpk` with VitaShell.
2. Copy `GameDataFolder` from a PC copy of Oni to `ux0:data/Oni/GameDataFolder` (about 610 MB).
   It is not included.
3. Start Oni. Saves, settings and `vita_log_7.txt` end up in `ux0:data/Oni`.

Nothing else is needed: no `libshacccg.suprx`, no plugins. `uma0:data/Oni`, `imc0:data/Oni` and
`ur0:data/Oni` work as well.

## Controls

| | Game | | Game |
|---|---|---|---|
| Left stick | move | L (tap) | action |
| Right stick | look | D-pad up / down | swap or pick up / drop weapon |
| Cross | jump | D-pad left / right | hypo / look mode |
| Circle | crouch | L + square | reload |
| Square | punch | L + R | alternate fire |
| Triangle | kick | L + circle | walk |
| R | fire | Start / Select | menu / objectives |

In menus: d-pad or a stick to move the highlight, cross selects, circle goes back, and L / R turn
the pages of the objectives screen. A button skips the chapter picture. "Invert Look" is on by default.

## Options

Lines in `oni_vita.cfg`, in `ux0:data/Oni`:

| | |
|---|---|
| `ONI_LOOK_SPEED=7` | how fast the right stick turns |
| `ONI_ANTIALIAS=4` | smoother edges (2 or 4), but slower |
| `ONI_NO_SOUND=1` | no sound |
| `ONI_AUTOSTART=4` | start in a level (1-4, 6, 8-14, 18, 19) instead of the menu |

## Building

With [vitasdk](https://vitasdk.org):

    cd vita
    VITASDK=/path/to/vitasdk make

`sce_sys/README.md` lists the pictures for the bubble.

## How it works

- `src/vita_gl.c`: the engine's OpenGL calls on top of sceGxm, with the interface of the PSP
  version (`../psp/src/psp_gl.h`). The engine projects everything itself; that is undone, so that
  the graphics chip can draw textures in perspective. Everything is drawn by one pair of
  shaders, which come from vitaGL and are compiled already (`shaders/README.md`, LGPL 3).
- `src/vita_filemap.c`: the level files are read into memory as a whole. The Vita has plenty.
- The menus, the texts that name buttons and the sound mixer are shared with the Xbox version, in
  `../xbox/src`; the small stand-ins for OpenGL and SDL headers with the PSP version, in
  `../psp/compat`.
- `-fno-short-enums` matters: Oni's files store enums as 32 bits, and ARM compilers make them as
  small as possible. The code is not vectorised by the compiler, because it would then expect
  more alignment than some of Oni's data has.

If the picture stands still for 20 seconds, a report goes to the log and the end of the log appears on
the screen.
`vita_log_7.txt` gets a line about speed and memory every ten seconds.
