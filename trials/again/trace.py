"""trace.py <tst_storage_profiles.cpp>: lets storeMayChangeWhenALoadEnds() tell its signals and the title a while later."""

import sys

path = sys.argv[1]
with open(path, encoding="utf-8") as opened:
    text = opened.read()
start = text.index("void StorageProfilesE2ETest::storeMayChangeWhenALoadEnds()\n")
end = text.index("\n}\n", start)
body = text[start:end]
SIGNALS = '''
    QElapsedTimer clock;
    clock.start();
    QStringList told;
    const auto tell = [&](const QString &what) {
        told << QStringLiteral("%1 %2%3").arg(clock.elapsed()).arg(what, backend.offTheRecord() ? "'" : "");
    };
    connect(&backend, &MobileWebViewBackend::titleChanged, &backend, [&]() { tell("title=" + backend.title()); });
    connect(&backend, &MobileWebViewBackend::loadingChanged, &backend, [&]() { tell(backend.loading() ? "loading" : "still"); });
    connect(&backend, &MobileWebViewBackend::loadedChanged, &backend, [&]() { tell(backend.loaded() ? "loaded" : "not loaded"); });
    connect(&backend, &MobileWebViewBackend::urlChanged, &backend, [&]() { tell("url=" + backend.url().path()); });
'''
LATER = '''    const QString atOnce = backend.title();
    tell("compare");
    QTest::qWait(1500);
    qInfo().noquote() << "TRACE" << QTest::currentDataTag() << "at once" << atOnce << "later" << backend.title() << "|" << told.join(" | ");
    QCOMPARE(atOnce, QStringLiteral("page"));
'''
for old, new in (
    ("    // The view goes while it tells about its page.\n", SIGNALS + "    // The view goes while it tells about its page.\n"),
    ('    QCOMPARE(backend.title(), QStringLiteral("page"));\n', LATER),
):
    if body.count(old) != 1:
        sys.exit(f"{body.count(old)} times: {old}")
    body = body.replace(old, new)
text = "#include <QElapsedTimer>\n" + text[:start] + body + text[end:]
with open(path, "w", encoding="utf-8") as opened:
    opened.write(text)
