"""Starts the bare program over and over and tells which step of a slow start is slow."""

import os
import statistics
import subprocess
import sys
import time

import psutil

program, folder, minutes = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), float(sys.argv[3])
for options in sys.argv[4:] or [""]:
    os.environ["WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS"] = options
    rounds: list[dict[str, int]] = []
    bad = 0
    deadline = time.monotonic() + 60 * minutes
    while time.monotonic() < deadline:
        done = subprocess.run([program, f"{folder}-{sys.argv.index(options) if options else 0}"], stdout=subprocess.PIPE, text=True, timeout=120)
        steps = dict((line.split()[0], int(line.split()[1])) for line in done.stdout.splitlines() if len(line.split()) == 2)
        engine = [p for p in psutil.process_iter(["name"]) if p.info["name"] == "msedgewebview2.exe"]
        psutil.wait_procs(engine, timeout=30)
        if done.returncode or "page" not in steps:
            bad += 1
            continue
        rounds.append({"environment": steps["environment"], "controller": steps["controller"] - steps["environment"],
                       "page": steps["page"] - steps["controller"], "all": steps["page"]})
    rounds = rounds[1:]
    slow = [r for r in rounds if r["all"] > 2500]
    print(f"BARE [{options}]: {len(slow)} slow of {len(rounds)}, {bad} bad; usual "
          + ", ".join(f"{k} {statistics.median(r[k] for r in rounds if r not in slow)}" for k in rounds[0])
          + ("; slow " + ", ".join(f"{k} {statistics.median(r[k] for r in slow)}" for k in rounds[0]) if slow else ""), flush=True)
