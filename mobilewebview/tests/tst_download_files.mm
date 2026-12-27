#include <QtTest/QtTest>

#include <QQuickWindow>
#include <QTcpServer>
#include <QTcpSocket>

#include <signal.h>
#import <WebKit/WebKit.h>

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewdownload.h"

@interface WKWebsiteDataStore (NetworkProcess)
- (pid_t)_networkProcessIdentifier;
@end

// What a Download leaves at its Target with the real engine: the whole file or
// nothing, and never less of a file that is not its own.

using State = MobileWebViewDownload::State;

namespace {

constexpr int kHalf = 200000;
const auto kNoRest = QStringLiteral("The server did not send the rest of the file");

QByteArray wholeFile()
{
    return QByteArray(kHalf, 'a') + QByteArray(kHalf, 'b');
}

QByteArray contentOf(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void writeFile(const QString &path, const QByteArray &content)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

QByteArray httpAnswer(const QByteArray &status, const QByteArray &body, const QByteArray &headers = {})
{
    return "HTTP/1.1 " + status + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n"
        + headers + "\r\n" + body;
}

// "whole" comes at once. The others wait for goOn() or breakOff(): "half" in the
// middle, "none" before the first byte, "held" before the answer has begun.
// With "ranges" in the name it can be resumed, with "sizeless" its size is not told,
// with "deflated" it is that of the compressed file.
class FileServer : public QTcpServer
{
public:
    FileServer() { listen(QHostAddress::LocalHost); }

    QUrl url(const QString &name) const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/%2").arg(serverPort()).arg(name));
    }

    int requests(const QString &name) const { return m_requests.count(name); }

    // From now on every file is answered with this
    void answerWith(const QByteArray &answer) { m_answer = answer; }

    void goOn()
    {
        for (const Stopped &s : std::exchange(m_stopped, {})) {
            if (s.socket) {
                s.socket->write(s.rest);
                s.socket->flush();
            }
        }
    }

    void breakOff()
    {
        for (const Stopped &s : std::exchange(m_stopped, {})) {
            if (s.socket)
                s.socket->disconnectFromHost();
        }
    }

    // Somebody still waits for the rest of a file
    bool isAwaited() const
    {
        return std::any_of(m_stopped.cbegin(), m_stopped.cend(), [](const Stopped &s) { return s.socket; });
    }

protected:
    void incomingConnection(qintptr handle) override
    {
        auto *socket = new QTcpSocket(this);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
            if (socket->canReadLine() && socket->peek(64 * 1024).contains("\r\n\r\n"))
                answer(socket, socket->readAll());
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        socket->setSocketDescriptor(handle);
    }

private:
    struct Stopped {
        QPointer<QTcpSocket> socket;
        QByteArray rest;
    };

    void answer(QTcpSocket *socket, const QByteArray &request)
    {
        const QString name = QString::fromLatin1(request.split(' ').value(1).mid(1));
        m_requests << name;
        if (name == QLatin1String("page")) {
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: 4\r\n\r\npage");
            return;
        }

        if (!m_answer.isEmpty()) {
            socket->write(m_answer);
            if (!m_answer.contains("Content-Length"))
                socket->disconnectFromHost();
            return;
        }

        const bool deflated = name.contains(QLatin1String("deflated"));
        const QByteArray file = deflated ? qCompress(wholeFile(), 0).mid(4) : wholeFile();
        const bool ranges = name.contains(QLatin1String("ranges"));
        const qsizetype asked = request.toLower().indexOf("range: bytes=");
        const int from = ranges && asked >= 0
            ? request.mid(asked + 13).split('-').value(0).toInt() : 0;

        QByteArray head = from ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
        head += "Content-Type: application/octet-stream\r\n"
                "Content-Disposition: attachment; filename=\"file.bin\"\r\n";
        if (from || !name.contains(QLatin1String("sizeless")))
            head += "Content-Length: " + QByteArray::number(file.size() - from) + "\r\n";
        if (deflated)
            head += "Content-Encoding: deflate\r\n";
        if (ranges)
            head += "Accept-Ranges: bytes\r\nETag: \"1\"\r\n";
        if (from) {
            head += "Content-Range: bytes " + QByteArray::number(from) + '-'
                + QByteArray::number(file.size() - 1) + '/' + QByteArray::number(file.size()) + "\r\n";
        }
        head += "\r\n";

        const QByteArray reply = head + file.mid(from);
        qsizetype now = reply.size();
        if (name.startsWith(QLatin1String("held")))
            now = 0;
        else if (name.startsWith(QLatin1String("none")) || from)
            now = head.size();
        else if (name.startsWith(QLatin1String("half")))
            now = head.size() + kHalf;
        socket->write(reply.first(now));
        if (now < reply.size())
            m_stopped.append({ socket, reply.sliced(now) });
    }

    QStringList m_requests;
    QList<Stopped> m_stopped;
    QByteArray m_answer;
};

// Calls the function in the turn after the object got a child
class AtChildAdded : public QObject
{
public:
    AtChildAdded(QObject *object, std::function<void()> function) : m_function(std::move(function))
    {
        object->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::ChildAdded)
            QMetaObject::invokeMethod(this, m_function, Qt::QueuedConnection);
        return false;
    }

private:
    std::function<void()> m_function;
};

} // namespace

class DownloadFilesTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { m_window.create(); }
    void init();
    void leavesNoFile_data();
    void leavesNoFile();
    void pausedDownloadKeepsItsFile_data();
    void pausedDownloadKeepsItsFile();
    void resumeWithoutTheRest_data();
    void resumeWithoutTheRest();
    void pausedOnAnErrorPage();
    void resumeThatStartsOver_data();
    void resumeThatStartsOver();
    void fileRemovedWhilePaused_data();
    void fileRemovedWhilePaused();
    void wrongLengthIsNoError();
    void httpErrorIsNoFile_data();
    void httpErrorIsNoFile();
    void completedFileOutlivesTheView();
    void retryUnderTheSameNameKeepsItsFile();
    void nextDownloadKeepsItsFile();
    void pathIsFreeOnceTheDownloadEnded();
    void fileThatWasThereStays_data();
    void fileThatWasThereStays();
    void fileOfAnotherDownloadStays();
    void fileSwappedWhilePausedStays();
    void fileThatComesLateIsRemoved();
    void cancelledWhileWebKitAsks();
    void viewGoesBeforeTheHostIsTold_data();
    void viewGoesBeforeTheHostIsTold();

private:
    enum Trigger { ByHost, ByPage };

    // What the host sees of one Download
    struct Seen {
        QPointer<MobileWebViewDownload> download;
        State state = State::Requested;
        QString error;
        bool fileWhenTold = false;
    };

    void start(Trigger trigger, const QString &name, std::function<void(MobileWebViewDownload *)> handler);
    std::shared_ptr<Seen> watch(MobileWebViewDownload *download);
    void call(const QString &what);
    void waitAfter(const QString &call, const QString &name);

    QQuickWindow m_window;
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<FileServer> m_server;
    std::unique_ptr<MobileWebViewBackend> m_backend;
    std::shared_ptr<Seen> m_seen;
    QString m_path;
};

void DownloadFilesTest::init()
{
    m_backend.reset();
    m_seen.reset();
    m_dir = std::make_unique<QTemporaryDir>();
    m_path = m_dir->filePath(QStringLiteral("file.bin"));
    m_server = std::make_unique<FileServer>();
    m_backend = std::make_unique<MobileWebViewBackend>();
    m_backend->setOffTheRecord(true);
    m_backend->setParentItem(m_window.contentItem());
    m_backend->setSize(QSizeF(320, 240));
    m_backend->loadUrl(m_server->url(QStringLiteral("page")));
    QTRY_VERIFY_WITH_TIMEOUT(m_backend->loaded(), 15000);
}

std::shared_ptr<DownloadFilesTest::Seen> DownloadFilesTest::watch(MobileWebViewDownload *download)
{
    auto seen = std::make_shared<Seen>();
    seen->download = download;
    connect(download, &MobileWebViewDownload::stateChanged, this, [this, seen, download] {
        seen->state = download->state();
        seen->error = download->errorString();
        seen->fileWhenTold = QFile::exists(m_path);
    });
    return seen;
}

