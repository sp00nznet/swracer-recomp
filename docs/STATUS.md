# Status

Last updated 2026-12-23.

![The Boonta Training Course and Mon Gazza at 16:9, and the results: first](img/widescreen.png)

*1280x720, raced by `--autopilot`.*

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
| **A full race** | `--autopilot`, three laps of the Boonta Training Course: 1st, 3:48.060, 1,200 truguts | `img/widescreen.png` |
| **A second track** | Mon Gazza Speedway, from the same run's menus: 39.21, 29.60 and 31.28, 1:40.08 | `img/widescreen.png` |
| Saves | after a restart the save loads, with race 1's medal and race 2 unlocked; a player can be made and removed | `img/options.png` |
| Settings | every screen opens (video, audio, joystick, mouse, keyboard, force feedback, load/save); OK keeps the video switches; a race runs with reflections, smoke and lens flares on | `img/options.png` |
| Widescreen | 1280x720 and about 21:9: more track at the sides, the HUD unstretched | `img/widescreen.png` |
| Window | on a VM's desktop: F11 to 1280x800 and back, F10 then W turns widescreen off and on in `swracer.ini`, a click opens Settings in the window and in fullscreen (the game's cursor follows the letterbox) | |
| Xbox pad | a scripted XInput on a VM's desktop: A through the menus to the grid, 0 on the speedometer with the stick and triggers at rest, RT to 300, the stick steers. Under LT the speed falls faster than coasting (190, 79, 17), but the pod met a wall then, so the brake is likely, not proven | |
| `Setup.cmd` | from a fresh clone on a test VM, with the disc's files: exit 0 in 3 minutes, all imports bound | |
| `--classic` | a 640x480 picture, 4:3, raced for 15 s | |
| Sound | the movies, the menus and the race all reach DirectSound: peaks to full scale in every 5 s of a 66 s run | `--wav` |
| Speed | no GPU (WARP): 28 to 34 frames a second in a race at 1280x720, about 37 at 640x480; 10 to 17 with every video switch on, on a slower VM | `[fps]` lines |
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

- A real GPU, or a person playing. Every run so far was scripted, on a VM.
- The other 23 tracks, Free Play, buying parts.
- Force feedback and multiplayer.
- `--ddraw`; a real Xbox pad; `Setup.cmd` with the installer (it was run from a clone).

## Known faults

- In widescreen the suns stop at the 4:3 picture's edges. The game draws them
  as 2D sprites, placed and cut in 640x480.
- F10 has no scaling filters and F12 does nothing here. The 3D is already drawn
  at the window's size, so there is no picture to scale.
- Behind another window the game pauses, as it always did.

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
7. **The suns shone through rock.** The game locks its depth buffer and looks at
   8x8 pixels where a sun should be. Nothing filled that buffer; pcrecomp's
   `d3d6` now reads the real one back.
8. **Progress was lost at the next start.** `tgfd.dat` is hidden, and Windows NT
   refuses to create a hidden file anew without the hidden attribute. The host
   asks again with it.
9. **"Not Responding" during the movies.** The game reads no messages while one
   plays, and Windows covered the window. The host reads them at each frame.

## Running it on a VM

`tools/vm.sh` copies the build to a test VM and runs it there, muted and
headless. Direct3D 11 makes no swap chain in session 0 (plain ssh), so
`DESKTOP=1` starts it from the logged-on session. The VM needs the game's
files in its `swracergame\` folder and the rebased modules in `rebased\`.
