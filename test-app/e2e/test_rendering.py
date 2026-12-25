"""What the window shows: the size of the page, its snapshot, the page behind a dialog of the app."""

import pytest
from testapp import App, is_magenta, wait_until


@pytest.mark.parametrize(("width", "height"), [(700, 500), (960, 660)])
def test_page_follows_the_size_of_the_window(app: App, width: int, height: int) -> None:
    app.open("navigation")
    app.call("set_window", width=width, height=height)
    wait_until(lambda: app.view["place"]["width"] == width, "the item to follow")
    place = app.view["place"]
    size = pytest.approx([place["width"], place["height"]], abs=1)
    wait_until(lambda: app.js("[innerWidth, innerHeight]") == size, "the page to follow")


def test_snapshot_shows_the_page(app: App) -> None:
    app.open("rendering")
    app.go("/colour/ff00ff")
    app.invoke("open_dialog")
    wait_until(lambda: app.screen["snapshotReady"], "the snapshot")
    snapshot = app.call("find_item", text="snapshot")
    wait_until(lambda: is_magenta(app.colour(snapshot)), "the page in the snapshot")


# A page behind the window of another program is hidden all the time.
@pytest.mark.desktop
def test_page_rests_behind_a_dialog_of_the_app(app: App) -> None:
    def wait_for_visibility(state: str) -> None:
        wait_until(lambda: app.js("document.visibilityState") == state, f"a {state} page")

    app.open("rendering")
    wait_for_visibility("visible")
    app.invoke("open_dialog")
    wait_for_visibility("hidden")
    app.invoke("close_dialog")
    wait_for_visibility("visible")
