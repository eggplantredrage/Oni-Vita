# Oni for the PSP

A native port for the PSP-2000, 3000, Go and Street with custom firmware. The
PSP-1000 has too little memory: the largest level needs about 44 MB, and that
model has 24 MB for programs.

It has been tested on real PSP hardware, and through the opening of all 14 levels
in the PPSSPP emulator. The intro and ending movies are not played.

## Installing

1. Make a folder `PSP/GAME/Oni` on the Memory Stick and put `EBOOT.PBP` in it.
2. Copy `GameDataFolder` from a PC copy of Oni next to it (about 610 MB). It is
   not included.
3. Start Oni from the Game menu. Saves, settings and `psp_log.txt` end up in the
   same folder.

If it says that there is not enough memory, look for a setting in the custom
firmware that gives homebrew the extra memory ("high memory", "force extra
memory").

## Controls

| | Game | | Game |
|---|---|---|---|
| Analog nub | move; left and right also turn the camera | L (tap) | action |
| D-pad | look | L + up / down | swap or pick up / drop weapon |
| Cross | jump | L + left / right | hypo / look mode |
| Circle | crouch | L + square | reload |
| Square | punch | L + R | alternate fire |
| Triangle | kick | L + circle | walk |
| R | fire | Start / Select | menu / objectives |

In menus: d-pad or nub to move the highlight, cross selects, circle goes back, and
L / R turn the pages of the objectives screen. "Invert Look" is on by default.

## Options

Lines in `oni_psp.cfg`, next to `EBOOT.PBP`:

| | |
|---|---|
| `ONI_LOOK_SPEED=5` | how fast the d-pad turns |
| `ONI_NUB_TURN=35` | how much the nub turns the camera, in percent of the d-pad; 0 is off |
| `ONI_NO_SOUND=1` | no sound |
| `ONI_AUTOSTART=4` | start in a level (1-4, 6, 8-14, 18, 19) instead of the menu |

## Building

With a [pspdev](https://github.com/pspdev/pspdev) toolchain:

    cd psp
    PSPDEV=/path/to/pspdev make

## How it works

- `src/psp_raw.c`: the engine maps `level*.raw` (up to 37 MB) into memory. The PSP
  cannot load memory on demand, so a mapping is only a range of addresses, and the
  few places that use the data fetch it: textures when they are uploaded, sounds
  block by block, and the key frames of animations through a cache.
- `src/psp_gl.c`: the engine's OpenGL calls on top of sceGu. The engine projects
  everything itself; that is undone, so that the graphics chip can draw textures in
  perspective. One frame is built while the one before it is drawn.
- `compat/psp_math.h`: turns every `double` in the engine into a `float`. The PSP
  has no hardware for doubles.
- The menus, the texts that name buttons and the sound mixer are shared with the
  Xbox version, in `../xbox/src`.
- Structures in byte buffers need `UUmAlign4`: the PSP crashes on misaligned
  access, although PPSSPP's fast modes do not.

`psp_log.txt` gets a line about speed and memory every ten seconds.
