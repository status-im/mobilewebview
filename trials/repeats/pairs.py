"""Starts two builds of tst_exit_probe in turns on one machine and compares their first views.

pairs.py <minutes> <name>=<program> <name>=<program>, with COLD=1 on an empty file cache"""

import os
import statistics
import subprocess
import sys
import time

import psutil

from cold import empty_the_file_cache

minutes = float(sys.argv[1])
builds = dict(argument.split("=", 1) for argument in sys.argv[2:])
cold = bool(os.environ.get("COLD"))
title = "cold" if cold else "warm"


def first_view(program: str) -> int:
    if cold:
        empty_the_file_cache()
    env = os.environ | {"PROFILES": "1", "SHOWN": "1", "EXPECT": "", "WRITE": "x"}
    app = subprocess.Popen([program], env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    took = -1
    for line in app.stdout:
        if line.startswith("WRITTEN"):
            took = int(line.split()[3])
            app.stdin.write("\n")
            app.stdin.flush()
            break
    app.stdout.read()
    app.wait(120)
    psutil.wait_procs([p for p in psutil.process_iter(["name"]) if p.info["name"] == "msedgewebview2.exe"], timeout=60)
    return took


print("the first start of all:", {name: first_view(program) for name, program in builds.items()}, flush=True)
rounds: list[dict[str, int]] = []
deadline = time.monotonic() + 60 * minutes
while time.monotonic() < deadline:
    order = list(builds.items())[:: 1 if len(rounds) % 2 else -1]
    rounds.append({name: first_view(program) for name, program in order})
names = list(builds)
for name in names:
    times = sorted(r[name] for r in rounds)
    print(f"PAIRS {title} {name}: median {statistics.median(times):.0f} ms, p10 {times[len(times) // 10]}, "
          f"p90 {times[len(times) * 9 // 10]}, at most {times[-3:]}, over 2.5 s {sum(t > 2500 for t in times)} of {len(times)}")
gains = [r[names[0]] - r[names[1]] for r in rounds]
print(f"PAIRS {title}: {names[1]} was sooner by {statistics.median(gains):.0f} ms (median), in {sum(g > 0 for g in gains)} of {len(gains)} pairs")