// Calls the handler inside of downloadRequested, as a host does.
void DownloadFilesTest::start(Trigger trigger, const QString &name,
                              std::function<void(MobileWebViewDownload *)> handler)
{
    bool asked = false;
    const auto connection = connect(m_backend.get(), &MobileWebViewBackend::downloadRequested, this,
                                    [&asked, handler](MobileWebViewDownload *download) {
        asked = true;
        handler(download);
    });
    if (trigger == ByHost)
        m_backend->downloadUrl(m_server->url(name));
    else
        m_backend->runJavaScript(QStringLiteral("location.href = '/%1'").arg(name));
    const bool inTime = QTest::qWaitFor([&asked] { return asked; }, 10000);
    disconnect(connection);
    if (!inTime && name == QLatin1String("none"))
        QSKIP("This WebKit asks for the path only after the first bytes");
    QVERIFY(inTime);
}

void DownloadFilesTest::call(const QString &what)
{
    QVERIFY2(m_seen->download, "it has ended already");
    if (what == QLatin1String("accept"))
        m_seen->download->accept(m_path);
    else if (what == QLatin1String("cancel"))
        m_seen->download->cancel();
    else if (what == QLatin1String("pause"))
        m_seen->download->pause();
    else if (what == QLatin1String("resume"))
        m_seen->download->resume();
    else if (what == QLatin1String("break"))
        m_server->breakOff();
    else if (what == QLatin1String("switch profile"))
        m_backend->setOffTheRecord(false);
    else if (what == QLatin1String("close"))
        m_backend.release()->deleteLater();
    else
        QFAIL(qPrintable(what));
}

// Until WebKit has done its part of the call
void DownloadFilesTest::waitAfter(const QString &call, const QString &name)
{
    if (call == QLatin1String("accept")) {
        QTRY_VERIFY(QFile::exists(m_path));
        QTRY_COMPARE(QFileInfo(m_path).size(), name.startsWith(QLatin1String("none")) ? 0 : kHalf);
    } else if (call == QLatin1String("pause")) {
        QTest::qWait(700); // the data to resume with comes, or does not
    } else if (call == QLatin1String("resume")) {
        QTRY_COMPARE(m_server->requests(name), 2);
    }
}

void DownloadFilesTest::leavesNoFile_data()
{
    QTest::addColumn<Trigger>("trigger");
    QTest::addColumn<QString>("file");
    QTest::addColumn<QStringList>("calls"); // without a pause between them: in one turn
    QTest::addColumn<State>("end");

    const State cancelled = State::Cancelled;
    const State interrupted = State::Interrupted;

    // The path reaches WebKit in two ways
    for (const Trigger trigger : { ByHost, ByPage }) {
        const auto row = [trigger](const char *name, const QStringList &calls, State end) {
            QTest::addRow("%s, by the %s", name, trigger == ByHost ? "host" : "page")
                << trigger << "half" << calls << end;
        };
        row("refused", { "cancel" }, cancelled);
        row("cancelled at once", { "accept", "cancel" }, cancelled);
        row("cancelled", { "accept", "wait", "cancel" }, cancelled);
        row("broken", { "accept", "wait", "break" }, interrupted);
        row("view closed at once", { "accept", "close" }, cancelled);
    }

    const auto row = [](const char *name, const QString &file, const QStringList &calls, State end) {
        QTest::newRow(name) << ByPage << file << calls << end;
    };
    row("cancelled before the first byte", "none", { "accept", "wait", "cancel" }, cancelled);
    row("cancelled while pausing", "half-ranges", { "accept", "wait", "pause", "cancel" }, cancelled);
    row("cancelled soon after a pause", "half-ranges",
        { "accept", "wait", "pause", "100 ms", "cancel" }, cancelled);
    row("cancelled while paused", "half-ranges",
        { "accept", "wait", "pause", "wait", "cancel" }, cancelled);
    row("cancelled while resuming", "half-ranges",
        { "accept", "wait", "pause", "wait", "resume", "cancel" }, cancelled);
    row("cancelled after a resume", "half-ranges",
        { "accept", "wait", "pause", "wait", "resume", "wait", "cancel" }, cancelled);
    row("paused again while resuming, and cancelled", "half-ranges",
        { "accept", "wait", "pause", "100 ms", "resume", "pause", "wait", "cancel" }, cancelled);
    row("cannot be resumed", "half", { "accept", "wait", "pause" }, interrupted);
    row("resumed at once, but cannot be", "half", { "accept", "wait", "pause", "resume" }, interrupted);
    QTest::newRow("paused too early, and resumed")
        << ByHost << "half" << QStringList{ "accept", "pause", "wait", "resume" } << interrupted;
    row("broken before the first byte", "none", { "accept", "wait", "break" }, interrupted);
    row("broken after a resume", "half-ranges",
        { "accept", "wait", "pause", "wait", "resume", "wait", "break" }, interrupted);
    row("view closed", "half", { "accept", "wait", "close" }, cancelled);
    row("view closed while pausing", "half-ranges", { "accept", "wait", "pause", "close" }, cancelled);
    row("view closed soon after a pause", "half-ranges",
        { "accept", "wait", "pause", "100 ms", "close" }, cancelled);
    row("view closed while paused", "half-ranges",
        { "accept", "wait", "pause", "wait", "close" }, cancelled);
    row("view closed while resuming", "half-ranges",
        { "accept", "wait", "pause", "wait", "resume", "close" }, cancelled);
    row("profile switched", "half", { "accept", "wait", "switch profile" }, cancelled);
}

