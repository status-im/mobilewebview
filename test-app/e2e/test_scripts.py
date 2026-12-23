"""Scripts of the app in a page, and calls between them over a WebChannel."""

import json

import pytest
from testapp import App, AppError, wait_until


@pytest.mark.parametrize("value", [2, 0.5, "text", True, None])
def test_app_gets_the_value_of_a_script(app: App, value: object) -> None:
    app.open("navigation")
    result = app.call("eval_js", script=json.dumps(value)).get("value")
    assert (type(result), result) == (type(value), value)


def test_app_gets_the_error_of_a_script(app: App) -> None:
    app.open("navigation")
    with pytest.raises(AppError, match="broken"):
        app.call("eval_js", script="throw new Error('broken')")


def test_page_and_app_call_each_other(app: App) -> None:
    app.open("scripts")
    wait_until(lambda: app.js("document.getElementById('__test_webchannel_button') !== null"), "the channel")

    app.click("__test_webchannel_button")
    wait_until(lambda: app.screen["clickCount"] == 1, "the call of the page")
    assert app.screen["lastMessage"] == "button-click"

    app.invoke("increment")
    overlay = "document.getElementById('__test_webchannel_overlay').textContent"
    wait_until(lambda: "ount=2" in app.js(overlay), "the page to hear of the change")


def test_scripts_of_the_app_have_a_world_of_their_own(app: App) -> None:
    app.open("scripts")
    app.invoke("run_isolation_probe")
    wait_until(lambda: app.screen["isolationDetail"] not in ("", "Running probe…"), "the verdict")
    assert app.screen["isolationVerdict"] == "isolated", app.screen["isolationDetail"]


def test_scripts_of_the_app_run_in_frames_when_asked(app: App) -> None:
    app.open("scripts")
    app.load("invoke", action="load_frames")

    # Of two scripts one runs everywhere, the other in the page alone.
    expected = {"page:marked:marked", "127.0.0.1:marked:undefined", "localhost:marked:undefined"}
    marks = "document.getElementById('marks').textContent"
    wait_until(lambda: set(app.js(marks).split()) == expected, "the marks of the page and both frames")
