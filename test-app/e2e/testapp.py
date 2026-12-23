"""The test-app as a scenario sees it: a program that is driven over a local port."""

from __future__ import annotations

import ctypes
import json
import os
import signal
import socket
import subprocess
import sys
import time
import urllib.request
from collections.abc import Callable
from pathlib import Path
from typing import Any

from PIL import Image

Colour = tuple[int, int, int]


class AppError(Exception):
    """The test-app has ended or refuses a call. That is never a known gap of an engine."""


# The files of the test site.
SITE_FILES = Path(__file__).parent.parent / "web" / "site"
# The first view on a machine can need 20 s: the engine was never started there.
TIMEOUT = 60.0
# For what an engine may not do at all.
SOON = 10.0
# All of it has to be on the screen, also on that of a small virtual machine.
WINDOW = {"width": 900, "height": 640}


def wait_until(check: Callable[[], Any], what: str, timeout: float = TIMEOUT) -> Any:
    """Asks until the answer is true, and gives it back. While the machine stands still, no time is lost."""
    left = timeout
    while True:
        start = time.monotonic()
        answer = check()
        if answer:
            return answer
        assert left > 0, f"waited {timeout:g} s for {what}, last answer: {answer!r}"
        time.sleep(0.05)
        left -= min(time.monotonic() - start, 1)


def free_port() -> int:
    """A port where nothing listens."""
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


def is_magenta(colour: Colour) -> bool:
    """Whether this is #ff00ff, as a screen shows it."""
    red, green, blue = colour
    return red > 180 and green < 90 and blue > 180


