"""After every scenario: is the window of the test-app still drawn? The first empty picture is noted with the system's log."""

import subprocess
import time

import pytest
from PIL import Image

seen = {}


def is_empty(path):
    with Image.open(path) as picture:
        return all(low == high == 0 for low, high in picture.convert("RGBA").getextrema())


def look(app, results, scenario):
    notes = results / "watch.txt"
    state = seen.setdefault(id(app), {"good": time.time(), "after": "the start", "empty": False, "pictures": 0})
    if state["empty"]:
        return
    path = results / "watch.png"
    try:
        app.call("screenshot", path=str(path))
        empty = is_empty(path)
    except Exception as error:
        with notes.open("a") as out:
            print(f"NO PICTURE after {scenario}: {error!r}", file=out)
        return
    state["pictures"] += 1
    if not empty:
        state.update(good=time.time(), after=scenario)
        return
    state["empty"] = True
    since = time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(state["good"] - 2))
    with notes.open("a") as out:
        print(f"EMPTY after {scenario}, good after {state['after']}, {state['pictures']} pictures, since {since}", file=out)
    wanted = 'process IN {"MobileWebViewTest", "kernel", "WindowServer"} OR process BEGINSWITH "com.apple.WebKit"'
    log = ["/usr/bin/log", "show", "--start", since, "--info", "--debug", "--style", "compact", "--predicate", wanted]
    with (results / "system.log").open("ab") as out:
        subprocess.run(log, stdout=out, stderr=out, timeout=240, check=False)


@pytest.hookimpl(wrapper=True, tryfirst=True)
def pytest_runtest_teardown(item):
    launcher = item.funcargs.get("launcher") if hasattr(item, "funcargs") else None
    app = launcher.running if launcher else None
    if app is not None:
        look(app, launcher.results, item.name)
    return (yield)
