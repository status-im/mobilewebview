"""The zoom factor."""

import pytest
from testapp import SOON, TIMEOUT, App, is_magenta, wait_until


def width_of_square(app: App) -> int:
    """How wide the square of 100 pixels in the corner of the page looks."""
    picture = app.picture(app.view["place"])
    return sum(is_magenta(picture.getpixel((x, 5))) for x in range(picture.width))


def wait_for_width(app: App, width: int, timeout: float = TIMEOUT) -> None:
    wait_until(lambda: abs(width_of_square(app) - width) <= 1, f"a square {width} wide", timeout)


@pytest.fixture
def zoomed(app: App) -> App:
    """A page at 150 %."""
    app.open("zoom")
    app.go("/square.html")
    wait_for_width(app, 100)
    app.invoke("zoom_in")
    app.invoke("zoom_in")
    assert app.view["zoomFactor"] == 1.5
    return app


def test_zoom_scales_the_page(zoomed: App) -> None:
    wait_for_width(zoomed, 150)
    zoomed.invoke("reset")
    wait_for_width(zoomed, 100)


def test_zoom_stays_after_a_reload(zoomed: App) -> None:
    zoomed.load("reload")
    wait_for_width(zoomed, 150, timeout=SOON)


def test_zoom_stays_on_the_next_page(zoomed: App) -> None:
    zoomed.go("/square.html?next")
    wait_for_width(zoomed, 150, timeout=SOON)