void DownloadFilesTest::leavesNoFile()
{
    QFETCH(Trigger, trigger);
    QFETCH(QString, file);
    QFETCH(QStringList, calls);
    QFETCH(State, end);
    // WebKit may make the file right after the last call, and then it is there for a moment
    const QString before = calls.value(calls.size() - 2);
    const bool mayComeLater = before == QLatin1String("accept") || before == QLatin1String("resume");

    QString last;
    QString wait;
    const auto callUntilWait = [&] {
        while (!calls.isEmpty()) {
            const QString next = calls.takeFirst();
            if (next == QLatin1String("wait") || next == QLatin1String("100 ms")) {
                wait = next;
                return;
            }
            call(next);
            last = next;
        }
    };
    start(trigger, file, [&](MobileWebViewDownload *download) {
        m_seen = watch(download);
        callUntilWait();
    });
    if (QTest::currentTestResolved())
        return;
    while (!calls.isEmpty()) {
        if (wait == QLatin1String("wait"))
            waitAfter(last, file);
        else
            QTest::qWait(100);
        if (QTest::currentTestFailed())
            return;
        callUntilWait();
    }

    QTRY_COMPARE(m_seen->state, end);
    QVERIFY(mayComeLater || !m_seen->fileWhenTold);
    QTest::qWait(300);
    QTRY_VERIFY_WITH_TIMEOUT(!m_server->isAwaited(), 15000);
    QTRY_VERIFY2(QDir(m_dir->path()).isEmpty(),
                 qPrintable(QStringLiteral("%1 bytes are left").arg(QFileInfo(m_path).size())));
}

void DownloadFilesTest::pausedDownloadKeepsItsFile_data()
{
    QTest::addColumn<int>("ms");
    QTest::newRow("resumed at once") << 0;
    QTest::newRow("resumed soon") << 100;
    QTest::newRow("resumed later") << 700;
}

void DownloadFilesTest::pausedDownloadKeepsItsFile()
{
    QFETCH(int, ms);
    start(ByPage, QStringLiteral("half-ranges"), [&](MobileWebViewDownload *download) {
        m_seen = watch(download);
        download->accept(m_path);
    });
    QTRY_COMPARE(QFileInfo(m_path).size(), kHalf);
    m_seen->download->pause();
    if (ms)
        QTest::qWait(ms);
    QCOMPARE(m_seen->state, State::Paused);
    QCOMPARE(QFileInfo(m_path).size(), kHalf);

    m_seen->download->resume();
    QTest::qWait(700); // all that the pause left behind has run
    QTRY_COMPARE(m_server->requests(QStringLiteral("half-ranges")), 2);
    m_server->goOn();
    QTRY_COMPARE(m_seen->state, State::Completed);
    QCOMPARE(contentOf(m_path), wholeFile());
}

