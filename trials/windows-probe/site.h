// A web site inside the probe: answers by path, keeps the requests.
#pragma once

#include <QHash>
#include <QImage>
#include <QBuffer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

class Site : public QTcpServer
{
public:
    struct Request
    {
        QByteArray path;
        QByteArray text;
    };

    Site()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] { read(socket); });
            }
        });
        listen(QHostAddress::LocalHost);
        QImage red(4, 4, QImage::Format_RGB32);
        red.fill(Qt::red);
        QBuffer buffer(&picture);
        buffer.open(QIODevice::WriteOnly);
        red.save(&buffer, "PNG");
    }

    QString url(const QString &path, const QString &host = QStringLiteral("127.0.0.1")) const
    {
        return QStringLiteral("http://%1:%2%3").arg(host).arg(serverPort()).arg(path);
    }

    int count(const QByteArray &path) const
    {
        int found = 0;
        for (const Request &request : requests)
            found += request.path == path;
        return found;
    }

    QByteArray header(const QByteArray &path, const QByteArray &name) const
    {
        for (qsizetype i = requests.size() - 1; i >= 0; --i) {
            if (requests.at(i).path != path)
                continue;
            for (const QByteArray &line : requests.at(i).text.split('\n')) {
                const qsizetype colon = line.indexOf(':');
                if (colon > 0 && line.left(colon).compare(name, Qt::CaseInsensitive) == 0)
                    return line.mid(colon + 1).trimmed();
            }
            return "(none)";
        }
        return "(not asked)";
    }

    QList<Request> requests;
    QByteArray picture;
    static constexpr int slowSize = 3 * 1024 * 1024;

private:
    void read(QTcpSocket *socket)
    {
        const QByteArray text = socket->property("text").toByteArray() + socket->readAll();
        socket->setProperty("text", text);
        if (!text.contains("\r\n\r\n"))
            return;
        socket->setProperty("text", QByteArray());
        const QByteArray path = text.split(' ').value(1);
        requests.append({path, text});
        answer(socket, path, text);
    }

    static void send(QTcpSocket *socket, const QByteArray &status, const QByteArray &headers, const QByteArray &body)
    {
        socket->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n"
                      + headers + "\r\n" + body);
        socket->disconnectFromHost();
    }

    static QByteArray page(const QByteArray &title, const QByteArray &body = "text")
    {
        return "<!doctype html>" + (title.isNull() ? QByteArray() : "<title>" + title + "</title>") + "<body style='margin:0'>" + body;
    }

    void answer(QTcpSocket *socket, const QByteArray &path, const QByteArray &text)
    {
        const QByteArray html = "Content-Type: text/html; charset=utf-8\r\n";
        const QByteArray fresh = html + "Cache-Control: no-store\r\n";
        if (path == "/silent")
            return;
        if (path == "/1" || path == "/2" || path == "/3")
            return send(socket, "200 OK", html, page("Page " + path.mid(1)));
        if (path == "/untitled")
            return send(socket, "200 OK", html, page({}));
        if (path == "/icon")
            return send(socket, "200 OK", html, page("icon", "<link rel=icon href=/icon.png>"));
        if (path == "/404")
            return send(socket, "404 Not Found", html, page("not here"));
        if (path == "/500")
            return send(socket, "500 Internal Server Error", html, page("broken"));
        if (path == "/500-empty")
            return send(socket, "500 Internal Server Error", html, {});
        if (path == "/204")
            return send(socket, "204 No Content", {}, {});
        if (path == "/redirect")
            return send(socket, "302 Found", "Location: /2\r\n", {});
        if (path == "/attachment")
            return send(socket, "200 OK", "Content-Type: text/plain\r\nContent-Disposition: attachment; filename=\"report 1.txt\"\r\n", "saved text");
        if (path == "/odd")
            return send(socket, "200 OK", "Content-Type: application/x-odd\r\n", "odd");
        if (path == "/plain.txt")
            return send(socket, "200 OK", "Content-Type: text/plain\r\n", "plain text");
        if (path == "/icon.png" || path == "/picture.png")
            return send(socket, "200 OK", "Content-Type: image/png\r\n", picture);
        if (path == "/login")
            return send(socket, "200 OK", fresh + "Set-Cookie: host=1; HttpOnly; Max-Age=3600\r\nSet-Cookie: site=1; Domain=site.test; Max-Age=3600\r\n",
                        page("login", "<script src=/cached.js></script><script>localStorage.k = 'v'</script>"));
        if (path == "/echo")
            return send(socket, "200 OK", fresh, page("echo", "<script src=/cached.js></script>"));
        if (path == "/cached.js")
            return send(socket, "200 OK", "Content-Type: text/javascript\r\nCache-Control: public, max-age=3600\r\n", "window.cached = 1;");
        if (path == "/start")
            return send(socket, "200 OK", fresh,
                        page("start", "<script>window.early = [typeof window.__user, typeof window.qtbridge, typeof window.__isolated].join();"
                                      "window.trapped = false; const e = new Error('x');"
                                      "Object.defineProperty(e, 'stack', { get() { trapped = true; return ''; } }); console.debug(e);</script>"));
        if (path.startsWith("/early"))
            return send(socket, "200 OK", fresh,
                        page("early", "<script>document.dispatchEvent(new CustomEvent('ask', {detail: 'early'}));</script>"));
        if (path == "/domain")
            return send(socket, "200 OK", fresh + "Set-Cookie: host=1; Max-Age=3600\r\nSet-Cookie: site=1; Domain=site.localhost; Max-Age=3600\r\n",
                        page("domain", "<script src=/cached.js></script><script>localStorage.k = 'v'</script>"));
        if (path == "/csp")
            return send(socket, "200 OK", fresh + "Content-Security-Policy: default-src 'none'; script-src 'none'\r\n", page("csp"));
        if (path == "/sandboxed")
            return send(socket, "200 OK", fresh + "Content-Security-Policy: sandbox\r\n", page("sandboxed"));
        if (path == "/outer")
            return send(socket, "200 OK", fresh,
                        page("outer", "<iframe src=/inner></iframe><iframe src='" + url("/inner", "localhost").toUtf8() + "'></iframe>"));
        if (path == "/inner")
            return send(socket, "200 OK", fresh, page("inner"));
        if (path == "/slow.bin")
            return slow(socket, text);
        if (path == "/breaks.bin")
            return slow(socket, text, true);
        if (path == "/breaks-first.bin")
            return slow(socket, text, count(path) == 1);
        if (path == "/twin.bin") // each transfer has its own tag and breaks once
            return slow(socket, text, !text.toLower().contains("range: bytes="), tagOf(text));
        if (path == "/quick.bin" || path == "/quick-breaks.bin")
            return quick(socket, text, path == "/quick-breaks.bin" && !text.toLower().contains("range: bytes="));
        if (path == "/goes-on-late.bin") { // the first one breaks, and what goes on with it gets its answer late
            if (!text.toLower().contains("range: bytes="))
                return slow(socket, text, count(path) == 1);
            QTimer::singleShot(1500, socket, [this, socket, text] { slow(socket, text); });
            return;
        }
        if (path == "/breaks-once.bin") {
            if (count(path) > 1)
                return socket->abort();
            return slow(socket, text, true);
        }
        send(socket, "404 Not Found", {}, {});
    }

    QByteArray tagOf(const QByteArray &text)
    {
        const qsizetype asked = text.toLower().indexOf("if-range: ");
        return asked < 0 ? "\"" + QByteArray::number(++tags) + "\"" : text.mid(asked + 10).split('\r').value(0);
    }
    int tags = 0;

