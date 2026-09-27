# zpilot

zpilot is a C17 gravity-and-thrust cave flyer for Windows, Linux and macOS. It uses libdesktop and libfiles' PNG
codec. Its names take the prefix `zp_`; [dd's docs](../dd/README.md) hold the shared rules.

## Commands

Run from the repository root. On Linux and macOS use `./dd` for the wrapper commands.

| Task | Command |
| --- | --- |
| Build Debug and Release | `.\dd.ps1 build` (`debug` or `release` for one) |
| Test, headless: the gate | `.\dd.ps1 test -L headless` (or `.\dd.ps1 test-debug -L headless` / `.\dd.ps1 test-release -L headless`) |
| Rerun without building | `ctest --preset debug -L headless` (see `CMakePresets.json` for other presets) |
| One CTest suite | `ctest --preset debug -R '^zpilot-input$'` |
| One runner case | `.\build\debug\zpilot_tests.exe input.held_key_presses_once` |
| One runner suite | `.\build\debug\zpilot_tests.exe "input.*"` (`--list` prints cases) |
| Scripted capture only | `ctest --preset release -R '^zpilot_capture$'` |
| Sanitizers | `.\dd.ps1 asan -L headless` (ASan, plus fatal UBSan with GCC) |
| Format | `.\dd.ps1 fmt` (clang-format over `src` and `tests`) |
| Play | `.\dd.ps1 run` (draws on the CPU; `-gpu` opts into automatic GPU selection) |
| Agent session | `.\build\release\zpilot.exe -mcp` ([setup and tiers](docs/mcp.md)) |
| Remove the build folders | `.\dd.ps1 clean` (`build\debug`, `build\release` and `build\asan`) |
| Load MSVC in the current shell | `.\dd.ps1 env` |

[Build prerequisites](README.md#building): configure needs Python 3.9+, and capture needs PowerShell 7.
`DD_SIBLINGS`, on by default, builds the sibling libdesktop and libfiles; a clone without them, such
as CI's, builds the pins.

## Layout

- `src/app.c` owns the one canvas, fixed-step loop, agent tables (`kTools`, `kTopics`) and capture script
  (`kScript`, `kTaps`, `kShots`); `src/game.c` advances state and `src/game_draw.c` draws it.
- `zpilot_tests` links the game without the app entry; the capture and agent tests start the app.
  See [the parts](docs/design.md#the-parts) for the source map and [agent tests](docs/mcp.md#testing) for their scope.

## Rules

- **Memory:** use the [app-owned arenas](docs/design.md#data), with no per-frame heap allocation; `alloc-sites`
  checks `src` and `tests`.
- **Bodies by index:** do not keep a `zp_body*` across an add or remove; [lists move and slots are reused](docs/design.md#data).
- **No recursive blasts:** light the tank's fuse; [`update_props` detonates it](docs/design.md#the-world-is-simulated).
- **Damage:** the field pushes in `repel` and the hull is hurt only through `hull_hit`; a new solid body needs both
  ([the rule](docs/design.md#fuel-is-the-only-clock)).
- **Generator version:** after approval, bump `ZP_GEN_VERSION` for generation or placement changes; this discards
  saved scores and is separate from `ZP_PROFILE_FILE_VERSION`, the [record layout](docs/design.md#the-record).
- **Drawing:** keep simulation mutations and RNG draws in `zp_game_step` (including `shake_rng`), not in `zp_game_draw`.
- **Determinism:** keep the [fixed step](docs/design.md#the-step-the-keys-and-the-frame), seeded generation and
  `/fp:precise`; take one RNG draw per statement (`make_name`), never order by pointer, clock or frame rate.
- **Convex slice:** preserve `trace_strips`' convex pieces and [shared grid crossings](docs/design.md#one-grid-two-materials).
- **Layout:** size the HUD, title, star map and results in 1600x900 units times `ui_scale` (`src/game_draw.c`).
- **Fenced OS code:** only the [OS and placement backends](docs/design.md#the-parts) select system-specific behaviour.
- **Output:** reserve app console diagnostics for capture and `-profile:` refusals; use `log_line` (`src/app.c`) otherwise.
- **Text:** use upper case for text drawn by `src/font.c`, "factory" and "orb" in player-facing text,
  and British spelling in comments.
- **Synth thread:** shared fields stay under `lock`; `stop` and `audio_failed` are atomic ([synth hand-off](docs/design.md#threads)).
- **Agent tools:** update `kTools` and `kTopics` with [the tool docs](docs/mcp.md#application-tools).
- **Capture:** `tests/capture.ps1` reads `kShots`; the script must reach each shot's frame, screen and planet.

## Boundaries

- **Always:** run the headless gate after a change; read the [design invariants](docs/design.md#invariants)
  before changing the look or play.
- **Ask first:** before changing an invariant, `ZP_GEN_VERSION`, the record format, `cmake/dd-dependencies.json` pins
  or `dd.h` in the sibling checkout; never edit the vendored `include/dd.h`.
- **Never:** add a game asset (texture, model, sprite, sound or font); generate it in code.
- **Never:** touch the player's record or settings in a test; give the app a private `-profile:<folder>`.
- **Never:** run visible `-capture` unattended; `zpilot_capture` uses `--capture-headless`.
- **Never:** remove the capture's third act (results, grade and real save) or dismiss blanks, wrong screens or hangs
  as flaky; use a focused CTest `-R` filter for a quicker loop.

## Before finishing

1. Build warning-free: `.\dd.ps1 build`.
2. Run the focused cases, then `.\dd.ps1 test -L headless`; for Linux code builds, run `./dd test-debug` there.
   Then the sanitizers, which CI does not run: `.\dd.ps1 asan -L headless`, and
   `./dd asan -L headless` on Linux or in WSL.
3. Format with `.\dd.ps1 fmt`; use the [shared format rules](../dd/docs/build.md#formatting) for hand-laid tables.
4. For look or flow, check `zpilot_capture` (15 lit shots on the named screens); for agent tools, check
   `zpilot-agent` and `zpilot_mcp`.
5. Report commands, failures and unchecked platforms; say if capture results were not visually inspected.

## Documents

| Read | When |
| --- | --- |
| [docs/design.md](docs/design.md) | before changing the game, its look, or how the parts fit together |
| [docs/mcp.md](docs/mcp.md) | before changing an agent tool or topic |
| [README.md](README.md) | for the controls, the command line and the save file |
| [../dd/docs/apps.md](../dd/docs/apps.md) | before changing the window, the view, the step or agent mode |
| [../dd/docs/memory.md](../dd/docs/memory.md) | before allocating |
| [../dd/docs/threads.md](../dd/docs/threads.md) | before changing what the synthesiser's thread shares |
| [../dd/docs/testing.md](../dd/docs/testing.md) | before adding a test |
| [../dd/docs/build.md](../dd/docs/build.md) | before changing CMake, the presets or the pins |
| [../dd/docs/c.md](../dd/docs/c.md) | for the C rules |
| [../libdesktop/docs/mcp.md](../libdesktop/docs/mcp.md) | for the agent session and its generic tools |
