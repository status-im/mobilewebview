"""Starts the bare program over and over and tells which step of a slow start is slow.

starts.py <program> <minutes> <steps>|<options of the engine>...
With FRESH=1 each start has a data folder of its own, with COLD=1 the file cache of Windows is empty.
With TRACE=1 it reads the trace of the first slow starts. With STACKS=first or STACKS=later it shows
what the threads of the browser wait for when a view does not come up."""

import collections
import ctypes
import http.server
import json
import os
import statistics
import subprocess
import sys
import threading
import time
from ctypes import wintypes
from pathlib import Path

import psutil


class Privilege(ctypes.Structure):
    _fields_ = [("count", wintypes.DWORD), ("luid", wintypes.LARGE_INTEGER), ("attributes", wintypes.DWORD)]
    _pack_ = 4


def empty_the_file_cache() -> list[str]:
    """As after a boot: nothing of the engine is in memory."""
    advapi, kernel, ntdll = ctypes.WinDLL("advapi32"), ctypes.WinDLL("kernel32"), ctypes.WinDLL("ntdll")
    kernel.GetCurrentProcess.restype = wintypes.HANDLE
    advapi.OpenProcessToken.argtypes = [wintypes.HANDLE, wintypes.DWORD, ctypes.POINTER(wintypes.HANDLE)]
    advapi.AdjustTokenPrivileges.argtypes = [wintypes.HANDLE, wintypes.BOOL, ctypes.c_void_p, wintypes.DWORD, ctypes.c_void_p, ctypes.c_void_p]
    token = wintypes.HANDLE()
    advapi.OpenProcessToken(kernel.GetCurrentProcess(), 0x28, ctypes.byref(token))
    for name in ("SeProfileSingleProcessPrivilege", "SeIncreaseQuotaPrivilege"):
        privilege = Privilege(1, 0, 2)
        luid = wintypes.LARGE_INTEGER()
        advapi.LookupPrivilegeValueW(None, name, ctypes.byref(luid))
        privilege.luid = luid
        advapi.AdjustTokenPrivileges(token, False, ctypes.byref(privilege), 0, None, None)
    # Working sets, the modified list, the standby list.
    return [hex(ntdll.NtSetSystemInformation(80, ctypes.byref(ctypes.c_int(c)), 4) & 0xFFFFFFFF) for c in (2, 3, 4)]


class Page(http.server.BaseHTTPRequestHandler):
    def do_GET(self) -> None:
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(b"<title>page</title>")

    def log_message(self, *_args: object) -> None:
        pass


def told(event: dict) -> str:
    args = json.dumps(event.get("args", {}))
    return f"{event['name']} [{event.get('cat', '')}] {event.get('dur', 0) / 1000:.0f} ms {args[:420]}"


def read_trace(path: Path) -> None:
    """The long events, and what each thread of the browser did around its longest pause."""
    events = json.loads(path.read_text("utf-8", "replace"))["traceEvents"]
    names = {}
    for e in events:
        if e.get("ph") == "M" and e["name"] in ("process_name", "thread_name"):
            names[(e["name"], e["pid"], e.get("tid") if e["name"] == "thread_name" else 0)] = e["args"]["name"]
    timed = [e for e in events if e.get("ph") in "XBbie" and e.get("ts")]
    first = min(e["ts"] for e in timed)
    print(f"TRACE {path.name}: {len(events)} events, {(max(e['ts'] for e in timed) - first) / 1e6:.1f} s")

    def where(e: dict) -> str:
        return f"{names.get(('process_name', e['pid'], 0), e['pid'])}/{names.get(('thread_name', e['pid'], e['tid']), e['tid'])}"

    for e in sorted(timed, key=lambda e: -e.get("dur", 0))[:14]:
        if e.get("dur", 0) > 2e6:
            print(f"   LONG +{(e['ts'] - first) / 1000:.0f} {where(e)}: {told(e)}")
    begun = {}
    for e in timed:
        key = (e["pid"], e.get("cat"), e["name"], str(e.get("id", e.get("id2"))))
        if e["ph"] == "b":
            begun[key] = e
        elif e["ph"] == "e" and key in begun and e["ts"] - begun[key]["ts"] > 3e6:
            b = begun.pop(key)
            print(f"   SPAN +{(b['ts'] - first) / 1000:.0f} for {(e['ts'] - b['ts']) / 1000:.0f} ms {where(b)}: {told(b)}")
    threads = collections.defaultdict(list)
    for e in timed:
        if e["ph"] == "X" and names.get(("process_name", e["pid"], 0)) == "Browser":
            threads[(e["pid"], e["tid"])].append(e)
    for own in threads.values():
        own.sort(key=lambda e: e["ts"])
        if len(own) < 20:
            continue
        gap, at = max((b["ts"] - a["ts"] - a.get("dur", 0), i) for i, (a, b) in enumerate(zip(own, own[1:], strict=False)))
        if gap < 1e6:
            continue
        print(f"   PAUSE of {gap / 1000:.0f} ms in {where(own[0])}, {len(own)} events")
        for e in own[max(0, at - 9):at + 1]:
            print(f"      before +{(e['ts'] - first) / 1000:.0f} {told(e)}")
        for e in own[at + 1:at + 22]:
            print(f"      after  +{(e['ts'] - first) / 1000:.0f} {told(e)}")
    sys.stdout.flush()


