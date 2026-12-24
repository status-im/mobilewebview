"""Downloads: what starts one, and what the app can do with it."""

import os
import time
from pathlib import Path
from string import ascii_lowercase
from typing import Any

import pytest
from testapp import SITE_FILES, SOON, App, wait_until

# The bytes of /save/large-32.bin.
LARGE = 32 * 1024 * 1024
ENDED = ("Completed", "Cancelled", "Interrupted")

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
    """Waits until the latest download is in this state, or has ended in another."""

    def settled() -> dict[str, Any] | None:
        download = latest(app)
        return download if download["state"] in (state, *ENDED) else None

    download = wait_until(settled, f"a download that is {state}")
    assert download["state"] == state, download
    return download


def content(download: dict[str, Any]) -> bytes:
    return Path(download["path"]).read_bytes()


def start_large(app: App) -> None:
    """A download that takes 20 s, or as long as the site is slow."""
    app.call("site_slow", on=True)
    app.set(largeUrl=f"{app.site}/save/large-32.bin")
    app.invoke("download_large")
    wait_for_more(app)


def wait_for_more(app: App) -> None:
    received = wait_for(app, "InProgress")["receivedBytes"]
    wait_until(lambda: wait_for(app, "InProgress")["receivedBytes"] > received, "more of the file")


def pause(app: App) -> None:
    app.invoke("pause_latest")
    wait_for(app, "Paused")


def resume(app: App) -> None:
    app.invoke("resume_latest")
    wait_for_more(app)


def expect_whole(app: App) -> None:
    """Every part has to end up in its place: the file is the alphabet over and over."""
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
    # A second one for the same click would come a little later.
    time.sleep(1)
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
    start = time.time()
    start_large(app)
    app.invoke("cancel_latest")
    folder = Path(wait_for(app, "Cancelled")["path"]).parent

    # An engine may keep a part under a name of its own.
    def left() -> list[str]:
        return [entry.name for entry in os.scandir(folder) if entry.stat().st_mtime >= start]

    wait_until(lambda: not left(), "the file to go", timeout=SOON)


@both_modes
def test_paused_download_waits_and_goes_on(app: App, mode: str) -> None:
    open_downloads(app, mode)
    start_large(app)
    pause(app)
    # Without a pause all of the file would come in this time.
    app.call("site_slow", on=False)
    time.sleep(2)
    app.call("site_slow", on=True)
    wait_for(app, "Paused")
    resume(app)
    expect_whole(app)


def test_download_goes_on_after_several_pauses(app: App) -> None:
    open_downloads(app)
    start_large(app)
    for _ in range(3):
        pause(app)
        time.sleep(1)
        resume(app)
    expect_whole(app)


def test_download_goes_on_right_after_a_pause(app: App) -> None:
    open_downloads(app)
    start_large(app)
    pause(app)
    resume(app)
    expect_whole(app)


@both_modes
def test_failed_download_can_be_tried_again(app: App, mode: str) -> None:
    open_downloads(app, mode)
    # The site is down for the first try of the screen, and back for the second.
    app.invoke("retry")
    wait_until(lambda: app.screen["verdicts"]["retry"] != "unknown", "the verdict")
    assert [download["state"] for download in app.screen["downloads"]] == ["Interrupted", "Completed"]
    assert content(latest(app)) == (SITE_FILES / "page.pdf").read_bytes()


def test_download_ends_with_its_profile(app: App) -> None:
    open_downloads(app)
    start_large(app)
    app.invoke("set_incognito")
    wait_for(app, "Cancelled")
    wait_until(lambda: app.state()["site"]["transfers"] == 0, "the engine to hang up", timeout=SOON)