void DownloadFilesTest::resumeWithoutTheRest_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<QByteArray>("answer");

    const QString sized = QStringLiteral("half-ranges");
    const QString sizeless = QStringLiteral("half-ranges-sizeless");
    const QByteArray expired = httpAnswer("403 Forbidden", "Link expired");
    QTest::newRow("error page") << sized << expired;
    QTest::newRow("error page, size not told") << sizeless << expired;
    QTest::newRow("long error page") << sized << httpAnswer("403 Forbidden", QByteArray(kHalf + 1, 'x'));
    QTest::newRow("error without a page") << sized << httpAnswer("503 Service Unavailable", {});
    QTest::newRow("another page") << sized << httpAnswer("200 OK", "Log in");
    QTest::newRow("another version") << sized << httpAnswer("200 OK", wholeFile() + 'c', "ETag: \"2\"\r\n");
    QTest::newRow("rest cut short")
        << sized << QByteArray("HTTP/1.1 206 Partial Content\r\nETag: \"1\"\r\n"
                               "Content-Range: bytes 200000-399999/400000\r\n\r\nbbbb");
}

void DownloadFilesTest::resumeWithoutTheRest()
{
    QFETCH(QString, file);
    QFETCH(QByteArray, answer);
    start(ByPage, file, [&](MobileWebViewDownload *download) {
        m_seen = watch(download);
        download->accept(m_path);
    });
    QTRY_COMPARE(QFileInfo(m_path).size(), kHalf);
    m_server->answerWith(answer);
    m_seen->download->pause();
    m_seen->download->resume();
    QTRY_COMPARE(m_server->requests(file), 2);
    QTRY_COMPARE(m_seen->state, State::Interrupted);
    QCOMPARE(m_seen->error, kNoRest);
    QVERIFY(!m_seen->fileWhenTold);
    QVERIFY(QDir(m_dir->path()).isEmpty());

    m_server->answerWith({});
    start(ByHost, QStringLiteral("whole"), [&](MobileWebViewDownload *download) {
        m_seen = watch(download);
        download->accept(m_path);
    });
    QTRY_COMPARE(m_seen->state, State::Completed);
    QCOMPARE(contentOf(m_path), wholeFile());
}

void DownloadFilesTest::pausedOnAnErrorPage()
{
    const QString file = QStringLiteral("half-ranges-sizeless");
    start(ByPage, file, [&](MobileWebViewDownload *download) {
        m_seen = watch(download);
        download->accept(m_path);
    });
    QTRY_COMPARE(QFileInfo(m_path).size(), kHalf);
    const QByteArray page(30000, 'x');
    m_server->answerWith("HTTP/1.1 403 Forbidden\r\nContent-Length: 50000\r\nETag: \"1\"\r\n\r\n" + page);
    m_seen->download->pause();
    m_seen->download->resume();
    QTRY_COMPARE(contentOf(m_path), page);

    m_server->answerWith(httpAnswer("403 Forbidden", page, "ETag: \"1\"\r\n"));
    m_seen->download->pause();
    m_seen->download->resume();
    QTRY_COMPARE(m_server->requests(file), 3);
    QTRY_COMPARE(m_seen->state, State::Interrupted);
    QVERIFY(QDir(m_dir->path()).isEmpty());
}

void DownloadFilesTest::resumeThatStartsOver_data()
{
    QTest::addColumn<QString>("file");
    QTest::newRow("size told") << "half-ranges";
    QTest::newRow("size not told") << "half-ranges-sizeless";
    QTest::newRow("size of the compressed file told") << "half-ranges-deflated";
}

void DownloadFilesTest::resumeThatStartsOver()
{
    QFETCH(QString, file);
    start(ByPage, file, [&](MobileWebViewDownload *download) {
        m_seen = watch(download);
        download->accept(m_path);
    });
    QTRY_VERIFY(QFileInfo(m_path).size() > kHalf / 2);
    m_server->answerWith(httpAnswer("200 OK", wholeFile(), "ETag: \"1\"\r\n"));
    m_seen->download->pause();
    m_seen->download->resume();
    QTRY_VERIFY(m_seen->state == State::Completed || m_seen->state == State::Interrupted);
    if (m_seen->error == QLatin1String("Resume data unavailable"))
        QSKIP("This WebKit cannot resume a compressed file");
    QCOMPARE(m_seen->state, State::Completed);
    QCOMPARE(contentOf(m_path), wholeFile());
}