server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Page)
threading.Thread(target=server.serve_forever, daemon=True).start()
address = f"http://127.0.0.1:{server.server_port}/"
trace = Path("trace.json").resolve()


def stacks() -> None:
    """The stacks of the browser process while it keeps the program waiting."""
    for process in psutil.process_iter(["name"]):
        if process.info["name"] == "msedgewebview2.exe" and not any(a.startswith("--type=") for a in process.cmdline()):
            print(f"STACKS of {process.pid}", flush=True)
            symbols = "srv*C:\\symbols*https://msdl.microsoft.com/download/symbols"
            cdb = r"C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe"
            try:
                subprocess.run([cdb, "-pv", "-p", str(process.pid), "-y", symbols, "-c",
                                "!sym noisy; .reload /f msedge.dll; !sym quiet; lmvm msedge; .lines -d; ~0kc 90; ~*kc 40; q"], timeout=1500)
            except subprocess.TimeoutExpired:
                print("STACKS took too long")
            sys.stdout.flush()


def run(env: dict[str, str], folder: str, look: bool) -> tuple[int, list[str], bool]:
    """Starts the program once; looks at a slow start when asked to."""
    app = subprocess.Popen([program, folder, address], env=env, stdout=subprocess.PIPE, text=True)
    lines: list[str] = []
    reader = threading.Thread(target=lambda: lines.extend(app.stdout), daemon=True)
    reader.start()
    looked = False
    while look and not looked and app.poll() is None:
        seen = len(lines)
        time.sleep(1.8)
        waits_for = env["ORDER"][-1] if lines and lines[-1].split()[0] in ("environment", "blank") else ""
        if len(lines) == seen and waits_for == "n" and app.poll() is None:
            looked = True
            stacks()
    code = app.wait(1800)
    reader.join(10)
    return code, lines, looked


program, minutes = os.path.abspath(sys.argv[1]), float(sys.argv[2])
for number, case in enumerate(sys.argv[3:]):
    order, _, options = case.partition("|")
    folder = os.path.join(os.environ["LOCALAPPDATA"], f"bare-{number}")
    env = os.environ | {"ORDER": order}
    if os.environ.get("TRACE"):
        env["HOLD"] = "6000"
        options += f" --trace-startup --trace-startup-format=json --trace-startup-file={trace} --trace-startup-duration=8"
    if options:
        env["WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS"] = options.strip()
    rounds: list[dict[str, int]] = []
    bad = traces = looks = 0
    deadline = time.monotonic() + 60 * minutes
    while time.monotonic() < deadline:
        if os.environ.get("FRESH"):
            folder = os.path.join(os.environ["LOCALAPPDATA"], f"bare-{number}-{time.time_ns()}")
        if os.environ.get("COLD"):
            emptied = empty_the_file_cache()
            if not rounds:
                print("emptied the file cache:", emptied)
        look = {"first": not rounds, "later": len(rounds) > 1}.get(os.environ.get("STACKS", ""), False)
        code, lines, looked = run(env, folder, look and looks < 1)
        looks += looked
        steps = [(line.split()[0], int(line.split()[1])) for line in lines if len(line.split()) == 2]
        engine = [p for p in psutil.process_iter(["name"]) if p.info["name"] == "msedgewebview2.exe"]
        psutil.wait_procs(engine, timeout=60)
        if code or not steps or steps[-1][0] != "page":
            bad += 1
            continue
        took = {"all": steps[-1][1]}
        for (_, before), (name, at) in zip([("", 0)] + steps, steps, strict=False):
            took[name] = at - before
        rounds.append(took)
        if os.environ.get("TRACE") and trace.exists():
            if len(rounds) > 1 and took["all"] > 2500 and traces < 3:
                traces += 1
                print(f"TRACED a start of {took}")
                kept = trace.with_name(f"slow-{number}-{traces}.json")
                trace.replace(kept)
                read_trace(kept)
            elif len(rounds) > 1 and took["all"] <= 2500 and not Path("quick.json").exists():
                trace.replace("quick.json")
            else:
                trace.unlink()
    print(f"BARE [{case}]: the first start of all took {rounds[0]}")
    print(f"BARE [{case}]: step {order[-1]} of each start: {[r[order[-1]] for r in rounds[1:]][:120]}")
    rounds = rounds[1:]
    slow = [r for r in rounds if r["all"] > 2500]
    usual = [r for r in rounds if r["all"] <= 2500]
    print(f"BARE [{case}]: {len(slow)} slow of {len(rounds)}, {bad} bad"
          + "".join(f"; {what} " + ", ".join(f"{k} {statistics.median(r[k] for r in them):.0f}" for k in them[0])
                    for what, them in (("usual", usual), ("slow", slow)) if them), flush=True)
