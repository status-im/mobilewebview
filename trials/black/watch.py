"""After every scenario: is the window of the test-app still drawn? An app that has lost it makes way for a new one."""

import subprocess
import time

import pytest
from PIL import Image

lives = []


def is_empty(path):
    with Image.open(path) as picture:
        return all(low == high == 0 for low, high in picture.convert("RGBA").getextrema())


def look(app, results, scenario):
    if not lives or lives[-1]["app"] is not app:
        lives.append({"app": app, "scenarios": 0, "lost": False, "good": time.time()})
    life = lives[-1]
    life["scenarios"] += 1
    path = results / "watch.png"
    app.call("screenshot", path=str(path))
    if not is_empty(path):
        life["good"] = time.time()
        return False
    life["lost"] = True
    since = time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(life["good"] - 1))
    log = ["/usr/bin/log", "show", "--start", since, "--info", "--style", "compact", "--predicate", 'process == "MobileWebViewTest" AND sender == "Metal"']
    with (results / "metal.log").open("ab") as out:
        out.write(f"### {scenario}\n".encode())
        subprocess.run(log, stdout=out, stderr=out, timeout=240, check=False)
    return True


@pytest.hookimpl(wrapper=True, tryfirst=True)
def pytest_runtest_teardown(item):
    launcher = item.funcargs.get("launcher") if hasattr(item, "funcargs") else None
    app = launcher.running if launcher else None
    lost = app is not None and look(app, launcher.results, item.name)
    answer = yield
    if lost:
        launcher.kill()
    return answer


def pytest_terminal_summary(terminalreporter):
    done = sum(life["scenarios"] for life in lives)
    lost = [life["scenarios"] for life in lives if life["lost"]]
    terminalreporter.write_line(f"LIVES {len(lives)} apps, {done} scenarios, {len(lost)} windows lost after {lost}")