void DownloadFilesTest::fileRemovedWhilePaused_data()
{
    QTest::addColumn<bool>("expired");
    QTest::newRow("server sends the file") << false;
    QTest::newRow("server refuses") << true;
}

void DownloadFilesTest::fileRemovedWhilePaused()
{
    QFETCH(bool, expired);
    start(ByPage, QStringLiteral("half-ranges"), [&](MobileWebViewDownload *download) {
        m_seen = watch(download);
        download->accept(m_path);
    });
    QTRY_COMPARE(QFileInfo(m_path).size(), kHalf);
    m_seen->download->pause();
    QTest::qWait(700);
    QVERIFY(QFile::remove(m_path));
    m_server->answerWith(expired ? httpAnswer("403 Forbidden", "Link expired")
                                 : httpAnswer("200 OK", wholeFile(), "ETag: \"1\"\r\n"));
    m_seen->download->resume();
    QTRY_COMPARE(m_seen->state, expired ? State::Interrupted : State::Completed);
    QCOMPARE(contentOf(m_path), expired ? QByteArray() : wholeFile());
    QCOMPARE(QFile::exists(m_path), !expired);
}

void DownloadFilesTest::wrongLengthIsNoError()
{
    m_server->answerWith("HTTP/1.1 200 OK\r\nContent-Length: 3\r\nTransfer-Encoding: chunked\r\n\r\n"
                         "5\r\nabcde\r\n0\r\n\r\n");
    start(ByHost, QStringLiteral("whole"), [&](MobileWebViewDownload *download) {
        m_seen = watch(download);
        download->accept(m_path);
    });
    QTRY_VERIFY(m_seen->state == State::Completed || m_seen->state == State::Interrupted);
    if (m_seen->state == State::Interrupted && m_seen->error != kNoRest)
        QSKIP("This WebKit refuses a wrong length itself");
    QCOMPARE(m_seen->state, State::Completed);
    QCOMPARE(contentOf(m_path), "abcde");
}

void DownloadFilesTest::httpErrorIsNoFile_data()
{
    QTest::addColumn<Trigger>("trigger");
    QTest::addColumn<QByteArray>("status");
    QTest::addColumn<QByteArray>("page");
    QTest::addColumn<QString>("error");
    QTest::newRow("by the host") << ByHost << QByteArray("403 Forbidden") << QByteArray("Link expired") << "HTTP 403";
    QTest::newRow("by the host, no page") << ByHost << QByteArray("503 Service Unavailable") << QByteArray() << "HTTP 503";
    QTest::newRow("by the page") << ByPage << QByteArray("404 Not Found") << QByteArray("No such file") << "HTTP 404";
}

void DownloadFilesTest::httpErrorIsNoFile()
{
    QFETCH(Trigger, trigger);
    QFETCH(QByteArray, status);
    QFETCH(QByteArray, page);
    QFETCH(QString, error);
    m_server->answerWith(httpAnswer(status, page, "Content-Disposition: attachment\r\n"));
    start(trigger, QStringLiteral("whole"), [&](MobileWebViewDownload *download) {
        m_seen = watch(download);
        download->accept(m_path);
    });
    QTRY_COMPARE(m_seen->state, State::Interrupted);
    QCOMPARE(m_seen->error, error);
    QTest::qWait(300);
    QVERIFY(QDir(m_dir->path()).isEmpty());
}

void DownloadFilesTest::completedFileOutlivesTheView()
{
    start(ByPage, QStringLiteral("whole"), [&](MobileWebViewDownload *download) {
        m_seen = watch(download);
        download->accept(m_path);
    });
    QTRY_COMPARE(m_seen->state, State::Completed);
    m_backend.reset();
    QTest::qWait(300);
    QCOMPARE(contentOf(m_path), wholeFile());
}

