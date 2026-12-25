"""The browser of the app on the test dApp of MetaMask: whose wallet a page has got after it was opened, after the
reload button, a link and the back button, and after a reload of a page that was connected.

Runs among the end-to-end tests of status-app. The answers come from the debugging port of Qt WebEngine, which is
asked only once a page has been still for a while.
"""

import json
import logging
import os
import time
import urllib.request

import driver
from gui.elements.button import Button
from gui.objects_map import browser_names, dapps_names
from scripts.utils.failure_screenshot import save_failure_screenshot
from scripts.utils.system_path import SystemPath
from websockets.sync.client import connect

LOG = logging.getLogger(__name__)
PAGE = "https://metamask.github.io/test-dapp/"
TURNS = 8
RESULTS = SystemPath(os.environ["TRIAL_RESULTS"])
RELOAD_BUTTON = {
    "container": browser_names.browserLayout,
    "type": "LandscapeToolbarButton",
    "icon.name": "refresh",
    "visible": True,
}
BACK_BUTTON = {**RELOAD_BUTTON, "icon.name": "arrow-previous"}
LOOK = """JSON.stringify({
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
    now: Math.round(performance.now()),
    agent: navigator.userAgent
})"""


def ask(mark, script, as_person=False):
    """The value of a script in the page whose address ends with the mark, run as a press of a person if asked."""
    address = f"http://127.0.0.1:{os.environ['QTWEBENGINE_REMOTE_DEBUGGING']}/json/list"
    with urllib.request.urlopen(address, timeout=10) as answer:
        pages = json.load(answer)
    page = next(page for page in pages if page["type"] == "page" and page["url"].endswith(mark))
    with connect(page["webSocketDebuggerUrl"], open_timeout=10, max_size=None) as port:
        question = {"expression": script, "returnByValue": True, "userGesture": as_person}
        port.send(json.dumps({"id": 1, "method": "Runtime.evaluate", "params": question}))
        while True:
            said = json.loads(port.recv(timeout=20))
            if said.get("id") == 1:
                return said["result"]["result"].get("value")


def look(mark):
    return json.loads(ask(mark, LOOK))


def look_when_still(mark, before=None):
    """What a page looks like three seconds after its load, but not the page before."""
    deadline = time.monotonic() + 90
    time.sleep(6)
    while True:
        try:
            page = look(mark)
            if page["born"] != before and page["load"] and page["now"] - page["load"] > 3000:
                return page
        except (StopIteration, OSError, KeyError, TypeError, ValueError) as error:
            page = repr(error)
        assert time.monotonic() < deadline, f"no page {mark}: {page}"
        time.sleep(2)


def connect_with_status(mark):
    """What a person presses on the page: Status on its list of wallets, then Connect."""
    found = ask(mark, """(() => {
        const button = [...document.querySelectorAll("#providers button")]
            .find((one) => one.textContent === "Use Status");
        button?.click();
        return Boolean(button);
    })()""", as_person=True)
    time.sleep(3)
    ask(mark, "document.getElementById('connectButton').click()", as_person=True)
    return found


def test_wallet_of_the_app(main_screen):
    RESULTS.mkdir(parents=True, exist_ok=True)
    seen = []

    def note(what, page):
        seen.append({"what": what, **page})
        LOG.info("SEEN %s: %s", what, json.dumps(page))
        (RESULTS / "app.json").write_text(json.dumps(seen, indent=1), encoding="utf-8")

    browser = main_screen.left_panel.open_browser()
    for turn in range(TURNS):
        mark = f"#visit={turn}"
        browser.open_url(PAGE + mark)
        page = look_when_still(mark)
        note("new tab", page)
        driver.click(RELOAD_BUTTON)
        page = look_when_still(mark, page["born"])
        note("reload", page)
        ask(mark, f"location.href = '?page=2{mark}'", as_person=True)
        page = look_when_still(mark, page["born"])
        note("link within the site", page)
        driver.click(BACK_BUTTON)
        note("back", look_when_still(mark, page["born"]))
    for what in ("new tab", "reload", "link within the site", "back"):
        owners = [page["owner"] for page in seen if page["what"] == what]
        LOG.info("COUNT %s: %d of %d without our wallet", what, len(owners) - owners.count("Status"), len(owners))

    # Connected, then reloaded
    browser.open_url(PAGE + "#story")
    note("story: opened", look_when_still("#story"))
    connect_with_status("#story")
    approve = Button(dapps_names.connect_dapp_primary_button)
    approve.wait_until_appears(30_000)
    save_failure_screenshot(RESULTS / "1-the-app-asks.png")
    approve.wait_until_enabled(30_000)
    approve.click()
    # The same button closes the window that says that the dApp is connected.
    assert driver.wait_until(lambda: approve.text == "Close", 30_000)
    approve.click()
    time.sleep(5)
    page = look("#story")
    note("story: connected", page)
    save_failure_screenshot(RESULTS / "2-connected.png")

    driver.click(RELOAD_BUTTON)
    note("story: reloaded", look_when_still("#story", page["born"]))
    save_failure_screenshot(RESULTS / "3-reloaded.png")
    connect_with_status("#story")
    time.sleep(8)
    note("story: connect again", look("#story"))
    save_failure_screenshot(RESULTS / "4-connect-again.png")
    LOG.info("THE APP ASKS AGAIN: %s", driver.exists(dapps_names.connect_dapp_primary_button))
