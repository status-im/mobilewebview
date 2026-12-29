"""Does a key overtake the click before it? A page that is busy with every move of the mouse makes it visible."""

import pytest
from testapp import wait_until

pytestmark = pytest.mark.desktop
BUSY = "(addEventListener('mousemove', () => { const end = performance.now() + 100; while (performance.now() < end); }), true)"


@pytest.mark.parametrize("page", ["quiet", "busy"])
@pytest.mark.parametrize("person", ["at once", "after the focus"])
def test_first_letter(app, desktop, page, person):
    app.open("navigation")
    app.go("/form.html")
    if page == "busy":
        app.js(BUSY)
    desktop.click(app.place_of("text"))
    if person == "after the focus":
        wait_until(lambda: app.js("document.activeElement.id") == "text", "the focus in the page")
    desktop.type("page")
    wait_until(lambda: app.js("document.getElementById('text').value").endswith("e"), "the last letter", timeout=5)
    assert app.js("document.getElementById('text').value") == "page"