void DownloadFilesTest::retryUnderTheSameNameKeepsItsFile()
{
    std::shared_ptr<Seen> second;
    start(ByHost, QStringLiteral("half"), [&](MobileWebViewDownload *download) {
        m_seen = watch(download);
        download->accept(m_path);
    });
    QTRY_COMPARE(QFileInfo(m_path).size(), kHalf);
    connect(m_backend.get(), &MobileWebViewBackend::downloadRequested, this,
            [&](MobileWebViewDownload *download) {
        second = watch(download);
        download->accept(m_path);
    });
    // In one turn: the second one must not lose its file to the end of the first
    m_seen->download->cancel();
    m_seen->download->retry();
    QVERIFY(second);
    QTRY_COMPARE(m_server->requests(QStringLiteral("half")), 2);
    QTRY_COMPARE(QFileInfo(m_path).size(), kHalf);
    QTest::qWait(300);
    m_server->goOn();
    QTRY_COMPARE(second->state, State::Completed);
    m_backend.reset();
    QCOMPARE(contentOf(m_path), wholeFile());
}

void DownloadFilesTest::nextDownloadKeepsItsFile()
{
    std::shared_ptr<Seen> first;
    std::shared_ptr<Seen> next;
    start(ByPage, QStringLiteral("half"), [&](MobileWebViewDownload *download) {
        first = watch(download);
        download->accept(m_path);
    });
    QTRY_COMPARE(QFileInfo(m_path).size(), kHalf);
    start(ByPage, QStringLiteral("half-2"), [&](MobileWebViewDownload *download) { next = watch(download); });

    // In one turn: the end of the first and the start of the next
    first->download->cancel();
    next->download->accept(m_path);
    QThread::msleep(100); // its file is there before this thread hears that the first has stopped
    QTRY_COMPARE(QFileInfo(m_path).size(), kHalf);
    QTest::qWait(300);
    m_server->goOn();
    QTRY_COMPARE(next->state, State::Completed);
    QCOMPARE(contentOf(m_path), wholeFile());
}

void DownloadFilesTest::pathIsFreeOnceTheDownloadEnded()
{
    const auto download = [this](const QString &name) {
        start(ByPage, name, [&](MobileWebViewDownload *item) {
            m_seen = watch(item);
            item->accept(m_path);
        });
    };
    download(QStringLiteral("whole"));
    QTRY_COMPARE(m_seen->state, State::Completed);
    QVERIFY(QFile::remove(m_path));

    download(QStringLiteral("half"));
    QTRY_COMPARE(QFileInfo(m_path).size(), kHalf);
    m_server->breakOff();
    QTRY_COMPARE(m_seen->state, State::Interrupted);

    download(QStringLiteral("half"));
    QTRY_COMPARE(QFileInfo(m_path).size(), kHalf);
    QCOMPARE(m_seen->state, State::InProgress);
    m_seen->download->pause();
    QTRY_COMPARE(m_seen->state, State::Interrupted);

    download(QStringLiteral("whole"));
    QTRY_COMPARE(m_seen->state, State::Completed);
    QCOMPARE(contentOf(m_path), wholeFile());
}

void DownloadFilesTest::fileThatWasThereStays_data()
{
    QTest::addColumn<Trigger>("trigger");
    QTest::addColumn<bool>("cancel");
    QTest::newRow("refused by WebKit, by the host") << ByHost << false;
    QTest::newRow("refused by WebKit, by the page") << ByPage << false;
    QTest::newRow("cancelled at once, by the page") << ByPage << true;
}

void DownloadFilesTest::fileThatWasThereStays()
{
    QFETCH(Trigger, trigger);
    QFETCH(bool, cancel);

    writeFile(m_path, "of the user");
    start(trigger, QStringLiteral("whole"), [&](MobileWebViewDownload *download) {
        m_seen = watch(download);
        download->accept(m_path);
        if (cancel)
            download->cancel();
    });
    QTRY_COMPARE(m_seen->state, cancel ? State::Cancelled : State::Interrupted);
    QTest::qWait(300);
    QCOMPARE(contentOf(m_path), "of the user");
}

