# Star Wars Episode I: Racer — Static Recompilation

Static recompilation of LucasArts' **Star Wars Episode I: Racer** (May 1999,
Windows 95/98, MSVC 5, the US/Europe CD) from its shipping binaries to C,
linked into one 32-bit host on
[pcrecomp](https://github.com/sp00nznet/pcrecomp)'s `native32` runtime. Every
code module on the disc that the game runs is lifted: `SWEP1RCR.EXE`,
LucasArts' Smush movie player, Aureal's A3D 2.0 sound library and Immersion's
force-feedback library. No emulator, no patched binary.

![The Boonta Training Course and Mon Gazza at 16:9, and the results: first](docs/img/widescreen.png)

<sub>1280x720, the view widened at the sides and the HUD unstretched. The
Boonta Training Course, its final lap, Mon Gazza Speedway, and the results of a
race the test driver won. From gpu3d's own frames (`--shot`).</sub>

## What the recomp adds

- **Direct3D 6 on Direct3D 11**: the engine's DirectDraw 4 / Direct3D 3 calls
  are drawn by pcrecomp's `gpu3d/d3d6`. No Voodoo, no wrapper, no Windows
  compatibility shim.
- **Every pixel of the window**: the 3D is drawn at the window's own size, with
  4x multisampling and anisotropic filtering. The HUD, the menus and the movies
  are 640x480 pictures, scaled sharply.
- **Real widescreen**: the game's own camera is widened, so 16:9 and 21:9 show
  more of the track at the sides. The HUD, the menus and the movies stay in the
  4:3 middle, unstretched. F10 or `--4:3` turns it off.
- **An Xbox pad, analog**: it reaches the game as a DirectInput joystick, so the
  game's own steering curve, dead zone and Joystick Settings screen apply.
- **Its own window**: F11 or Alt+Enter gives borderless fullscreen, F10 a
  settings menu; the window and the settings are kept in `swracer.ini`.
- **Saved progress on today's Windows**: the game hides its save and then writes
  it anew, which Windows NT refuses; the host lets it.
- **Nothing to install**: no registry keys (a private `swracer.reg` beside
  the program holds the game's settings), no COM registration for A3D, no disc
  in the drive after setup.
- For harnesses: `--headless` (a desktop of its own), `--watchdog S`,
  `--shot S FILE.bmp`, `--wav FILE`, `--size WxH`, an input script (`--key`,
  `--click`), and `--autopilot`, which races by steering the joystick.

`--classic` is the look of 1999: a 640x480 window, 4:3, no smoothing, the game's
own texture filters. `--ddraw` draws through Windows' own DirectDraw and
Direct3D instead (untested).

## Getting Started

You need your own **Star Wars Episode I: Racer** CD for Windows: in a drive,
its files in a folder, or a BIN/CUE or ISO image of it. Nothing from the game
is in this repository or downloaded for you, and no generated source: the
lifted C is made on your machine into the gitignored `src/recomp/gen/`.

This needs an up-to-date pcrecomp `main` (23 December 2026 or later); Setup
checks, and says so if yours is older.

### The setup script (Windows)

1. Download this repository and unzip it somewhere with 3 GB free.
2. Double-click **`Setup.cmd`**. It checks the tools (Python with pefile and
   capstone, git, Visual Studio 2022 C++), asking before it installs any,
   fetches pcrecomp beside this folder, finds the disc or asks for it
   (`-GameDir <drive, folder, .cue or .iso>`; `-Yes` answers every install
   question), copies the disc's `gnome\` to `game\`, lifts, builds, and makes
   a shortcut.
3. Play with the **`Episode I Racer`** shortcut in that folder.

### By hand

```
py -3 -m pip install --user pefile capstone
git clone https://github.com/sp00nznet/pcrecomp ..\pcrecomp
set PCRECOMP=%CD%\..\pcrecomp
py -3 tools\gamefiles.py D:\path\to\RACER.cue   (or a drive, a folder, an .iso)
py -3 tools\catalog.py       # work\rebased\, work\<module>.functions.json
py -3 run_lift.py            # src\recomp\gen\, 0 errors expected
set CMAKE_ARGS=-DPCRECOMP=%PCRECOMP%
build.cmd                    # build\swracer.exe
build\swracer.exe            # dry run: maps and binds
build\swracer.exe --run      # the game
```

### Racing

The game's own defaults: `W` thrust, `S` brake, Left/Right steer, `A`/`D` roll,
Left Shift boost, Space slide, `R` repair, Enter to accept in the menus and to
skip a movie. Settings in the game changes them.

| Pad | |
|---|---|
| Left stick | steer, nose up and down |
| RT, LT | throttle, brake (analog) |
| A, B, X, Y | thrust, brake, boost, repair; A and B accept and go back in menus |
| LB, RB, right stick | roll |
| Back, right stick pressed | look back, next camera |
| Left stick pressed | slide |
| Start, D-pad | Escape, the arrow keys |

F10 has "Edit controller.ini" to change it. Reflections, smoke and dust, and
lens flares are off until you turn them on: Settings, Video Settings.

## Status

**Two races run to the finish, with sound.** `--autopilot` won the Boonta
Training Course (3:48.06) and then Mon Gazza Speedway (1:40.08), three laps
each, and the progress was there after a restart. Every settings screen opens.
All of it was
done by script, on test machines without a graphics card: nobody has played it by
hand or listened to it yet. Details and evidence:
**[docs/STATUS.md](docs/STATUS.md)**.

| Module | Base | Entries | What it is |
|---|---|---|---|
| `SWEP1RCR.EXE` | `0x00400000` | 4,269 | the game |
| `Smush.dll` | `0x20000000` | 1,026 | LucasArts' movie player |
| `IFORCE2.dll` | `0x21000000` | 368 | Immersion force feedback |
| `a3dapi.dll` | `0x22000000` | 2,297 | Aureal A3D 2.0 |

7,960 entries, 0 lift errors, 0 unresolved imports. The three DLLs were all
linked at `0x10000000`, so each is relocated once, before the lift.

## Screenshots

![Video and joystick settings, the second race unlocked, the end of a race](docs/img/options.png)

![Choosing a vehicle, the cantina, the Boonta Training Course, the main menu](docs/img/menus.png)

## Documentation

- [docs/STATUS.md](docs/STATUS.md): what runs, with evidence; the walls so far.
- [EXISTING_EFFORTS.md](EXISTING_EFFORTS.md): other work on this game.
- [ROADMAP.md](ROADMAP.md), [CHANGELOG.md](CHANGELOG.md).
- [CONTRIBUTING.md](CONTRIBUTING.md), [NOTICE.md](NOTICE.md).

## Contributors

See [CONTRIBUTORS.md](CONTRIBUTORS.md) for who did what, and
[CONTRIBUTING.md](CONTRIBUTING.md) before you send something.

Star Wars Episode I: Racer by LucasArts. The host follows our Recoil recomp.

## License

MIT for this repository's own code ([LICENSE](LICENSE)). The game is
© Lucasfilm Ltd. and LucasArts Entertainment Company; none of its files, and
nothing generated from them, is in this repository ([NOTICE.md](NOTICE.md)).
