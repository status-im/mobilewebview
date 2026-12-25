"""The search in a page that the app drives."""

import pytest
from testapp import App, wait_until


@pytest.mark.needs("findSupported")
def test_search_steps_through_the_matches(app: App) -> None:
    def shows(active: int, count: int) -> None:
        wait_until(lambda: app.screen == {"activeMatch": active, "matchCount": count}, f"match {active} of {count}")

    app.open("find")
    app.set(text="needle")
    shows(0, 3)
    app.invoke("find_next")
    shows(1, 3)
    app.invoke("find_previous")
    shows(0, 3)

    app.set(caseSensitive=True)
    app.invoke("find_next")
    shows(0, 2)

    app.set(text="haystack")
    shows(-1, 0)
