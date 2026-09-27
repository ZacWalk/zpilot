# zpilot

[![Build](https://github.com/ZacWalk/zpilot/actions/workflows/build.yml/badge.svg)](https://github.com/ZacWalk/zpilot/actions/workflows/build.yml)

A gravity-and-thrust cave flyer in the spirit of Thrust and XPilot. Fly through cutaway caverns, latch onto an orb and
haul it back to the surface on a swinging chain. The caves, graphics and audio are generated in code.

![zpilot gameplay showing the ship, flight HUD and faceted walls inside the first planet's cavern](docs/screenshot.png)

## Playing

Press **Enter** for the star map. There are **35 planets** across five star systems; clear any four in the current
system to unlock the next. There is no timer: your score rewards objectives, fuel left, hull left and hidden
relics. The shield pushes you off whatever is solid and recharges from fuel. Come in too fast, or with it drained, and
the hull pays; nothing repairs it, and at zero the ship is lost.

<kbd>W</kbd>/<kbd>S</kbd> drive and retro, <kbd>A</kbd>/<kbd>D</kbd> turn, <kbd>Space</kbd> fires, <kbd>E</kbd> or
<kbd>Shift</kbd> is the tractor beam and <kbd>F</kbd> or <kbd>Tab</kbd> slows time. The shield needs no key.
The arrow keys also fly the ship; the left mouse button fires and the right works the tractor.

<kbd>R</kbd> retries at once and <kbd>P</kbd> pauses. <kbd>Esc</kbd> steps back a screen at a time: from flight to
paused, then to the star map, the title and out. A flight you leave in the air is abandoned and counts for nothing; a lost
ship counts, however you leave it. <kbd>F1</kbd> opens the flight manual, <kbd>F3</kbd> mutes,
<kbd>F11</kbd> toggles full screen and <kbd>F12</kbd> saves a PNG in the working directory.

## Building

zpilot uses libdesktop and libfiles. A clone on its own downloads the commits pinned in
[cmake/dd-dependencies.json](cmake/dd-dependencies.json); checkouts beside it at `../libdesktop` and `../libfiles` are
built instead where they exist.

Requires a C17 toolchain, CMake 3.21+, Ninja and Python 3.9+; the capture test also needs PowerShell 7. On Windows,
install Visual Studio's Desktop development with C++ workload; the Linux packages are listed in the
[CI workflow](.github/workflows/build.yml).

```powershell
.\dd.ps1 run
.\dd.ps1 test -L headless
```

On Linux and macOS use `./dd run` and `./dd test -L headless`. zpilot renders on the CPU by default; pass `-gpu` to
`run` for automatic GPU selection, or `-cpu` for software.

## Saves and agent mode

Progress is saved in `zpilot/profile.dat` under `%APPDATA%` on Windows, `$XDG_CONFIG_HOME` (`~/.config` by default)
on Linux, or `~/Library/Preferences` on macOS. Where that file is absent, the game reads `z-pilot/profile.dat` from the
same place, and never writes it. Use `-profile:<folder>` to keep progress and window settings in a folder of your own.

`zpilot -mcp` opens a libdesktop agent session, out of sight, for flight a fixed number of steps at a time, telemetry
and screenshots. It reads your progress but never writes it; given `-profile:<folder>`, it keeps a record of its own
in that folder instead.

- [How the game works](docs/design.md)
- [Agent mode: setup and tools](docs/mcp.md)
- [Working on zpilot](AGENTS.md)

## License

[MIT](LICENSE). The executable includes [libdesktop](https://github.com/ZacWalk/libdesktop) and
[libfiles](https://github.com/ZacWalk/libfiles), which are licensed under the Mozilla Public License 2.0: anyone
distributing the executable must tell its recipients where to get their source code, including any changes made to
it. `tools/iconlib.py` is vendored from libdesktop under the same licence.
