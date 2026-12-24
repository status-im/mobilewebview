"""Does one thing with the test-app over and over, and says how often it went wrong."""

import os
import re
import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "test-app" / "e2e"))

from testapp import App, wait_until

what, program, results, minutes = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3]), float(sys.argv[4])
results.mkdir(parents=True, exist_ok=True)


def cookies(app: App) -> None:
    app.open("profile-isolation")
    app.invoke("run_test")
    start = time.monotonic()
    try:
        wait_until(lambda: app.screen["phase"] == "done", "the verdict", timeout=30)
    except AssertionError:
        print(f"STALL in round {runs}: {[event for event in app.events()[-60:] if 'load' in event][-4:]}", flush=True)
        try:
            wait_until(lambda: app.screen["phase"] == "done", "the verdict", timeout=float(os.environ.get("LIMIT", 30)))
        finally:
            print(f"STALL in round {runs} took {time.monotonic() - start:.0f} s", flush=True)
    assert app.screen["verdict"] == "pass", app.screen["detail"]


def private(app: App) -> None:
    app.open("downloads")
    app.load("invoke", action="set_incognito")
    app.load("invoke", action="load_page")


deadline = time.monotonic() + 60 * minutes
runs = bad = 0
app = None
while time.monotonic() < deadline:
    runs += 1
    try:
        if app is None:
            app = App(program, results / "app.log", in_foreground=True)
        {"cookies": cookies, "fresh": cookies, "private": private}[what](app)
        app.call("go_home")
        if what == "fresh":
            app.kill()
            app = None
    except Exception as error:
        bad += 1
        print(f"BAD {runs}: {type(error).__name__}: {str(error)[:700]}", flush=True)
        try:
            print("\n".join(app.events()[-40:]), flush=True)
        except Exception as more:
            print(repr(more), flush=True)
        if app:
            app.kill()
        app = None
if app:
    app.kill()
print(f"TOTAL {what}: {bad} bad of {runs}", flush=True)
log = (results / "app.log").read_text(errors="replace").splitlines()
print("\n".join(line for line in log if "PROCESS FAILED" in line))
waits = sorted(int(line.split()[-2]) for line in log if "HOLDER READY" in line)
if waits:
    print(f"TOTAL waits for a holder: {len(waits)}, median {waits[len(waits) // 2]} ms, longest {waits[-5:]} ms")
calls = [(int(m[1]), int(m[2]), m[0]) for line in log if (m := re.search(r'title = "localStorage (\d+) cookie (\d+)"', line))]
print(f"TOTAL calls: {len(calls)}, over 2 s: localStorage {sum(c[0] > 2000 for c in calls)}, cookie {sum(c[1] > 2000 for c in calls)}")
for line in log:
    if (m := re.search(r'title = "localStorage (\d+) cookie (\d+)"', line)) and max(int(m[1]), int(m[2])) > 2000:
        print("SLOWCALL", line)
for data in Path(os.environ["LOCALAPPDATA"]).glob("*/WebView2/EBWebView/Crashpad"):
    for dump in data.rglob("*.dmp"):
        print("DUMP", dump, dump.stat().st_size)
        shutil.copy(dump, results / dump.name)
