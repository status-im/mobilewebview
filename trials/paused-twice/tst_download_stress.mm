#include <QtTest/QtTest>

#include <QQuickWindow>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>

#include <signal.h>
#import <WebKit/WebKit.h>

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewdownload.h"

@interface WKWebsiteDataStore (NetworkProcess)
- (pid_t)_networkProcessIdentifier;
@end

// Trial, not for the repository: many downloads with random pauses and answers.

using State = MobileWebViewDownload::State;

static int env(const char *name, int otherwise)
{
    return qEnvironmentVariableIsSet(name) ? qEnvironmentVariableIntValue(name) : otherwise;
}

static int any(int most) { return most > 0 ? QRandomGenerator::global()->bounded(most) : 0; }

static QByteArray content(int n)
{
    QRandomGenerator dice(n + 7);
    QByteArray bytes(1 + dice.bounded(env("BIGGEST", 1500000)), Qt::Uninitialized);
    for (char &c : bytes)
        c = char(dice.bounded(256));
    return bytes;
}

struct One {
    int n = 0;
    bool sizeless = false;
    int pauses = 0;
    int paused = 0;
    qint64 pausedAt = 0;
    QStringList answers;
    bool refused = false;  // a request got something else than the file
    bool newRequestRefused = false;
    bool wrongStart = false; // WebKit asked for the rest from beyond the end of the file
    QPointer<MobileWebViewDownload> download;
    State state = State::Requested;
    QString error;
    bool ended = false;
    QString path;
    QElapsedTimer since;
    QStringList trail;
    void note(const QString &what) { trail << QStringLiteral("%1@%2").arg(what).arg(since.elapsed()); }
};

class Server : public QTcpServer
{
public:
    Server(QHash<int, std::shared_ptr<One>> &all) : m_all(all) { listen(QHostAddress::LocalHost); }

    QUrl url(int n) const { return QUrl(QStringLiteral("http://127.0.0.1:%1/f%2").arg(serverPort()).arg(n)); }
    QUrl page() const { return QUrl(QStringLiteral("http://127.0.0.1:%1/page").arg(serverPort())); }

protected:
    void incomingConnection(qintptr handle) override
    {
        auto *socket = new QTcpSocket(this);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
            if (socket->peek(64 * 1024).contains("\r\n\r\n"))
                answer(socket, socket->readAll());
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        socket->setSocketDescriptor(handle);
    }

private:
    static QByteArray said(const QByteArray &status, const QByteArray &body, const QByteArray &more = {})
    {
        return "HTTP/1.1 " + status + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n" + more + "\r\n" + body;
    }

