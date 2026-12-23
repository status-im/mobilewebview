// Counted from the begin of the page: when does its own script run, and when do the library's?
class Race : public QObject
{
    Q_OBJECT

private slots:
    void nextPage()
    {
        Site first;
        Site second;
        first.page = second.page = "<!doctype html><body>page<script>"
                                   "window.__own = performance.now(); window.__missed = window.qt ? 0 : 1;</script>";
        QTemporaryDir dir;
        MobileWebViewBackend view;
        view.setUserScripts({userScript(dir, QStringLiteral("ran.js"),
                                        "window.__ran = window.__ran || performance.now();", false)});
        attachToWindow(view, theWindow());
        QStringList times;
        for (int visit = 0; visit <= 100; ++visit) {
            const QUrl page((visit % 2 ? second : first).origin() + QLatin1Char('/'));
            if (visit == 0)
                view.loadUrl(page);
            else
                runJs(view, QStringLiteral("location.href = '%1'").arg(page.toString()));
            QVERIFY(QTest::qWaitFor([&]() { return view.url() == page && view.loaded(); }, 10000));
            QTest::qWait(60);
            const QString one = runJs(view, QStringLiteral(
                "[window.__own, window.__ran].map(ms => (ms - performance.timing.domLoading + performance.timeOrigin)"
                ".toFixed(1)).join('/') + '/' + window.__missed"));
            if (visit > 0)
                times += one;
        }
        for (int from = 0; from < times.size(); from += 50)
            say(QStringLiteral("race ") + times.mid(from, 50).join(QLatin1Char(' ')));
    }
};
