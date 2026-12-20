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
import time

sys.dont_write_bytecode = True
sys.path.insert(0, sys.argv[1])

from mcp_client import McpError, Session, ToolError  # noqa: E402


def player_records():
    """The player's record and the older one it is read from."""
    if sys.platform == "win32":
        roaming = os.environ.get("APPDATA", "")
    elif sys.platform == "darwin":
        roaming = os.path.expanduser("~/Library/Preferences")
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
    return session.call("fly_state", check=True).get("structuredContent", {})


def fly_to_results(session):
    screen = view(session).get("screen")
    for _ in range(20):
        if screen == "results":
            break
        step = session.call("fly_step", {"frames": 60, "thrust": True, "pause_after": True},
                            check=True).get("structuredContent", {})
        screen = step.get("screen")
    return screen


def published(path, seconds=10.0):
    """Whether the file appears within the time. A run's record is saved on the writer's strand after its results show,
    and published by a rename, so the file appears whole once the save is done."""
    deadline = time.monotonic() + seconds
    while not os.path.isfile(path):
        if time.monotonic() >= deadline:
            return False
        time.sleep(0.01)
    return True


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
        shots = os.path.join(root, "shots")
        os.mkdir(shots)
        old_capture = os.path.join(shots, "profile.dat")
        with open(old_capture, "wb") as f:
            f.write(b"keep the previous capture")
        before = stamp(old_capture)
        for flag in ("-capture", "--capture-headless"):
            refused = subprocess.run([exe, flag, "-profile:" + folder], cwd=root, capture_output=True,
                                     timeout=20, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            check(refused.returncode != 0 and b"existing 'shots' entry" in refused.stdout
                  and stamp(old_capture) == before, f"{flag} leaves an existing capture alone")
        try:
            # Both processes start with empty records, using two spellings of the same folder.
            with Session(exe, args=["-profile:pilot"], allow="write", cwd=root, timeout=60) as first, \
                    Session(exe, args=["-profile:" + folder], allow="write", timeout=60) as second:
                first.call("planet_start", {"planet": 1, "pause_after": True}, check=True)
                second.call("planet_start", {"planet": 4, "pause_after": True}, check=True)
                screen = fly_to_results(first)
                check(screen == "results" and published(os.path.join(folder, "profile.dat")),
                      f"a run flown to its results is saved in the profile's folder ({screen})")
                check(fly_to_results(second) == "results", "the other session finishes a different planet")
                second.call("planet_start", {"planet": 1, "pause_after": True}, check=True)
                check(fly_to_results(second) == "results", "the other session adds an attempt to the first planet")
                check(first.close() == 0 and second.close() == 0, "the sessions end cleanly")

            with Session(exe, args=["-profile:" + folder], allow="write", timeout=60) as session:
                state = session.call("planet_start", {"screen": "grid"}, check=True).get("structuredContent", {})
                check(state.get("screen") == "star map" and state.get("attempts") == 2,
                      f"both sessions' attempts on planet 1 survived ({state.get('attempts')})")
                planets = session.call("planet_list", check=True).get("structuredContent", {}).get("planets", [])
                check(len(planets) >= 4 and planets[3].get("attempts") == 1, "the attempt on planet 4 survived")
                session.close()
        except (McpError, ToolError, OSError) as e:
            check(False, f"the sessions ran: {e}")

    check(all(stamp(path) == before for path, before in players.items()), "the player's own record is untouched")
    print(f"{len(failures)} failed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
