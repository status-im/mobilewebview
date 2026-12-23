"""What a person sees and does: with the real screen, mouse and keyboard."""

import pytest
from desktop import Desktop
from testapp import App, wait_until

pytestmark = pytest.mark.desktop


def is_magenta(colour: tuple[int, int, int]) -> bool:
    red, green, blue = colour
    return red > 180 and green < 90 and blue > 180


def test_page_is_seen_where_its_item_is(app: App, desktop: Desktop) -> None:
    app.open("rendering")
    app.go("/colour/ff00ff")
    place = app.view["place"]
    inside = [(0.02, 0.03), (0.98, 0.03), (0.5, 0.5), (0.02, 0.97), (0.98, 0.97)]
    above = (0.5, -0.03)

    wait_until(lambda: all(map(is_magenta, desktop.colours(place, inside))), "the page on the screen")
    assert not is_magenta(desktop.colours(place, [above])[0])

    app.call("go_home")
    wait_until(lambda: not any(map(is_magenta, desktop.colours(place, inside))), "the page to go")


def test_person_types_into_the_page_and_into_the_app(app: App, desktop: Desktop) -> None:
    def text_in_page() -> str:
        return app.js("document.getElementById('text').value")

    app.open("navigation")
    app.go("/form.html")
    address = app.view["url"]
    address_field = app.call("find_item", text=address)

    desktop.click(app.place_of("text"))
    desktop.type("page")
    wait_until(lambda: text_in_page() == "page", "the text in the page")

    desktop.click(address_field, x=0.9)
    desktop.type("app")
    wait_until(lambda: app.has_item(address + "app"), "the text in the address field")
    assert text_in_page() == "page"

    desktop.click(app.place_of("text"), x=0.9)
    desktop.type("2")
    wait_until(lambda: text_in_page() == "page2", "more text in the page")
