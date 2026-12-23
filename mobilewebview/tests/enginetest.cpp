#include "enginetest.h"

#include <QFile>

namespace {

QString platformName()
{
#if defined(Q_OS_IOS)
    return QStringLiteral("ios");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("macos");
#elif defined(Q_OS_WIN)
    return QStringLiteral("windows");
#else
    return QStringLiteral("linux");
#endif
}

// Test ("Class::function") to reason, for this platform.
QHash<QString, QString> readSkips(QString *error)
{
    QHash<QString, QString> skips;
    QFile file(QFINDTESTDATA("engine_skips.txt"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        *error = QStringLiteral("engine_skips.txt not found");
        return skips;
    }
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        const QStringList fields = line.split(QLatin1Char('|'));
        if (fields.size() != 3 || fields.at(2).trimmed().isEmpty()) {
            *error = QStringLiteral("engine_skips.txt: not \"platform | test | reason\": ") + line;
            return skips;
        }
        if (fields.at(0).trimmed() == platformName())
            skips.insert(fields.at(1).trimmed(), fields.at(2).trimmed());
    }
    return skips;
}

} // namespace

void EngineTest::init()
{
    if (!MobileWebViewCapabilities::isAvailable()) {
        if (qEnvironmentVariableIntValue("MOBILEWEBVIEW_ENGINE_REQUIRED"))
            QFAIL("This machine is said to have a web engine, and the library finds none");
        QSKIP("No web engine on this system");
    }

    static QString error;
    static const QHash<QString, QString> skips = readSkips(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));

    const QString test = QLatin1String(metaObject()->className()) + QLatin1String("::")
        + QLatin1String(QTest::currentTestFunction());
    const QString reason = skips.value(test);
    if (!reason.isEmpty())
        QSKIP(qPrintable(reason));
}

PageServer::PageServer(QObject *parent)
    : QTcpServer(parent)
{
    connect(this, &QTcpServer::newConnection, this, &PageServer::serve);
    if (!listen(QHostAddress::LocalHost))
        qFatal("PageServer: %s", qPrintable(errorString()));
}

void PageServer::setPage(const QByteArray &path, const QByteArray &body, const QByteArray &headers,
                         const QByteArray &status)
{
    m_responses.insert(path, "HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Length: "
                           + QByteArray::number(body.size()) + "\r\n"
                           + (headers.toLower().contains("content-type:")
                                  ? QByteArray()
                                  : QByteArrayLiteral("Content-Type: text/html; charset=utf-8\r\n"))
                           + headers + "\r\n" + body);
    const auto waiting = m_held.take(path);
    for (QTcpSocket *socket : waiting) {
        if (socket)
            answer(socket, path);
    }
}

QUrl PageServer::url(const QByteArray &path, const QString &host) const
{
    return QUrl(QStringLiteral("http://%1:%2%3").arg(host).arg(serverPort())
                    .arg(QString::fromLatin1(path)));
}

QByteArray PageServer::lastHeader(const QByteArray &path, const QByteArray &name) const
{
    const QList<QByteArray> requests = m_requests.value(path);
    if (requests.isEmpty())
        return {};
    const QList<QByteArray> lines = requests.last().split('\n');
    for (const QByteArray &line : lines) {
        const qsizetype colon = line.indexOf(':');
        if (colon > 0 && line.left(colon).compare(name, Qt::CaseInsensitive) == 0)
            return line.mid(colon + 1).trimmed();
    }
    return {};
}

void PageServer::serve()
{
    while (QTcpSocket *socket = nextPendingConnection()) {
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
            const QByteArray request = socket->property("request").toByteArray() + socket->readAll();
            socket->setProperty("request", request);
            if (!request.contains("\r\n\r\n"))
                return;
            const QByteArray path = request.split(' ').value(1);
            m_requests[path].append(request);
            if (const auto held = m_held.find(path); held != m_held.end())
                held->append(socket);
            else
                answer(socket, path);
        });
    }
}

void PageServer::answer(QTcpSocket *socket, const QByteArray &path)
{
    socket->write(m_responses.value(
        path, "HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n"));
    socket->disconnectFromHost();
}

namespace EngineTesting {

void attachToWindow(MobileWebViewBackend &backend, QQuickWindow &window)
{
    backend.setParentItem(window.contentItem());
    backend.setWidth(320);
    backend.setHeight(240);
    backend.setVisible(true);
    window.setGeometry(0, 0, 480, 320);
    window.show();
    QCoreApplication::processEvents();
}

bool load(MobileWebViewBackend &backend, const std::function<void()> &start)
{
    bool ended = false;
    const auto connection = QObject::connect(&backend, &MobileWebViewBackend::loadingChanged, [&]() {
        ended = ended || !backend.loading();
    });
    start();
    const bool inTime = QTest::qWaitFor([&]() { return ended; }, kTimeoutMs);
    QObject::disconnect(connection);
    return inTime && backend.loaded();
}

bool loadUrl(MobileWebViewBackend &backend, const QUrl &url)
{
    return load(backend, [&]() { backend.loadUrl(url); });
}

bool loadHtml(MobileWebViewBackend &backend, const QString &body, const QUrl &baseUrl)
{
    return load(backend, [&]() {
        backend.loadHtml(QStringLiteral("<!doctype html><html><body>%1</body></html>").arg(body), baseUrl);
    });
}

bool waitForLoaded(MobileWebViewBackend &backend)
{
    return QTest::qWaitFor([&]() { return backend.loaded(); }, kTimeoutMs);
}

QString runJs(MobileWebViewBackend &backend, const QString &script)
{
    QSignalSpy resultSpy(&backend, &MobileWebViewBackend::javaScriptResult);
    backend.runJavaScript(script);
    if (!resultSpy.wait(kTimeoutMs))
        return {};
    const QString error = resultSpy.at(0).at(1).toString();
    if (!error.isEmpty()) {
        qWarning() << "runJs:" << error << script;
        return {};
    }
    return resultSpy.at(0).at(0).value<QVariant>().toString();
}

} // namespace EngineTesting
