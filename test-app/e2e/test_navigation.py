"""Loads, the address, the title, the icon, the history."""

from testapp import App


def test_page_opens(app: App) -> None:
    app.open("navigation")
    app.go("/page/One")

    view = app.view
    assert view["url"] == app.site + "/page/One"
    assert view["title"] == "One"
    assert view["loaded"] and not view["loading"]
    assert view["loadProgress"] == 100
    assert view["favicon"] == app.site + "/icon.png"
    assert app.js("document.querySelector('h1').innerText") == "One"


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