    void answer(QTcpSocket *socket, const QByteArray &request)
    {
        const QByteArray name = request.split(' ').value(1).mid(1);
        if (name == "page") {
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: 4\r\n\r\npage");
            return;
        }
        const auto one = m_all.value(name.mid(1).toInt());
        if (!one)
            return socket->close();
        const QByteArray file = content(one->n);
        const qsizetype asked = request.toLower().indexOf("range: bytes=");
        const int from = asked < 0 ? 0 : request.mid(asked + 13).split('-').value(0).toInt();
        const QByteArray type = "Content-Type: application/octet-stream\r\nContent-Disposition: attachment\r\nETag: \"1\"\r\nAccept-Ranges: bytes\r\n";

        // The file may be gone by now: the download has ended meanwhile.
        if (asked >= 0 && !one->ended && from != QFileInfo(one->path).size() && from != one->pausedAt)
            one->wrongStart = true;
        const int dice = any(100);
        const bool again = one->answers.size() > 0;
        QByteArray reply;
        bool close = false;
        if (again ? dice < env("REFUSE", 40) : dice < env("REFUSE_NEW", 8)) {
            one->refused = true;
            one->newRequestRefused = asked < 0 && !again;
            const int kind = any(again ? 6 : 3);
            one->answers << QString::number(asked < 0 ? -1 : from) + QStringList{ "403", "503", "404", "302", "login", "cut" }.value(kind);
            if (kind == 0)
                reply = said("403 Forbidden", "<h1>Link expired</h1>", type);
            else if (kind == 1)
                reply = said("503 Service Unavailable", {}, type);
            else if (kind == 2)
                reply = "HTTP/1.1 404 Not Found\r\nTransfer-Encoding: chunked\r\n" + type + "\r\n5\r\nwrong\r\n0\r\n\r\n";
            else if (kind == 3)
                reply = said("302 Found", {}, "Location: /f999999\r\n");
            else if (kind == 4)
                reply = said("200 OK", "<h1>Log in</h1>", "Content-Type: text/html\r\n");
            else {
                reply = "HTTP/1.1 206 Partial Content\r\n" + type + "Content-Range: bytes " + QByteArray::number(from) + "-"
                    + QByteArray::number(file.size() - 1) + "/" + QByteArray::number(file.size()) + "\r\n\r\n" + file.mid(from, (file.size() - from) / 2);
                close = true;
            }
        } else if (asked >= 0 && from >= file.size()) {
            one->answers << QString::number(from) + "beyond";
            one->refused = true;
            reply = said("416 Range Not Satisfiable", "<h1>416</h1>", "Content-Range: bytes */" + QByteArray::number(file.size()) + "\r\n");
        } else if (asked >= 0 && any(5)) {
            one->answers << QString::number(from) + "rest";
            reply = "HTTP/1.1 206 Partial Content\r\n" + type + "Content-Length: " + QByteArray::number(file.size() - from) + "\r\nContent-Range: bytes "
                + QByteArray::number(from) + "-" + QByteArray::number(file.size() - 1) + "/" + QByteArray::number(file.size()) + "\r\n\r\n" + file.mid(from);
        } else {
            one->answers << (asked < 0 ? QStringLiteral("whole") : QString::number(from) + "anew");
            reply = "HTTP/1.1 200 OK\r\n" + type;
            if (one->sizeless)
                close = true;
            else
                reply += "Content-Length: " + QByteArray::number(file.size()) + "\r\n";
            reply += "\r\n" + file;
        }
        send(socket, reply, close);
    }

    void send(QPointer<QTcpSocket> socket, const QByteArray &rest, bool close)
    {
        if (!socket)
            return;
        const int now = qMin<int>(rest.size(), 1 + any(120000));
        socket->write(rest.first(now));
        const QByteArray later = rest.sliced(now);
        if (later.isEmpty()) {
            if (close)
                socket->disconnectFromHost();
            return;
        }
        QTimer::singleShot(any(8), this, [=, this] { send(socket, later, close); });
    }

    QHash<int, std::shared_ptr<One>> &m_all;
};

class DownloadStress : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { m_window.create(); }
    void many();
    void viewsThatGo();

private:
    std::unique_ptr<MobileWebViewBackend> view(Server &server);
    void act(const std::shared_ptr<One> &one);
    void freeze();

    QQuickWindow m_window;
    QHash<int, std::shared_ptr<One>> m_all;
};

std::unique_ptr<MobileWebViewBackend> DownloadStress::view(Server &server)
{
    auto backend = std::make_unique<MobileWebViewBackend>();
    backend->setOffTheRecord(true);
    backend->setParentItem(m_window.contentItem());
    backend->setSize(QSizeF(320, 240));
    backend->loadUrl(server.page());
    if (!QTest::qWaitFor([&] { return backend->loaded(); }, 20000))
        qWarning("the page did not load");
    return backend;
}

// Pauses and resumes at random moments
void DownloadStress::act(const std::shared_ptr<One> &one)
{
    if (one->ended || !one->download || one->paused >= one->pauses)
        return;
    if (QFileInfo(one->path).size() <= one->pausedAt) {
        QTimer::singleShot(1, this, [this, one] { act(one); });
        return;
    }
    QTimer::singleShot(any(80), this, [this, one] {
        if (one->ended || !one->download || one->download->state() != State::InProgress)
            return;
        one->paused += 1;
        one->download->pause();
        one->note("pause");
        one->pausedAt = qMax(one->pausedAt, QFileInfo(one->path).size());
        QTimer::singleShot(any(3) ? any(900) : 0, this, [this, one] {
            if (one->ended || !one->download)
                return;
            one->download->resume();
            one->note("resume");
            act(one);
        });
    });
}

