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
    wait_until(lambda: app.screen["dialogOpen"], "the dialog")
    button = app.call("find_item", text="Close")

    def page_is_seen() -> bool:
        return is_magenta(desktop.colours(button, [(0.1, 0.5)])[0])

    wait_until(lambda: not page_is_seen(), "the button of the dialog on the screen")
    app.invoke("close_dialog")
    wait_until(page_is_seen, "the page in its place")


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


def wait_for_dialog(app: App) -> None:
    """A dialog of the engine takes the keyboard from the window. The page may stand still behind it."""
    wait_until(lambda: not app.state()["window"]["active"], "a dialog", timeout=10)
    # It shows before it takes keys.
    time.sleep(1)


def test_person_answers_a_question_of_the_page(app: App, desktop: Desktop) -> None:
    app.open("navigation")
    app.go("/form.html")
    desktop.click(app.place_of("confirm"))
    wait_for_dialog(app)
    desktop.type("\r")
    wait_until(lambda: app.js(ANSWER) == "true", "the answer in the page", timeout=10)


def test_person_chooses_a_file(app: App, desktop: Desktop, tmp_path: Path) -> None:
    file = tmp_path / "chosen.txt"
    file.write_text("chosen")
    app.open("navigation")
    app.go("/form.html")
    desktop.click(app.place_of("file"), x=0.1)
    wait_for_dialog(app)
    desktop.type(f"{file}\r")
    wait_until(lambda: app.js(ANSWER) == "chosen.txt", "the name of the file in the page", timeout=10)
