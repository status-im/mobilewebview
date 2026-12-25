"""dApps and the wallet of the app: on a page of the app, and with --live on sites of others."""

import json
from typing import Any

import pytest
from testapp import App, wait_until

HELLO = "0x68656c6c6f"
# What the test dApp of MetaMask wants signed.
EXAMPLE = "0x" + b"Example `personal_sign` message".hex()


def asked(app: App, method: str) -> dict[str, Any]:
    """The request that the person has to answer next, once it is of this method."""

    def next_one() -> list[dict[str, Any]]:
        return [request for request in app.screen["requests"][:1] if request["method"] == method]

    return wait_until(next_one, f"a request {method}")[0]


def press(app: App, button: str) -> None:
    """Clicks a button as soon as the dApp has made it ready."""
    wait_until(lambda: app.js(f"document.getElementById('{button}')?.disabled === false"), f"the button {button}")
    app.click(button)


def expect_text(app: App, element: str, text: str) -> None:
    wait_until(lambda: app.js(f"document.getElementById('{element}').textContent") == text, f"{element}: {text}")


def ask(app: App, method: str, *params: str) -> None:
    """The dApp asks for something that it has no button for."""
    request = json.dumps({"method": method, "params": params})
    app.js(f"(document.getElementById('request').value = {json.dumps(request)}, true)")
    press(app, "ask")


def test_dapp_connects_and_gets_a_signature(app: App) -> None:
    app.open("wallet")
    account = app.screen["account"]
    expect_text(app, "wallet", "Test wallet")

    press(app, "connect")
    assert asked(app, "eth_requestAccounts")["site"] == app.site
    app.invoke("approve")
    expect_text(app, "account", account)

    press(app, "sign")
    assert asked(app, "personal_sign")["params"] == [HELLO, account]
    app.invoke("reject")
    expect_text(app, "signature", "error 4001")

    press(app, "sign")
    asked(app, "personal_sign")
    app.invoke("approve")
    expect_text(app, "signature", app.screen["signatures"][HELLO])


def test_dapp_hears_when_it_gets_the_account(app: App) -> None:
    app.open("wallet")
    account = app.screen["account"]
    expect_text(app, "wallet", "Test wallet")

    # The second time it has the account already, so nothing changes.
    for _ in range(2):
        press(app, "connect")
        asked(app, "eth_requestAccounts")
        app.invoke("approve")
        expect_text(app, "account", account)
        expect_text(app, "changes", account)


def test_wallet_speaks_for_its_own_account_only(app: App) -> None:
    app.open("wallet")
    account = app.screen["account"]
    signature = app.screen["signatures"][HELLO]
    expect_text(app, "wallet", "Test wallet")

    # Capitals make no difference in an address.
    for signer, answer in (("0x" + "1" * 40, "error 4200"), ("0x" + account[2:].upper(), signature)):
        ask(app, "personal_sign", HELLO, signer)
        asked(app, "personal_sign")
        app.invoke("approve")
        expect_text(app, "answer", answer)

    # Nobody has signed what comes without a signature.
    for params, answer in (((HELLO, signature), account), ((), "null"), (("0x00",), "null")):
        ask(app, "personal_ecRecover", *params)
        expect_text(app, "answer", answer)


@pytest.mark.live
def test_dapp_of_metamask_accepts_the_signature(app: App) -> None:
    """It is made for tests of wallets, and finds out by itself who has signed."""
    app.open("wallet")
    account = app.screen["account"]
    app.set(isMetaMask=True)
    app.go("https://metamask.github.io/test-dapp/")

    # Once loaded, it takes a wallet: one of its own if ours is late. Ours gets onto its list either way.
    ours = "document.querySelector('#providers button')"
    wait_until(lambda: app.js(f"{ours} !== null"), "the wallet on the list of the dApp")
    app.js(f"({ours}.click(), true)")
    expect_text(app, "activeProviderName", "MetaMask")

    press(app, "connectButton")
    assert asked(app, "eth_requestAccounts")["site"] == "https://metamask.github.io"
    app.invoke("approve")
    expect_text(app, "accounts", account)

    press(app, "personalSign")
    assert asked(app, "personal_sign")["params"][:2] == [EXAMPLE, account]
    app.invoke("approve")
    expect_text(app, "personalSignResult", app.screen["signatures"][EXAMPLE])

    press(app, "personalSignVerify")
    expect_text(app, "personalSignVerifySigUtilResult", account)


@pytest.mark.live
def test_infura_asks_the_wallet_to_sign_in(app: App) -> None:
    """Infura signs in over a Snap, which MetaMask alone has. The person refuses, so no account is made."""
    app.open("wallet")
    app.set(isMetaMask=True)
    app.go("https://app.infura.io/login")

    press(app, "mm-auth-button")
    assert asked(app, "wallet_requestSnaps")["site"] == "https://app.infura.io"
    app.invoke("reject")
    wait_until(lambda: "The person has refused" in app.js("document.body.innerText"), "the refusal on the page")
