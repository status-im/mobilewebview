"""What sites keep: who shares it, how long it stays, how it is cleared."""

import json
import time

import pytest
from testapp import App, Launcher, wait_until

KINDS = ("clearCache", "clearCookies", "clearDomStorage")


def test_profiles_share_nothing_and_a_private_one_forgets(app: App) -> None:
    app.open("profile-isolation")
    app.invoke("run_test")
    wait_until(lambda: app.screen["verdict"] != "unknown", "the verdict")
    assert app.screen["verdict"] == "pass", app.screen["detail"]


def test_sites_of_one_profile_share_nothing(app: App) -> None:
    app.open("origin")
    app.invoke("run_test")
    wait_until(lambda: app.screen["verdict"] != "unknown", "the verdict")
    panes = app.screen
    assert panes["verdict"] == "isolated", panes
    assert json.loads(panes["paneA"])["ls"]
    assert json.loads(panes["paneB"]) == {"ls": None}


@pytest.mark.parametrize(("screen", "field"), [("cookies", "cookie"), ("localstorage", "ls")])
def test_data_outlives_the_app(app: App, launcher: Launcher, screen: str, field: str) -> None:
    def ask(app: App, action: str) -> dict[str, str]:
        app.invoke(action)
        return wait_until(lambda: app.screen["probe"], f"the page to {action}")

    for _ in range(4):
        value = f"written-{time.time_ns()}"
        app.open(screen)
        app.set(value=value)
        ask(app, "write")

        quit_at = time.monotonic()
        app = launcher.restart()
        app.open(screen)
        read = ask(app, "read")
        # After ten seconds WebView2 gives up saving: a restart on a machine that stalls proves nothing.
        if time.monotonic() - quit_at < 10:
            break
    assert read == {field: value}


def kept(app: App) -> dict[str, bool]:
    """What the site still has in this profile, by the property of the screen that clears it."""
    asked = len(app.requests("/kept.png"))
    app.go(f"/cached/{time.time_ns()}")
    from_cache = len(app.requests("/kept.png")) == asked
    app.go("/headers")
    headers = json.loads(app.js("document.getElementById('headers').textContent"))
    return {
        "clearCache": from_cache,
        "clearCookies": "session=open" in headers.get("cookie", ""),
        "clearDomStorage": app.js("localStorage.getItem('kept')") == "yes",
    }


@pytest.mark.parametrize("kind", KINDS)
def test_one_kind_of_data_is_cleared(app: App, kind: str) -> None:
    app.open("data-clearing")
    # The cookie of /login is one that scripts do not see.
    app.go("/login")
    app.js("(localStorage.setItem('kept', 'yes'), true)")
    app.go("/cached/First")
    assert all(kept(app).values())

    # WebKit writes a page to its cache a second after the load. A clearing before that would spare it.
    time.sleep(1.5)
    app.set(**{each: each == kind for each in KINDS})
    app.invoke("clear_selected")
    wait_until(lambda: not app.screen["busy"], "the end of the clearing")
    assert kept(app) == {each: each != kind for each in KINDS}


def test_profile_is_cleared(app: App) -> None:
    app.open("data-clearing")
    app.invoke("run_profile_test")
    wait_until(lambda: app.screen["profileVerdict"] != "unknown", "the verdict")
    assert app.screen["profileVerdict"] == "pass", app.screen["profileDetail"]


@pytest.mark.needs("clearSiteDataSupported")
def test_clearing_a_site_spares_the_others(app: App) -> None:
    app.open("data-clearing")
    app.invoke("run_site_test")
    wait_until(lambda: app.screen["siteVerdict"] != "unknown", "the verdict")
    assert app.screen["siteVerdict"] == "pass", app.screen["siteDetail"]
