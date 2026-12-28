"""Trial, not for the repository: is it there at the next start what a site wrote right before the app was closed?"""

import time
from collections import Counter

import pytest
from testapp import App, Launcher, wait_until

ROUNDS = 100


def ask(app: App, action: str) -> dict[str, str]:
    app.invoke(action)
    return wait_until(lambda: app.screen["probe"], f"the page to {action}")


def read(launcher: Launcher) -> dict[str, str]:
    app = launcher.app()
    app.open("localstorage")
    return ask(app, "read")


@pytest.mark.parametrize(("before_quit", "before_start"), [(0, 0), (0, 2), (1.5, 0)])
def test_quit(launcher: Launcher, before_quit: float, before_start: float) -> None:
    seen: Counter[str] = Counter()
    for _ in range(ROUNDS):
        value = f"written-{time.time_ns()}"
        app = launcher.app()
        app.open("localstorage")
        app.set(value=value)
        ask(app, "write")
        time.sleep(before_quit)
        launcher.quit()
        time.sleep(before_start)
        first = read(launcher)
        if first == {"ls": value}:
            seen["there"] += 1
            continue
        launcher.quit()
        time.sleep(1)
        seen["there only at the second start" if read(launcher) == {"ls": value} else "lost"] += 1
        print("   ", value, "but", first)
    print(f"\nQUIT after {before_quit} s, START after {before_start} s:", dict(seen))
