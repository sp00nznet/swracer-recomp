# Star Wars Episode I: Racer — Static Recompilation

Static recompilation of LucasArts' **Star Wars Episode I: Racer** (May 1999,
Windows 95/98, MSVC 5, the US/Europe CD) from its shipping binaries to C,
linked into one 32-bit host on
[pcrecomp](https://github.com/sp00nznet/pcrecomp)'s `native32` runtime. Every
code module on the disc that the game runs is lifted: `SWEP1RCR.EXE`,
LucasArts' Smush movie player, Aureal's A3D 2.0 sound library and Immersion's
force-feedback library. No emulator, no patched binary.

![On the grid, off the line, banking into the pack, fourth](docs/img/race.png)

<sub>The Boonta Training Course on scripted keys: Enter through the menus, W
for thrust, Left to steer. From gpu3d's own frames (`--shot`).</sub>

## What the recomp adds

- **Direct3D 6 on Direct3D 11**: the engine's DirectDraw 4 / Direct3D 3 calls
  are drawn by pcrecomp's `gpu3d/d3d6`. No Voodoo, no wrapper, no Windows
  compatibility shim.
- **Its own window**: the 640x480 full screen stays in a resizable window,
  through pcrecomp's shared presenter. F11 or Alt+Enter gives borderless
  fullscreen, F10 a settings menu; the window's place is kept in `swracer.ini`.
- **Nothing to install**: no registry keys (a private `swracer.reg` beside
  the program holds the game's settings), no COM registration for A3D, no disc
  in the drive after setup.
- For harnesses: `--headless` (a desktop of its own), `--watchdog S`,
  `--shot S FILE.bmp`, `--wav FILE`, and an input script (`--key`, `--click`).

`--classic` draws through Windows' own DirectDraw and Direct3D (untested).

The remaster proper (higher resolutions, widescreen, an Xbox pad) is a later
round: [ROADMAP.md](ROADMAP.md).

## Getting Started

You need your own **Star Wars Episode I: Racer** CD for Windows: in a drive,
its files in a folder, or a BIN/CUE or ISO image of it. Nothing from the game
is in this repository or downloaded for you, and no generated source: the
lifted C is made on your machine into the gitignored `src/recomp/gen/`.

This needs pcrecomp's `swracer` branch until its fixes are on `main`; Setup
checks for them and says so if they are missing.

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

The game's own defaults: `W` thrust, `S` brake, Left/Right steer, Left Shift
boost, Enter to accept in the menus and to skip a movie. Options in the game
changes them.

## Status

**In game: the movies, the menus and a race run, with sound.** On scripted
keys the pod leaves the line, steers, and goes from 12th to 4th on the first
straight. A full race to the finish line has not been run. Details and
evidence: **[docs/STATUS.md](docs/STATUS.md)**.

| Module | Base | Entries | What it is |
|---|---|---|---|
| `SWEP1RCR.EXE` | `0x00400000` | 4,269 | the game |
| `Smush.dll` | `0x20000000` | 1,026 | LucasArts' movie player |
| `IFORCE2.dll` | `0x21000000` | 368 | Immersion force feedback |
| `a3dapi.dll` | `0x22000000` | 2,297 | Aureal A3D 2.0 |

7,960 entries, 0 lift errors, 0 unresolved imports. The three DLLs were all
linked at `0x10000000`, so each is relocated once, before the lift.

## Screenshots

![The opening movie, the cantina, the Boonta Training Course, the main menu](docs/img/menus.png)

## Documentation

- [docs/STATUS.md](docs/STATUS.md): what runs, with evidence; the walls so far.
- [EXISTING_EFFORTS.md](EXISTING_EFFORTS.md): other work on this game.
- [ROADMAP.md](ROADMAP.md), [CHANGELOG.md](CHANGELOG.md).
- [CONTRIBUTING.md](CONTRIBUTING.md), [NOTICE.md](NOTICE.md).

## Contributors

Star Wars Episode I: Racer by LucasArts. The host follows our Recoil recomp.

## License

MIT for this repository's own code ([LICENSE](LICENSE)). The game is
© Lucasfilm Ltd. and LucasArts Entertainment Company; none of its files, and
nothing generated from them, is in this repository ([NOTICE.md](NOTICE.md)).
