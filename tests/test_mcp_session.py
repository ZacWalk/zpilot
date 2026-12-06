#!/usr/bin/env python3
"""End-to-end headless MCP session test for zpilot.

    test_mcp_session.py <libdesktop's tools folder> <zpilot>
"""

import os
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, sys.argv[1])

from mcp_client import McpError, Session, ToolError  # noqa: E402


def main():
    exe = os.path.abspath(sys.argv[2])
    failures = []

    def check(ok, what):
        print(("PASS  " if ok else "FAIL  ") + what, flush=True)
        if not ok:
            failures.append(what)

    try:
        with Session(exe, allow="write,capture", timeout=60) as s:
            info = s.server.get("serverInfo", {})
            check(info.get("name") == "zpilot", f"serverInfo name is zpilot ({info})")
            check("fly_step" in s.server.get("instructions", ""), "server instructions mention fly_step")

            names = set(s.tools())
            expected = {"planet_list", "planet_start", "fly_state", "fly_step", "game_control", "screenshot"}
            check(expected.issubset(names), f"all zpilot MCP tools exposed ({sorted(expected - names)})")

            help_res = s.call("help", {"topic": "controls"}, check=True)
            check("fly_step" in help_res["content"][0]["text"], "help(controls) explains fly_step controls")

            # 1. List all 35 planets.
            plist = s.call("planet_list", check=True).get("structuredContent", {})
            check(plist.get("count") == 35 and len(plist.get("planets", [])) == 35,
                  f"planet_list returns 35 planets ({plist.get('count')})")
            check(plist.get("unlocked", 0) >= 1 and plist["planets"][0].get("unlocked") is True,
                  f"planet 1 is unlocked ({plist.get('unlocked')} unlocked)")

            # 2. Launch planet 1 paused and inspect telemetry.
            start = s.call("planet_start", {"planet": 1, "pause_after": True}, check=True).get("structuredContent", {})
            check(start.get("screen") == "flying" and start.get("planet") == 1 and start.get("paused") is True,
                  f"planet_start launches planet 1 paused ({start.get('screen')}, paused={start.get('paused')})")
            ship0 = start.get("ship", {})
            check("x" in ship0 and "y" in ship0 and "wall_clearance" in ship0,
                  f"planet_start returns ship telemetry ({ship0})")
            check("orb" in start and "factory" in start and "counts" in start and "escape_y" in start,
                  "planet_start returns orb, factory, counts, and escape_y")

            # 3. Deterministic flight step: rotate left and thrust for 30 frames (0.5 s).
            step1 = s.call(
                "fly_step",
                {"frames": 30, "left": True, "thrust": True, "pause_after": True},
                check=True,
            ).get("structuredContent", {})
            ship1 = step1.get("ship", {})
            check(step1.get("paused") is True, "fly_step pauses cleanly after stepping")
            moved = (ship1.get("x") != ship0.get("x")) or (ship1.get("y") != ship0.get("y"))
            turned = ship1.get("angle_deg") != ship0.get("angle_deg")
            check(moved and turned,
                  f"fly_step moves and turns ship (({ship0.get('x')},{ship0.get('y')})->{ship1.get('x')},{ship1.get('y')}, ang {ship0.get('angle_deg')}->{ship1.get('angle_deg')})")
            check(step1.get("fuel", 100) < 100, f"thrusting burns fuel ({step1.get('fuel')}%)")

            # 4. fly_state matches the paused frame.
            state = s.call("fly_state", check=True).get("structuredContent", {})
            check(state.get("ship", {}).get("x") == ship1.get("x") and state.get("ship", {}).get("y") == ship1.get("y"),
                  "fly_state matches paused ship coordinates")

            # 5. game_control: manual overlay, mute toggle, restart.
            manual_on = s.call("game_control", {"manual": True}, check=True).get("structuredContent", {})
            check(manual_on.get("manual") is True, "game_control opens flight manual")
            shot = s.call("screenshot", check=True)
            has_img = any(item.get("type") == "image" for item in shot.get("content", []))
            check(has_img, "screenshot returns rendered cavern image")

            restarted = s.call("game_control", {"restart": True, "pause": True}, check=True).get("structuredContent", {})
            check(restarted.get("fuel") == 100 and restarted.get("manual") is False and restarted.get("paused") is True,
                  f"game_control restart resets fuel and closes manual (fuel={restarted.get('fuel')})")

            # 6. Return to star map and check locked/out-of-range planet error.
            grid = s.call("planet_start", {"screen": "grid"}, check=True).get("structuredContent", {})
            check(grid.get("screen") == "star map", f"planet_start(screen='grid') opens star map ({grid.get('screen')})")

            locked = s.call("planet_start", {"planet": 35})
            check(locked.get("isError") is True, "planet_start rejects locked planet 35 cleanly")

            check(s.close() == 0, "session closes cleanly")
    except (McpError, ToolError, OSError) as exc:
        check(False, f"session failed: {exc}")

    print(f"{len(failures)} failed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
