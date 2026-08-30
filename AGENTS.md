# AGENTS.md — working on zpilot

Read [docs/design.md](docs/design.md) first. It records the player's mental model
and the invariants that keep it intact. **Most bad changes to this project are
not bugs — they are violations of that document.** If a change conflicts with
it, the change is wrong unless the human explicitly says the model has moved.
[README.md](README.md) covers the game, its controls and its save file.

---

## Build and verify

```powershell
.\dd.ps1 build debug            # or release; `build` alone builds both
.\dd.ps1 test --label headless  # the gate (--label zpilot runs the same tests)
.\dd.ps1 clean --dry-run
```

dd sets up the MSVC environment itself; do not try to source `vcvars` by hand.
Build output lands in `build/release` and `build/debug`. dd's GUI targets are
Windows-only, so Linux builds and tests through the CMake presets, into
`build/linux-debug` and `build/linux-release`:

```bash
cmake --preset linux-debug && cmake --build --preset linux-debug
ctest --preset linux-debug      # the same gate; linux-release for Release
```

`dd.ps1` and `.dd/` are the [dd](https://github.com/ZacWalk/dd) driver, vendored
unmodified with its hashes in [docs/dd-upstream.json](docs/dd-upstream.json);
never edit them. Keep zpilot's dd configuration in `dd.psd1` and the libdesktop
and libfiles pins in `CMakeLists.txt`. dd's own documentation covers its
[CLI/MCP modes](https://github.com/ZacWalk/dd/blob/main/docs/mcp.md#two-modes)
and [built-in commands](https://github.com/ZacWalk/dd/blob/main/docs/cli.md#commands).

**`.\dd.ps1 test --label headless` is the gate; run it after every change**, and
`ctest --preset linux-debug` on Linux for a change that reaches it. It runs the
unit checks — profiles, input and audio conversion, in
[tests/smoke.cpp](tests/smoke.cpp) and [tests/input.cpp](tests/input.cpp) — and
`zpilot.exe --capture-headless`, the deterministic fly-through of 1,701 frames
that `kScript`, `kTaps` and `kShots` in [src/Main.cpp](src/Main.cpp) define;
[tests/capture.ps1](tests/capture.ps1) checks every PNG is non-blank and was
taken on the screen (`Mode`) its `kShots` entry names, in a fresh
`captures/run-*/shots` under the build tree. The capture draws every frame in
the shell's offscreen window — a real native window, shown so it paints but
cloaked from the desktop and never activated, which the capture checks; on Linux
an SDL window libdesktop keeps hidden, on SDL's offscreen video driver and dummy
audio device ([design §12](docs/design.md#12-platform-and-renderer-boundary)) —
and each shot again on libdesktop's software renderer, and prints what each
costs. It takes
10–20 seconds a configuration on a desktop; a runner without a GPU is slower, so
the check allows ten minutes before calling the run hung. The gate also runs
`zpilot-agent`, libdesktop's smoke test of the game's agent session (`-mcp`,
[libdesktop's docs/agent.md](https://github.com/ZacWalk/libdesktop/blob/main/docs/agent.md)),
and `zpilot_profile` ([tests/agent_profile.py](tests/agent_profile.py)): a
`-profile:` naming no folder is refused, and a session given one flies a run to
its results, saves it there and reads it back.
`ctest --preset debug -L headless -V --no-tests=error` reruns it without
rebuilding (`release`, `linux-debug`, `linux-release`). `-capture` is the
visible variant; do not use it for unattended verification.

The capture is in three acts. The third is the only deterministic way the
results screen, `Grade`, `Profile::Submit` and the save file are ever executed:
it relaunches a planet and holds the drive so the ship leaves without the orb,
which ends the run. Do not delete it to save four seconds. The capture keeps
that save file in its fresh run's `shots/` (`Profile::UseFolder`), and its
settings in the run (`-profile:`); the check fails if the save file is missing
or if either of the player's profiles in `%APPDATA%` (on Linux
`$XDG_CONFIG_HOME`, or `~/.config`) or their settings changed.

Three traps:

- The frame check reads its shot list from `kShots`, so adding or renaming a
  shot needs no second edit — but a shot whose frame the script never reaches
  fails the check as missing.
- A key the script presses is ignored if the screen is not ready for it (the
  results screen takes none for its first half second), and the game then sits
  on the wrong screen with every frame still lit. That is what the `Mode` (and,
  after the second act's taps, the planet) on each shot catches: the capture
  exits with 100 plus the shot's index. The second act's star-map moves are
  `kTaps`, real key messages that go down and up inside one frame, so they also
  cover the shell's latch for taps shorter than a step; the input test covers
  the same `ui::key_input` path directly.
- The capture is the gameplay coverage. A frame going blank, a shot on the
  wrong screen or the run hanging is a real regression, not a flaky test.

---

## What this project is

A C++20 game for Windows and Linux, drawn in 2D in a 16-bit home computer's style, with
**no assets of any kind**: when something looks flat or repetitive, write a
better algorithm, do not add a file
([design §10](docs/design.md#10-everything-is-generated)).
`Application` is a libdesktop `ui::shell`: the shell owns the window, the fixed
60 Hz step, the keys, fullscreen and the loop (the capture's too, which steps
frame by frame through `run_steps`), and the game draws on its canvas through
libdesktop's `render::draw_context` — Direct3D 11 in the window on Windows, the
software renderer in screenshots and in the window on Linux. libdesktop also
supplies audio, which `Synth` renders on a thread of its own
(`platform::start_thread`), and libfiles the PNG encoder
([design §12](docs/design.md#12-platform-and-renderer-boundary)).

---

## Layout

| File | Responsibility |
|---|---|
| `Common.h` | Vec2/3/4, quaternions, `Rng`, value noise and `fbm`. Header only. |
| `Field.*` | Procedural planet: signed field, archetypes, validation, blueprint. |
| `Physics.*` | 2D rigid body solver. Knows about `Field`, knows nothing about the game. |
| `Geometry.*` | Everything visible, generated: the planet slice (rock, bore bands, facets, boundary, sky) built once per planet, and the made and natural figures, the ship and the orb. |
| `Renderer.*` | The 2D camera and drawing primitives over `render::draw_context`; the twelve-bit palette; PNG screenshots. |
| `Font.*` | Stroke font as bars and quads, screen space and world space; the chrome lettering. |
| `Input.*` | The game's keys, bound over the shell's `ui::key_input`. |
| `Synth.*` | Procedural audio rendered into libdesktop's audio stream. |
| `Profile.*` | Save file in the roaming application data, `%APPDATA%\zpilot\profile.dat` or `~/.config/zpilot/profile.dat`, or in the folder `-profile:` names (`ProfileSwitch`); the capture keeps its own in `shots/`, and an agent's session without a profile saves nothing (`ReadOnly`). |
| `Game.*` | Everything else: modes, flight, props, HUD, star map, and what an agent's `ui_state` says (`Describe`). `Step` simulates; `Draw` only draws. |
| `Main.cpp` | The `ui::shell` application, `-profile:`, fullscreen, F12's screenshots in the working folder, and the deterministic capture. |

Dependencies run one way: `Main` → `Game` and `Input`; `Game` → everything;
`Geometry` → `Field` and `Renderer`; `Physics` and `Profile` → `Field`; `Font` →
`Renderer`. Nothing calls back into `Game`.

---

## The things that will bite you

### `World::AddBody` can reallocate

`bodies_` is a `std::vector`. **Never hold a `Body&` across a call that might add
one** — including `LatchOrb`. Hold an index instead. Bodies are never erased, but
`RemoveBody` marks one dead and frees its slot for the next `AddBody`, so drop an
index when its body is removed: a stale one can name a newer body.

### Explosions must not recurse

Destroying a tank calls `Blast`, so `Blast` never destroys a tank: it sets the
tank's `Prop::fuse`, and `UpdateProps` does the detonating. Break that and a
chain reaction becomes unbounded recursion.

### `kGenVersion`

In [src/Field.h](src/Field.h). Bump it whenever generation or placement changes.
Saved scores refer to caverns built by a specific generator, and `Profile`
discards the file when the version moves. `Profile`'s own `kFileVersion` is
separate and tracks the *record layout*.

### The slice shares its crossings

The rock, each of the bore's bands and the boundary are cut from the same grid by
the same marching squares (`BuildTerrain`), and they meet with no seam only
because a point where the field crosses a cell edge has one name and one
position whichever cell or strip asks for it (`Grid`), and a saddle cell is
split the same way for all of them. Compute a crossing any other way and
slivers of background open along every wall.

### The slice must stay convex

`draw_polygon` cuts a concave outline into triangles every time it is drawn —
around a hundred microseconds for forty points on Direct3D — and the slice is
drawn every frame. So `TraceStrips` only ever emits convex pieces (cells joined
along a row while the union stays convex, whole-cell runs as rectangles), and
the boundary is drawn as border-only outlines, which are never triangulated.
New terrain geometry must keep to the same rules or the frame time goes.

### Big gradients are slow in software

Shots are drawn on libdesktop's software renderer, where a gradient fill costs
about 140 ns a pixel, a translucent fill about 40 and an opaque rectangle about
one: a single full-screen radial is some 190 ms. Keep large areas opaque and
flat — the nebulae are opaque bands for that reason — and cut gradients down to
where they show, as the bore's lamp pools are cut to the lamp's reach.

### `Draw` must not change the game

`Game::Draw` runs once per paint, not per step, and again for every screenshot.
It reads the state the last step left and nothing else may depend on it: the
lamps are gathered there because they are a drawing concern, and the camera
shake is rolled in `Step` because it comes from `shakeRng_`. Anything that feeds
the simulation or an `Rng` belongs in `Step`, or the capture stops being
deterministic. `GatherLights` sorts the lamps brightest first; the facets take
the first `kMaxLights` and the bore pools only the first `kBorePools`.

### Determinism

The physics runs on a fixed 1/120 step in a fixed order, and generation is a pure
function of the seed. Both are load-bearing: a planet index must always produce
the same cavern. Do not introduce iteration over unordered containers, or
anything that depends on frame rate, in either path.

### The screens are laid out in 1600x900 units

The HUD, title, star map and results multiply every size and offset by
`UiScale`, which grows with the window's height and shrinks a window too short
for the manual or too narrow for the star map's names — down to half — so that
nothing overlaps. Lay new screen text out the same way, and look at it at
800x560 as well as 1600x900.

---

## Conventions

- **British spelling** in comments and identifiers (`colour`, `centre`,
  `normalise`), matching what is already there.
- Comments say **why**, never what. If a comment restates the next line, delete
  it. Most functions need none.
- Player-facing strings are **upper case** — the stroke font has no lower case.
- Tuning constants live at the top of their file with a one-line reason. Prefer
  changing a named constant to adding a special case.
- No `printf` debugging left behind; the only console output is the capture's,
  and the reason a `-profile:` naming no folder is refused, on stderr.
  What fails out of the player's sight — a save, a screenshot, the audio — is
  logged with `core::log("zpilot", ...)`; `core::trace` is compiled out of
  Release.
- `.clang-format` is the layout: tabs, Allman braces, 120 columns.
  `.\dd.ps1 fmt` applies it to `src` and `tests` (dd formats only `include`,
  `src` and `tests`, which here is all of zpilot's C++), given clang-format on
  PATH, the only place dd looks; Visual Studio installs one in
  `VC\Tools\Llvm\x64\bin`. Hand-laid tables — the capture script, the
  archetype and sound parameters, the song — keep their layout between
  `// clang-format off` and `// clang-format on`.
- Both targets build with no warnings in Debug and Release, at MSVC's `/W4` and
  GCC's `-Wall -Wextra`, in standard C++ that both compile: `std::snprintf` and
  `std::size`, not MSVC's `sprintf_s` and `_countof`. `.clang-tidy` names the
  bug-finding and performance checks the code is kept
  clean against; a deliberate exception is a
  `// NOLINTNEXTLINE(check): reason` above its line.

---

## Reviewing your own work

Before saying you are done:

1. `.\dd.ps1 test --label headless` passes, and `ctest --preset linux-debug` on
   Linux.
2. Nothing you added is set but never read. Dead fields are this codebase's
   recurring fault — check.
3. Player-facing names are consistent. The factory is not sometimes a reactor;
   the orb is not sometimes a pod.
4. If you touched anything visual, re-read the invariants in `docs/design.md`.
5. If you could not see the result, **say so**. Frame mean/peak from the capture
   tells you a frame is not blank; it does not tell you it looks right.
