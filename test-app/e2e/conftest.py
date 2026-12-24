"""Fixtures of the scenarios. How to run them: README.md."""

from __future__ import annotations

import json
import re
import shutil
from collections.abc import Iterator
from pathlib import Path

import pytest

pytest.register_assert_rewrite("testapp")

from desktop import Desktop, picture_of_screen
from testapp import App, Launcher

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
    parser.addoption("--live", action="store_true", help="let scenarios open sites of others")


def known_gaps() -> dict[tuple[str, str], str]:
    gaps = {}
    for line in (HERE / "known_gaps.txt").read_text().splitlines():
        if line.strip() and not line.startswith("#"):
            platform, scenario, reason = (field.strip() for field in line.split("|"))
            gaps[platform, scenario] = reason
    return gaps


@pytest.fixture(scope="session")
def launcher(request: pytest.FixtureRequest) -> Iterator[Launcher]:
    options = request.config.getoption
    launcher = Launcher(options("--app"), options("--results"), in_foreground=options("--desktop"))
    try:
        assert launcher.app().capabilities["available"], "the test-app finds no web engine on this machine"
        yield launcher
        launcher.quit()
    finally:
        launcher.kill()


@pytest.fixture
def app(launcher: Launcher, request: pytest.FixtureRequest) -> Iterator[App]:
    """The test-app on its home screen."""
    scenario = request.node
    shutil.rmtree(folder_of(launcher, scenario.name), ignore_errors=True)
    for name in ("desktop", "live"):
        if scenario.get_closest_marker(name) and not request.config.getoption(f"--{name}"):
            pytest.skip(f"needs --{name}")
    app = launcher.app()
    for marker in scenario.iter_markers("needs"):
        if not app.capabilities[marker.args[0]]:
            pytest.skip(f"{app.platform}: {marker.args[0]} is false")
    if reason := known_gaps().get((app.platform, scenario.name)):
        always = not reason.startswith("sometimes")
        scenario.add_marker(pytest.mark.xfail(reason=reason, strict=always, raises=AssertionError))

    yield app

    if scenario.stash.get(FAILED, False):
        launcher.kill()
    else:
        launcher.app().call("go_home")


@pytest.fixture
def desktop(app: App) -> Desktop:
    return Desktop(app.state()["window"]["scale"])


@pytest.hookimpl(wrapper=True)
def pytest_runtest_makereport(item: pytest.Item, call: pytest.CallInfo[None]) -> Iterator[None]:
    report = yield
    skipped = call.excinfo is not None and isinstance(call.excinfo.value, pytest.skip.Exception)
    if call.when != "teardown" and call.excinfo is not None and not skipped:
        item.stash[FAILED] = True
        if report.failed and "launcher" in item.funcargs:
            describe_failure(item.funcargs["launcher"], item.name, item.config.getoption("--desktop"))
    return report


def folder_of(launcher: Launcher, scenario: str) -> Path:
    return launcher.results / re.sub(r"\W+", "-", scenario)


def describe_failure(launcher: Launcher, scenario: str, with_screen: bool) -> None:
    """Leaves the state, the journal of the views and pictures in a folder of the scenario."""
    folder = folder_of(launcher, scenario)
    folder.mkdir(exist_ok=True)
    try:
        if with_screen:
            picture_of_screen().save(folder / "screen.png")
        app = launcher.running
        if app is None:
            return
        (folder / "state.json").write_text(json.dumps(app.state(), indent=2), encoding="utf-8")
        (folder / "events.txt").write_text("\n".join(app.events()), encoding="utf-8")
        (folder / "requests.json").write_text(json.dumps(app.requests(""), indent=2), encoding="utf-8")
        app.call("screenshot", path=str(folder / "app.png"))
    except Exception as error:  # noqa: BLE001
        (folder / "app.txt").write_text(repr(error), encoding="utf-8")
