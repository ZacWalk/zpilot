# zpilot MCP server

zpilot exposes a [Model Context Protocol](https://modelcontextprotocol.io) server over stdio via libdesktop's shared agent host (see [libdesktop's MCP reference](../../libdesktop/docs/mcp.md)). An agent can inspect all 35 procedural planets, launch missions directly, fly deterministic 60 Hz steps with full ship/orb/factory/cavern telemetry, toggle pause/mute/manual/restart, and capture cavern screenshots — all headlessly without touching the player's saved profile unless `-profile:<folder>` is passed.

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

Pass `-profile:<folder>` to save and restore pilot progress in an isolated folder during a session; without it the player's profile is read-only and never modified. To see the live window on screen, add `-mcp-ui:visible`.

## Permission tiers

| Flag | Unlocks |
| --- | --- |
| *(default: read)* | Read-only generic tools (`help`, `status`, `window`, `ui_state`, `ui_controls`, `command_list`, `wait_until_idle`, `diagnostics`, `coverage`, `log_read`) plus `planet_list` and `fly_state` |
| `-mcp-allow:write` | `ui_act`, `ui_input`, `planet_start`, `fly_step`, `game_control` |
| `-mcp-allow:capture` | `screenshot` |

Sessions run muted by default until unmuted via `game_control` or `F3`.

## Application tools

In addition to libdesktop's generic window and diagnostic tools (documented in [libdesktop/docs/mcp.md](../../libdesktop/docs/mcp.md)), zpilot registers:

| Tool | Tier | Purpose |
| --- | --- | --- |
| `planet_list` | `read` | List all 35 procedural planets (`1..35`) with name, archetype, gravity, unlock status, attempts, and best score. |
| `planet_start` | `write` | Launch an unlocked planet (`planet: 1..35`, optional `briefing`, `pause_after` default `true`), or pass `screen: "grid"` to return to the star map. |
| `fly_state` | `read` | Read full mission telemetry: screen, score, fuel, shield, objective, ship pose/velocity/angle/wall clearance, orb position/attachment, factory hits, `escape_y`, live entity counts, and up to 12 nearest hazards/pickups (`nearby`). |
| `fly_step` | `write` | Step the 60 Hz physics simulation deterministically for `frames` (`1..300`, default `10`) with any combination of `left`, `right`, `thrust`, `retro`, `fire`, `tractor`, `shield`, and `slow_mo` held, then pause (`pause_after: true` by default) and return full telemetry. |
| `game_control` | `write` | Toggle or set `pause`, `mute`, `manual` (in-game flight manual), or `restart: true` to restart the current planet. |

## Example workflows

1. **Inspect planets and launch a mission**: call `planet_list` to see unlocked planets and archetypes, then call `planet_start` with `{"planet": 1}` to enter planet 1 paused at the cavern mouth.
2. **Closed-loop autonomous flight**: call `fly_step` with `{"frames": 15, "thrust": true, "left": true}` to fire the drive and rotate for 0.25 s, inspect the returned `ship.wall_clearance`, `orb`, `factory`, and `nearby` hazards, then plan the next step without drifting while thinking.
3. **Visual and manual verification**: call `game_control` with `{"manual": true}` and `screenshot` (with `-mcp-allow:capture`) to verify the in-game flight manual overlay and HUD.

## Testing

```powershell
.\dd.ps1 test -L headless
```

- `zpilot-agent` — libdesktop's shared smoke test.
- `zpilot_profile` ([tests/agent_profile.py](../tests/agent_profile.py)) — verifies `-profile:<folder>` isolation and persistence.
- `zpilot_mcp` ([tests/test_mcp_session.py](../tests/test_mcp_session.py)) — exercises `help`, `planet_list`, `planet_start`, `fly_state`, `fly_step`, `game_control`, locked-planet errors, and `screenshot`.
