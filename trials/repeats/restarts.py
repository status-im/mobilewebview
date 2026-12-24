"""Writes a cookie, quits the app, starts it at once and reads the cookie, over and over."""

import os
import re
import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "test-app" / "e2e"))

from testapp import App, wait_until

program, results, minutes, before = Path(sys.argv[1]), Path(sys.argv[2]), float(sys.argv[3]), sys.argv[4]
results.mkdir(parents=True, exist_ok=True)
data = Path(os.environ["LOCALAPPDATA"])


def lockfiles() -> list[Path]:
    return list(data.glob("*/WebView2/EBWebView/lockfile"))


def first_view_ms(app: App) -> int:
    """From the first load that was asked for to the view."""
    start = None
    for event in app.events():
        if m := re.match(r"(\d+) (\S+) loading = true", event):
            start = start or int(m[1])
        if start and (m := re.match(r"(\d+) (\S+) loadProgress = 10", event)):
            return int(m[1]) - start
    return -1


deadline = time.monotonic() + 60 * minutes
rounds = lost = broken = 0
slow: list[int] = []
ends: list[int] = []
app = App(program, results / "app.log", in_foreground=True)
while time.monotonic() < deadline:
    rounds += 1
    try:
        if before == "views":
            app.open("profile-isolation")
            app.invoke("run_test")
            wait_until(lambda: app.screen["phase"] == "done", "the verdict")
            app.open("origin")
            app.invoke("run_test")
            wait_until(lambda: app.screen["verdict"] != "unknown", "the verdict")
        value = f"written-{time.time_ns()}"
        app.open("cookies")
        app.set(value=value)
        app.invoke("write")
        wait_until(lambda: app.screen["probe"], "the page to write")
        app.quit()
        quit_at = time.monotonic()
        if before == "alone-waits":
            while lockfiles() and time.monotonic() - quit_at < 30:
                time.sleep(0.02)
            ends.append(round(1000 * (time.monotonic() - quit_at)))
        app = App(program, results / "app.log", in_foreground=True)
        app.open("cookies")
        app.invoke("read")
        wait_until(lambda: app.screen["probe"], "the page to read")
        took = first_view_ms(app)
        slow.append(took)
        if app.screen["probe"] != {"cookie": value}:
            lost += 1
            print(f"LOST in round {rounds}: {app.screen['probe']}, the first view took {took} ms", flush=True)
        elif took > 2500:
            print(f"SLOW in round {rounds}: {took} ms, the cookie is there", flush=True)
    except Exception as error:
        broken += 1
        print(f"BROKEN {rounds}: {type(error).__name__}: {str(error)[:300]}", flush=True)
        app.kill()
        app = App(program, results / "app.log", in_foreground=True)
app.quit()
slow.sort()
print(f"TOTAL restarts {before}: {lost} lost of {rounds}, {broken} broken; the first view took {slow[len(slow) // 2]} ms, "
      f"at most {slow[-5:]}; over 2.5 s {sum(s > 2500 for s in slow)}", flush=True)
if ends:
    ends.sort()
    print(f"TOTAL the engine ended {ends[len(ends) // 2]} ms after the app, at most {ends[-5:]}", flush=True)
for dump in data.glob("*/WebView2/EBWebView/Crashpad/**/*.dmp"):
    print("DUMP", dump, dump.stat().st_size, time.strftime("%H:%M:%S", time.gmtime(dump.stat().st_mtime)))
    shutil.copy(dump, results / dump.name)
