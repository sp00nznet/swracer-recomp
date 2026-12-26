# Changelog

All notable changes to this project. Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/);
versions follow [SemVer](https://semver.org/).

## [0.1.0] - 2026-12-25

### Added
- `launcher/launcher.json` for the recomp launcher; Setup offers to install git.
- Widescreen (Hor+): the game's camera frustum is widened to the window's shape;
  the HUD, menus and movies stay 4:3. F10 "Widescreen", `--4:3`.
- An Xbox pad as the game's DirectInput joystick, analog, through
  `controller.ini`.
- The first window is 16:9.
- `--autopilot` (races through that joystick), `--size WxH`, the frame rate in
  the log every 10 s.
- `--classic`: a 640x480 window, 4:3, the game's own filters. What it did before
  (Windows' own DirectDraw) is `--ddraw`.
- `SWEP1RCR.EXE`, `Smush.dll`, `IFORCE2.dll` and `a3dapi.dll` lifted whole
  (7,960 entries, 0 errors) and run on pcrecomp's `native32`.
- The movies, the menus and a race: thrust and steering on scripted keys.
- Direct3D 6 on Direct3D 11 (pcrecomp `gpu3d/d3d6`), in a resizable window
  (pcrecomp's presenter: F10, F11).
- Sound: A3D 2.0 from the lifted `a3dapi.dll`, with no COM registration.
- The CD check answered from the player's own copy of the disc's files.
- `Setup.cmd`; `tools/gamefiles.py` reads a drive, a folder, a BIN/CUE or an ISO.
- `--headless`, `--shot`, `--wav`, `--key`, `--click`, `--watchdog`, `--peek`.

### Fixed
- A player's progress was lost at the next start: the game could not write its
  hidden `tgfd.dat` again.
- The suns shone through rock: the game tests them against its depth buffer,
  which was empty.
- The menus' cursor was at the screen's place, not the window's.
- Windows called the window "Not Responding" during the movies.
- The game kept a core busy while paused behind another window.

