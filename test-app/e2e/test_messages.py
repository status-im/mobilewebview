"""Messages between the app and a page. The page has a strict Content-Security-Policy."""

from testapp import App, wait_until


def origins(app: App) -> list[str]:
    return [message["origin"] for message in app.screen["received"]]


def test_messages_go_both_ways(app: App) -> None:
    app.open("messages")
    app.click("send")
    wait_until(lambda: app.screen["received"], "the message of the page")
    assert app.screen["received"] == [{"message": "from the page", "origin": app.site, "isMainFrame": True}]

    app.invoke("send")
    received = "document.getElementById('received').textContent"
    wait_until(lambda: app.js(received) == '{"text":"from the app"}', "the message of the app")


def test_other_site_is_not_heard_after_a_link(app: App) -> None:
    app.open("messages")
    app.load("eval_js", script=f"location.href = '{app.other_site}/messages.html'; null")
    app.click("send")
    app.load("go_back")
    app.click("send")
    wait_until(lambda: app.site in origins(app), "the message of the site that may speak")
    assert origins(app) == [app.site]


def test_other_site_is_not_heard_after_the_app_opens_it(app: App) -> None:
    app.open("messages")
    app.load("invoke", action="load_other_site")
    app.click("send")
    app.load("invoke", action="load_page")
    app.click("send")
    wait_until(lambda: app.site in origins(app), "the message of the site that may speak")
    assert origins(app) == [app.site]
