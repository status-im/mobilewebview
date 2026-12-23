"""The User-Agent of a view."""

import json

from testapp import App


def sent(app: App) -> str:
    """What the server got with the page on show."""
    return json.loads(app.js("document.getElementById('headers').innerText"))["user-agent"]


def test_agent_of_the_host_comes_and_goes(app: App) -> None:
    app.open("user-agent")
    default = sent(app)
    assert app.view["defaultHttpUserAgent"] == default

    app.load("invoke", action="apply")
    assert sent(app) == "Test-App/1.0"
    assert app.js("navigator.userAgent") == "Test-App/1.0"

    app.load("invoke", action="reset")
    assert sent(app) == default
