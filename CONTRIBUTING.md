# Contributing

Issues and pull requests are welcome.

- Never commit game files: nothing from `game\` or `work\`, and no lifted C
  (`src/recomp/gen/`). `.gitignore` covers them; check `git status` anyway.
- No code or data from the projects in
  [EXISTING_EFFORTS.md](EXISTING_EFFORTS.md): most are GPL or AGPL, this one
  is MIT.
- No IDA or other commercial tools; pcrecomp's own pipeline only.
- Fixes that help other recomps go to pcrecomp, not here.
- Contributions must be your own work or MIT-compatible.
- Screenshots come from `--shot`, never from the screen.

Before a pull request:

1. `py -3 run_lift.py` reports 0 lift errors.
2. `build\swracer.exe` (dry run) prints 0 unresolved.
3. The race in [docs/STATUS.md](docs/STATUS.md) still runs.
