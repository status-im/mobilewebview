"""The browser of the app on the test dApp of MetaMask: whose wallet a page has got after it was opened, after the
reload button, a link and the back button, and after reloads of a page that was connected.

Runs among the end-to-end tests of status-app. A page is asked through the app itself, without the debugging port of
Qt WebEngine, and only once it has been still for a while.
"""

import json
import logging
import os
import time
import uuid

import driver
from gui.elements.button import Button
from gui.objects_map import browser_names, dapps_names
from scripts.utils.failure_screenshot import save_failure_screenshot
from scripts.utils.system_path import SystemPath

LOG = logging.getLogger(__name__)
PAGE = "https://metamask.github.io/test-dapp/"
TURNS = 10
RESULTS = SystemPath(os.environ["TRIAL_RESULTS"])
RELOAD_BUTTON = {
    "container": browser_names.browserLayout,
    "type": "LandscapeToolbarButton",
    "icon.name": "refresh",
    "visible": True,
}
BACK_BUTTON = {**RELOAD_BUTTON, "icon.name": "arrow-previous"}
LOOK = """({
    mark: location.hash,
    owner: !window.ethereum ? "nobody" : window.ethereum.isStatus ? "Status"
        : window.ethereum.isMetaMask ? "MetaMask SDK" : "another",
    answered: Boolean(window.ethereumProvider),
    active: document.getElementById("activeProviderName")?.textContent,
    list: [...document.querySelectorAll("#providers button")].map((button) => button.textContent),
    accounts: document.getElementById("accounts")?.textContent,
    windows: [...document.querySelectorAll("*")].map((element) => element.localName)
        .filter((name) => name.startsWith("mm-")),
    born: performance.timeOrigin,
    load: Math.round(performance.getEntriesByType("navigation")[0].loadEventEnd),
    now: Math.round(performance.now())
})"""


def ask(script):
    """The value of a script in the page on show. The page hands it over in its title."""
    layout = driver.find(browser_names.browserLayout)
    key = uuid.uuid4().hex[:8]
    layout.runJsOnCurrentTab(f"(() => {{ const value = {script}; "
                             f"document.title = '{key}' + JSON.stringify(value ?? null) }})()")
    if not driver.wait_until(lambda: str(layout.currentTitle).startswith(key), 5000):
        raise LookupError("the page does not answer")
    return json.loads(str(layout.currentTitle)[len(key):])


def look_when_still(mark, before=None):
    """What a page looks like three seconds after its load, but not the page before."""
    deadline = time.monotonic() + 90
    time.sleep(6)
    while True:
        try:
            page = ask(LOOK)
            if (page["mark"] == mark and page["born"] != before and page["load"]
                    and page["now"] - page["load"] > 3000):
                return page
        except (LookupError, RuntimeError, ValueError) as error:
            page = repr(error)
        assert time.monotonic() < deadline, f"no page {mark}: {page}"
        time.sleep(2)


def follow_link(mark):
    """A press on a link to another page of the site."""
    ask(f"""(() => {{
        const link = document.body.appendChild(document.createElement("a"));
        link.href = "?page=2{mark}";
        link.style = "position: fixed; inset: 0; z-index: 99999";
        return link.href;
    }})()""")
    time.sleep(0.5)
    driver.click(browser_names.browserLayout)


def connect_with_status():
    """What a person presses on the page: Status on its list of wallets, then Connect."""
    found = ask("""(() => {
        const button = [...document.querySelectorAll("#providers button")]
            .find((one) => one.textContent === "Use Status");
        button?.click();
        return Boolean(button);
    })()""")
    time.sleep(3)
    ask("document.getElementById('connectButton').click()")
    return found


def test_wallet_of_the_app(main_screen):
    RESULTS.mkdir(parents=True, exist_ok=True)
    seen = []

    def note(what, page):
        seen.append({"what": what, **page})
        LOG.info("SEEN %s: %s", what, json.dumps(page))
        (RESULTS / "app.json").write_text(json.dumps(seen, indent=1), encoding="utf-8")
        return page

    browser = main_screen.left_panel.open_browser()
    for turn in range(TURNS):
        mark = f"#visit={turn}"
        browser.open_url(PAGE + mark)
        page = note("new tab", look_when_still(mark))
        driver.click(RELOAD_BUTTON)
        page = note("reload", look_when_still(mark, page["born"]))
        follow_link(mark)
        page = note("link within the site", look_when_still(mark, page["born"]))
        driver.click(BACK_BUTTON)
        note("back", look_when_still(mark, page["born"]))

    # Connected, then reloaded
    browser.open_url(PAGE + "#story")
    note("story: opened", look_when_still("#story"))
    connect_with_status()
    approve = Button(dapps_names.connect_dapp_primary_button)
    approve.wait_until_appears(30_000)
    save_failure_screenshot(RESULTS / "1-the-app-asks.png")
    approve.wait_until_enabled(30_000)
    approve.click()
    # The same button closes the window that says that the dApp is connected.
    assert driver.wait_until(lambda: approve.text == "Close", 30_000)
    approve.click()
    time.sleep(5)
    page = note("story: connected", ask(LOOK))
    save_failure_screenshot(RESULTS / "2-connected.png")

    for turn in range(15):
        driver.click(RELOAD_BUTTON)
        page = note("story: reloaded" if turn < 5 else "story: reloaded until lost",
                    look_when_still("#story", page["born"]))
        if turn >= 4 and page["owner"] != "Status":
            break
    save_failure_screenshot(RESULTS / "3-reloaded.png")
    connect_with_status()
    time.sleep(8)
    note("story: connect again", ask(LOOK))
    save_failure_screenshot(RESULTS / "4-connect-again.png")
    LOG.info("THE APP ASKS AGAIN: %s", driver.exists(dapps_names.connect_dapp_primary_button))
