"""Downloads: what starts one, and what the app can do with it."""

import time
from pathlib import Path
from string import ascii_lowercase
from typing import Any

import pytest
from testapp import SITE_FILES, App, wait_until

# The bytes of /save/large-32.bin.
LARGE = 32 * 1024 * 1024

# A link of the page /downloads.html: the name and the content of its file.
LINKS = {
    "attachment": ("notes.txt", (SITE_FILES / "notes.txt").read_bytes()),
    "zip": ("archive.zip", (SITE_FILES / "archive.zip").read_bytes()),
    "named": ("renamed.txt", (SITE_FILES / "notes.txt").read_bytes()),
    "data": ("data.txt", b"made by the page"),
    "blob": ("blob.txt", b"made by the page"),
}


both_modes = pytest.mark.parametrize("mode", ["standard", "incognito"])


def open_downloads(app: App, mode: str = "standard") -> None:
    app.open("downloads")
    if mode == "incognito":
        # Another store takes another view, which loads the page again.
        app.load("invoke", action="set_incognito")


def latest(app: App) -> dict[str, Any]:
    downloads = app.screen["downloads"]
    return downloads[-1] if downloads else {"state": "none"}


def wait_for(app: App, state: str) -> dict[str, Any]:
    wait_until(lambda: latest(app)["state"] == state, f"a download that is {state}")
    return latest(app)


def content(download: dict[str, Any]) -> bytes:
    return Path(download["path"]).read_bytes()


def start_large(app: App) -> None:
    """A download that takes 20 s, or as long as the site is slow."""
    app.call("site_slow", on=True)
    app.set(largeUrl=f"{app.site}/save/large-32.bin")
    app.invoke("download_large")
    wait_for(app, "InProgress")
    wait_for_more(app)


def wait_for_more(app: App) -> None:
    received = latest(app)["receivedBytes"]
    wait_until(lambda: latest(app)["receivedBytes"] > received, "more of the file")


def pause_and_go_on(app: App, times: int, pause: float) -> None:
    """Every part has to end up in its place: the file is the alphabet over and over."""
    start_large(app)
    for _ in range(times):
        app.invoke("pause_latest")
        wait_for(app, "Paused")
        time.sleep(pause)
        app.invoke("resume_latest")
        wait_for(app, "InProgress")
        wait_for_more(app)
    # What a pause leaves behind has to spare the download that goes on.
    time.sleep(1)
    app.call("site_slow", on=False)

    file = content(wait_for(app, "Completed"))
    expected = (ascii_lowercase.encode() * (LARGE // 26 + 1))[:LARGE]
    whole = file == expected
    wrong = (at for at, (came, sent) in enumerate(zip(file, expected, strict=False)) if came != sent)
    assert whole, f"{len(file)} bytes of {LARGE}, the first wrong one is {next(wrong, None)}"


@both_modes
@pytest.mark.parametrize("link", LINKS)
def test_link_of_a_page_is_saved(app: App, link: str, mode: str) -> None:
    open_downloads(app, mode)
    app.load("invoke", action="load_page")
    app.click(link)

    download = wait_for(app, "Completed")
    assert (download["suggestedFileName"], content(download)) == LINKS[link]
    assert len(app.screen["downloads"]) == 1


@both_modes
def test_app_saves_an_address(app: App, mode: str) -> None:
    open_downloads(app, mode)
    app.invoke("url_small")
    assert content(wait_for(app, "Completed")) == (SITE_FILES / "page.pdf").read_bytes()


@both_modes
def test_app_decides_on_a_download(app: App, mode: str) -> None:
    open_downloads(app, mode)
    app.invoke("accept_mode_manual")
    app.invoke("url_small")
    wait_for(app, "Requested")
    app.invoke("cancel_latest")
    wait_for(app, "Cancelled")

    app.invoke("clear_list")
    app.invoke("url_small")
    wait_for(app, "Requested")
    app.invoke("accept_latest")
    assert content(wait_for(app, "Completed")) == (SITE_FILES / "page.pdf").read_bytes()


def test_cancelled_download_leaves_no_file(app: App) -> None:
    open_downloads(app)
    start_large(app)
    app.invoke("cancel_latest")
    path = Path(wait_for(app, "Cancelled")["path"])
    wait_until(lambda: not path.exists(), "the file to go", timeout=3)


@both_modes
def test_paused_download_goes_on(app: App, mode: str) -> None:
    open_downloads(app, mode)
    pause_and_go_on(app, times=1, pause=1)


def test_download_goes_on_after_several_pauses(app: App) -> None:
    open_downloads(app)
    pause_and_go_on(app, times=3, pause=1)


def test_download_goes_on_right_after_a_pause(app: App) -> None:
    open_downloads(app)
    pause_and_go_on(app, times=1, pause=0)


@both_modes
def test_failed_download_can_be_tried_again(app: App, mode: str) -> None:
    open_downloads(app, mode)
    # The screen saves from a host that is not there, and tries again once.
    app.invoke("retry")
    wait_until(lambda: app.screen["verdicts"]["retry"] != "unknown", "the verdict")
    assert app.screen["verdicts"]["retry"] == "pass", app.screen["details"]["retry"]
    assert [download["state"] for download in app.screen["downloads"]] == ["Interrupted", "Interrupted"]


def test_download_ends_with_its_profile(app: App) -> None:
    open_downloads(app)
    start_large(app)
    app.invoke("set_incognito")
    wait_for(app, "Cancelled")
