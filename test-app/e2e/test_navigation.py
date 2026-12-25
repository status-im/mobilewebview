"""Loads, the address, the title, the icon, the history."""

import time

import pytest
from testapp import SOON, App, AppError, free_port, wait_until


def test_page_opens(app: App) -> None:
    app.open("navigation")
    app.go("/page/One")
    app.expect(url=app.site + "/page/One", title="One", favicon=app.site + "/icon.png", loaded=True, loading=False)
    assert app.js("document.querySelector('h1').innerText") == "One"


def test_load_reports_its_progress(app: App) -> None:
    app.open("navigation")
    before = len(app.events())
    app.go("/page/One")

    def is_on_its_way(event: str) -> bool:
        _, found, percent = event.partition(" loadProgress = ")
        return bool(found) and 0 < int(percent) < 100

    wait_until(lambda: any(map(is_on_its_way, app.events(before))), "a part of the way")
    app.expect(loadProgress=100)


def test_link_in_a_page_is_followed(app: App) -> None:
    app.open("navigation")
    app.load("eval_js", script="document.getElementById('one').click(); null")
    app.expect(url=app.site + "/page/One", canGoBack=True)


def test_address_is_where_a_redirect_led(app: App) -> None:
    app.open("navigation")
    app.go("/redirect/page/One")
    app.expect(url=app.site + "/page/One")


def test_view_goes_on_after_a_page_that_does_not_open(app: App) -> None:
    app.open("navigation")
    with pytest.raises(AppError, match="the page did not load"):
        app.go(f"http://127.0.0.1:{free_port()}/")
    app.expect(loaded=False, loading=False)

    app.go("/page/One")
    app.expect(title="One")


def test_page_ends_with_its_screen(app: App) -> None:
    app.open("navigation")
    app.js("(setInterval(() => fetch('/page/still-here'), 100), true)")

    def asks_on() -> bool:
        # A hidden page gets its turn only once a second.
        before = len(app.requests("/page/still-here"))
        time.sleep(3)
        return len(app.requests("/page/still-here")) > before

    wait_until(asks_on, "the page to ask the site")
    app.call("go_home")
    wait_until(lambda: not asks_on(), "the page to end", timeout=SOON)


@pytest.mark.desktop
def test_view_goes_on_after_its_page_has_crashed(app: App) -> None:
    app.open("navigation")
    app.go("/page/One")
    before = len(app.events())
    app.end_renderers()
    wait_until(
        lambda: any(" renderProcessGone(true" in event for event in app.events(before)),
        "the app to hear of it",
        timeout=SOON,
    )

    app.load("reload")
    assert app.js("document.title") == "One"


def test_load_can_be_stopped(app: App) -> None:
    app.open("navigation")
    app.call("navigate", url=app.site + "/never")
    wait_until(lambda: app.requests("/never"), "the request")
    assert app.view["loading"]

    app.call("stop")
    app.expect(loading=False)
    app.go("/page/One")
    app.expect(title="One")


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
    app.expect(url="https://made.invalid/path/", title="Made here")
    assert app.js("location.origin") == "https://made.invalid"


def titles_of_history(app: App) -> list[str]:
    return [entry["title"] for entry in app.view["historyItems"]]


def test_history_goes_back_and_forward(app: App) -> None:
    app.open("navigation")
    app.go("/page/One")
    app.go("/page/Two")

    app.load("go_back")
    app.expect(title="One", canGoBack=True, canGoForward=True, currentHistoryIndex=1)
    assert titles_of_history(app) == ["Test site", "One", "Two"]

    app.load("go_forward")
    app.expect(title="Two", canGoForward=False)


def test_page_of_the_history_can_be_chosen(app: App) -> None:
    app.open("navigation")
    for title in ("One", "Two", "Three"):
        app.go(f"/page/{title}")

    app.set(historyIndex=1)
    app.load("invoke", action="go_to_history_item")
    app.expect(title="One", currentHistoryIndex=1)


def test_cleared_history_has_only_the_page_on_show(app: App) -> None:
    app.open("navigation")
    app.go("/page/One")
    app.go("/page/Two")

    app.invoke("clear_history")
    wait_until(lambda: titles_of_history(app) == ["Two"], "a history of one page", timeout=SOON)
    app.expect(canGoBack=False)
    assert app.js("document.title") == "Two"
