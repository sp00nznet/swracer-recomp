# Changelog

All notable changes to this project. Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/);
versions follow [SemVer](https://semver.org/).

## [Unreleased]

### Added
- `SWEP1RCR.EXE`, `Smush.dll`, `IFORCE2.dll` and `a3dapi.dll` lifted whole
  (7,960 entries, 0 errors) and run on pcrecomp's `native32`.
- The movies, the menus and a race: thrust and steering on scripted keys.
- Direct3D 6 on Direct3D 11 (pcrecomp `gpu3d/d3d6`), in a resizable window
  (pcrecomp's presenter: F10, F11).
- Sound: A3D 2.0 from the lifted `a3dapi.dll`, with no COM registration.
- The CD check answered from the player's own copy of the disc's files.
- `Setup.cmd`; `tools/gamefiles.py` reads a drive, a folder, a BIN/CUE or an ISO.
- `--headless`, `--shot`, `--wav`, `--key`, `--click`, `--watchdog`, `--peek`.
