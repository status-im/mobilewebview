"""What the sites of others show to a wallet. Prints, and checks nothing."""

import json
import time

import pytest
from testapp import App, AppError

PAGE = """({
  address: location.href, title: document.title, ready: document.readyState,
  buttons: [...document.querySelectorAll('button, [data-testid]')].map(
    b => [b.tagName, b.id, b.dataset.testid || '', (b.innerText || '').trim().slice(0, 60)].join('|')).slice(0, 60),
  frames: [...document.querySelectorAll('iframe')].map(f => f.src.slice(0, 120)),
  text: (document.body ? document.body.innerText : '').replace(/\\s+/g, ' ').slice(0, 1200)
})"""


def look(app: App, what: str) -> dict:
    try:
        page = app.js(PAGE)
    except AppError as error:
        page = {"error": str(error)}
    print(f"\n=== {what}\n" + json.dumps(page, indent=1) + "\nasked: " + json.dumps(app.screen["requests"]))
    return page


def picture(app: App, name: str) -> None:
    app.call("screenshot", path=str(app.log.with_name(name + ".png")))


@pytest.mark.parametrize("as_metamask", [False, True])
def test_infura(app: App, as_metamask: bool) -> None:
    app.open("wallet")
    app.set(isMetaMask=as_metamask)
    app.go("https://app.infura.io/login")
    for second in (1, 5, 10):
        time.sleep(5 if second > 1 else 1)
        look(app, f"infura, MetaMask={as_metamask}, after about {second} s")
    picture(app, f"infura-{as_metamask}")
    if as_metamask:
        app.js("(document.querySelector('[data-testid=mm-auth-button]')?.click(), true)")
        time.sleep(5)
        look(app, "infura, clicked")
        picture(app, "infura-clicked")
        if app.screen["requests"]:
            app.invoke("reject")
            time.sleep(5)
            look(app, "infura, refused")
            picture(app, "infura-refused")


def test_dapp_of_metamask(app: App) -> None:
    app.open("wallet")
    app.set(isMetaMask=True)
    app.go("https://metamask.github.io/test-dapp/")
    time.sleep(5)
    look(app, "test dapp")
    picture(app, "dapp")
    app.js("([...document.querySelectorAll('#providers button')].find(b => b.innerText.includes('MetaMask'))?.click(), true)")
    time.sleep(2)
    look(app, "test dapp, chosen")
    app.click("connectButton")
    time.sleep(2)
    print("asked", app.screen["requests"])
    app.invoke("approve")
    time.sleep(2)
    print("accounts", app.js("document.getElementById('accounts').innerText"))
    app.click("personalSign")
    time.sleep(2)
    print("asked", app.screen["requests"])
    app.invoke("approve")
    time.sleep(2)
    app.click("personalSignVerify")
    time.sleep(3)
    print("result", app.js("['personalSignResult', 'personalSignVerifySigUtilResult'].map(id => document.getElementById(id).innerText)"))
    print("asked", app.screen["requests"])
    picture(app, "dapp-signed")
