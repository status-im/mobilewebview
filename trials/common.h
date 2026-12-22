// Shared by both trial programs: waiting, screen colours, PASS and FAIL lines.
#pragma once

#include <QColor>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QGuiApplication>
#include <QImage>
#include <QPixmap>
#include <QQuickItem>
#include <QQuickView>
#include <QScreen>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>

#include <cstdio>
#include <functional>

inline int failures = 0;
inline QString outDir;
inline QQuickView *view = nullptr;

inline const QColor sceneColor(0x20, 0x40, 0xc0);
inline const QColor pageColor(0x00, 0xc8, 0x00);
inline const QRectF itemPlace(50, 100, 500, 300);
inline const QRectF movedPlace(100, 150, 400, 200);

inline void line(const char *kind, const char *name, const QString &detail)
{
    std::printf("%s %s: %s\n", kind, name, detail.toUtf8().constData());
    std::fflush(stdout);
}
inline void info(const char *name, const QString &detail) { line("INFO", name, detail); }
inline void report(const char *name, bool ok, const QString &detail)
{
    line(ok ? "PASS" : "FAIL", name, detail);
    failures += !ok;
}

// Runs the event loop until the condition holds. False when the time is up.
inline bool waitFor(const std::function<bool()> &done, int ms = 15000)
{
    QElapsedTimer timer;
    timer.start();
    while (!done()) {
        if (timer.elapsed() > ms)
            return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    return true;
}
inline void settle(int ms)
{
    QElapsedTimer timer;
    timer.start();
    waitFor([&] { return timer.elapsed() >= ms; }, ms + 1000);
}

// Set when the platform has no picture of the whole screen: gives the one of our window.
inline QImage (*grabView)() = nullptr;
inline QImage grab() { return grabView ? grabView() : view->screen()->grabWindow(0).toImage(); }

// A point of the window in the pixels of the screen.
inline QPoint screenPixel(QPointF at)
{
    const QPointF global = view->mapToGlobal(at) - QPointF(view->screen()->geometry().topLeft());
    return (global * view->screen()->devicePixelRatio()).toPoint();
}

struct Spot
{
    const char *what;
    QPointF at;
    QColor color;
};

// Compares colours of the real screen, so native child windows count.
inline void expectColors(const char *name, const QList<Spot> &spots)
{
    const auto close = [](const QColor &a, const QColor &b) {
        return qAbs(a.red() - b.red()) < 24 && qAbs(a.green() - b.green()) < 24 && qAbs(a.blue() - b.blue()) < 24;
    };
    QImage image;
    QString detail;
    const bool ok = waitFor([&] {
        image = grab();
        detail.clear();
        bool all = true;
        for (const Spot &spot : spots) {
            const QPoint pixel = grabView ? (spot.at * view->devicePixelRatio()).toPoint() : screenPixel(spot.at);
            const QColor seen = image.rect().contains(pixel) ? image.pixelColor(pixel) : QColor();
            all = all && seen.isValid() && close(seen, spot.color);
            detail += QStringLiteral("%1 %2 want %3; ").arg(QLatin1String(spot.what), seen.name(), spot.color.name());
        }
        return all;
    }, 8000);
    image.save(outDir + QLatin1Char('/') + QLatin1String(name) + QStringLiteral(".png"));
    report(name, ok, detail.trimmed());
}

// Calls back on every mouse press in the Qt scene.
class PressFilter : public QObject
{
public:
    std::function<void()> onPress;
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::MouseButtonPress && onPress)
            onPress();
        return false;
    }
};

inline void screenshot(const char *name)
{
    grab().save(outDir + QLatin1Char('/') + QLatin1String(name) + QStringLiteral(".png"));
}

// A page in a granted folder that also asks for a picture outside of it.
struct GrantedFolder
{
    QTemporaryDir dir;
    QString path = QDir(dir.path()).canonicalPath() + QStringLiteral("/granted/");
    QUrl page = QUrl::fromLocalFile(path + QStringLiteral("page.html"));
    static constexpr auto widths = "[a.naturalWidth, b.naturalWidth].join()";

    GrantedFolder()
    {
        QDir().mkpath(path);
        QImage picture(4, 4, QImage::Format_RGB32);
        picture.fill(Qt::red);
        picture.save(path + QStringLiteral("in.png"));
        picture.save(path + QStringLiteral("../out.png"));
        QFile file(page.toLocalFile());
        if (file.open(QIODevice::WriteOnly))
            file.write("<!doctype html><title>grant</title><img id=a src=in.png><img id=b src=../out.png>");
    }
};

// Runs in the isolated world. send is the engine's way to reach the program.
inline QString bridgeScript(const char *send)
{
    return QStringLiteral(R"JS((() => {
  window.__isolated = 1;
  const send = (kind, text) => %1(JSON.stringify({ kind, text: String(text), origin: location.origin, top: window.top === window }));
  document.addEventListener('__sq_req__', e => send('page', e.detail));
  send('start', document.documentElement ? 'html' : 'null');
})())JS").arg(QLatin1String(send));
}
