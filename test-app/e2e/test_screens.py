"""The screens themselves."""

import re

from testapp import App


def test_every_screen_opens_without_a_complaint(app: App) -> None:
    said_before = len(app.log.read_bytes())
    for screen in app.call("list_screens")["screens"]:
        app.call("open_screen", id=screen["id"])
        assert app.state()["screenId"] == screen["id"]
    said = app.log.read_bytes()[said_before:].decode(errors="replace")
    assert not re.findall(r"^.*(?:ReferenceError|TypeError|Unable to assign|Binding loop).*$", said, re.MULTILINE)
