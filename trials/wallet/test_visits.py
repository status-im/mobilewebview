"""The visit to the test dApp of MetaMask, as the scenario makes it and with the wallet picked from its list."""

from test_wallet import EXAMPLE, asked, expect_text, press
from testapp import App, wait_until

ABOUT = """({
    active: document.getElementById('activeProviderName').textContent,
    list: [...document.querySelectorAll('#providers button')].map((one) => one.textContent),
    button: document.getElementById('connectButton')?.textContent,
    asksForItsOwn: document.querySelector('body').innerHTML.includes('Scan to connect')
        || [...document.querySelectorAll('*')].some((one) => one.shadowRoot?.textContent.includes('Scan to connect')),
})"""


def go_there(app: App) -> str:
    app.open("wallet")
    account = app.screen["account"]
    app.set(isMetaMask=True)
    app.go("https://metamask.github.io/test-dapp/")
    return account


def finish(app: App, account: str) -> None:
    press(app, "connectButton")
    try:
        asked(app, "eth_requestAccounts")
    except AssertionError as error:
        raise AssertionError(f"no request: {app.js(ABOUT)}") from error
    app.invoke("approve")
    expect_text(app, "accounts", account)

    press(app, "personalSign")
    asked(app, "personal_sign")
    app.invoke("approve")
    expect_text(app, "personalSignResult", app.screen["signatures"][EXAMPLE])

    press(app, "personalSignVerify")
    expect_text(app, "personalSignVerifySigUtilResult", account)
    expect_text(app, "personalSignVerifyECRecoverResult", account)


def test_as_now(app: App) -> None:
    finish(app, go_there(app))


def test_picked(app: App) -> None:
    account = go_there(app)
    wait_until(lambda: app.js("document.querySelector('#providers button') !== null"), "the wallet on the list")
    app.js("(document.querySelector('#providers button').click(), true)")
    expect_text(app, "activeProviderName", "MetaMask")
    finish(app, account)
