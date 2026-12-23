#include <QWebChannel>

class Site : public QTcpServer
{
public:
    QByteArray redirect;
    QByteArray page = "<!doctype html><body>page</body>";

    Site()
    {
        connect(this, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket *socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() {
                    if (socket->readAll().startsWith("GET /go")) {
                        socket->write("HTTP/1.1 302 Found\r\nLocation: " + redirect
                                      + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    } else {
                        socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n"
                                      "Content-Length: " + QByteArray::number(page.size()) + "\r\n\r\n" + page);
                    }
                    socket->disconnectFromHost();
                });
            }
        });
        listen(QHostAddress::LocalHost);
    }

    QString origin() const { return QStringLiteral("http://127.0.0.1:%1").arg(serverPort()); }
};

class Greeter : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString note READ note CONSTANT)

public:
    QString note() const { return QStringLiteral("reachable"); }
};

class AutoBridge : public QObject
{
    Q_OBJECT

private slots:
    void page_data()
    {
        QTest::addColumn<QString>("way");
        for (const char *way : {"opened by the app", "link", "link, then reload", "redirect of the app's address",
                                "link, both origins listed"})
            QTest::newRow(way) << QString::fromLatin1(way);
    }

    void page()
    {
        QFETCH(QString, way);
        Site first;
        Site second;
        first.redirect = second.origin().toUtf8() + '/';
        Greeter greeter;
        QWebChannel channel;
        channel.registerObject(QStringLiteral("greeter"), &greeter);

        QQuickWindow window;
        window.setGeometry(0, 0, 400, 300);
        MobileWebViewBackend view;
        view.setUserScripts({QStringLiteral("qrc:/qtwebchannel/qwebchannel.js"), QStringLiteral(":/probe.js")});
        view.setWebChannel(&channel);
        view.setParentItem(window.contentItem());
        view.setWidth(300);
        view.setHeight(200);
        view.setVisible(true);
        window.show();
        QCoreApplication::processEvents();
        if (way.endsWith(QLatin1String("listed")))
            view.installMessageBridge(QStringLiteral("qt"), {first.origin(), second.origin()}, QStringLiteral("key"));

        const auto runJs = [&view](const QString &script) {
            QSignalSpy results(&view, &MobileWebViewBackend::javaScriptResult);
            view.runJavaScript(script);
            return results.wait(5000) ? results.first().at(0).toString() : QStringLiteral("no answer");
        };
        const auto arrived = [&view](const Site &site) {
            return QTest::qWaitFor([&]() { return view.url().port() == site.serverPort() && view.loaded(); }, 10000);
        };

        if (way.startsWith(QLatin1String("opened"))) {
            view.loadUrl(QUrl(second.origin() + QLatin1Char('/')));
        } else if (way.startsWith(QLatin1String("redirect"))) {
            view.loadUrl(QUrl(first.origin() + QStringLiteral("/go")));
        } else {
            view.loadUrl(QUrl(first.origin() + QLatin1Char('/')));
            QVERIFY(arrived(first));
            runJs(QStringLiteral("location.href = '%1/'").arg(second.origin()));
        }
        QVERIFY(arrived(second));
        if (way.endsWith(QLatin1String("reload"))) {
            view.reload();
            QTest::qWait(1000);
        }
        QTest::qWait(1000);
        qInfo().noquote() << "RESULT" << runJs(QStringLiteral("document.documentElement.dataset.note || 'NOT reachable'"));
    }
};

