#include "testsite.h"

#include <QFile>
#include <QJsonDocument>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <memory>

namespace {

// A large file goes out in parts, 1.6 MB a second or 200.
constexpr qsizetype kSlowPart = 32 * 1024;
constexpr qsizetype kFastPart = 4 * 1024 * 1024;
constexpr int kStepMs = 20;

QByteArray htmlPage(const QString &title, const QByteArray &body)
{
    return "<!doctype html><html><head><meta charset='utf-8'>"
           "<meta name='viewport' content='width=device-width,initial-scale=1'><title>"
        + title.toHtmlEscaped().toUtf8()
        + "</title><link rel='icon' href='/icon.png'><link rel='stylesheet' href='/site.css'>"
          "</head><body>" + body + "</body></html>";
}

// The alphabet over and over: a part that lands in the wrong place shows.
QByteArray largeFile(qsizetype size)
{
    QByteArray bytes(size, Qt::Uninitialized);
    for (qsizetype i = 0; i < size; ++i)
        bytes[i] = char('a' + i % 26);
    return bytes;
}

} // namespace

struct TestSite::Answer
{
    QByteArray body;
    QByteArray type = "text/html; charset=utf-8";
    QByteArray status = "200 OK";
    QByteArray headers = "Cache-Control: no-store\r\n";
    bool slow = false;
    bool never = false;
};

TestSite::TestSite(QObject *parent)
    : QObject(parent)
    , m_server(new QTcpServer(this))
{
    // "localhost" is the IPv6 address first on some systems.
    auto *ipv6 = new QTcpServer(this);
    for (QTcpServer *server : {m_server, ipv6}) {
        connect(server, &QTcpServer::newConnection, this, [this, server]() {
            while (QTcpSocket *socket = server->nextPendingConnection())
                serve(socket);
        });
    }
    if (!m_server->listen(QHostAddress::LocalHost))
        qWarning("TestSite: %s", qPrintable(m_server->errorString()));
    ipv6->listen(QHostAddress::LocalHostIPv6, m_server->serverPort());
}

QString TestSite::url() const
{
    return QStringLiteral("http://127.0.0.1:%1").arg(m_server->serverPort());
}

QString TestSite::otherUrl() const
{
    return QStringLiteral("http://localhost:%1").arg(m_server->serverPort());
}

void TestSite::serve(QTcpSocket *socket)
{
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    const auto request = std::make_shared<QByteArray>();
    connect(socket, &QTcpSocket::readyRead, this, [this, socket, request]() {
        // An engine opens connections in advance, so also one from before.
        if (m_down) {
            socket->abort();
            return;
        }
        request->append(socket->readAll());
        const qsizetype end = request->indexOf("\r\n\r\n");
        if (end < 0)
            return;
        socket->disconnect(SIGNAL(readyRead()));

        QList<QByteArray> lines = request->left(end).split('\n');
        const QString path = QUrl::fromEncoded(lines.takeFirst().split(' ').value(1)).path();
        QJsonObject headers;
        for (const QByteArray &line : std::as_const(lines)) {
            const qsizetype colon = line.indexOf(':');
            headers.insert(QString::fromLatin1(line.left(colon)).toLower(),
                           QString::fromLatin1(line.mid(colon + 1).trimmed()));
        }
        m_requests.append(QJsonObject{{QStringLiteral("path"), path},
                                      {QStringLiteral("headers"), headers}});
        send(socket, answerTo(path, headers), headers.value(QStringLiteral("range")).toString());
    });
}

