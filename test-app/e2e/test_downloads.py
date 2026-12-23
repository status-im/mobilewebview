"""Downloads: what starts one, and what the app can do with it."""

from pathlib import Path
from string import ascii_lowercase
from typing import Any

import pytest
from testapp import SITE_FILES, App, wait_until

MIB = 1024 * 1024

# A link of the page /downloads.html: the name and the content of its file.
LINKS = {
    "attachment": ("notes.txt", (SITE_FILES / "notes.txt").read_bytes()),
    "zip": ("archive.zip", (SITE_FILES / "archive.zip").read_bytes()),
    "named": ("renamed.txt", (SITE_FILES / "notes.txt").read_bytes()),
    "data": ("data.txt", b"made by the page"),
    "blob": ("blob.txt", b"made by the page"),
}


def latest(app: App) -> dict[str, Any]:
    downloads = app.screen["downloads"]
    return downloads[-1] if downloads else {"state": "none"}


def wait_for(app: App, state: str) -> dict[str, Any]:
    wait_until(lambda: latest(app)["state"] == state, f"a download that is {state}")
    return latest(app)


def content(download: dict[str, Any]) -> bytes:
    return Path(download["path"]).read_bytes()


def start_large(app: App, size: int) -> None:
    """A download of so many MiB, 1.6 of them a second."""
    app.set(largeUrl=f"{app.site}/save/large-{size}.bin")
    app.invoke("download_large")
    wait_for(app, "InProgress")
    wait_for_more(app)


def wait_for_more(app: App) -> None:
    received = latest(app)["receivedBytes"]
    wait_until(lambda: latest(app)["receivedBytes"] > received, "more of the file")


@pytest.mark.parametrize("mode", ["standard", "incognito"])
@pytest.mark.parametrize("link", LINKS)
def test_link_of_a_page_is_saved(app: App, link: str, mode: str) -> None:
    app.open("downloads")
    app.invoke(f"set_{mode}")
    app.load("invoke", action="load_page")
    app.click(link)

    download = wait_for(app, "Completed")
    assert (download["suggestedFileName"], content(download)) == LINKS[link]
    assert len(app.screen["downloads"]) == 1


def test_app_saves_an_address(app: App) -> None:
    app.open("downloads")
    app.invoke("url_small")
    assert content(wait_for(app, "Completed")) == (SITE_FILES / "page.pdf").read_bytes()


def test_app_decides_on_a_download(app: App) -> None:
    app.open("downloads")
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
    app.open("downloads")
    start_large(app, 8)
    app.invoke("cancel_latest")
    path = Path(wait_for(app, "Cancelled")["path"])
    wait_until(lambda: not path.exists(), "the file to go", timeout=3)


@pytest.mark.parametrize("mode", ["standard", "incognito"])
def test_paused_download_goes_on(app: App, mode: str) -> None:
    app.open("downloads")
    app.invoke(f"set_{mode}")
    start_large(app, 8)
    for _ in range(3):
        app.invoke("pause_latest")
        wait_for(app, "Paused")
        app.invoke("resume_latest")
        wait_for(app, "InProgress")
        wait_for_more(app)

    # Every part in its place: the file is the alphabet over and over.
    file = content(wait_for(app, "Completed"))
    assert len(file) == 8 * MIB
    assert file == (ascii_lowercase.encode() * (8 * MIB // 26 + 1))[: 8 * MIB]


def test_failed_download_can_be_tried_again(app: App) -> None:
    app.open("downloads")
    # The screen saves from a host that is not there, and tries again once.
    app.invoke("retry")
    wait_until(lambda: app.screen["verdicts"]["retry"] != "unknown", "the verdict")
    assert app.screen["verdicts"]["retry"] == "pass", app.screen["details"]["retry"]
    assert [download["state"] for download in app.screen["downloads"]] == ["Interrupted", "Interrupted"]


def test_download_ends_with_its_profile(app: App) -> None:
    app.open("downloads")
    start_large(app, 8)
    app.invoke("set_incognito")
    wait_for(app, "Cancelled")
