"""Loads, the address, the title, the icon, the history."""

import pytest
from testapp import App, wait_until

# Nothing listens there.
CLOSED_PORT = "http://127.0.0.1:1/"


def test_page_opens(app: App) -> None:
    app.open("navigation")
    app.go("/page/One")

    view = app.view
    assert view["url"] == app.site + "/page/One"
    assert view["title"] == "One"
    assert view["loaded"] and not view["loading"]
    assert view["favicon"] == app.site + "/icon.png"
    assert app.js("document.querySelector('h1').innerText") == "One"


def test_load_reports_its_progress(app: App) -> None:
    app.open("navigation")
    before = len(app.events())
    app.go("/page/One")

    progress = [int(line.rpartition(" = ")[2]) for line in app.events(before) if " loadProgress = " in line]
    assert progress == sorted(progress)
    assert progress[-1] == 100


def test_link_in_a_page_is_followed(app: App) -> None:
    app.open("navigation")
    app.load("eval_js", script="document.getElementById('one').click(); null")
    assert app.view["url"] == app.site + "/page/One"
    assert app.view["canGoBack"]


def test_address_is_where_a_redirect_led(app: App) -> None:
    app.open("navigation")
    app.go("/redirect/page/One")
    assert app.view["url"] == app.site + "/page/One"


def test_view_goes_on_after_a_page_that_does_not_open(app: App) -> None:
    app.open("navigation")
    with pytest.raises(AssertionError, match="the page did not load"):
        app.go(CLOSED_PORT)
    assert not app.view["loaded"] and not app.view["loading"]

    app.go("/page/One")
    assert app.view["title"] == "One"


def test_load_can_be_stopped(app: App) -> None:
    app.open("navigation")
    app.call("navigate", url=app.site + "/never")
    wait_until(lambda: app.requests("/never"), "the request")
    assert app.view["loading"]

    app.invoke("stop")
    wait_until(lambda: not app.view["loading"], "the end of the load")
    app.go("/page/One")
    assert app.view["title"] == "One"


def test_reload_past_the_cache_asks_the_server_again(app: App) -> None:
    app.open("navigation")
    app.go("/cached/One")
    asked = len(app.requests("/kept.png"))
    app.go("/cached/Two")
    assert len(app.requests("/kept.png")) == asked

    app.load("invoke", action="reload_past_cache")
    assert len(app.requests("/kept.png")) == asked + 1


def test_html_of_the_app_has_the_origin_of_its_address(app: App) -> None:
    app.open("navigation")
    app.load("load_html", html="<title>Made here</title><p>text</p>", baseUrl="https://made.invalid/path/")
    assert app.view["url"] == "https://made.invalid/path/"
    assert app.view["title"] == "Made here"
    assert app.js("location.origin") == "https://made.invalid"


def test_history_goes_back_and_forward(app: App) -> None:
    app.open("navigation")
    app.go("/page/One")
    app.go("/page/Two")

    app.load("go_back")
    view = app.view
    assert view["title"] == "One"
    assert view["canGoBack"] and view["canGoForward"]
    assert [entry["title"] for entry in view["historyItems"]] == ["Test site", "One", "Two"]
    assert view["currentHistoryIndex"] == 1

    app.load("go_forward")
    assert app.view["title"] == "Two"
    assert not app.view["canGoForward"]


def test_page_of_the_history_can_be_chosen(app: App) -> None:
    app.open("navigation")
    for title in ("One", "Two", "Three"):
        app.go(f"/page/{title}")

    app.set(historyIndex=1)
    app.load("invoke", action="go_to_history_item")
    assert app.view["title"] == "One"
    assert app.view["currentHistoryIndex"] == 1


def test_cleared_history_has_only_the_page_on_show(app: App) -> None:
    app.open("navigation")
    app.go("/page/One")
    app.go("/page/Two")

    app.invoke("clear_history")
    wait_until(
        lambda: [entry["title"] for entry in app.view["historyItems"]] == ["Two"], "a history of one page", timeout=5
    )
    assert not app.view["canGoBack"]
    assert app.js("document.title") == "Two"
