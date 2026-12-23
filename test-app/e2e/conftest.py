"""Fixtures of the scenarios. How to run them: README.md."""

from __future__ import annotations

import json
import os
import re
import sys
from collections.abc import Iterator
from pathlib import Path

import pytest

pytest.register_assert_rewrite("testapp")

from desktop import Desktop, picture_of_screen  # noqa: E402
from testapp import App  # noqa: E402

HERE = Path(__file__).parent
FAILED = pytest.StashKey[bool]()


def pytest_addoption(parser: pytest.Parser) -> None:
    parser.addoption("--app", type=Path, required=True, help="the test-app: its program file")
    parser.addoption("--results", type=Path, default=HERE / "results", help="where the reports of failures go")
    parser.addoption(
        "--desktop",
        action="store_true",
        help="let scenarios look at the screen, move the mouse and type: only on a machine nobody uses",
    )


def known_gaps() -> dict[tuple[str, str], str]:
    gaps = {}
    for line in (HERE / "known_gaps.txt").read_text().splitlines():
        if line.strip() and not line.startswith("#"):
            platform, scenario, reason = (field.strip() for field in line.split("|"))
            gaps[platform, scenario] = reason
    return gaps


class Launcher:
    """Keeps one test-app for all scenarios, and starts a new one after a failure."""

    def __init__(self, config: pytest.Config) -> None:
        self._program = config.getoption("--app").absolute()
        self.results = config.getoption("--results").absolute()
        self.results.mkdir(parents=True, exist_ok=True)
        self._app: App | None = None

    def app(self) -> App:
        if self._app is None:
            self._app = App(self._program, self.results / "app.log")
        return self._app

    def stop(self) -> None:
        if self._app is not None:
            self._app.stop()
            self._app = None

    def restart(self) -> App:
        self.stop()
        return self.app()


@pytest.fixture(scope="session")
def launcher(request: pytest.FixtureRequest) -> Iterator[Launcher]:
    launcher = Launcher(request.config)
    assert launcher.app().capabilities["available"], "the test-app finds no web engine on this machine"
    yield launcher
    launcher.stop()


@pytest.fixture
def app(launcher: Launcher, request: pytest.FixtureRequest) -> Iterator[App]:
    """The test-app on its home screen."""
    scenario = request.node
    if scenario.get_closest_marker("desktop") and not request.config.getoption("--desktop"):
        pytest.skip("needs --desktop")
    app = launcher.app()
    for marker in scenario.iter_markers("needs"):
        if not app.capabilities[marker.args[0]]:
            pytest.skip(f"{app.platform}: {marker.args[0]} is false")
    if reason := known_gaps().get((app.platform, scenario.name)):
        scenario.add_marker(pytest.mark.xfail(reason=reason, strict=True))

    yield app

    if scenario.stash.get(FAILED, False) or not launcher.app().is_alive():
        launcher.stop()
    else:
        launcher.app().call("go_home")


@pytest.fixture
def desktop(app: App) -> Desktop:
    return Desktop(app.state()["window"]["scale"])


@pytest.hookimpl(wrapper=True)
def pytest_runtest_makereport(item: pytest.Item, call: pytest.CallInfo[None]) -> Iterator[None]:
    report = yield
    if call.when == "call" and call.excinfo is not None:
        item.stash[FAILED] = True
        if report.failed and "launcher" in item.funcargs:
            describe_failure(item.funcargs["launcher"], item.name, item.config.getoption("--desktop"))
    return report


def describe_failure(launcher: Launcher, scenario: str, with_screen: bool) -> None:
    """Leaves the state, the journal of the views and pictures in a folder of the scenario."""
    folder = launcher.results / re.sub(r"\W+", "-", scenario)
    folder.mkdir(exist_ok=True)
    if with_screen:
        picture_of_screen().save(folder / "screen.png")
    try:
        app = launcher.app()
        (folder / "state.json").write_text(json.dumps(app.state(), indent=2))
        (folder / "events.txt").write_text("\n".join(app.call("events")["events"]))
        app.call("screenshot", path=str(folder / "app.png"))
    except Exception as error:  # noqa: BLE001
        (folder / "app.txt").write_text(repr(error))
