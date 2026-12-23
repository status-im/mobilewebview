"""Files of the app in a view, under a Read Grant."""

import pytest
from testapp import App, wait_until

SIBLING = "document.getElementById('sibling').textContent"


def is_green(colour: tuple[int, int, int]) -> bool:
    red, green, blue = colour
    return green > red + 40 and green > blue + 40


def test_page_reads_the_folder_it_was_granted(app: App) -> None:
    app.open("local-files")
    assert app.view["url"].startswith("file://")
    assert app.view["title"] == "Local page"
    assert app.js(SIBLING) == "read"


def test_page_granted_alone_reads_nothing_beside_it(app: App) -> None:
    app.open("local-files")
    app.load("invoke", action="open_page_alone")
    assert app.view["title"] == "Local page"
    assert app.js(SIBLING) == "not read"


def test_file_does_not_open_by_its_address(app: App) -> None:
    app.open("local-files")
    app.go("/page/One")
    app.load("invoke", action="open_by_address")
    assert app.view["url"] == app.site + "/page/One"
    assert app.js("document.title") == "One"


def test_text_shows_in_the_view(app: App) -> None:
    app.open("local-files")
    app.load("invoke", action="open_text")
    assert app.view["url"].endswith("/notes.txt")
    assert app.js("document.body.innerText").strip() == "Notes from the test site."


@pytest.mark.needs("pdfViewerSupported")
def test_pdf_shows_in_the_view(app: App) -> None:
    app.open("local-files")
    app.load("invoke", action="open_pdf")
    assert app.view["url"].endswith("/page.pdf")
    # Its only page is green.
    wait_until(lambda: is_green(app.colour(app.view["place"])), "the page of the PDF")