class App:
    """A running test-app. In the foreground it takes the keyboard from whoever uses the machine."""

    def __init__(self, program: Path, log: Path, in_foreground: bool) -> None:
        self.log = log
        port = free_port()
        self._address = f"http://127.0.0.1:{port}"
        settings = {"MWV_AGENT_PORT": str(port), "QT_FORCE_STDERR_LOGGING": "1"}
        startup = None
        if not in_foreground and sys.platform == "darwin":
            # Otherwise Qt brings the app to the front.
            settings["QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM"] = "1"
        elif not in_foreground and sys.platform == "win32":
            # Shows the window and leaves the keyboard where it is.
            startup = subprocess.STARTUPINFO(dwFlags=subprocess.STARTF_USESHOWWINDOW, wShowWindow=4)
        with log.open("ab") as output:
            self._process = subprocess.Popen(
                [program], env=os.environ | settings, stdout=output, stderr=subprocess.STDOUT, startupinfo=startup
            )
        try:
            self.platform: str = wait_until(self._answers, "the test-app to start")["platform"]
            self.capabilities: dict[str, bool] = self.call("capabilities")
            self.site: str = self.state()["site"]["url"]
            self.other_site: str = self.state()["site"]["otherUrl"]
        except BaseException:
            self.kill()
            raise

    def _answers(self) -> dict[str, Any] | None:
        self.check_alive()
        try:
            return self._request("/health")
        except OSError:
            return None

    def check_alive(self) -> None:
        code = self._process.poll()
        if code is not None:
            raise AppError(f"the test-app has ended with code {code}")

    def _request(self, path: str, body: dict[str, Any] | None = None) -> dict[str, Any]:
        request = urllib.request.Request(
            self._address + path,
            data=None if body is None else json.dumps(body).encode(),
            headers={"content-type": "application/json"},
        )
        with urllib.request.urlopen(request, timeout=2 * TIMEOUT) as response:
            return json.load(response)

    def quit(self) -> None:
        """Closes it the way a person does, and expects it to end well."""
        self.call("quit")
        code = self._process.wait(TIMEOUT)
        if code != 0:
            raise AppError(f"the test-app has ended with code {code}")

    def kill(self) -> None:
        self._process.terminate()
        self._process.wait(TIMEOUT)

    # The control API

    def call(self, method: str, **params: Any) -> dict[str, Any]:
        """A method of the control API, see test-app/agentcontrol.cpp."""
        try:
            answer = self._request("/rpc", {"method": method, "params": params})
        except OSError:
            self.check_alive()
            raise
        if not answer["ok"]:
            raise AppError(f"{method}: {answer.get('error')}")
        return answer.get("result", {})

    def state(self) -> dict[str, Any]:
        return self.call("state")

    @property
    def view(self) -> dict[str, Any]:
        """The properties of the Web View on the current screen."""
        return self.state()["webView"]

    def expect(self, **properties: Any) -> None:
        """Waits until the view has these properties: an engine may tell of them only after the load."""
        wait_until(lambda: properties.items() <= self.view.items(), f"a view with {properties}")

    @property
    def screen(self) -> dict[str, Any]:
        """What the current screen says about itself, its agentState()."""
        return self.state()["screen"]

    def open(self, screen: str) -> None:
        """Opens a screen and waits for its page, if it has one."""
        self.call("set_window", **WINDOW)
        self.call("open_screen", id=screen)
        if self.state()["webView"]:
            self.call("wait_loaded", timeoutMs=int(TIMEOUT * 1000))

    def has_item(self, text: str) -> bool:
        """Whether something with this text is visible outside of the pages."""
        return self._request("/rpc", {"method": "find_item", "params": {"text": text}})["ok"]

    def invoke(self, action: str) -> None:
        """Does what a button of the current screen does."""
        answer = self.call("invoke", action=action).get("value")
        if isinstance(answer, dict) and not answer.get("ok", True):
            raise AppError(f"{action}: {answer.get('error')}")

    def set(self, **properties: Any) -> None:
        for name, value in properties.items():
            self.call("set_prop", name=name, value=value)

    def events(self, since: int = 0) -> list[str]:
        """The signals of all views, see viewjournal.h."""
        return self.call("events", **{"from": since})["events"]

    def picture(self, place: dict[str, Any]) -> Image.Image:
        """What the window shows in a place, in its own size. The app makes it, not the screen."""
        window = self.state()["window"]
        path = self.log.with_name("window.png")
        self.call("screenshot", path=str(path))
        left, top = place["x"] - window["x"], place["y"] - window["y"]
        box = [left, top, left + place["width"], top + place["height"]]
        with Image.open(path) as whole:
            part = whole.convert("RGB").crop([round(edge * window["scale"]) for edge in box])
        return part.resize((round(place["width"]), round(place["height"])), Image.Resampling.NEAREST)

    def colour(self, place: dict[str, Any]) -> Colour:
        """What the window shows in the middle of a place."""
        picture = self.picture(place)
        return picture.getpixel((picture.width // 2, picture.height // 2))

    # Pages

    def load(self, method: str, **params: Any) -> None:
        """Does what starts a load, by any method, and waits for its page."""
        self.call(method, load=True, **params)
        self.call("wait_loaded", timeoutMs=int(TIMEOUT * 1000))

    def go(self, address: str) -> None:
        """Opens an address, a path is one of the test site."""
        self.load("navigate", url=address if "://" in address else self.site + address)

    def end_renderers(self) -> None:
        """Ends the processes that run the pages of this app, as a crash does."""
        if sys.platform == "darwin":
            # Children of launchd. The system holds the same program responsible for them as for the app:
            # the terminal, if that has started it, and then also for the pages of its other programs.
            owner_of = ctypes.CDLL(None).responsibility_get_pid_responsible_for_pid
            found = subprocess.run(
                ["pgrep", "-f", "com.apple.WebKit.WebContent"], capture_output=True, text=True, check=False
            )
            owner = owner_of(self._process.pid)
            pages = [pid for pid in map(int, found.stdout.split()) if owner_of(pid) == owner]
            if not pages:
                raise AppError("no process of a page was found")
            for pid in pages:
                os.kill(pid, signal.SIGKILL)
        else:
            script = f"""
                $all = Get-CimInstance Win32_Process -Filter "Name='msedgewebview2.exe'"
                $engine = $all | Where-Object ParentProcessId -eq {self._process.pid}
                $pages = $all | Where-Object {{ $_.ParentProcessId -in $engine.ProcessId -and
                    $_.CommandLine -match '--type=renderer' }}
                if (!$pages) {{ throw 'no process of a page was found' }}
                # One may end by itself meanwhile.
                Stop-Process -Force -Id $pages.ProcessId -ErrorAction SilentlyContinue
                exit 0
            """
            subprocess.run(["powershell", "-NoProfile", "-Command", script], check=True)

    def run_js(self, script: str) -> Any:
        """The value of a script in the page, as the app gets it."""
        return self.call("eval_js", script=script, timeoutMs=int(TIMEOUT * 1000)).get("value")

    def js(self, expression: str) -> Any:
        """The value of an expression in the page."""
        value = self.run_js(f"JSON.stringify({expression})")
        return None if value is None else json.loads(value)

    def click(self, element: str) -> None:
        """Clicks an element of the page by its id. A script of the host acts for the user."""
        self.js(f"(document.getElementById('{element}').click(), true)")

    def place_of(self, element: str) -> dict[str, float]:
        """Where an element of the page is on the screen."""
        inside = self.js(f"document.getElementById('{element}').getBoundingClientRect()")
        view = self.view["place"]
        return {
            "x": view["x"] + inside["x"],
            "y": view["y"] + inside["y"],
            "width": inside["width"],
            "height": inside["height"],
        }

    def requests(self, path: str) -> list[dict[str, Any]]:
        """What the test site was asked for at this path so far."""
        return self.call("site_requests", path=path)["requests"]


class Launcher:
    """Keeps one test-app for all scenarios, and starts a new one after a failure."""

    def __init__(self, program: Path, results: Path, in_foreground: bool) -> None:
        self.results = results.absolute()
        self.results.mkdir(parents=True, exist_ok=True)
        self._program = program.absolute()
        self._log = self.results / "app.log"
        self._log.write_bytes(b"")
        self._in_foreground = in_foreground
        self._app: App | None = None

    def app(self) -> App:
        """The running app. If it has died, the caller learns of it, and the next one gets a new app."""
        app, self._app = self._app, None
        if app is None:
            app = App(self._program, self._log, self._in_foreground)
        app.check_alive()
        self._app = app
        return app

    def quit(self) -> None:
        if self._app is not None:
            self._app.quit()
        self._app = None

    def kill(self) -> None:
        app, self._app = self._app, None
        if app is not None:
            app.kill()

    def restart(self) -> App:
        self.quit()
        return self.app()
