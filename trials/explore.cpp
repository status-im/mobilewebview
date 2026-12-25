
// Cases nobody has promised anything about yet: what happens?

static void tell(const QString &text) { qInfo().noquote() << "TELLS" << text; }

static const QString kNames = QStringLiteral(
    "[location.href, 'location.origin ' + location.origin, 'self.origin ' + self.origin, 'host ' + (location.host || 'none'),"
    " 'document.domain ' + (document.domain || 'none'), 'bridge ' + (document.documentElement.dataset.sqBridgeReady || 'none')].join(', ')");

// A page of the app at an address of its own: what does the page itself know of the address?
void CLASS::whatAPageOfTheAppCallsItself()
{
    for (const char *base : {"myapp://ui/page.html", "myapp://other/page.html", "https://app.example/page.html", "file:///nowhere/page.html"}) {
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {QStringLiteral("myapp://ui")}, QStringLiteral("key")));
        QStringList heard;
        connect(&backend, &MobileWebViewBackend::webMessageReceived, &backend,
                [&](const QString &, const QString &origin) { heard += origin; });
        backend.loadHtml(QStringLiteral("<!doctype html><body>own<script>onclick = () => qt.webChannelTransport.send('hello');</script>"),
                         QUrl(QLatin1String(base)));
        waitFor([&]() { return backend.loaded(); });
        waitFor([]() { return false; }, 1000);
        runJs(backend, QStringLiteral("document.body.click(); 1"));
        waitFor([]() { return false; }, 500);
        tell(QStringLiteral("%1 with myapp://ui listed: %2; url %3, heard from [%4]")
                 .arg(QLatin1String(base), runJs(backend, kNames), backend.url().toString(), heard.join(QLatin1String(", "))));
    }
}

// Can a page open one that it has made, in its own place, in a frame and in a new window?
void CLASS::whatOfAPageMadeByAnother()
{
    const char *const ways[] = {"location.href = made", "location.replace(made)",
                                "const a = document.createElement('a'); a.href = made; document.body.append(a); a.click()",
                                "const f = document.createElement('iframe'); f.src = made; document.body.append(f)"};
    for (const char *way : ways) {
        OriginServer site;
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        backend.loadUrl(QUrl(site.origin() + QStringLiteral("/silent")));
        QVERIFY(waitFor([&]() { return backend.loaded(); }));
        runJs(backend, QStringLiteral("const made = URL.createObjectURL(new Blob(['<!doctype html><body>made'], {type: 'text/html'})); %1; 1")
                           .arg(QLatin1String(way)));
        waitFor([]() { return false; }, 2000);
        tell(QStringLiteral("%1: %2, says '%3', url %4").arg(QLatin1String(way), runJs(backend, kNames),
                 runJs(backend, QStringLiteral("document.body.innerText")), backend.url().toString()));
    }
}
