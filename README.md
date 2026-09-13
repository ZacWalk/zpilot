# zpilot

[![Build](https://github.com/ZacWalk/zpilot/actions/workflows/build.yml/badge.svg)](https://github.com/ZacWalk/zpilot/actions/workflows/build.yml)

A gravity-and-thrust cave flyer for Windows, Linux and macOS, in the spirit of
Thrust and XPilot. You fly a rocket through tunnels bored into a planet that has
been cut in half, hauling an orb on a chain that drapes, swings and whips.

![zpilot gameplay: the ship, inside its shield, descending through a cavern cut into the planet, with the flight HUD](docs/screenshot.png)

*The first planet's cavern, flown through the game's agent session.*

## The game

Gravity pulls, the rock does not move, and the only thing you spend is fuel —
for the engines that move you and the shield that pays for your mistakes.

- **Nothing counts down.** No timer; speed is worth nothing. The score is a live
  percentage of objectives banked, fuel left, shield integrity and relics found.
- **One ship per planet**, and retrying costs a single keypress.
- **35 planets in a 7×5 grid**, each a fixed seed. A row is a star system; the
  next unlocks once you clear four of seven.
- **Everything is a rigid body** — ship, orb, chain, drums, crates, boulders and
  propped shelves — so every hazard is also a tool.
- **No assets.** There are no textures, models, sprites, sound files or fonts:
  the rock, ships, props, glyphs, music and effects are all generated in code
  from a seed.
- **A 16-bit look at full resolution.** Everything is drawn in 2D in a
  twelve-bit palette: copper-banded skies and caverns, faceted rock, chrome
  lettering and crisp edges.

[docs/design.md](docs/design.md) explains why each of these holds.

## Controls

<kbd>W</kbd>/<kbd>S</kbd> drive and retro, <kbd>A</kbd>/<kbd>D</kbd> turn,
<kbd>Space</kbd> fires, <kbd>E</kbd> is the tractor beam, <kbd>Q</kbd>
overcharges the shield and <kbd>F</kbd> slows time. The arrow keys,
<kbd>Shift</kbd>, <kbd>Ctrl</kbd> and <kbd>Tab</kbd> do the same jobs (the
in-game manual shows that set), and the mouse buttons fire and tractor.

<kbd>R</kbd> restarts the planet, <kbd>P</kbd> pauses, <kbd>Esc</kbd> steps
back towards the star map, <kbd>F1</kbd> shows the manual, <kbd>F3</kbd> mutes,
<kbd>F11</kbd> toggles fullscreen and <kbd>F12</kbd> saves a screenshot,
`zpilot_<time>.png`, in the folder the game runs from.

Progress is saved in `%APPDATA%\zpilot\profile.dat` on Windows and in
`zpilot/profile.dat` under `$XDG_CONFIG_HOME` (`~/.config`) on Linux. Without
one, the game reads the `profile.dat` of a `z-pilot` folder in the same place,
leaves it untouched and saves to the `zpilot` folder; a `zpilot` profile always
takes precedence, even one that cannot be read. `zpilot -profile:<folder>`
keeps the progress and the window's settings in that folder instead.

## Building

C++23, Python 3.9+ and, for the capture check, PowerShell 7. On Windows it
requires Visual Studio with the Desktop C++ workload; `dd.ps1` locates it and
uses the CMake and Ninja that ship with it.

```powershell
.\dd.ps1 build             # both configurations
.\dd.ps1 test -L headless  # the gate, in both; -L zpilot runs the same tests
.\dd.ps1 run               # build Release, then wait for the game to exit
```

The executable is `zpilot.exe`, in `build\release` or `build\debug`. Linux
(GCC 13, CMake, Ninja and libdesktop's Linux dependencies, which
[.github/workflows/build.yml](.github/workflows/build.yml) installs) and macOS
(Xcode Command Line Tools, CMake and Ninja) build with `./dd` or CMake's presets
(`linux-release`, `linux-debug`, `macos-release`, `macos-debug`):

```bash
cmake --preset linux-release && cmake --build --preset linux-release   # or macos-release
ctest --preset linux-release      # the gate
./build/linux-release/zpilot      # play
```

The gate runs the unit checks and `--capture-headless`: the whole three-act
script - 1,701 frames, 15 reference screenshots each checked for its screen and
planet, and a save file and settings kept apart from the player's - in a native
window that never shows or takes the keyboard, on Linux SDL's offscreen video
driver and dummy audio device. Each run keeps its shots in a fresh
`build\<config>\captures\run-*\shots`; `-capture` is the visible variant. The
gate also runs `zpilot_icon`, the icon generator's `--check` on the icon the
build made, `zpilot-agent`, libdesktop's smoke test of the game's agent
session, `zpilot_profile`, which flies a session with `-profile:`, and
`zpilot_mcp`, which exercises the game's MCP flight tools.
`ctest --preset debug -L headless -V --no-tests=error` reruns it
without building (`release`, `linux-debug`, `linux-release`). Run directly, the
GUI executable has to be piped or awaited, as the capture script does.

`zpilot -mcp` serves the game's window to an agent - a test, or a model working
for you - as every libdesktop application does
([docs/mcp.md](docs/mcp.md), [libdesktop's docs/mcp.md](https://github.com/ZacWalk/libdesktop/blob/main/docs/mcp.md)):
out of sight and muted (<kbd>F3</kbd> unmutes) unless `-mcp-ui:visible` asks for
the window, with tools to list planets, launch missions, step flight physics
deterministically, and inspect cavern telemetry. A session starts from your
progress but saves none of it, unless `-profile:<folder>` gives it a record of
its own.

The build rasterises `tools\generate_icon.py` - a rocket hull, engine flame and
chained orb - into the game's icon: an ICO resource on Windows, and on Linux a
bitmap the window shows under X11 (Wayland takes an icon from a desktop
launcher, which the game does not install). No artwork is checked in, and the
script needs only Python's standard library and the vendored `tools\iconlib.py`.
`python tools\generate_icon.py --output tmp\zpilot.ico` exports it, `--check`
verifies it, and `--output tmp\icon-128.png --size 128` writes another size.

## Documentation

- [docs/design.md](docs/design.md) — what the player is meant to believe is
  happening, and the invariants the code must not break
- [docs/mcp.md](docs/mcp.md) — MCP server setup, permission tiers, and flight tools
- [AGENTS.md](AGENTS.md) — the gate, the traps and the conventions, for
  contributors and coding agents

## License

[MIT](LICENSE). The executable includes
[libdesktop](https://github.com/ZacWalk/libdesktop) and
[libfiles](https://github.com/ZacWalk/libfiles), which are licensed under the
Mozilla Public License 2.0: anyone distributing the executable must tell its
recipients where to get their source code, including any changes made to it.
`tools/iconlib.py` is vendored from libdesktop under the same licence.
