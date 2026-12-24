"""Tells what a fresh Windows machine does in its first minutes: how long a small write takes and who is busy."""

import os
import subprocess
import sys
import time

import psutil

minutes = float(sys.argv[1])


def snapshot() -> dict[tuple[int, str], tuple[float, int, int]]:
    seen = {}
    for process in psutil.process_iter(["name"]):
        try:
            cpu, io = process.cpu_times(), process.io_counters()
            seen[(process.pid, process.info["name"])] = (cpu.user + cpu.system, io.read_bytes, io.write_bytes)
        except (psutil.Error, OSError):
            pass
    return seen


def busiest(before: dict, now: dict, field: int, unit: float, least: float) -> str:
    grown = [((told[field] - before.get(key, (0, 0, 0))[field]) / unit, key[1]) for key, told in now.items()]
    return ", ".join(f"{name} {amount:.1f}" for amount, name in sorted(grown, reverse=True)[:4] if amount >= least)


def clock() -> str:
    passed = round(time.time() - psutil.boot_time())
    return f"{passed // 60}:{passed % 60:02d}"


subprocess.run(["wevtutil", "sl", "Microsoft-Windows-TaskScheduler/Operational", "/e:true"], check=False)
print("STALL cores", psutil.cpu_count(), "up for", clock(), "at", time.strftime("%H:%M:%S", time.gmtime()), flush=True)
before = snapshot()
deadline = time.monotonic() + 60 * minutes
while time.monotonic() < deadline:
    worst = 0.0
    end = time.monotonic() + 5
    while time.monotonic() < end:
        start = time.monotonic()
        with open("stall-probe.bin", "wb") as f:
            f.write(os.urandom(4096))
            f.flush()
            os.fsync(f.fileno())
        worst = max(worst, time.monotonic() - start)
        time.sleep(0.2)
    now = snapshot()
    print(f"STALL {time.strftime('%H:%M:%S', time.gmtime())} up {clock()} cpu {psutil.cpu_percent():.0f} % write {1000 * worst:.0f} ms"
          f" | cpu s: {busiest(before, now, 0, 1, 0.5)} | read MB: {busiest(before, now, 1, 1e6, 5)}"
          f" | written MB: {busiest(before, now, 2, 1e6, 5)}", flush=True)
    before = now