public:
    int broken = 0;
    int breaksAfter = 0; // ms from the answer
    int beforeBreak = 0; // ms
    std::function<void()> breaksSoon;

private:
    // 1 MB, 32 KB every 20 ms; breaks off at a time of its own.
    void quick(QTcpSocket *socket, const QByteArray &text, bool breaks)
    {
        constexpr qint64 size = 1024 * 1024;
        const qsizetype range = text.toLower().indexOf("range: bytes=");
        const qint64 first = range < 0 ? 0 : text.mid(range + 13).split('-').value(0).toLongLong();
        socket->write((range < 0 ? QByteArray("HTTP/1.1 200 OK\r\n")
                                 : "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + QByteArray::number(first) + '-'
                                       + QByteArray::number(size - 1) + '/' + QByteArray::number(size) + "\r\n")
                      + "Content-Type: application/octet-stream\r\nAccept-Ranges: bytes\r\nETag: " + tagOf(text)
                      + "\r\nLast-Modified: Wed, 21 Oct 2015 07:28:00 GMT\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: "
                      + QByteArray::number(size - first) + "\r\n\r\n");
        auto *timer = new QTimer(socket);
        const auto left = std::make_shared<qint64>(size - first);
        connect(timer, &QTimer::timeout, socket, [socket, timer, left] {
            const qint64 part = qMin<qint64>(*left, 32 * 1024);
            socket->write(QByteArray(int(part), 'x'));
            *left -= part;
            if (*left == 0) {
                timer->stop();
                socket->disconnectFromHost();
            }
        });
        timer->start(20);
        if (!breaks)
            return;
        if (breaksSoon) {
            QTimer::singleShot(breaksAfter - beforeBreak, Qt::PreciseTimer, this, [this] {
                const std::function<void()> tell = breaksSoon;
                if (tell)
                    tell();
            });
        }
        QTimer::singleShot(breaksAfter, Qt::PreciseTimer, socket, [this, socket] {
            ++broken;
            socket->abort();
        });
    }

    // 64 KB every 40 ms, any range. Breaks off in the second half.
    void slow(QTcpSocket *socket, const QByteArray &text, bool breaks = false, const QByteArray &tag = "\"one\"")
    {
        qint64 first = 0;
        const qsizetype range = text.toLower().indexOf("range: bytes=");
        if (range >= 0)
            first = text.mid(range + 13).split('-').value(0).toLongLong();
        const QByteArray common = "Content-Type: application/octet-stream\r\nAccept-Ranges: bytes\r\nETag: " + tag + "\r\nCache-Control: no-store\r\n"
                                  "Content-Disposition: attachment; filename=slow.bin\r\nConnection: close\r\nContent-Length: "
            + QByteArray::number(slowSize - first) + "\r\n";
        if (range >= 0)
            socket->write("HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + QByteArray::number(first) + "-" + QByteArray::number(slowSize - 1) + "/"
                          + QByteArray::number(slowSize) + "\r\n" + common + "\r\n");
        else
            socket->write("HTTP/1.1 200 OK\r\n" + common + "\r\n");
        auto *timer = new QTimer(socket);
        const auto left = std::make_shared<qint64>(slowSize - first);
        connect(timer, &QTimer::timeout, socket, [this, socket, timer, left, breaks] {
            if (breaks && *left < slowSize / 2) {
                ++broken;
                timer->stop();
                socket->abort();
                return;
            }
            const qint64 size = qMin<qint64>(*left, 64 * 1024);
            socket->write(QByteArray(int(size), 'x'));
            *left -= size;
            if (*left == 0) {
                timer->stop();
                socket->disconnectFromHost();
            }
        });
        timer->start(40);
    }
};
