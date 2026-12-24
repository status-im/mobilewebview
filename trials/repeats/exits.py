"""Runs tst_exit_probe over and over: each run reads the cookies of the one before. Tells what
was lost, and how the processes of the engine ended after the run that wrote it."""

import collections
import ctypes
import os
import subprocess
import sys
import time
from ctypes import wintypes

import psutil

program, minutes, profiles, shown = sys.argv[1], float(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
waits = sys.argv[5] == "waits"
name = " ".join(sys.argv[3:])

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
k32.OpenProcess.restype = wintypes.HANDLE
k32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
k32.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
k32.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
k32.GetProcessTimes.argtypes = [wintypes.HANDLE] + 4 * [ctypes.POINTER(wintypes.FILETIME)]
k32.CloseHandle.argtypes = [wintypes.HANDLE]
SYNCHRONIZE, QUERY = 0x00100000, 0x1000


def kind_of(process: psutil.Process) -> str:
    options = dict(a.split("=", 1) for a in process.cmdline() if a.startswith("--") and "=" in a)
    return options.get("--utility-sub-type", "").split(".")[-1] or options.get("--type", "browser")


def engine() -> list[tuple[str, int]]:
    """The processes of the engine by kind, each with a handle that outlives it."""
    found = []
    for process in psutil.process_iter(["name"]):
        if process.info["name"] == "msedgewebview2.exe":
            handle = k32.OpenProcess(SYNCHRONIZE | QUERY, False, process.pid)
            try:
                found.append((kind_of(process), handle))
            except psutil.Error:
                k32.CloseHandle(handle)
    return found


def end_of(handle: int) -> tuple[int, float]:
    """The exit code and the time of the end in ms."""
    code = wintypes.DWORD()
    k32.GetExitCodeProcess(handle, ctypes.byref(code))
    times = [wintypes.FILETIME() for _ in range(4)]
    k32.GetProcessTimes(handle, *map(ctypes.byref, times))
    return code.value, ((times[1].dwHighDateTime << 32) + times[1].dwLowDateTime) / 10000


def ends(processes: list[tuple[str, int]], app_end: float) -> dict[str, tuple[int, int]]:
    """By kind the exit code and how many ms after the app it ended."""
    told = {}
    for kind, handle in processes:
        if k32.WaitForSingleObject(handle, 15000) == 0:
            code, end = end_of(handle)
            told[kind] = (code, round(end - app_end))
        else:
            told[kind] = (-1, -1)
        k32.CloseHandle(handle)
    return told


deadline = time.monotonic() + 60 * minutes
expected, before = "", None
rounds = cookies = lost = lost_rounds = failed = 0
firsts: list[int] = []
good: dict[str, list[tuple[int, int]]] = collections.defaultdict(list)
network_last = known = 0
while time.monotonic() < deadline:
    rounds += 1
    value = f"v{time.time_ns()}"
    env = os.environ | {"PROFILES": str(profiles), "SHOWN": str(shown), "EXPECT": expected, "WRITE": value}
    app = subprocess.Popen([program], env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")
    lines, processes = [], []
    for line in app.stdout:
        lines.append(line.rstrip())
        if line.startswith("WRITTEN"):
            processes = engine()
            app.stdin.write("\n")
            app.stdin.flush()
            break
    try:
        code = app.wait(120)
    except subprocess.TimeoutExpired:
        app.kill()
        code = app.wait()
    losses = [line for line in lines if line.startswith("LOST")]
    if before is not None:
        told = ends(*before)
        if losses:
            lost_rounds += 1
            lost += len(losses)
            print(f"LOST in round {rounds}: {len(losses)} of {profiles}, {lines[-1]}; the engine before: {told}", flush=True)
            for line in losses:
                print("   ", line, flush=True)
        else:
            for kind, end in told.items():
                good[kind].append(end)
        if "browser" in told and "NetworkService" in told and not losses:
            known += 1
            network_last += told["NetworkService"][1] > told["browser"][1]
    if not processes or code != 0:
        failed += 1
        print(f"FAILED {rounds}: code {code}: " + " | ".join(lines)[-600:], flush=True)
        expected, before = "", None
        if processes:
            ends(processes, 0)
        continue
    if expected:
        cookies += profiles
    firsts.append(int(lines[-1].split()[3]))
    expected, before = value, (processes, end_of(int(app._handle))[1])
    if waits:
        for _, handle in processes:
            k32.WaitForSingleObject(handle, 30000)

firsts.sort()
print(f"TOTAL exits {name}: {lost} of {cookies} cookies lost in {lost_rounds} of {rounds} rounds, {failed} failed; "
      f"the first view took {firsts[len(firsts) // 2]} ms, at most {firsts[-5:]}, over 2.5 s {sum(f > 2500 for f in firsts)}")
print(f"TOTAL after good rounds the network service ended after the browser in {network_last} of {known}")
for kind, told in sorted(good.items()):
    codes = dict(collections.Counter(code for code, _ in told).most_common(4))
    after = sorted(ms for _, ms in told)
    print(f"TOTAL {kind}: codes {codes}, ended {after[len(after) // 2]} ms after the app, from {after[0]} to {after[-3:]}")
