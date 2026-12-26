"""The steps of the issue 23849 of status-app: the test dApp of MetaMask starts a download and stays on the screen.
Does its page still get the signatures?
"""

import json
import logging
import time

import driver
from gui.elements.button import Button
from gui.objects_map import dapps_names
from helpers.wallet_helper import sign_with_password
from scripts.utils.failure_screenshot import save_failure_screenshot
from tests.browser.test_wallet_of_the_app import LOOK, PAGE, RESULTS, ask, connect_with_status, look_when_still

LOG = logging.getLogger(__name__)
SIGNATURE = """({
    button: document.getElementById("personalSign").textContent.trim(),
    result: document.getElementById("personalSignResult").textContent,
    born: performance.timeOrigin,
})"""


def press_sign():
    ask("""(() => {
        document.getElementById("personalSignResult").textContent = "";
        document.getElementById("personalSign").textContent = "Sign";
        document.getElementById("personalSign").click();
        return true;
    })()""")
    Button(dapps_names.dapp_sign_button).wait_until_appears(30_000)


def approve_signature(user_account):
    for _ in range(3):
        time.sleep(3)  # The window slides in
        Button(dapps_names.dapp_sign_button).click()
        try:
            return sign_with_password(user_account)
        except TimeoutError:
            LOG.info("The app has not asked for the password")
    raise AssertionError("The app does not take the approval")


def outcome(timeout=20):
    """What the page shows once the person has said yes."""
    until = time.monotonic() + timeout
    while True:
        page = ask(SIGNATURE)
        if page["result"] or page["button"] != "Sign" or time.monotonic() > until:
            return page
        time.sleep(1)


def test_dapp_after_a_download(main_screen, user_account):
    RESULTS.mkdir(parents=True, exist_ok=True)
    seen = []

    def note(what, page):
        seen.append({"what": what, **page})
        LOG.info("SEEN %s: %s", what, json.dumps(page))
        (RESULTS / "download.json").write_text(json.dumps(seen, indent=1), encoding="utf-8")

    browser = main_screen.left_panel.open_browser()
    browser.open_url(PAGE + "#download")
    look_when_still("#download")
    connect_with_status()
    approve = Button(dapps_names.connect_dapp_primary_button)
    approve.wait_until_appears(30_000)
    approve.wait_until_enabled(30_000)
    approve.click()
    # The same button closes the window that says that the dApp is connected.
    assert driver.wait_until(lambda: approve.text == "Close", 30_000)
    approve.click()
    time.sleep(3)
    note("connected", ask(LOOK))

    press_sign()
    approve_signature(user_account)
    note("signed before the download", outcome())

    press_sign()
    ask("(location.href = 'https://github.com/status-im/mobilewebview/archive/refs/heads/master.zip', true)")
    time.sleep(5)
    note("asked before the download, not approved yet", ask(SIGNATURE))
    save_failure_screenshot(RESULTS / "download-1-asked-before.png")
    approve_signature(user_account)
    note("asked before the download, approved after it", outcome())

    press_sign()
    approve_signature(user_account)
    note("asked and approved after the download", outcome())
    save_failure_screenshot(RESULTS / "download-2-asked-after.png")
