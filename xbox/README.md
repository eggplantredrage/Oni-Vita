# Oni for the original Xbox

A port of Oni-Linux to the original Xbox (64 MB retail consoles), built with
the open source [nxdk](https://github.com/XboxDev/nxdk). It contains no game
data: you need the `GameDataFolder` of the **PC retail version**. Data from the
Mac version does not work, because its sounds are stored differently.

**Status: experimental.** It runs on a real console. All 14 levels load and run
on the fake kernel described under "Tests", within 64 MB.

## Build

    ./setup.sh                                  # fetches nxdk into xbox/nxdk
    make -j4                                    # makes bin/default.xbe
    make iso DATA=/path/to/GameDataFolder       # makes oni.iso, for xemu

The packages you need are listed at the top of `setup.sh`. To use an nxdk you
already have, set `NXDK_DIR` and put `$NXDK_DIR/bin` in `PATH`.

## Install

* **xemu**: load `oni.iso` as the disc.
* **Modded console**: copy these to one folder, for example `E:\Games\Oni`:

      default.xbe
      GameDataFolder\
      oni_xbox.cfg        (optional)

Saves and the log go to `E:\UDATA\4f4e4958`.

## Controls

| Pad | Game | | Pad | Game |
|---|---|---|---|---|
| Left stick | move | | White | action |
| Right stick | aim | | Black | reload |
| A | jump | | D-pad up / down | swap / drop weapon |
| B | crouch | | D-pad left / right | hypo / look mode |
| X | punch | | L3 | walk |
| Y | kick | | R3 | third fire |
| RT / LT | fire / alternate fire | | Start / Back | menu / objectives |

Menus have no pointer. The D-pad or either stick moves a highlight, A selects
and B goes back. Left and right change a slider or a choice, up and down move
through a list, and LT / RT turn the pages of the objectives screen (Back).

The game's own texts name these buttons instead of keys and the mouse. The table
is in `src/xb_prompt.c`; change it together with the mapping in `src/xb_input.c`.
The highlight is in `src/xb_menu.c`.

## Options

`oni_xbox.cfg` has one `KEY=VALUE` per line:

| Key | Default | Meaning |
|---|---|---|
| `ONI_RAW_CACHE_MB` | 8 | memory for paging `.raw` files; lower it if memory runs out |
| `ONI_LOOK_SPEED` | 7 | right stick speed |
| `ONI_NO_SOUND` | off | `1` turns sound off |
| `ONI_AUTOSTART` | off | a level number (1-4, 6, 8-14, 18, 19) to start in, instead of the menu |
| `ONI_DIAG_VERBOSE` | off | `1` logs much more, which slows the game down |

## When it goes wrong

* A crash shows a screen with registers and callers. Look the
  addresses up in the `oni.map` of the same build.
* `E:\UDATA\4f4e4958\xbox_log.txt` holds the log.

## How it fits in 64 MB

* `.raw` files are not loaded. Their address range is reserved, and a page
  fault handler reads 16 KB blocks on demand (`src/xb_vm.c`).
* The engine's memory pools commit pages only as they grow.
* Textures stay in 16-bit or DXT1 form and are uploaded as they are, with a
  14 MB limit. The least recently used go first.

## Sound

`src/xb_ac97.c` drives the sound chip directly. nxdk's driver, which SDL uses,
goes silent for good after the game has been late with new data a few times.

## Known limits

* 640x480 only. Movies and network play are not supported.
* Environment maps use the engine's two-pass path.
* Screenshots taken by the game come out black.

## Layout

`src/` platform code, `compat/` headers that stand in for Linux and SDL ones,
`pbgl/` a modified copy of pbGL (changes listed in its README), `tests/` tests.
Engine changes outside this folder are inside `#if ONI_XBOX`, except two:

* `gl_utility.c`: the texture sort read the wrong pointer, so textures were
  purged in random order on every platform.
* `BFW_TM_Game.c`: 32-bit builds of any platform misread every object with a raw
  data field and crashed in level 0. 64-bit builds use other code.

## Tests

`tests/run.sh` runs on a Linux PC. `tests/hle/run.sh` runs the real Xbox program
as a Linux process on a small fake kernel with the memory of a retail console:

    tests/hle/run.sh game_stub /folder/with/GameDataFolder /tmp/work

`game_stub.c` plays the game with a scripted controller (`work/root/E/script.txt`)
and `softgpu.h` decodes and draws the GPU commands, so it can take screenshots.
It does not measure speed, and it does not replace a test on real hardware.
