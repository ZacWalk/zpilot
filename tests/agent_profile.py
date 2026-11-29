#!/usr/bin/env python3
"""zpilot's -profile:<folder>: one naming no folder is refused before any window opens, and an agent's session given
one keeps the pilot's record there - a run flown to its results is saved in it and the next session's star map reads
it back - while the player's own record is never touched.

    agent_profile.py <libdesktop's tools folder> <zpilot>
"""

import hashlib
import os
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, sys.argv[1])

from mcp_client import McpError, Session, ToolError  # noqa: E402


def player_records():
    """The player's record and the older one it is read from, where Profile.cpp keeps them."""
    if sys.platform == "win32":
        roaming = os.environ.get("APPDATA", "")
    else:
        roaming = os.environ.get("XDG_CONFIG_HOME") or os.path.join(os.path.expanduser("~"), ".config")
    return [os.path.join(roaming, name, "profile.dat") for name in ("zpilot", "z-pilot")]


def stamp(path):
    try:
        with open(path, "rb") as f:
            return os.stat(path).st_mtime_ns, hashlib.sha256(f.read()).hexdigest()
    except FileNotFoundError:
        return None


def view(session):
    return session.call("ui_state", check=True).get("structuredContent", {})


def main():
    failures = []

    def check(ok, what):
        print(("PASS  " if ok else "FAIL  ") + what, flush=True)
        if not ok:
            failures.append(what)

    exe = os.path.abspath(sys.argv[2])
    refused = subprocess.run([exe, "-profile:"], capture_output=True, timeout=60,
                             creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    reason = refused.stderr.decode("utf-8", errors="replace").strip()
    check(refused.returncode != 0 and "-profile:<folder>" in reason,
          f"a -profile naming no folder is refused (exit code {refused.returncode}, {reason!r})")

    players = {path: stamp(path) for path in player_records()}
    with tempfile.TemporaryDirectory() as root:
        folder = os.path.join(root, "pilot")
        try:
            # Named from where the game runs, as a player types it.
            with Session(exe, args=["-profile:pilot"], allow="write", cwd=root, timeout=60) as session:
                session.call("ui_input", {"steps": "key enter\nwait 1\nkey enter\nwait 1\nkey enter\nwait 1"},
                             check=True)
                # Holding the drive takes the ship out of the planet without the orb, or into the rock: either ends
                # the run.
                screen = view(session).get("screen")
                for _ in range(20):
                    if screen == "results":
                        break
                    session.call("ui_input", {"steps": "hold w 1"}, check=True)
                    screen = view(session).get("screen")
                check(screen == "results" and os.path.isfile(os.path.join(folder, "profile.dat")),
                      f"a run flown to its results is saved in the profile's folder ({screen})")
                check(session.close() == 0, "the session ends cleanly")

            with Session(exe, args=["-profile:" + folder], allow="write", timeout=60) as session:
                session.call("ui_input", {"steps": "key enter\nwait 1"}, check=True)
                state = view(session)
                check(state.get("screen") == "star map" and state.get("attempts") == 1,
                      f"the next session's star map reads it back ({state.get('screen')}, "
                      f"{state.get('attempts')} attempts)")
                session.close()
        except (McpError, ToolError, OSError) as e:
            check(False, f"the sessions ran: {e}")

    check(all(stamp(path) == before for path, before in players.items()), "the player's own record is untouched")
    print(f"{len(failures)} failed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
