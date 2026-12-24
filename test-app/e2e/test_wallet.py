"""A dApp and the wallet of the app."""

from typing import Any

from testapp import App, wait_until

HELLO = "0x68656c6c6f"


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
