# zpilot design

zpilot is a gravity-and-thrust cave flyer: one ship, one cavern a planet, an orb to haul out of it on a rope, and
fuel as the only clock. It is a C17 application on libdesktop, with libfiles for PNG alone, and it follows dd's
[applications](../../dd/docs/apps.md), [memory](../../dd/docs/memory.md), [threads](../../dd/docs/threads.md) and
[testing](../../dd/docs/testing.md) documents. Most of what follows records what the player believes is happening
while they play, and the rules the code keeps so that belief holds: a change that breaks one is wrong, not the
document.

## The parts

| Part | Files | What it does |
| --- | --- | --- |
| The application | `src/app.c` | The window and its one view, the loop's step, keys and pointer, feeding the synthesiser, screenshots, the capture, the agent's tools, and `main` |
| The game | `src/game.c`, `src/game.h` | One `zp_game`: the screens, the fixed step, the flight, hazards and props, the rope, the score, the camera and the sound cues |
| The picture | `src/game_draw.c` | `zp_game_draw`: the world, the dark, the effects, the HUD, the title, the star map and the results |
| The generator | `src/field.c`, `src/field.h` | A planet's spec and name, its signed field, carving, repair, the blueprint, the props and the star map's cards; `zp_list` |
| The terrain | `src/terrain.c`, `src/terrain.h` | The sky, the skirt, the cut face, the bore, the lamps' pools and the boundary, built once a planet |
| The solver | `src/physics.c`, `src/physics.h` | Circles and convex polygons against each other and the field, breakable joints, blasts |
| The figures | `src/figures.c`, `src/figures.h` | Every made and natural shape on the play plane, the ship and the orb, drawn in code |
| The renderer | `src/renderer.c`, `src/renderer.h` | The camera, the palette snap and the primitives, recorded into libdesktop's draw list |
| The font | `src/font.c`, `src/font.h` | A stroke font: line segments drawn as quads over a hard drop shadow |
| The synthesiser | `src/synth.c`, `src/synth.h`, `src/audio.h` | Music and effects, rendered on a thread of its own into libdesktop's audio stream |
| The keys | `src/input.c`, `src/input.h` | What is held, and the presses since the last step, per key code |
| The record | `src/profile.c`, `src/profile.h`, `src/files.c`, `src/files.h` | The pilot record on disk, its lock, and atomic publication |
| The writer | `src/writer.c`, `src/writer.h` | Serial record saves and PNG writes, with results posted back to the field's view |
| The system | `src/os.h`, `src/os_win.c`, `src/os_posix.c`, `src/placement.h`, `src/placement.c`, `src/placement_win.c`, `src/placement_posix.c`, `src/args.c`, `src/args.h` | The file lock, the window's placement and the command line |
| Shared | `src/common.h` | The small types and maths the other parts use |
| The tests | `tests/` | The game's tests (`zpilot_tests`) and the application's: the capture, the record and the agent session |
| The icon | `tools/generate_icon.py`, `tools/iconlib.py` | The icon, drawn from vector instructions as the build is configured |

