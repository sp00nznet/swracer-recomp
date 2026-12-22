# Status

Last updated 2026-12-22.

![On the grid, off the line, banking into the pack, fourth](img/race.png)

*The Boonta Training Course: 0, 126, 294 and 351 on the speedometer; W held,
Left tapped twice. Frames from gpu3d (`--shot`), not the screen.*

## What runs

| Step | State | Evidence |
|---|---|---|
| Rebase + catalog + lift | 4 modules, 7,960 entries (4,585 bodies, 3,375 alias stubs), 0 errors; unimplemented: `fnstenv`/`fldenv` 2+2 in a3dapi | `run_lift.py` |
| Build | netlab farm, `--slot swracer`, clang-cl `/O1`, about 25 s | `build-farm-swracer/swracer.exe` |
| Binding | 0 unresolved imports in all 4 modules | `[bind]` lines |
| CD check | passes against the copied disc folder | |
| Movies | the LucasArts logo and the intro, decoded by the lifted Smush.dll at full speed, with sound | `img/menus.png` |
| Menus | player, cantina, tournament, vehicle, Main Menu, all by Enter | `img/menus.png` |
| **Racing** | thrust takes the pod from 0 to 351, Left banks it through the pack from 12th to 4th; it hits the wall where the track turns, as nobody steers there | `img/race.png` |
| Sound | the movies, the menus and the race all reach DirectSound: peaks to full scale in every 5 s of a 66 s run | `--wav` |
| Speed | about 37 frames a second in the race on a VM with no GPU (WARP) | `[shot] ... frames` |
| `--headless` | the whole run above, on a desktop that is never shown | |

The run (66 s; Enter through the menus, then W, with two taps of Left):

```
build\swracer.exe --run --headless --watchdog 66 --wav race.wav ^
    --key 0x1C@9+200 --key 0x1C@12+200 --key 0x1C@15+200 --key 0x1C@19+200 ^
    --key 0x1C@23+200 --key 0x1C@27+200 --key 0x1C@31+200 --key 0x1C@35+200 ^
    --key 0x1C@39+200 --key 0x1C@43+200 --key 0x1C@47+200 ^
    --key 0x11@48+17000 --key 0xCB@50+800 --key 0xCB@52+500 ^
    --shot 46 grid.bmp --shot 49 line.bmp --shot 51 bank.bmp --shot 53 fourth.bmp
```

## Not tested

- A race to its finish line; any track but the Boonta Training Course.
- A real GPU, or a person playing. Every run so far was scripted, on a test VM.
- `Setup.cmd` end to end. `tools/gamefiles.py` was checked: a BIN/CUE gives
  the same files as the disc.
- `--classic`; F10 and F11 in this game; saved games; the options screens.
- Joystick, force feedback, multiplayer.

## Walls so far

1. **The CD check writes to the CD.** It opens `wheel.map` on the disc for
   writing and takes success for a hard disk ("BAD INSTALL"). The host refuses
   writes to the disc folder by its absolute path, as a CD would. It also
   wants a CD-ROM drive type, the disc's label, and `PlanetG.znm` at its size.
2. **A switch's jump table read as code.** A false pointer into the table
   before `0x00401340` hid that callback. Fixed in pcrecomp's `disasm32`.
3. **No sound without an installer.** The engine asks COM for A3D 2.0, which
   the installer registered. The host makes the class from the lifted
   `a3dapi.dll`.
4. **Smush leaves its timer callbacks with `longjmp`**, from a CRT linked into
   the DLL. pcrecomp's `drive32` now knows that pair by its code.
5. **The movies stood still.** Smush waits for its timer thread in a loop, and
   pcrecomp's machine lock went back to the loop every time. The lock now
   takes turns, and this build yields every 256 loop turns
   (`RECOMP_YIELD_EVERY`).
6. **"No 3D Hardware Found" when headless.** With no display driver behind the
   desktop, DirectDraw reports no 3D. pcrecomp's `d3d6` reports its own.

## Running it on a VM

`tools/vm.sh` copies the build to a test VM and runs it there, muted and
headless. Direct3D 11 makes no swap chain in session 0 (plain ssh), so
`DESKTOP=1` starts it from the logged-on session. The VM needs the game's
files in its `swracergame\` folder and the rebased modules in `rebased\`.
