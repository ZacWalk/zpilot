# zpilot's agent mode

zpilot serves libdesktop's agent session, the [Model Context Protocol](https://modelcontextprotocol.io) over standard
input and output ([libdesktop's agent mode](../../libdesktop/docs/mcp.md)). An agent can list the 35 planets, launch
one, fly it a fixed number of 60 Hz steps at a time with the controls it names held, read the flight's telemetry, set
pause, mute and the flight manual, restart a planet and take screenshots, all out of sight. The player's record is
read and never written, unless `-profile:<folder>` gives the session a record of its own.

## Configuration

### VS Code (`.vscode/mcp.json`)

```json
{
  "servers": {
    "zpilot": {
      "type": "stdio",
      "command": "C:\\path\\to\\zpilot.exe",
      "args": ["-mcp", "-mcp-allow:write,capture"]
    }
  }
}
```

### Copilot CLI, Claude Desktop, Cursor

```json
{
  "mcpServers": {
    "zpilot": {
      "command": "C:\\path\\to\\zpilot.exe",
      "args": ["-mcp", "-mcp-allow:write,capture"]
    }
  }
}
```

`-profile:<folder>` keeps the session's record, `profile.dat`, and libdesktop's settings in that folder, so a later
session given the same folder carries on from it; without it the session reads the player's record and never writes
it. Add `-mcp-ui:visible` to see the window on the desktop; libdesktop lists the switches under
[Starting a session](../../libdesktop/docs/mcp.md#starting-a-session).

## Permission tiers

| Switch | Unlocks |
| --- | --- |
| *(default: read)* | libdesktop's read tools (`help`, `status`, `list_windows`, `snapshot`, `wait_until_idle`, `job_wait`, `job_cancel`, `diagnostics`, `log_read`), `planet_list` and `fly_state` |
| `-mcp-allow:write` | libdesktop's write tools (`act`, `press`, `set_text`, `run_command`, `keys`, `type_text`, `resize_window`, `window_command`), `planet_start`, `fly_step` and `game_control` |
| `-mcp-allow:capture` | `screenshot` |

[libdesktop's agent mode](../../libdesktop/docs/mcp.md#what-a-session-may-do) says what each tier allows.

A session out of sight starts muted, as the headless capture does; `game_control` with `"mute": false`, or F3,
unmutes it. A session with `-mcp-ui:visible` is not muted.

The window holds one view, `field`, whose only control is the cavern's canvas: `snapshot` shows it as one node,
`cavern` (an image), whose value is the screen's description - the planet, and on the star map its record, in flight
the score, fuel, field, hull and objective. `keys` reaches the game through that canvas, as the player's keys do.

## Application tools

Beside libdesktop's tools ([the tools](../../libdesktop/docs/mcp.md#the-tools)), zpilot registers these, each answering
as text and JSON: `planet_list` with the planets, the others with the flight's telemetry. Until the game has started,
`fly_state` answers "Not initialised yet" and the others fail with "Game is not ready."

| Tool | Tier | Purpose |
| --- | --- | --- |
| `planet_list` | read | The 35 planets (1 to 35), each with its name, archetype, gravity, whether it is unlocked, whether it has been attempted, its attempts and its best score; with the planet selected on the star map and the count unlocked. |
| `planet_start` | write | Launches an unlocked planet (`planet`, 1 to 35, default 1) into flight, or into its briefing with `"briefing": true`, paused unless `"pause_after": false`; or, given `"screen": "grid"`, returns to the star map. A paused briefing stays on screen. A locked planet fails, naming `planet_list`. Leaving a flight still in the air abandons it, counting nothing; leaving a lost ship counts its attempt. |
| `fly_state` | read | The screen's description, and in a briefing, in flight or as the ship is lost: the ship (position, velocity, speed, `angle_deg`, `wall_clearance`, `dilation` and `tractor`), the orb (position, `attached`, `delivered`), the factory (position, `destroyed`, `hits`, `hits_needed`), `escape_y`, the counts of turrets, mines, drones, fuel cells and relics left, and `nearby`: up to 12 of them within 80 of the ship, nearest first. |
| `fly_step` | write | Holds the controls named (`left`, `right`, `thrust`, `retro`, `fire`, `tractor`, `slow_mo`) for `frames` 60 Hz steps (1 to 300, default 10), lets them go, pauses unless `"pause_after": false`, and answers as `fly_state` does. Within each step the flight moves in fixed 1/120 s steps. |
| `game_control` | write | Sets `pause`, `mute` or `manual` (the flight manual, shown only over a mission); `"restart": true` restarts the planet from its briefing, flight, loss or results, paused unless `"pause": false`. A restart leaves the attempt as `planet_start` does. |

In the telemetry, `field` is the shield's charge and `hull` what is left of the ship, both in percent. A hard hit to the
hull takes the field offline for 2.5 seconds, when `field` keeps its charge but protects nothing. `paused` and `manual`
say whether the game is paused and the manual open. On the results screen the telemetry holds `score`, `completed` and
`save_failed`. A session without `-profile:<folder>` keeps its runs in memory alone, so it never reports a failed save.

## Example workflows

1. **Inspect the planets and launch one**: call `planet_list` to see which planets are unlocked and their archetypes,
   then `planet_start` with `{"planet": 1}` to enter planet 1, paused.
2. **Fly in a closed loop**: call `fly_step` with `{"frames": 15, "thrust": true, "left": true}` to fire the drive and
   turn for 0.25 s, read the answer's `ship.wall_clearance`, `orb`, `factory` and `nearby`, and plan the next step;
   the ship waits, paused, between calls.
3. **Check the manual and the HUD by eye**: call `game_control` with `{"manual": true}`, then `screenshot` (with
   `-mcp-allow:capture`).

## Testing

```powershell
.\dd.ps1 test -L headless
```

- `zpilot-agent`: libdesktop's smoke test of an application's session, run against zpilot
  ([Tests](../../libdesktop/docs/mcp.md#tests)).
- `zpilot_profile` ([tests/agent_profile.py](../tests/agent_profile.py)): `-profile:` naming no folder is refused,
  and a session given a folder keeps its record there, which the next session reads back, while the player's record
  is never touched.
- `zpilot_mcp` ([tests/test_mcp_session.py](../tests/test_mcp_session.py)): the server's instructions and its tools,
  `help`, `planet_list`, `planet_start`, `fly_state`, `fly_step`, `game_control`, `screenshot`, the return to the star
  map and a locked planet's error.