void DownloadStress::freeze()
{
    WKWebsiteDataStore *store = [WKWebsiteDataStore defaultDataStore];
    const pid_t pid = [store respondsToSelector:@selector(_networkProcessIdentifier)] ? [store _networkProcessIdentifier] : 0;
    if (pid > 0) {
        kill(pid, SIGSTOP);
        QTimer::singleShot(any(250), this, [pid] { kill(pid, SIGCONT); });
    }
    QTimer::singleShot(300 + any(700), this, &DownloadStress::freeze);
}

void DownloadStress::many()
{
    const int count = env("COUNT", 300), together = env("TOGETHER", 6), most = env("PAUSES", 1);
    QTemporaryDir dir;
    Server server(m_all);
    auto backend = view(server);
    connect(backend.get(), &MobileWebViewBackend::downloadRequested, this, [&](MobileWebViewDownload *download) {
        const auto one = m_all.value(download->url().path().mid(2).toInt());
        QVERIFY(one);
        one->download = download;
        connect(download, &MobileWebViewDownload::stateChanged, this, [one, download] {
            one->state = download->state();
            one->error = download->errorString();
            one->note(QVariant::fromValue(one->state).toString().section(':', -1));
            one->ended = one->state == State::Completed || one->state == State::Interrupted || one->state == State::Cancelled;
        });
        download->accept(one->path);
        act(one);
    });
    if (env("FREEZE", 0))
        freeze();

    int next = 1;
    QList<std::shared_ptr<One>> running;
    QMap<QString, int> outcomes;
    QStringList wrong;
    const auto judge = [&](const One &one) {
        const QByteArray expected = content(one.n);
        QFile file(one.path);
        const bool atOnce = file.exists();
        QElapsedTimer waiting;
        waiting.start();
        if (one.ended && one.state != State::Completed && atOnce)
            QTest::qWaitFor([&] { return !QFile::exists(one.path); }, 7000);
        const bool there = file.exists();
        const QString went = atOnce && !there ? QStringLiteral(", gone after %1 ms").arg(waiting.elapsed()) : QString();
        const QByteArray found = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        const QString what = QStringLiteral("f%1 %2%3 bytes, %4 pauses (at most at %5): %6 -> %7 (%8), file %9")
            .arg(one.n).arg(one.sizeless ? "sizeless, " : "").arg(expected.size()).arg(one.paused).arg(one.pausedAt).arg(one.answers.join(' '))
            .arg(QVariant::fromValue(one.state).toString(), one.error, there ? QString::number(found.size()) : "none" + went)
            + " | " + one.trail.join(' ');
        QString outcome;
        if (!one.ended)
            outcome = "HANGS";
        else if (one.state == State::Completed)
            outcome = found == expected ? "completed, whole"
                : one.sizeless && one.wrongStart && found.size() >= one.pausedAt ? "size not told: completed, broken, WebKit asked from a wrong start"
                : one.sizeless && one.answers.last().endsWith("cut") && found.size() >= one.pausedAt ? "size not told: completed, cut"
                : one.sizeless && found.size() >= one.pausedAt && found.size() < 30 ? "size not told: completed, a page longer than the part"
                : "COMPLETED BUT WRONG";
        else if (there)
            outcome = "INTERRUPTED BUT A FILE IS LEFT";
        else if (one.error.startsWith("Pause not") || one.error.startsWith("Resume data"))
            outcome = "interrupted: nothing to resume with";
        else if (one.newRequestRefused)
            outcome = one.error.startsWith("HTTP ") ? "interrupted, HTTP error" : "INTERRUPTED WITHOUT THE HTTP ERROR";
        else if (one.refused)
            outcome = "interrupted, the resume was refused";
        else if (one.wrongStart)
            outcome = "interrupted, WebKit asked from a wrong start";
        else
            outcome = "INTERRUPTED BUT THE SERVER SENT ALL";
        if (one.wrongStart && env("STRICT_START", 0))
            outcome = "ASKED FROM A WRONG START, " + outcome;
        outcomes[outcome] += 1;
        if (outcome.startsWith("size not told") || !went.isEmpty())
            qInfo().noquote() << outcome + ": " + what;
        if (outcome.left(5).toUpper() == outcome.left(5) || env("TELL", 0))
            wrong << outcome + ": " + what;
        QFile::remove(one.path);
    };
    while (next <= count || !running.isEmpty()) {
        while (next <= count && running.size() < together) {
            auto one = std::make_shared<One>();
            one->n = next++;
            one->sizeless = any(100) < env("SIZELESS", 25);
            one->pauses = most > 1 ? any(most + 1) : (any(4) ? 1 : 0);
            one->path = dir.filePath(QStringLiteral("%1.bin").arg(one->n));
            one->since.start();
            m_all.insert(one->n, one);
            running << one;
            backend->downloadUrl(server.url(one->n));
        }
        QTest::qWait(5);
        for (qsizetype i = running.size() - 1; i >= 0; --i) {
            const auto one = running.at(i);
            if (!one->ended && one->since.elapsed() < 25000)
                continue;
            if (one->ended && one->since.elapsed() < 0)
                continue;
            running.removeAt(i);
            QTest::qWait(20);
            judge(*one);
        }
    }
    for (auto it = outcomes.cbegin(); it != outcomes.cend(); ++it)
        qInfo().noquote() << QStringLiteral("%1 x %2").arg(it.value(), 5).arg(it.key());
    for (const QString &one : std::as_const(wrong))
        qInfo().noquote() << one;
    QTest::qWait(1500);
    const QStringList left = QDir(dir.path()).entryList(QDir::Files);
    QVERIFY2(left.isEmpty(), qPrintable("left later: " + left.join(' ')));
    QCOMPARE(wrong.size(), 0);
}

