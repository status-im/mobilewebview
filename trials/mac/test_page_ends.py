"""Does a page go on after its screen has closed?"""

import subprocess
import time

from testapp import App, wait_until

ASKED = "/page/still-here"


def alive(app: App) -> str:
    out = subprocess.run(["heap", str(app._process.pid)], capture_output=True, text=True, check=False).stdout
    return " | ".join(" ".join(line.split()) for line in out.splitlines() if "WKWebView" in line and "Conf" not in line)


def ask_on(app: App) -> None:
    app.js(f"(setInterval(() => fetch('{ASKED}'), 100), true)")
    wait_until(lambda: app.requests(ASKED), "the page to ask")


def seconds_until_quiet(app: App) -> float:
    start = time.monotonic()
    while time.monotonic() - start < 20:
        before = len(app.requests(ASKED))
        time.sleep(1)
        if len(app.requests(ASKED)) == before:
            return round(time.monotonic() - start - 1, 1)
    return -1


def test_navigation(app: App) -> None:
    app.open("navigation")
    app.go("/page/One")
    print("BEFORE", alive(app))
    ask_on(app)
    app.call("go_home")
    print("PAGE ENDS navigation:", seconds_until_quiet(app))
    print("AFTER", alive(app))


def test_messages(app: App) -> None:
    app.open("messages")
    ask_on(app)
    app.call("go_home")
    print("PAGE ENDS messages:", seconds_until_quiet(app))
    print("AFTER", alive(app))


def test_other_store(app: App) -> None:
    app.open("downloads")
    app.load("invoke", action="load_page")
    ask_on(app)
    app.load("invoke", action="set_incognito")
    print("PAGE ENDS another store:", seconds_until_quiet(app))
    print("AFTER", alive(app))
    app.call("go_home")
    time.sleep(2)
    print("AFTER home", alive(app))
