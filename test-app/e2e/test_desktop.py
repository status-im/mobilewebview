"""What a person sees and does: with the real screen, mouse and keyboard."""

import time
from pathlib import Path

import pytest
from desktop import Desktop
from testapp import App, is_magenta, wait_until

pytestmark = pytest.mark.desktop

ANSWER = "document.getElementById('answer').textContent"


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


def test_dialog_of_the_app_lies_over_the_page(app: App, desktop: Desktop) -> None:
    app.open("rendering")
    app.go("/colour/ff00ff")
    app.invoke("open_dialog")
    # With the snapshot it has its final size.
    wait_until(lambda: app.screen["snapshotReady"], "the dialog")

    def page_is_seen(at: dict[str, float]) -> bool:
        return is_magenta(desktop.colours(at, [(0.1, 0.5)])[0])

    wait_until(lambda: not page_is_seen(app.call("find_item", text="Close")), "the button of the dialog on the screen")
    button = app.call("find_item", text="Close")
    app.invoke("close_dialog")
    wait_until(lambda: page_is_seen(button), "the page in its place")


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


def click_for_dialog(app: App, desktop: Desktop, element: str, x: float) -> None:
    """Clicks an element of /form.html that asks something, and waits for the question over an empty part of it.
    The page itself cannot be asked: it may stand still behind the dialog."""
    view = app.view["place"]
    empty = view | {"x": view["x"] + view["width"] * 0.35, "width": view["width"] * 0.6}
    wait_until(lambda: desktop.is_empty(empty), "the page on the screen")
    desktop.click(app.place_of(element), x)
    wait_until(lambda: not desktop.is_empty(empty), "a dialog", timeout=10)
    # It shows before it takes keys.
    time.sleep(1)


def test_person_answers_a_question_of_the_page(app: App, desktop: Desktop) -> None:
    app.open("navigation")
    app.go("/form.html")
    click_for_dialog(app, desktop, "confirm", x=0.5)
    desktop.type("\r")
    wait_until(lambda: app.js(ANSWER) == "true", "the answer in the page", timeout=10)


def test_person_chooses_a_file(app: App, desktop: Desktop, tmp_path: Path) -> None:
    file = tmp_path / "chosen.txt"
    file.write_text("chosen")
    app.open("navigation")
    app.go("/form.html")
    click_for_dialog(app, desktop, "file", x=0.1)
    desktop.type(f"{file}\r")
    wait_until(lambda: app.js(ANSWER) == "chosen.txt", "the name of the file in the page", timeout=10)
