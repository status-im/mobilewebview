"""The zoom factor."""

import pytest
from testapp import App, wait_until


def room(app: App) -> int:
    """How many pixels of its own the page has for a line."""
    return app.js("document.body.clientWidth")


@pytest.fixture
def zoomed(app: App) -> tuple[App, int]:
    """A page at 150 %, and the room it has there."""
    app.open("zoom")
    width = room(app)
    app.invoke("zoom_in")
    app.invoke("zoom_in")
    assert app.view["zoomFactor"] == 1.5
    return app, pytest.approx(width / 1.5, abs=1)


def test_zoom_scales_the_page(zoomed: tuple[App, int]) -> None:
    app, width = zoomed
    wait_until(lambda: room(app) == width, "a page that is half as large again")


def test_zoom_stays_after_a_reload(zoomed: tuple[App, int]) -> None:
    app, width = zoomed
    app.load("reload")
    wait_until(lambda: room(app) == width, "the same zoom", timeout=3)


def test_zoom_stays_on_the_next_page(zoomed: tuple[App, int]) -> None:
    app, width = zoomed
    app.go("/page/One")
    wait_until(lambda: room(app) == width, "the same zoom", timeout=3)