TestSite::Answer TestSite::answerTo(const QString &path, const QJsonObject &headers)
{
    const QString kind = path.section(QLatin1Char('/'), 1, 1);
    const QString rest = path.section(QLatin1Char('/'), 2);
    Answer answer;

    if (kind == QLatin1String("page") || kind == QLatin1String("cached")) {
        const auto visits = std::count_if(m_requests.cbegin(), m_requests.cend(), [&](const QJsonValue &request) {
            return request[QStringLiteral("path")] == path;
        });
        answer.body = htmlPage(rest, "<h1>" + rest.toHtmlEscaped().toUtf8()
                                         + "</h1><p>Sent by the server: <b id='visits'>"
                                         + QByteArray::number(qint64(visits)) + "</b></p>"
                                         + (kind == QLatin1String("cached") ? "<img src='/kept.png'>" : ""));
    } else if (kind == QLatin1String("colour")) {
        answer.body = htmlPage(rest, "<style>html { background: #" + rest.toHtmlEscaped().toUtf8() + " }</style>");
    } else if (kind == QLatin1String("headers")) {
        answer.body = htmlPage(kind, "<pre id='headers'>"
                                         + QString::fromUtf8(QJsonDocument(headers).toJson()).toHtmlEscaped().toUtf8()
                                         + "</pre>");
    } else if (kind == QLatin1String("login")) {
        answer.body = htmlPage(kind, "<h1>Logged in</h1>");
        answer.headers += "Set-Cookie: session=open; HttpOnly; Path=/\r\n";
    } else if (kind == QLatin1String("redirect")) {
        answer.status = "302 Found";
        answer.headers += "Location: /" + rest.toUtf8() + "\r\n";
    } else if (kind == QLatin1String("never")) {
        answer.never = true;
    } else {
        const bool save = kind == QLatin1String("save");
        const QString name = save ? rest : path.mid(1);
        static const QRegularExpression large(QStringLiteral("^large-(\\d+)\\.bin$"));
        const QRegularExpressionMatch size = large.match(name);
        QFile file(QStringLiteral(":/MobileWebViewTest/web/site/")
                   + (name.isEmpty() ? QStringLiteral("index.html") : name));
        if (size.hasMatch()) {
            answer.body = largeFile(size.captured(1).toInt() * 1024 * 1024);
            answer.type = "application/octet-stream";
            answer.slow = true;
        } else if (file.open(QIODevice::ReadOnly)) {
            answer.body = file.readAll();
            answer.type = QMimeDatabase().mimeTypeForFile(file.fileName(), QMimeDatabase::MatchExtension)
                              .name().toUtf8();
            if (answer.type.startsWith("text/"))
                answer.type += "; charset=utf-8";
        } else {
            answer.status = "404 Not Found";
            answer.body = htmlPage(QStringLiteral("Not found"), "<h1>No such page</h1>");
        }
        if (save)
            answer.headers += "Content-Disposition: attachment; filename=\"" + name.toUtf8() + "\"\r\n";
        if (name.startsWith(QLatin1String("kept.")))
            answer.headers = "Cache-Control: max-age=3600\r\n";
        if (name.startsWith(QLatin1String("messages.")) || name.startsWith(QLatin1String("dapp.")))
            answer.headers += "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'\r\n";
    }
    return answer;
}

void TestSite::send(QTcpSocket *socket, const Answer &answer, const QString &range)
{
    if (answer.never)
        return;

    const qsizetype size = answer.body.size();
    qsizetype first = 0;
    qsizetype last = size - 1;
    QByteArray status = answer.status;
    QByteArray headers = answer.headers;
    static const QRegularExpression bytes(QStringLiteral("^bytes=(\\d*)-(\\d*)$"));
    if (const QRegularExpressionMatch asked = bytes.match(range); asked.hasMatch() && status == "200 OK") {
        if (asked.captured(1).isEmpty()) {
            first = std::max<qsizetype>(0, size - asked.captured(2).toLongLong());
        } else {
            first = asked.captured(1).toLongLong();
            if (!asked.captured(2).isEmpty())
                last = std::min<qsizetype>(last, asked.captured(2).toLongLong());
        }
        const bool exists = first <= last;
        status = exists ? "206 Partial Content" : "416 Range Not Satisfiable";
        headers += "Content-Range: bytes "
            + (exists ? QByteArray::number(first) + '-' + QByteArray::number(last) : QByteArray("*")) + '/'
            + QByteArray::number(size) + "\r\n";
    }
    const QByteArray body = answer.body.mid(first, std::max<qsizetype>(0, last - first + 1));
    socket->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nAccept-Ranges: bytes\r\nETag: \"1\"\r\nContent-Type: "
                  + answer.type + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n" + headers + "\r\n");
    if (!answer.slow) {
        socket->write(body);
        socket->disconnectFromHost();
        return;
    }

    ++m_transfers;
    connect(socket, &QObject::destroyed, this, [this]() { --m_transfers; });
    auto *step = new QTimer(socket);
    connect(step, &QTimer::timeout, socket, [this, socket, step, body, sent = qsizetype(0)]() mutable {
        // A client that has paused takes nothing.
        if (socket->bytesToWrite() > 0)
            return;
        const qsizetype part = m_slow ? kSlowPart : kFastPart;
        socket->write(body.mid(sent, part));
        sent += part;
        if (sent >= body.size()) {
            step->stop();
            socket->disconnectFromHost();
        }
    });
    step->start(kStepMs);
}