// Views closed while their downloads wait, are resumed or refused
void DownloadStress::viewsThatGo()
{
    QTemporaryDir dir;
    m_all.clear();
    Server server(m_all);
    int n = 1000000, completed = 0;
    for (int round = 0; round < env("ROUNDS", 25); ++round) {
        auto backend = view(server);
        QList<std::shared_ptr<One>> mine;
        connect(backend.get(), &MobileWebViewBackend::downloadRequested, this, [&](MobileWebViewDownload *download) {
            const auto one = m_all.value(download->url().path().mid(2).toInt());
            one->download = download;
            connect(download, &MobileWebViewDownload::stateChanged, this, [one, download] {
                one->state = download->state();
                one->ended = one->state == State::Completed || one->state == State::Interrupted || one->state == State::Cancelled;
            });
            download->accept(one->path);
            act(one);
        });
        for (int i = 0; i < 6; ++i) {
            auto one = std::make_shared<One>();
            one->n = ++n;
            one->pauses = 1;
            one->path = dir.filePath(QStringLiteral("%1.bin").arg(one->n));
            m_all.insert(one->n, one);
            mine << one;
            backend->downloadUrl(server.url(one->n));
        }
        QTest::qWait(any(1200));
        backend.reset();
        QTest::qWait(any(40));
        for (const auto &one : std::as_const(mine)) {
            if (one->state != State::Completed)
                continue;
            QFile file(one->path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QVERIFY(file.readAll() == content(one->n));
            QVERIFY(file.remove());
            completed += 1;
        }
    }
    QTest::qWait(6000);
    const QStringList left = QDir(dir.path()).entryList(QDir::Files);
    qInfo("%d completed before their view went, %d files left", completed, int(left.size()));
    QVERIFY2(left.isEmpty(), qPrintable(left.join(' ')));
}

QTEST_MAIN(DownloadStress)
#include "tst_download_stress.moc"