`game.h` is included directly by `app.c`, `game.c`, `game_draw.c`, `writer.h` and `tests/simulation_tests.c`.
`writer.c` alone includes libfiles' encoder. `input.h`, `audio.h`, `files.h`, `args.h` and `common.h` include only C
headers. `ZPILOT_GAME_SOURCES` is everything but the entry, `app.c`, so `zpilot_tests` links the game itself. The system's
code is fenced into `os_win.c` and `placement_win.c` for Windows and `os_posix.c` and `placement_posix.c` for the
rest, and CMake builds the pair for the system
([fenced files](../../dd/docs/c.md#the-operating-system-and-fenced-files)).

## Data

The application's state is one static `app` in `app.c`: the allocator every part draws on (`app.alloc`,
[the allocator](../../dd/docs/memory.md#the-allocator)), the one `zp_game`, the `zp_synth`, the keys, the writer and
the shots' arena. The game holds no pointer back to the application: it reads the keys through the pointer
`zp_game_init` is given, and hands back its sound cues and its fullscreen and screenshot requests through
`zp_game_take_audio_events` and the take-request calls.

| Arena | Made in | Chunks of | Holds | Lifetime |
| --- | --- | --- | --- | --- |
| `level` | `zp_game_init` | 16 MiB | The planet's field, terrain and world, and its lists of props, relics, turrets, mines, drones, wells and fuel cells | Restored at every `start_planet` to `level_mark`, the mark of the empty arena |
| `scratch` | `zp_game_init` | 16 MiB | Generation's and the terrain build's working memory | Marked and restored around each use |
| `frame` | `zp_game_init` | 4 MiB | The points of the shapes one picture records | Marked and restored around each `zp_game_draw` |
| `shots` | `main` | 8 MiB | Draw lists and raster scratch; also the scripted capture's pixels and PNG | Marked and restored around each `draw_picture` and `save_frame`, on the loop thread |
| `encode` | `zp_writer_start` | 4 MiB | A player screenshot's PNG | Used only on the writer strand, restored after each `zp_png_publish` and freed after the strand stops |

These [arenas](../../dd/docs/memory.md#arenas-scratch) grow in chunks from `app.alloc`. `zp_game_init`
reserves the first chunk of `scratch` and `frame`, so the marks taken in them keep it across restores, and fails,
freeing what it made, when the allocator refuses. The star map's cards are built once, at start, in `level` and
`scratch`, both restored after each card.

Fixed pools in `zp_game` hold what comes and goes many times a second: 1024 bullets, 13000 particles, 1800 debris
shards and 128 sound cues. A full pool drops what is added. The lamps (256) are gathered afresh for each picture, in
the draw's own storage rather than the game's, and the brightest eight of them light it.

A `zp_list` grows in the level arena, to eight records and then double. Its records are reached by index, and a
pointer to one lasts only until the next push; `zp_list_push` traps where the arena refuses. The solver keeps its
bodies and joints in the level arena too and reuses a freed slot, so a body is named by its index and checked with
`zp_world_valid`: in range, and alive.

The fifteen figures are built once by `zp_game_init` into fixed storage in `zp_game`; the ship and the orb are drawn
by code of their own. The star map's cards (`thumbs`, 32x20 a planet) come from `zp_field_generate_coarse`: the same
seed, carving and repair as the planet, on 3-unit cells against 2, without props, rastered by
`zp_field_raster_thumb`, which crops the sky so the card is the cavern.

### The record

The pilot record is `profile.dat`: a header of four little-endian 32-bit words (`ZP_PROFILE_MAGIC`, the file's
version, `ZP_GEN_VERSION` and the planet count), then one 12-byte row a planet: attempted, completed, medal, relics,
best score, three zero bytes, and the attempts as a little-endian 32-bit count.

It lives in the folder `-profile:<folder>` names, or else in `zpilot` under the roaming application data (under the
run's own folder in a test). With no folder named and no `zpilot/profile.dat`, the record is read from
`z-pilot/profile.dat` beside it; it is written under `zpilot` alone.

`load_profile` keeps what can be trusted. An absent, short or mismatched file is an empty record, so a header for
another generator discards the scores, which belong to other caverns; a file that cannot be read is a failure; and
every value is clamped to its range rather than show a card at 255%.

`finish_run` counts the attempt in the game's in-memory record. On the writer strand, `zp_profile_submit` locks
`profile.dat.lock` beside the disk record (`profile_lock`: a stable sidecar, never unlinked, rather than the
record that publication replaces), reloads the record, and counts the attempt through `zp_profile_apply`, keeping
the best score and relic count. `zp_file_publish` writes beside the target and renames over it before the lock is
released, so a crash mid-save cannot damage the old record and concurrent writers do not lose each other's attempts.
If locking, reloading or publishing fails, the attempt still counts in memory but is not written. A reported failure
for the current attempt shows PILOT RECORD NOT SAVED. A failed attempt stays counted in memory after that: the game
keeps the attempts whose saves failed apart (`unsaved`) and counts them into every record a later save reads back
(`zp_game_record_saved`, `zp_profile_absorb`), so a later save that succeeds does not drop them. The game never writes
them itself; the disk holds what its saves wrote.

An agent session without `-profile:` reads the player's record and saves nothing to it (`zp_profile_read_only`):
its attempts apply in memory alone. A capture keeps its record in its own `shots` folder.

The window's placement is the one setting zpilot keeps through libdesktop's settings, in the platform's own form:
the Windows placement's bytes, or the client area's position and size in points elsewhere (`zp_placement_read`,
`zp_placement_save`). It is saved when the view closes, and only for a window the player sees: never for a capture,
nor for an agent's window out of sight.

## Threads

The loop thread owns the game and the field's view. It loads the initial record, runs the 60 Hz step and agent tools,
paints the window and rasterises screenshots. While the window is minimised a step samples the keys and silences
the engine and the beam, and the game does not advance.

The writer runs on one [background strand](../../dd/docs/threads.md#where-work-runs) in its own one-thread `sys` pool.
`take_record` queues the attempt by value; `take_screenshot` passes ownership of a single `zp_picture` allocation
holding the path and pixels. The writer reloads and saves records and encodes and publishes player PNGs in queue order.
Only the loop enqueues work: at most 16 jobs wait, and at most two pictures wait or are being written. If enqueueing
fails, the loop reports the failure immediately and `zp_writer_shot` frees a refused picture.

The writer [posts results](../../dd/docs/threads.md#posting) back to the field's view without mutating the game.
It sends a block with the reloaded record when possible, otherwise a copied save note; screenshots return a copied
success or failure note. A refused block is freed by the writer before it falls back to a note. `heard_posted` applies
results only while the game is ready and the view generation matches; `zp_game_record_saved` takes the attempt each
result is for, so an older one changes nothing but its failed save, which is still kept. At shutdown `app_stop` drains
the writer, waiting until every accepted job has run, before resetting the record target and freeing the game.

The synthesiser's thread (`thread_main`) renders blocks of 512 stereo frames at 44.1 kHz into libdesktop's audio
stream. It waits while the stream has no room, and keeps a rendered block until the stream takes it, so the music's
clock advances only with what plays. A refusal while the stream reports room is a broken endpoint: the thread stops
the stream, sets `audio_failed` and ends, and the game goes on silently. A stream that cannot open leaves the game
silent from the start.

The loop and synthesiser threads meet in `zp_synth`. After every step `flush_audio` sets the levels (muted, the engine,
the tractor and its tension, the field's hum, the music's intensity and seed) and moves the step's cues into
`zp_synth_play`'s queue of 128, which drops a cue when it is full. Every field the game's thread writes is under `lock`,
a `sys_mutex` that the setters and the render's drain take exclusive and the reads that only look take shared
([locks](../../dd/docs/threads.md#locks)); `stop` and `audio_failed` are read and written through `sys_atomic`.
`zp_synth_shutdown` sets `stop`, wakes the stream, joins the thread, and then stops and closes the stream.

## The core fiction

> You are flying a small rocket through tunnels bored into a planet. Someone has cut the planet in half and you are
> looking at the exposed face.

Everything else follows from that sentence. The player is not looking at a side-scrolling level but at a cross
section of a solid object: that is why the rock has strata, why the tunnels have a visible back wall, and why the
caverns grow deeper as they grow wider.

## The camera contract

The camera looks straight at the cut face and never rotates: `zp_renderer_set_camera` takes a centre and a distance,
and the distance only zooms, through a 50 degree lens (`ZP_VIEW_SLOPE`). The screen is the play plane: one world
unit is the same number of pixels everywhere on it.

The picture is drawn flat, back to front, and depth is something it says rather than something a renderer computes:

| Layer | Drawn by | What it says |
| --- | --- | --- |
| Space and the atmosphere | `zp_draw_sky` | Stars and nebulae far behind, sliding by slower the further back they are; the planet's sky in bands of height, moving with the slice |
| The skirt | `zp_draw_terrain` | The planet's top, seen in perspective behind its front edge |
| The cut face and the bore | `zp_draw_terrain` | Dead rock, and the inside of the tunnel stepping down in bands, with the lamps' pools across it |
| The boundary | `zp_draw_boundary` | The collision line, over both |
| The play plane | `render_world` | Fuel cells, the orb's cradle, turrets, wells, mines, drones, props, relics, the factory, the orb and the ship |
| The dark | `render_darkness` | On a dark planet, a veil beyond the ship's torch |
| The effects | `render_effects` | Particles, debris, bullets, the plume, the field, the rope, the props' legs, the beam and every warning, over the dark |
| The HUD | `render_hud`, `render_title`, `render_results` | Screen space, over everything |

The star map draws the sky and `render_grid` alone, with the camera 140 units above the surface.

Nothing on the play plane slides against the rock. Fixtures, props, the ship and the cut face move together exactly,
because they are one plane, and `zp_renderer_to_screen` places them all. Only what lies behind the slice takes depth,
through `zp_renderer_to_screen_depth`: the stars, the nebulae and the skirt; and particles, which drift a little
either side of the plane, so they slide by at slightly different rates. Particles are effects, not things the player
has to hit or miss. The title's ship is hung in front of the slice, so it stands larger than the plane's scale.

The rule that matters: gameplay is 2D and lives on one plane; depth is scenery. The player never has to judge depth
to play, and two consequences follow:

- Nothing gameplay-relevant is drawn as if it were behind the plane. A fuel cell drawn small, dimmed into the bore's
  colour or sliding with the stars would read as sitting on the back wall; in a cut-away, objects are in the
  passage, not pasted onto the surface behind it.
- Bullets and props agree. Both are on the play plane, so a shot that looks like it hits is a shot that hits.

## The cave is a bore, not a valley

The cavern's back surface is the inside of a deformed half pipe. Take the tunnel to be a cylinder of radius `R`
whose axis lies in the cut plane: sliced lengthwise, it is a trough, steep at the wall, flat along the centre line
and deepest there. `zp_terrain_build` gives each point a depth

```
depth = d(2R - d)/R
```

where `d` is the distance to the nearest wall and `R` the radius of the passage the point stands in. It is a
parabola rather than the true half circle, `sqrt(d(2R - d))`: the circle leaves the wall vertically, which would
crowd every band of depth into the wall line, while the parabola leaves it at a slope of 2, so the first bands have
room to be seen. Both are `R` deep at the centre line.

`d` is the signed field the ship flies against. `R` is not the same thing: it is the radius of the largest inscribed
circle that contains the point, so a tight neck has a small `R` even at its centre and a big chamber a large one
right up to its walls. `compute_radius` finds it once a planet, when the carving is finished, by propagating
(radius, remaining reach) out from every cell in three forward-and-back passes, into the field's `passage`.

Noise pushes both: `R` is scaled by 1 + 0.30 of one noise and kept at 3.5 or more, `d` by 1 + 0.24 of another and
kept within `R`, and a roughness is added to the depth, so no two stretches of tunnel have the same section. What
the player reads:

- Sides delineated: the bands crowd together at the wall, so the wall is a wall.
- Curving out at the bottom: they spread along the centre line, so the passage has a floor and not a crease.
- Narrow tunnels shallow, big chambers deep: depth tracks width, the way a real bore does.

### Stepped, not shaded

The bore is seven nested bands, each the part of the cave deeper than one step of `kBoreLevel` (0, 1.8, 4, 6.8, 10,
14 and 19), and each one flat colour: a copper list run down the inside of the tunnel. A band is the region where
`min(depth - step, open)` is positive, so each is cut from inside the last, cell by cell, and they nest without a
gap however the noise falls. `bore_colour` makes the deeper bands darker and more saturated, turns the bore toward
violet lower in the planet, and toward red in a meltdown. Each row of the star map, a star system, has its own
strata, bore and horizon colours.

### One grid, two materials

The rock and every band of the bore are cut from the same grid by the same marching squares (`cell_pieces`, saddles
included, and `trace_strips`, into convex pieces), and every point where the field crosses a cell edge has one name
and one position (`grid_id`) whichever piece asks for it. So the rock, the bands and the boundary meet exactly: no
seam, no overlap, no sliver of background.

| | The cut face | The bore |
| --- | --- | --- |
| What it is | Solid rock, seen end-on | The inside of the tunnel |
| Drawn as | Strata in four stones, in flat facets | Nested bands, one flat colour a step |
| Colour | The system's earth tones | The system's own hue |
| Light | None until a lamp reaches it | Lamps pool across it |
| Reads as | Dead stone | Somewhere you can fly |

The cut face is inert on purpose: it is what the caverns have to stand out from, and if the rock were bright too the
player would have nothing to read. A darker rim, the strata at 0.55, runs along every edge like the lip of a sawn
block. Islands and pillars (`add_disc` in `make_rooms`) are rock in the same field, so the bore meets them exactly as
it meets a wall.

The only hard silhouette in the scene is the planet against the sky, which is why that one edge has a skirt
(`kSkirt`): a slice of a planet has a thickness. The skirt is drawn first, along the surface alone, so where it falls
behind the cut face the rock covers it. Cavern edges never have one.

## The boundary line is a gameplay contract

The player flies against the field's isoline, and that line is the entire collision model: every crash, every near
miss and every threaded gap is judged against it. So `zp_draw_boundary` strokes it explicitly, with no fill, at a
constant width, `kEdgeWidth` (0.54 world units, zooming with the plane like everything on it). It is not the edge of
a fill, a gradient or a by-product of how the rock is cut, since all of those thin out or thicken with the zoom and
the pieces around them, and the player would be judging collisions against something that lies to them.

It is drawn after the rock, the bore and the lamps' pools, so no light tints or dims it; only its own colour
changes, heating toward `ink_edge_hot` in the shockfront after the factory goes. On a dark planet the veil covers it
beyond the torch, with everything else there.

> If you can see the bright line, you know exactly where you will crash.

Any change that softens, hides or varies the width of that line is a bug.

## The world is simulated

The world is simulated, not scripted. A purpose-built 2D solver (`physics.c`) runs at a fixed step in a fixed order,
so the same state and the same inputs always play out the same way. Its bodies are the ship, the orb, the links of
the orb's rope and the props; debris shards and particles are effects outside it. It does four things, and none of
the usual extras:

- Circles and convex polygons, against each other and against the signed field. Terrain needs no colliders: a body
  asks the field how deep it is and which way is out.
- Breakable joints. A distance or pin joint with a breaking impulse (`break_impulse`, 0 for never) is the whole
  structural vocabulary: a drum on its legs, a boulder pinned to a ceiling, a shelf hinged at the wall and propped
  at its far end. Cut the weak link and the thing moves.
- One blast call. `zp_world_apply_blast` shoves every body in range with a smooth falloff, blocked by rock, so a
  charge set off round a corner shakes the walls and moves nothing beyond them. The line from the charge to each body
  is walked exactly (`zp_field_segment_clear`, the walk that line of sight uses too), so a wall thinner than any
  sampling step still stops the wave. The damage a blast deals in `game.c` goes by distance alone.
- One impact number. Every body reports the largest contact impulse of the step (`impact`), and hull damage, dust
  and audio all read it, so rock, a crate and a falling boulder need no special cases.

Gravity wells bend every body, not only the ship, which is why they read as part of the world.

What that buys is that every hazard is also a tool. A drum is a threat, a demolition charge, a way to clear a turret
nest and a launch pad, depending on where you stand when it goes. Chain reactions are not a feature: they are what
happens when one blast lights another drum's fuse. A tank goes off only through its fuse (`hurt_prop` lights it,
`update_props` sets it off), so a chain can never recurse through `blast`.

Damage reaches the ship by one route, `hull_hit`. A contact goes straight there, because the field had its chance to
push and could not: rock, props and the orb all arrive as the impact, whose first 22 (`kImpactFree`) the landing
skids absorb. Bullets, blasts and drones carry costs of their own and meet the field first (`field_absorb`);
only what it could not take reaches the hull.

The orb hangs on a short chain, not one constraint: a tether of 10 (`kTetherLen`), split by three links into four
rope joints, which resist stretching alone and never break. A single distance joint is a stick; a chain drapes,
swings and whips, and that swing is the whole reason for hauling the thing. The tractor pulls the orb from within 17
and latches it within 8.5. Latched is a state, not a key you hold: the next press of the tractor lets it go.

## Where things stand

Every fixture stands on the 2D cave boundary and faces out of it along the wall's normal, the way equipment in a mine
is bolted to the rock beside you. `zp_field_snap_to_wall` projects a point onto the nearest wall and returns the
outward normal, and the drawing turns each figure to it (`face_wall`).

- The orb's cradle and the factory are heavy, so `make_blueprint` stands them on the floor, 2 and 3.6 units off it.
  The cradle stays when the orb is lifted, and only the factory's core turns.
- Fuel cells and relics take whichever wall is nearest, 1.5 and 2 units off it; turrets take a wall within 60, set
  0.6 off it.

So there are no pads: `make_blueprint` and `place_props` never carve or add rock, and a box goes on the wall as it
is. Pillars and ledges are the rooms' own rock.

Props are structures, held by the solver's joints (`place_props`):

| Prop | Held by | Placed | Breaks at |
| --- | --- | --- | --- |
| Tank | Breakable legs (`ZP_ANCHOR_STRUTS`) | Along the path | 22 |
| Crate | Nothing (`ZP_ANCHOR_FREE`) | On the floor | - |
| Boulder | A pin to the ceiling (`ZP_ANCHOR_PIN`) | Under the ceiling | 40 to 70 |
| Platform | A hinge at the wall and a prop at its far end (`ZP_ANCHOR_SHELF`) | At a wall within 50, its prop 1 to 18 long | 60 to 110, the hinge at 2.5 times that |

Shooting a tank's leg is enough to tip it over; a shelf's prop is the weak link, so the shelf survives a knock but
not a charge underneath it. A tank takes 1 hit, a boulder 16, a platform 30 and anything else 5, and nothing is
placed within 44 of the start. Mines, drones and wells hang in the open: mines at least 52 from the start and 9
apart, drones at least 52, wells at least 72.

## Fuel is the only clock

There is no timer. Nothing on the HUD measures elapsed time, the score has no time term, and being fast is worth
nothing; the only countdowns are fuses, and the player can see them. The player's one renewable resource is fuel, and
it feeds two consumers: the engines, which move you, and the field, which pays for your mistakes. So every planet comes
down to one question: how much fuel am I willing to spend on being clumsy?

The burns, a second: the main engine 6.6, or 8 while hauling the orb, for 1.45 times the thrust; the retro 4.2,
weaker on purpose, so flip-and-burn is the fast way and nudging back the safe one; the tractor 1.2 while it is held
or the orb is latched. The field recharges 22 points a second at 0.15 fuel a point. An emergency reserve never leaves
the player completely stranded: below 10, fuel creeps back at 1.8 a second, up to 10.

The score is a percentage, shown live, from one rubric (`rubric`), so the HUD's number and the results screen can
never drift apart:

| Line | Worth |
| --- | --- |
| The orb reached | 15 |
| The orb out | 20, or 35 on a planet with no factory |
| The factory destroyed | 15 |
| Fuel left | `20 * sat(fuel / 100)` |
| Hull integrity | `20 * sat(hull / 100)` |
| Relics | `10 * found / 3` |

An incomplete run halves the objectives and the relics, scores nothing for fuel or hull, and earns no medal.
Gold takes 90, silver 70 and bronze 40.

The field pushes and the hull gets hurt. The field is a springy bubble that comes back for fuel; the hull is the ship,
nothing in a run gives it back, and at none of it the ship is lost. So the player holds one rule: a collision the field
can turn away costs field, and one it cannot costs hull. It cannot when the ship comes in too fast, when the field is
drained, and when it is offline.

- It is automatic, and almost invisible until it does something: a field you can always see is wallpaper, and one
  that flares on a hit is information.
- It pushes the ship off everything solid, rock, props and the orb alike (`repel`), with an inverse-square force out
  to 7.5 units, so the last couple of metres are a cushion you can feel rather than a cliff you fall off. A full field
  stops a dive at about the speed where drag begins to bite (`kSoftSpeed`, 23), so "too fast" means overspeed. A body
  takes the equal and opposite push: a loose crate or the orb drifts away, and a drum on its legs holds.
- Pushing costs field for the change of speed it gives (`kPushCost`), so turning round a dive at 20 costs about half
  of it and a drift past a wall costs nothing. A push no harder than the heaviest planet's gravity is free
  (`kPushFree`), so a ship can rest on its field.
- It pushes at full strength until its last quarter (`kPushFull`), then ever more softly: the bubble goes soft before
  it goes, which is the warning.
- A push says so: the pushed side of the bubble flares and hums, harder as it works harder. Touching looks and sounds
  different: warm sparks, a clang, a shake and HULL -12%.
- It deflects incoming fire rather than swallowing it. The shot is reflected and becomes the player's, as lethal as
  it came and able to kill whatever fired it, for 4 points (`kBulletShieldCost`). A field that absorbed bullets
  would be a hit-point pool with a blue tint.
- With the field offline, or down to its last 5 points, a shot flies on to the hull and costs 6 (`kBulletHullCost`).
- A heavy knock to the hull, over 25 (`kHardHit`), takes the emitter offline for 2.5 seconds: FIELD OFFLINE. The
  charge it had is kept but does nothing: no push, no deflection and no recharge. Those seconds are the
  tensest in the game, and the player generated them. A lighter hit, on either, pauses the recharge for 0.3 seconds.
- The ship is lost only at no hull: HULL CRUSHED against something solid, HULL BREACHED otherwise. A whole
  hull survives one bad crash, and seldom two or three.
- It has no key: the player flies, shoots, hauls and slows time, and the field looks after itself. While it flares from
  a hit, for a quarter of a second, it throws mines within 4.4 clear and hurts and shoves drones within 4.2. It leaves
  a mine's fuse alone, because what the player did not ask for must only ever help.

## One ship, an instant retry

One life per planet; the retry loop is the star map. So time-to-retry is the real currency, not lives: `R` restarts
the planet at once, with no confirmation (`zp_game_restart_planet`), from the briefing, the flight, the wreck or the
results. Esc steps out a level at a time: from flight to paused, from a mission or its results to the star map, from the
star map to the title, and from the title out of the game.

What a mission's attempt becomes when the player leaves it is decided in one place, `zp_mission_counts_on_leave`. A lost
ship's attempt is counted, whatever the player does next: the wreck counts it when its two seconds run out, and a player
who leaves the wreck first is counted at once. A flight still in the air is abandoned, and nothing of it is counted. A
run in its results was counted when it ended. Every exit runs through `end_mission` or `leave_for_grid`:

| Exit | From a lost ship | From a flight in the air | From briefing or results |
| --- | --- | --- | --- |
| Escape | counted; the star map | paused, then abandoned; the star map | the star map |
| Restart | counted; relaunched | abandoned; relaunched | relaunched |
| Star map (`planet_start` with `screen` `grid`) | counted; the star map | abandoned; the star map | the star map |
| Relaunch (`planet_start`, `zp_game_launch_planet`) | counted; launched | abandoned; launched | launched |

Quitting the application counts a lost ship the same way (`zp_game_end_mission`). Leaving a flight never shows its
results, and a lost ship's results show only when the wreck runs out.

A planet is not passed, it is improved. You fly it, you get a percentage, and its card on the star map shows it.
The results break the score down with the weakest line called out, so a retry always has a target. They also say what
the run bettered in the record: NEW PERSONAL BEST for its score, MOST RELICS RECOVERED for its relics alone, both when
both.

## Planets are places, not levels

35 planets in a 7x5 grid (`ZP_PLANET_COLS` by `ZP_PLANET_ROWS`), each a fixed seed hashed from its index by
`zp_level_spec_for`. An index maps to exactly one cavern, which is why the card on the star map can show the real
thing.

- Planets have names (`make_name`), not numbers: a named place is remembered.
- Each row is a star system with colours of its own. The seventh planet of a row is the hard one, with a little more
  gravity and an extra turret. Row one is open from the start, and each later system unlocks at four of seven
  completed in the row before (`zp_profile_row_unlocked`): enough to prove competence, loose enough that one nasty
  planet never becomes a wall.
- Generation is repair, not rejection. When the objective cannot be reached at the ship's clearance (`zp_field_flyable`:
  a flood fill of the open space from the start to the orb and the factory, and from the sky to the orb), the passage is
  widened and the blueprint redrawn, up to three times, the same way every time, so the card shows the planet you will
  fly. Every blueprint is checked, the last one too: a planet still unflyable after the third repair is refused rather
  than shipped. Every planet, fine and coarse, is checked by a test.
- `ZP_GEN_VERSION` is in the record's header. Changing how planets are built means raising it, which discards the
  saved scores, since they belong to other caverns.

### Fun is authored, then varied

Noise does not make a level interesting. Each planet takes one of eight archetypes, and the archetype decides the
shape of the problem: how the spine descends, how the passage radius breathes along it, where the rooms go, and
which props belong there. Each is a different shape of problem, not a different noise seed.

| Archetype | Name | The problem |
| --- | --- | --- |
| `ZP_ARCH_SHAFT` | DESCENT SHAFT | A narrow vertical drop, precision braking |
| `ZP_ARCH_CHAIN` | CAVERN CHAIN | Wide rooms joined by tight necks |
| `ZP_ARCH_SILO` | OPEN SILO | One big chamber, everything visible at once |
| `ZP_ARCH_TWIN` | TWIN CHIMNEY | Two routes down, one fast and one safe |
| `ZP_ARCH_GALLERY` | LONG GALLERY | A wide horizontal sweep with ledges |
| `ZP_ARCH_FORTRESS` | FORTRESS | A defended objective: the puzzle is the approach |
| `ZP_ARCH_PENDULUM` | PENDULUM RUN | Built around swinging the orb through chokepoints |
| `ZP_ARCH_POWDERKEG` | POWDERKEG | Dense explosives: the chain reaction is the solution |

Procedural generation makes variations on a designed idea, never the idea itself. `kRowArch` sets the archetypes of
each row by hand, because the mix inside a row matters more than the shape of any single planet.

Every planet also gets exactly one set piece, 70 percent of the way along its path, marked `signature` and lit to be
noticed: four drums for a Powderkeg or a Chain; a boulder under the ceiling with a drum below it for a Pendulum or a
Shaft; otherwise a propped shelf with two drums under it. Players remember planets by their one moment.

### Difficulty is space first, then hazards

The cheapest difficulty dial is room: a wide bore forgives a clumsy approach without changing any other rule. The
tunnel radius falls from 20 on the first planet to 13 on the last (a Shaft takes 0.82 of it, a Silo 1.1); chambers
scale with the bore, so an easy planet is roomy throughout; and the necks' pinch grows from 0.35 to 1. Gravity
barely moves, 4.6 plus 0.34 a row: it is a feel constant, and the level does the varying.

Hazards arrive one or two at a time:

| From planet index | Arrives |
| --- | --- |
| 0 | Turrets |
| 1 | Tanks |
| 2 | Crates and boulders |
| 3 | The factory |
| 5 | Mines |
| 7 | Platforms |
| 9 | Drones |
| 13 | Gravity wells |
| 18 | Repulsor wells |

A hazard arrives weak and grows over the next 14 planets (wells over 12), its strength `s` rising from 0.45 to 1,
so the planet that brings it in is a lesson rather than an ambush. A young mine notices you later (it arms within
10 + 7s), gives you longer to leave (a fuse of 1.55 - 0.50s) and blasts smaller (7 + 6.5s); a young drone sees less
far (70 + 40s), flies slower (24 + 19s) and rams softer (8 + 13s); a young well pulls less. The first three planets
are close to unfailable: they teach that the field saves you, so they carry one to three turrets, six fuel cells,
and no mines, drones or platforms. A Powderkeg adds six tanks (to at most 16) and three crates, and a Fortress three
turrets (to at most 11).

## Everything is generated

No textures, no models, no sprites, no sound files, no fonts: rock, the ship, props, glyphs, music and effects are
produced in code. The icon follows the same rule: `tools/generate_icon.py` draws it from vector instructions as the
build is configured (an ICO, the bitmap a window shows off Windows, and the macOS bundle's ICNS), and nothing is
imported or loaded at run time. When something looks flat or repetitive, the answer is a better algorithm, not an
asset.

Two vocabularies, and they do not blur:

- Natural things, the cave walls and boulders, are irregular and faceted, in the planet's own stone
  (`ZP_SHADE_ROCK`, used by `zp_build_boulder` alone among the figures).
- Made things, the ship, drums, crates, turrets and the factory, are smooth, symmetrical and geometric.

The ship is a lathe drawn side on (`zp_draw_ship`): one hull turned from a radius profile, with three fins grown out
of it, rolling slowly about its long axis so the fins swing round, foreshortened as they turn, and it reads as a
solid object rather than a card. The orb is a sphere whose equator band and marks turn as it spins.

### Two materials

Made things are metal (`ZP_SHADE_METAL`, `draw_metal`): graded across each part by the one key light from the upper
left (`zp_light_dir`), with a glint, and outlined at a fixed pixel width (`kOutlinePx`, 1.5), so a prop reads as one
crisp sprite at every zoom. The light stays put as the part turns, which is what makes it read as lit rather than
painted. Their lamps and cores glow (`ZP_SHADE_GLOW`: a hot core out to its colour at the rim), and small details are
flat. Natural things never take a gradient or a glint: `draw_rock_part` draws a fan of facets from the centre, each
turned toward or away from the light by its own edge and stepped to one of four tones, with no highlight. No figure
has both, and that split tells the player at a glance which things are equipment and which are the planet.

### The palette is the era

The look is a 16-bit home computer's, drawn at the screen's own resolution:

- Twelve-bit colour. `zp_ocs` snaps every solid colour to four bits a channel, an Amiga's palette registers; the
  limited steps are most of what gives the screen its era. Effects are authored brighter than white and rolled into
  range by `zp_hot`, the hottest going white rather than clipping one channel at a time.
- Copper bands. The atmosphere changes colour in bands 1.5 units tall, seven tones, stepping rather than blending,
  with the next tone dithered over the last three lines of each band like a raster split. Where the air thins it is
  drawn on every second line, then every third and fourth, a screen door the stars show through. The bore steps the
  same way.
- Flat clouds. Nebulae are solid bands of palette colour that merge into one bank rather than stacking.
- Shared edges. Neighbouring pieces of rock, bore and boundary meet with neither gap nor overlap.
- Glows are for things that emit. Radial gradients belong to the engine, the orb, relics, blasts, the field, the
  dark's veil and the lamps' pools on the bore, never to stone.

Banding is a choice, and one thing is kept out of it: the boundary is the collision line, so it is never banded,
stepped or dithered.

### Every light belongs to something

> There are no fixtures in a mine shaft. Every lamp in the frame belongs to something the player owns, wants or has
> just set off, which is why an explosion floods the walls and a dead planet is dark.

`gather_lights` collects the lamps afresh for each picture: shockwaves, the engine's plume, the field, the orb until
it is delivered, the factory, wells, lit mines, lit tanks, relics and fuel cells. Each facet of the cut face a lamp
reaches steps brighter on its own, in four hard steps out from it (`lamps_at`), and the strongest lamps pool across
the bore. The budget is small on purpose: the eight brightest light the rock (`ZP_MAX_LIGHTS`) and at most four, of
strength 0.25 or more, pool across the bore (`kBorePools`).

Dark planets, the third and sixth of rows four and five, draw a veil over the frame (`render_darkness`): clear near
the ship and rising to 96 percent beyond its torch. The torch reaches 62 units, 55 more as the field shows and 14 more
with the engine lit, so a burn or a flare of the field shows more of the cave.

### Threats are shown before they land

`render_effects` draws every warning over the dark. A turret telegraphs its shot, so being hit is something you saw
coming. A mine's proximity ring makes the danger zone a shape on screen and not a number, and a well's dashed rim
marks exactly where the pull starts. A drone shows its lock-on, the factory a danger halo, and a bullet's hue says
where it came from: yours, theirs, or one the field sent back.

## The step, the keys and the frame

zpilot has one window and one [view in its slot](../../dd/docs/apps.md#views-in-slots): `kFieldDef`, a column whose
one control is a focusable `UI_CANVAS` the game paints. The loop runs `app_step` 60 times a second: it samples the
keys, then `advance` sets the view's size, runs `zp_game_step` and `flush_audio`, and serves the fullscreen and
screenshot requests; then the step's presses are spent. The paint (`paint_field`) draws the state the last step
left through `zp_game_draw`, and changes nothing a step reads.

`zp_game_step` clamps its time to 0.05 seconds and runs the solver in fixed substeps of 1/120 (`kFixedDt`), at most
eight, two a step at full speed; slow motion runs them at 0.40 of the time. The accumulator is exact at 60 Hz: a frame
adds exactly two substeps' worth of time, so sixty frames are one second of flight, with no drift
(`sixty_frames_are_two_fixed_steps_each`). Nothing in a step depends on whether or how often a frame is drawn, or whether
sound plays.

The application reaches the game through `advance` for a step, which settles after it, and through `settle` after any
other call (a refusal, a record ended, the sounds). The agent's `fly_step`, `planet_start` and `game_control`, the
capture and the window's loop therefore leave the game in the same state.

Each step reads what the platform holds (`sample_keys`), and a key held at this step and not at the last counts as a
press. A key-down the canvas hears between steps counts as a press too (`key_down`), so a tap shorter than a step
lands; a key with Alt is left alone, since Alt's chords are the window's. The pointer's buttons are FIRE and TRACTOR,
two codes no keyboard sends: a button's release counts wherever it is let go, and a lost capture, a cancel or the
loss of focus releases both. Agents (`fly_step`) and the capture's taps (`kTaps`) hold and release keys through the
same `zp_keys_down` and `zp_keys_up`.

`ui_scale` sizes the HUD: 1 for a window 780 to 900 high, growing with the height above that, shrinking for one under
780 high or 1280 wide, and never below half. The frame is polygons, lines, rectangles and gradient fills recorded into
libdesktop's draw list; zpilot has no graphics API, shader or mesh code of its own. It renders on the CPU by default;
`-gpu` opts into automatic GPU selection, and `-cpu` selects software ([rendering](../../dd/docs/apps.md#rendering)).

## Screenshots and the capture

F12 asks for a shot. After the step, `take_screenshot` allocates a picture at the window's size and `draw_picture`
rasterises the current game state into it on the loop thread, using the shots arena for scratch. The
[writer](#threads) takes the picture and writes `zpilot_<ms>.png` in the working directory. `zp_png_publish` encodes
with libfiles' `lf_encode_png` and uses `zp_file_publish` to write the file atomically. The loop shows SCREENSHOT SAVED
or SCREENSHOT FAILED for outcomes reported to the current view.

Scripted shots do not use the writer queue. `save_frame` uses the loop's shots arena for the pixels and PNG and
calls `zp_png_publish` synchronously, so `capture_shoot` can check the result, screen and planet before the next step.
The capture's real record save still runs on the writer strand and is drained at shutdown.

`--capture-headless` runs the game in a window the platform opens offscreen: it paints but never takes focus, and
`offscreen_verified` checks that when the window opens and before every frame, failing the run otherwise. The capture
does not use the loop's clock (`steps_per_second` 0): `run_capture` pumps the loop once per frame, and `capture_frame`
sets the keys through `capture_script` (`kScript` and `kTaps`), steps once by hand and takes that frame's shots. The
script lands on the same frames however long a frame takes to draw. It runs 1701 frames, muted, and takes the fifteen
shots `kShots` lists - the title, the star map, two briefings, flight, the manual and a planet's results - checking the
screen of each.

It exits 0 when every frame and shot is right, 1 when the run fails, and 100 plus the index of a wrong shot.
`-capture` is the visible variant. Both make a `shots` folder for their pictures and record, and refuse to run
where that name is taken.

`tests/capture.ps1` runs it in a fresh `captures/run-<guid>`, with `-profile:` set to it, for up to 600 seconds. It
checks the hidden-window line in the output, a record of more than 16 bytes in `shots`, that the player's own records
and settings are untouched, and that every shot is at least 320 wide, with a peak brightness over 60 and a mean
brightness over 1. On Linux the tests use SDL's offscreen video driver and on macOS its dummy one, with the dummy
audio driver on both.

## Agent sessions

`-mcp` serves the window to an agent through libdesktop's [agent mode](../../dd/docs/apps.md#agent-mode);
[mcp.md](mcp.md) holds the tools, their tiers and what a session sees. The tools (`kTools`) run on the loop's thread,
and one `fly_step` runs up to 300 steps there. Without `-profile:` a session saves nothing to the player's record,
and an out-of-sight window's placement is not kept, so what an agent flies never changes what the player's next start
finds; `-profile:<folder>` gives a session a record of its own, which it saves.

## Invariants

1. The camera never rotates, and gameplay never requires judging depth.
2. The boundary is an explicit line of constant width, drawn after the rock, the bore and the lamps' pools,
   untouched by light and never banded.
3. The play plane moves exactly with the rock; only what lies behind the slice, and particles, take depth.
4. Fixtures stand on the 2D boundary and face out of it, the heavy ones on floors, and nothing is carved or added to
   seat them; props are held by joints.
5. The rock, the bore and the boundary are cut from one grid and meet without a seam; the rock is inert and the bore
   carries the system's hue.
6. No clock runs against the player: nothing measures elapsed time, and speed earns nothing.
7. One ship per planet; a retry is one key.
8. A planet index gives the same cavern for a given `ZP_GEN_VERSION`, and its card shows that cavern.
9. No assets; natural geometry never takes a gradient or a highlight.
10. Every light in the world belongs to something in the fiction.
11. Damage reaches the hull only through `hull_hit`, nothing gives hull back, and the ship is lost only at none.
12. A tank goes off only through its fuse.
13. A step never depends on drawing or sound, and a picture changes nothing a step reads.
14. An attempt is counted once: a lost ship when it is left, a flight left in the air never.
15. The record in memory holds every attempt counted, including those whose save failed.

## Where this lives

| Part | File | Symbols |
| --- | --- | --- |
| The view, the step and the keys | [app.c](../src/app.c) | `kFieldDef`, `field_heard`, `paint_field`, `key_down`, `pointer_input`, `sample_keys`, `advance`, `settle`, `app_step`, `flush_audio` |
| Shots and the capture | [app.c](../src/app.c) | `take_screenshot`, `draw_picture`, `save_frame`, `run_capture`, `capture_script`, `capture_shoot`, `capture_frame`, `offscreen_verified`, `prepare_capture_profile`, `kScript`, `kTaps`, `kShots` |
| Writer hand-off | [app.c](../src/app.c), [game.c](../src/game.c), [writer.c](../src/writer.c), [writer.h](../src/writer.h) | `take_record`, `heard_posted`, `zp_game_record_saved`, `zp_writer_start`, `zp_writer_record`, `zp_writer_shot`, `zp_writer_stop`, `zp_png_publish` |
| The agent and the start | [app.c](../src/app.c) | `kTools`, `kTopics`, `kAgent`, `app_start`, `app_stop`, `main` |
| The game | [game.c](../src/game.c), [game.h](../src/game.h) | `zp_game`, `zp_game_init`, `build_thumbnails`, `start_planet`, `zp_game_step`, `simulate`, `zp_game_restart_planet`, `finish_run`, `end_mission`, `leave_for_grid`, `reset_effects`, `zp_mission_counts_on_leave`, `zp_game_record_saved` |
| Flight and damage | [game.c](../src/game.c) | `update_ship`, `repel`, `push_off`, `push_at`, `field_absorb`, `field_sweeps`, `hull_hit`, `hit_enemy_bullet`, `kHardHit`, `kLockout`, `kBulletShieldCost`, `update_rope`, `latch_orb`, `release_orb`, `kTetherLen`, `kFixedDt` |
| Hazards and the score | [game.c](../src/game.c) | `blast`, `hurt_prop`, `update_props`, `rubric`, `live_score`, `zp_game_describe`, `zp_game_describe_telemetry` |
| The picture | [game_draw.c](../src/game_draw.c) | `zp_game_draw`, `gather_lights`, `render_world`, `render_darkness`, `render_effects`, `render_hud`, `render_title`, `render_grid`, `render_results`, `kEdgeWidth`, `ui_scale` |
| The generator | [field.c](../src/field.c), [field.h](../src/field.h) | `zp_level_spec_for`, `kRowArch`, `make_name`, `make_spine`, `make_rooms`, `add_disc`, `make_blueprint`, `place_props`, `add_shelf`, `reachable`, `zp_field_flyable`, `compute_radius`, `zp_field_snap_to_wall`, `zp_field_generate`, `zp_field_generate_coarse`, `zp_field_raster_thumb`, `zp_field_segment_clear`, `piece_is_rock`, `zp_list_push`, `ZP_GEN_VERSION` |
| The terrain | [terrain.c](../src/terrain.c) | `zp_terrain_build`, `grid_id`, `cell_pieces`, `trace_strips`, `kBoreLevel`, `bore_colour`, `lamps_at`, `kBorePools`, `kSkirt`, `zp_draw_sky`, `zp_draw_terrain`, `zp_draw_boundary` |
| The solver | [physics.c](../src/physics.c), [physics.h](../src/physics.h) | `zp_world_reset`, `zp_world_add_body`, `zp_world_add_pin`, `zp_world_apply_blast`, `zp_body_gap`, `zp_world_step`, `zp_world_valid`, `zp_field_segment_clear` |
| The figures | [figures.c](../src/figures.c), [figures.h](../src/figures.h) | `zp_light_dir`, `kOutlinePx`, `draw_metal`, `draw_rock_part`, `zp_build_boulder`, `zp_draw_figure`, `zp_draw_ship`, `zp_draw_orb` |
| The renderer and the font | [renderer.c](../src/renderer.c), [renderer.h](../src/renderer.h), [font.c](../src/font.c) | `zp_ocs`, `zp_hot`, `zp_renderer_begin`, `zp_renderer_set_camera`, `zp_renderer_to_screen`, `zp_renderer_to_screen_depth`, `zp_renderer_glow`, `zp_draw_glyph_text` |
| The synthesiser | [synth.c](../src/synth.c), [synth.h](../src/synth.h) | `thread_main`, `render_block`, `zp_synth_init`, `zp_synth_play`, `zp_synth_shutdown` |
| The keys | [input.c](../src/input.c), [input.h](../src/input.h) | `zp_keys`, `zp_keys_down`, `zp_keys_up`, `zp_keys_next_step`, `zp_input_key_for` |
| The record | [profile.c](../src/profile.c), [files.c](../src/files.c) | `profile_path`, `load_profile`, `profile_lock`, `save_profile`, `zp_profile_apply`, `zp_profile_absorb`, `zp_profile_submit`, `zp_profile_read_only`, `zp_profile_row_unlocked`, `zp_file_publish` |
| The system | [os_win.c](../src/os_win.c), [os_posix.c](../src/os_posix.c), [placement.c](../src/placement.c), [placement_win.c](../src/placement_win.c), [placement_posix.c](../src/placement_posix.c), [args.c](../src/args.c) | `zp_os_lock_file`, `zp_monitor_on`, `zp_placement_read`, `zp_placement_save`, `zp_profile_switch`, `zp_has_switch` |
| The capture's checks | [capture.ps1](../tests/capture.ps1) | The shot and isolation checks |
| The icon | [generate_icon.py](../tools/generate_icon.py) | |
