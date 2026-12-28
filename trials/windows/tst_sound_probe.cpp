#include "enginetest.h"

#include <QDataStream>
#include <QTemporaryDir>

using namespace EngineTesting;

// Trial, not for the repository: how WebView2 ends the load of a sound, and the way back to a file.
class SoundProbe : public QObject
{
    Q_OBJECT

private slots:
    void sound_data();
    void sound();
    void back();
};

static QByteArray wave()
{
    constexpr int rate = 8000;
    QByteArray file;
    QDataStream stream(&file, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    const QByteArray samples(rate * 2, '\0');
    file += "RIFF";
    stream.device()->seek(4);
    stream << quint32(36 + samples.size());
    stream.writeRawData("WAVEfmt ", 8);
    stream << quint32(16) << quint16(1) << quint16(1) << quint32(rate) << quint32(rate * 2) << quint16(2) << quint16(16);
    stream.writeRawData("data", 4);
    stream << quint32(samples.size());
    stream.writeRawData(samples.constData(), samples.size());
    return file;
}

static QUrl put(const QTemporaryDir &dir, const QString &name, const QByteArray &content)
{
    QFile file(dir.filePath(name));
    if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size())
        qFatal("cannot write");
    return QUrl::fromLocalFile(file.fileName());
}

static void tell(MobileWebViewBackend &backend, const char *when, bool loaded, int downloads)
{
    qInfo().noquote() << when << "load()" << loaded << "loading" << backend.loading() << "loaded" << backend.loaded()
                      << backend.url().fileName() << "downloads" << downloads << "page"
                      << runJs(backend, QStringLiteral("location.href.split('/').pop() + ' ' + document.contentType + ' '"
                                                       " + document.body.innerText.trim().slice(0, 40) + ' '"
                                                       " + (document.querySelector('video, audio') || {}).duration"));
}

void SoundProbe::sound_data()
{
    QTest::addColumn<QString>("way");
    for (const char *way : {"file alone", "file with its folder", "site"})
        QTest::newRow(way) << QString::fromLatin1(way);
}

void SoundProbe::sound()
{
    QFETCH(QString, way);
    QTemporaryDir dir;
    const QUrl file = put(dir, QStringLiteral("sound.wav"), wave());
    PageServer server;
    server.setPage("/sound.wav", wave(), "Content-Type: audio/wav\r\n");
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QSignalSpy downloads(&backend, &MobileWebViewBackend::downloadRequested);
    const bool loaded = load(backend, [&]() {
        if (way == QLatin1String("site"))
            backend.loadUrl(server.url("/sound.wav"));
        else if (way == QLatin1String("file alone"))
            backend.loadFileUrl(file, file);
        else
            backend.loadFileUrl(file);
    });
    tell(backend, qPrintable("SOUND " + way), loaded, downloads.count());
    QTest::qWait(2000);
    tell(backend, "SOUND two seconds later", loaded, downloads.count());
}

void SoundProbe::back()
{
    QTemporaryDir one, two;
    const QUrl first = put(one, QStringLiteral("first.html"), "<body>first");
    const QUrl second = put(two, QStringLiteral("second.html"), "<body>second");
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    bool loaded = load(backend, [&]() { backend.loadFileUrl(first, first); });
    tell(backend, "BACK first", loaded, 0);
    loaded = load(backend, [&]() { backend.loadFileUrl(second); });
    tell(backend, "BACK second", loaded, 0);
    QTRY_VERIFY(backend.canGoBack());
    QSignalSpy loading(&backend, &MobileWebViewBackend::loadingChanged);
    QSignalSpy urls(&backend, &MobileWebViewBackend::urlChanged);
    backend.goBack();
    QTest::qWait(3000);
    tell(backend, "BACK back", backend.loaded(), 0);
    qInfo() << "BACK loading changed" << loading.count() << "times, url" << urls.count();
}

QTEST_MAIN(SoundProbe)
#include "tst_sound_probe.moc"
