"""What a page opens in a new window."""

import time

import pytest
from testapp import App, wait_until


@pytest.mark.parametrize(("element", "title"), [("link", "Linked"), ("open", "Opened")])
def test_new_window_is_left_to_the_app(app: App, element: str, title: str) -> None:
    address = f"/page/{title}"
    app.open("links")
    app.click(element)
    wait_until(lambda: app.screen["requests"], "the request of the page")
    assert [request["url"] for request in app.screen["requests"]] == [app.site + address]
    assert app.view["url"] == app.site + "/windows.html"
    assert not app.requests(address)

    app.load("invoke", action="open_last")
    app.expect(title=title)
    # A window of the engine would ask for it too.
    time.sleep(1)
    assert len(app.requests(address)) == 1