void DownloadFilesTest::fileOfAnotherDownloadStays()
{
    std::shared_ptr<Seen> first;
    std::shared_ptr<Seen> second;
    start(ByPage, QStringLiteral("half"), [&](MobileWebViewDownload *download) { first = watch(download); });
    start(ByPage, QStringLiteral("half"), [&](MobileWebViewDownload *download) { second = watch(download); });

    // In one turn: the first has no file yet
    first->download->accept(m_path);
    second->download->accept(m_path);
    QTRY_COMPARE(second->state, State::Interrupted);
    QTRY_COMPARE(QFileInfo(m_path).size(), kHalf);
    m_server->goOn();
    QTRY_COMPARE(first->state, State::Completed);
    QCOMPARE(contentOf(m_path), wholeFile());
}

void DownloadFilesTest::fileSwappedWhilePausedStays()
{
    start(ByPage, QStringLiteral("half-ranges"), [&](MobileWebViewDownload *download) {
        m_seen = watch(download);
        download->accept(m_path);
    });
    QTRY_COMPARE(QFileInfo(m_path).size(), kHalf);
    m_seen->download->pause();
    QTest::qWait(700);
    QCOMPARE(m_seen->state, State::Paused);

    QVERIFY(QFile::remove(m_path));
    writeFile(m_path, "of the user");
    m_seen->download->cancel();
    QTest::qWait(300);
    QCOMPARE(contentOf(m_path), "of the user");
}

void DownloadFilesTest::fileThatComesLateIsRemoved()
{
    start(ByPage, QStringLiteral("half"), [&](MobileWebViewDownload *download) { m_seen = watch(download); });
    WKWebsiteDataStore *store = [WKWebsiteDataStore defaultDataStore];
    if (![store respondsToSelector:@selector(_networkProcessIdentifier)])
        QSKIP("This WebKit does not tell its network process");

    // WebKit's network process makes the file, and stands still for a while
    const pid_t process = [store _networkProcessIdentifier];
    QCOMPARE(kill(process, SIGSTOP), 0);
    const auto goOn = qScopeGuard([process] { kill(process, SIGCONT); });
    m_seen->download->accept(m_path);
    m_seen->download->cancel();
    QTest::qWait(2000);
    QVERIFY(!QFile::exists(m_path));
    QCOMPARE(kill(process, SIGCONT), 0);
    QTest::qWait(500);
    QTRY_VERIFY(!m_server->isAwaited());
    QTRY_VERIFY(QDir(m_dir->path()).isEmpty());
}

void DownloadFilesTest::cancelledWhileWebKitAsks()
{
    start(ByHost, QStringLiteral("held"), [&](MobileWebViewDownload *download) {
        m_seen = watch(download);
        download->accept(m_path);
    });
    QTRY_VERIFY(m_server->isAwaited());
    QSignalSpy requests(m_backend.get(), &MobileWebViewBackend::downloadRequested);
    m_server->goOn();
    QThread::msleep(200); // its question for the path waits for this thread
    m_seen->download->cancel();
    QTest::qWait(300);
    QCOMPARE(requests.count(), 0);
    QVERIFY(QDir(m_dir->path()).isEmpty());
}

void DownloadFilesTest::viewGoesBeforeTheHostIsTold_data()
{
    QTest::addColumn<bool>("close");
    QTest::newRow("view closed") << true;
    QTest::newRow("profile switched") << false;
}

void DownloadFilesTest::viewGoesBeforeTheHostIsTold()
{
    QFETCH(bool, close);

    // The Download is there as soon as WebKit asks, the host is told one turn later
    bool gone = false;
    AtChildAdded atRequest(m_backend.get(), [&] {
        if (gone || !m_backend->findChild<MobileWebViewDownload *>())
            return;
        gone = true;
        if (close)
            m_backend.reset();
        else
            m_backend->setOffTheRecord(false);
    });
    QSignalSpy requests(m_backend.get(), &MobileWebViewBackend::downloadRequested);
    m_backend->runJavaScript(QStringLiteral("location.href = '/half'"));
    QTRY_VERIFY(gone);
    QTest::qWait(300);
    QCOMPARE(requests.count(), 0);
    QTRY_VERIFY(!m_server->isAwaited());
}

QTEST_MAIN(DownloadFilesTest)
#include "tst_download_files.moc"
