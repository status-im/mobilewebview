// Trial for issue 38: WebKitGTK inside a Qt Quick window over X11. Not library code.
#include "../common.h"

#include <QAbstractEventDispatcher>
#include <QAbstractNativeEventFilter>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#include <gdk/gdkx.h>
#include <X11/Xlib.h>
#include <xcb/xcb.h>

namespace {

constexpr auto World = "MobileWebViewBridge";

Display *display = nullptr;
GtkWidget *top = nullptr; // GTK's own window, moved into the Qt window
Window box = 0;           // the X window of top
WebKitWebView *web = nullptr;
QList<QJsonObject> messages; // from the isolated world
bool loaded = false;
QString loadError;

struct
{
    bool done;
    QString value;
} reply;

QString js(const QString &script, const char *world = nullptr)
{
    reply = {false, {}};
    const QByteArray text = script.toUtf8();
    webkit_web_view_evaluate_javascript(web, text.constData(), text.size(), world, nullptr, nullptr,
        +[](GObject *source, GAsyncResult *result, gpointer) {
            GError *error = nullptr;
            JSCValue *value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(source), result, &error);
            char *string = value ? jsc_value_to_string(value) : g_strdup(error->message);
            reply = {true, QString::fromUtf8(string)};
            g_free(string);
            g_clear_object(&value);
            g_clear_error(&error);
        }, nullptr);
    waitFor([] { return reply.done; });
    return reply.value;
}

void place(const QRectF &item)
{
    const qreal ratio = view->devicePixelRatio();
    const QRect area(QPointF(item.topLeft() * ratio).toPoint(), QSizeF(item.size() * ratio).toSize());
    XMoveResizeWindow(display, box, area.x(), area.y(), area.width(), area.height());
    gtk_window_resize(GTK_WINDOW(top), area.width(), area.height());
    XFlush(display);
}

QImage grabQtWindow()
{
    const QSize size = view->size() * view->devicePixelRatio();
    XImage *image = XGetImage(display, view->winId(), 0, 0, size.width(), size.height(), AllPlanes, ZPixmap);
    const QImage picture(reinterpret_cast<uchar *>(image->data), image->width, image->height, image->bytes_per_line, QImage::Format_RGB32);
    const QImage copy = picture.copy();
    XDestroyImage(image);
    return copy;
}

void createWebView(bool sandbox)
{
    display = GDK_DISPLAY_XDISPLAY(gdk_display_get_default());
    top = gtk_window_new(GTK_WINDOW_POPUP);
    gtk_window_set_default_size(GTK_WINDOW(top), 100, 100);
    gtk_widget_realize(top);
    box = GDK_WINDOW_XID(gtk_widget_get_window(top));
    // The window manager does not know a window inside another one, so it never
    // confirms its frames, and GTK would stop painting after the first.
    if (!qEnvironmentVariableIsSet("TRIAL_FRAME_SYNC"))
        gdk_x11_window_set_frame_sync_enabled(gtk_widget_get_window(top), FALSE);
    XReparentWindow(display, box, view->winId(), 0, 0);
    XFlush(display);

    WebKitUserContentManager *content = webkit_user_content_manager_new();
    g_signal_connect(content, "script-message-received::qtbridge",
        G_CALLBACK(+[](WebKitUserContentManager *, WebKitJavascriptResult *result, gpointer) {
            char *string = jsc_value_to_string(webkit_javascript_result_get_js_value(result));
            messages.append(QJsonDocument::fromJson(string).object());
            g_free(string);
        }), nullptr);
    webkit_user_content_manager_register_script_message_handler_in_world(content, "qtbridge", World);
    const QByteArray bridge = bridgeScript("webkit.messageHandlers.qtbridge.postMessage").toUtf8();
    webkit_user_content_manager_add_script(content, webkit_user_script_new_for_world(bridge.constData(),
        WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, World, nullptr, nullptr));
    webkit_user_content_manager_add_script(content, webkit_user_script_new(
        "window.__userScript = document.documentElement ? 'html' : 'null';",
        WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr));

    WebKitWebContext *context = webkit_web_context_new_with_website_data_manager(webkit_website_data_manager_new_ephemeral());
    webkit_web_context_set_sandbox_enabled(context, sandbox);
    web = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "user-content-manager", content, "web-context", context, nullptr));
    g_signal_connect(web, "load-changed", G_CALLBACK(+[](WebKitWebView *, WebKitLoadEvent event, gpointer) {
        loaded = loaded || event == WEBKIT_LOAD_FINISHED;
    }), nullptr);
    g_signal_connect(web, "load-failed", G_CALLBACK(+[](WebKitWebView *, WebKitLoadEvent, char *, GError *error, gpointer) -> gboolean {
        loadError = QString::fromUtf8(error->message);
        return FALSE;
    }), nullptr);
    g_signal_connect(web, "web-process-terminated", G_CALLBACK(+[](WebKitWebView *, WebKitWebProcessTerminationReason reason, gpointer) {
        loadError = QStringLiteral("web process ended, reason %1").arg(int(reason));
        loaded = true;
    }), nullptr);
    // GTK knows only whole scale factors, the zoom makes up the rest.
    webkit_web_view_set_zoom_level(web, view->devicePixelRatio());
    gtk_container_add(GTK_CONTAINER(top), GTK_WIDGET(web));
    place(itemPlace);
    gtk_widget_show_all(top);
}

bool go(const std::function<void()> &start)
{
    loaded = false;
    loadError.clear();
    start();
    const bool ended = waitFor([] { return loaded; }, 30000);
    if (!ended || !loadError.isEmpty())
        info("load-problem", ended ? loadError : QStringLiteral("not finished in 30 s"));
    return ended && loadError.isEmpty();
}
bool open(const QString &url)
{
    return go([&] { webkit_web_view_load_uri(web, url.toUtf8().constData()); });
}

QJsonObject messageOf(const QString &kind)
{
    for (const QJsonObject &message : std::as_const(messages)) {
        if (message.value(QStringLiteral("kind")).toString() == kind)
            return message;
    }
    return {};
}

QString compact(const QJsonObject &object) { return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)); }

void xdotool(const QStringList &arguments)
{
    QProcess process;
    process.start(QStringLiteral("xdotool"), arguments);
    waitFor([&] { return process.state() == QProcess::NotRunning; }, 10000);
    settle(300);
}
void pointer(const QPointF &at, bool press)
{
    const QPoint pixel = screenPixel(at);
    QStringList arguments{QStringLiteral("mousemove"), QString::number(pixel.x()), QString::number(pixel.y())};
    if (press)
        arguments << QStringLiteral("click") << QStringLiteral("1");
    xdotool(arguments);
}
void type(const QString &text) { xdotool({QStringLiteral("type"), QStringLiteral("--delay"), QStringLiteral("40"), text}); }

// WebKit ends the whole program when it cannot start bwrap, so ask first.
bool sandboxAllowed()
{
    QProcess process;
    process.start(QStringLiteral("bwrap"), {QStringLiteral("--ro-bind"), QStringLiteral("/"), QStringLiteral("/"),
        QStringLiteral("--proc"), QStringLiteral("/proc"), QStringLiteral("--dev"), QStringLiteral("/dev"),
        QStringLiteral("--unshare-all"), QStringLiteral("true")});
    const bool ended = process.waitForFinished(5000) && process.exitStatus() == QProcess::NormalExit;
    const bool allowed = ended && process.exitCode() == 0;
    info("sandbox-allowed", allowed ? QStringLiteral("yes") : QStringLiteral("no, ") + QString::fromUtf8(process.readAllStandardError()).trimmed());
    return allowed;
}

// A line of the kernel's description of the web process. A sandboxed one has its
// own pid namespace, so it has two pids.
QString webProcess(const QByteArray &field)
{
    const QStringList entries = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs);
    for (const QString &pid : entries) {
        QFile name(QStringLiteral("/proc/%1/comm").arg(pid));
        if (!name.open(QIODevice::ReadOnly) || !name.readAll().startsWith("WebKitWebProces"))
            continue;
        QFile status(QStringLiteral("/proc/%1/status").arg(pid));
        if (!status.open(QIODevice::ReadOnly))
            continue;
        const QList<QByteArray> lines = status.readAll().split('\n');
        for (const QByteArray &line : lines) {
            if (line.startsWith(field + ':'))
                return QString::fromLatin1(line.mid(field.size() + 1)).simplified();
        }
    }
    return {};
}

void viewTrial(const QString &base, bool sandbox)
{
    const bool ok = open(base + QStringLiteral("/plain"));
    info("loaded", QStringLiteral("%1, title %2").arg(ok).arg(js(QStringLiteral("document.title"))));
    const QString pids = webProcess("NSpid");
    const bool on = pids.contains(QLatin1Char(' '));
    report("sandbox", !pids.isEmpty() && on == sandbox && (on || qEnvironmentVariableIsSet("TRIAL_SANDBOX")),
           QStringLiteral("%1, web process pids '%2', seccomp %3").arg(on ? QStringLiteral("on") : QStringLiteral("off"), pids, webProcess("Seccomp")));

    expectColors("view", {{"page", {500, 350}, pageColor}, {"left of it", {25, 250}, sceneColor}, {"below it", {300, 440}, sceneColor}});
    const auto metrics = [] { return js(QStringLiteral("[innerWidth, innerHeight, devicePixelRatio].join()")); };
    report("size", metrics().startsWith(QStringLiteral("500,300,")), metrics());

    js(QStringLiteral("document.body.style.background = '#c800c8'; 1"));
    expectColors("repaint", {{"page", {500, 350}, QColor(0xc8, 0x00, 0xc8)}});
    js(QStringLiteral("document.body.style.background = '#00c800'; 1"));

    place(movedPlace);
    expectColors("move", {{"page", {480, 330}, pageColor}, {"old corner", {60, 110}, sceneColor}, {"old edge", {530, 380}, sceneColor}});
    waitFor([&] { return metrics().startsWith(QStringLiteral("400,200,")); }, 3000);
    report("resize", metrics().startsWith(QStringLiteral("400,200,")), metrics());

    XUnmapWindow(display, box);
    XFlush(display);
    expectColors("hide", {{"place of the page", {480, 330}, sceneColor}});
    XMapWindow(display, box);
    place(itemPlace);
    expectColors("show", {{"page", {500, 350}, pageColor}});
}

void bridgeTrial(const QString &base)
{
    const QJsonObject fromPage = messageOf(QStringLiteral("page"));
    report("bridge", fromPage.value(QStringLiteral("text")).toString() == QStringLiteral("from the page")
               && fromPage.value(QStringLiteral("origin")).toString() == base
               && fromPage.value(QStringLiteral("top")).toBool(), compact(fromPage));
    const QString seen = js(QStringLiteral("seen()"));
    report("bridge-hidden", seen == QStringLiteral("undefined,undefined,undefined undefined,undefined,undefined"), seen);
    info("page-notices-inspector", js(QStringLiteral("inspected()")));
    info("html-at-start", QStringLiteral("isolated world %1, page world %2").arg(messageOf(QStringLiteral("start")).value(QStringLiteral("text")).toString(),
                                                                                js(QStringLiteral("window.__userScript"))));
    const QString marker = js(QStringLiteral("window.__isolated"), World);
    js(QStringLiteral("document.dispatchEvent(new CustomEvent('__push__', { detail: 'hello' })); 1"), World);
    const QString pushed = js(QStringLiteral("window.pushed"));
    report("run-in-world", marker == QStringLiteral("1") && pushed == QStringLiteral("hello"), QStringLiteral("marker %1, page got %2").arg(marker, pushed));

    messages.clear();
    open(base + QStringLiteral("/csp"));
    waitFor([] { return !messages.isEmpty(); }, 3000);
    const QJsonObject strict = messageOf(QStringLiteral("start"));
    report("bridge-strict-csp", strict.value(QStringLiteral("origin")).toString() == base, compact(strict));

    messages.clear();
    open(base + QStringLiteral("/frames"));
    waitFor([] { return js(QStringLiteral("notes.length")) == QStringLiteral("2"); }, 5000);
    settle(500);
    QStringList worlds;
    for (const QJsonObject &message : std::as_const(messages))
        worlds << message.value(QStringLiteral("origin")).toString() + (message.value(QStringLiteral("top")).toBool() ? QStringLiteral(" top") : QStringLiteral(" frame"));
    info("isolated-world-in-frames", worlds.join(QStringLiteral(", ")));
    const QString notes = js(QStringLiteral("notes.sort().join(', ')"));
    report("user-script-in-frames", notes.count(QStringLiteral("=string")) == 2, notes);
}

// The page is a child of the Qt window, and X says so when the focus goes there.
// The application has to stay active, so Qt does not learn about that move.
class StayActive : public QAbstractNativeEventFilter
{
public:
    bool nativeEventFilter(const QByteArray &, void *message, qintptr *) override
    {
        const auto *event = static_cast<xcb_focus_out_event_t *>(message);
        return (event->response_type & 0x7f) == XCB_FOCUS_OUT && event->event == view->winId()
            && event->detail == XCB_NOTIFY_DETAIL_INFERIOR;
    }
};

void activeTrial()
{
    static StayActive filter;
    qApp->installNativeEventFilter(&filter);
    pointer({110, 135}, true);
    settle(500);
    const auto state = [] {
        return QStringLiteral("page %1, window %2, application %3").arg(js(QStringLiteral("document.hasFocus()")))
            .arg(view->isActive()).arg(int(QGuiApplication::applicationState()));
    };
    const QString inPage = state();
    Window other = XCreateSimpleWindow(display, DefaultRootWindow(display), 900, 600, 100, 100, 0, 0, 0);
    XMapWindow(display, other);
    XSync(display, False);
    settle(500);
    XSetInputFocus(display, other, RevertToParent, CurrentTime);
    XSync(display, False);
    settle(500);
    const QString elsewhere = state();
    XDestroyWindow(display, other);
    XSync(display, False);
    settle(500);
    qApp->removeNativeEventFilter(&filter);
    report("stays-active", inPage == QStringLiteral("page true, window 1, application 4") && elsewhere == QStringLiteral("page false, window 0, application 2"),
           QStringLiteral("focus in the page: %1; in another program: %2").arg(inPage, elsewhere));
}

void focusTrial(const QString &base)
{
    open(base + QStringLiteral("/plain"));
    auto *field = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("field"));
    const auto typed = [] { return js(QStringLiteral("document.getElementById('i').value")); };
    const auto hasFocus = [] { return js(QStringLiteral("document.hasFocus()")); };

    pointer({110, 135}, true);
    info("page-focus-untouched", QStringLiteral("document.hasFocus() %1").arg(hasFocus()));

    // Each side takes the X focus when it is clicked. X gives a key to the window
    // under the pointer when that window is inside the focused one, so GTK's window
    // asks for keys only while the page has the focus.
    static const auto wantKeys = [](bool on) {
        GdkWindow *window = gtk_widget_get_window(top);
        const int keys = GDK_KEY_PRESS_MASK | GDK_KEY_RELEASE_MASK;
        const int events = gdk_window_get_events(window);
        gdk_window_set_events(window, GdkEventMask(on ? events | keys : events & ~keys));
    };
    g_signal_connect(web, "button-press-event", G_CALLBACK(+[](GtkWidget *widget, GdkEvent *, gpointer) -> gboolean {
        wantKeys(true);
        XSetInputFocus(display, box, RevertToParent, CurrentTime);
        gtk_widget_grab_focus(widget);
        return FALSE;
    }), nullptr);
    PressFilter filter;
    filter.onPress = [] {
        wantKeys(false);
        XSetInputFocus(display, view->winId(), RevertToParent, CurrentTime);
        XFlush(display);
    };
    view->installEventFilter(&filter);

    pointer({110, 135}, true);
    pointer({600, 450}, false);
    type(QStringLiteral("hello"));
    report("type-page", typed() == QStringLiteral("hello"), typed());
    const QString pageFocus = hasFocus();
    screenshot("type-page");
    report("page-focus", pageFocus == QStringLiteral("true"), QStringLiteral("document.hasFocus() %1, Qt window active %2, application state %3")
        .arg(pageFocus).arg(view->isActive()).arg(int(QGuiApplication::applicationState())));

    pointer({60, 35}, true);
    pointer({300, 300}, false);
    type(QStringLiteral("qt"));
    report("type-scene", field->property("text").toString() == QStringLiteral("qt") && typed() == QStringLiteral("hello"),
           QStringLiteral("scene '%1', page '%2'").arg(field->property("text").toString(), typed()));
    report("scene-focus", hasFocus() == QStringLiteral("false"), QStringLiteral("document.hasFocus() %1, Qt window active %2").arg(hasFocus()).arg(view->isActive()));
    activeTrial();
}

void baseUrlTrial()
{
    const QByteArray html = "<!doctype html><title>base</title><p>hello<!--" + QByteArray(3 * 1024 * 1024, 'x') + "-->";
    messages.clear();
    const bool ok = go([&] { webkit_web_view_load_html(web, html.constData(), "https://example.com/dir/page.html"); });
    const QString seen = js(QStringLiteral("(() => { try { localStorage.k = 'v'; return [location.origin, document.title, localStorage.k, "
                                           "new URL('a.png', document.baseURI).href].join(' '); } catch (e) { return String(e); } })()"));
    report("base-url", ok && seen == QStringLiteral("https://example.com base v https://example.com/dir/a.png"), seen + QStringLiteral("; 3 MB"));
    const QJsonObject start = messageOf(QStringLiteral("start"));
    report("base-url-bridge", start.value(QStringLiteral("origin")).toString() == QStringLiteral("https://example.com"), compact(start));
}

void fileTrials(const QString &base)
{
    open(base + QStringLiteral("/plain"));
    open(base + QStringLiteral("/brown.pdf"));
    expectColors("pdf", {{"the sheet", {300, 280}, QColor(0x66, 0x33, 0x00)}, {"left of the view", {25, 250}, sceneColor}});

    GrantedFolder folder;
    const auto widths = [&] {
        open(folder.page.toString());
        return js(QLatin1String(GrantedFolder::widths));
    };
    const QString unguarded = widths();
    const QByteArray rules = R"([{"trigger":{"url-filter":"^file://"},"action":{"type":"block"}},
        {"trigger":{"url-filter":"^)" + QUrl::fromLocalFile(folder.path).toEncoded() + R"("},"action":{"type":"ignore-previous-rules"}}])";
    static bool stored = false;
    WebKitUserContentFilterStore *store = webkit_user_content_filter_store_new((folder.dir.path() + QStringLiteral("/rules")).toUtf8().constData());
    GBytes *bytes = g_bytes_new(rules.constData(), rules.size());
    webkit_user_content_filter_store_save(store, "grant", bytes, nullptr, +[](GObject *source, GAsyncResult *result, gpointer) {
        GError *error = nullptr;
        WebKitUserContentFilter *filter = webkit_user_content_filter_store_save_finish(WEBKIT_USER_CONTENT_FILTER_STORE(source), result, &error);
        if (filter)
            webkit_user_content_manager_add_filter(webkit_web_view_get_user_content_manager(web), filter);
        else
            info("filter-problem", QString::fromUtf8(error->message));
        stored = true;
    }, nullptr);
    waitFor([] { return stored; });
    const QString guarded = widths();
    report("read-grant", guarded == QStringLiteral("4,0"), QStringLiteral("widths inside and outside: '%1' without a guard, '%2' with it").arg(unguarded, guarded));
    webkit_user_content_manager_remove_all_filters(webkit_web_view_get_user_content_manager(web));
}

void clipTrial(const QString &base)
{
    open(base + QStringLiteral("/video"));
    const QString kind = js(QStringLiteral("document.createElement('video').canPlayType('video/mp4; codecs=\"avc1.42E01E, mp4a.40.2\"')"));
    js(QStringLiteral("document.getElementById('v').play(); 1"));
    const auto state = [] {
        return js(QStringLiteral("(v => [v.currentTime.toFixed(2), v.ended, v.error && v.error.code, v.videoWidth, v.webkitDecodedFrameCount > 0, "
                                 "v.webkitAudioDecodedByteCount > 0].join(' '))(document.getElementById('v'))"));
    };
    waitFor([&] { return state().split(QLatin1Char(' ')).value(1) == QStringLiteral("true"); }, 20000);
    const QString end = state();
    report("clip", end.startsWith(QStringLiteral("6.0")) && end.contains(QStringLiteral(" 160 ")),
           QStringLiteral("canPlayType '%1'; time, ended, error, width, video decoded, audio decoded: %2").arg(kind, end));
}

void extras(const QString &base)
{
    const double ratio = view->devicePixelRatio();
    webkit_web_view_set_zoom_level(web, 1.5 * ratio);
    open(base + QStringLiteral("/plain"));
    const int width = js(QStringLiteral("innerWidth")).toInt();
    report("zoom-stays", width > 320 && width < 340, QStringLiteral("level %1, innerWidth %2").arg(webkit_web_view_get_zoom_level(web)).arg(width));
    webkit_web_view_set_zoom_level(web, ratio);
}

} // namespace

int main(int argc, char **argv)
{
    gdk_set_allowed_backends("x11");
    gtk_init(nullptr, nullptr);
    QGuiApplication app(argc, argv);
    const QString base = app.arguments().value(1);
    outDir = app.arguments().value(2);

    QQuickView window;
    view = &window;
    window.setSource(QUrl::fromLocalFile(QStringLiteral(SCENE)));
    window.setPosition(8, 32);
    window.show();
    waitFor([&] { return window.isExposed(); });
    settle(500);
    info("screen", QStringLiteral("%1x%2, ratio %3").arg(window.screen()->size().width()).arg(window.screen()->size().height()).arg(window.devicePixelRatio()));
    info("versions", QStringLiteral("WebKitGTK %1.%2.%3, GTK %4.%5, Qt %6, event loop %7")
        .arg(webkit_get_major_version()).arg(webkit_get_minor_version()).arg(webkit_get_micro_version())
        .arg(gtk_get_major_version()).arg(gtk_get_minor_version()).arg(QLatin1String(qVersion()),
             QLatin1String(QAbstractEventDispatcher::instance()->metaObject()->className())));

    // TRIAL_SANDBOX is "off", "if-allowed", or not set: then the sandbox has to be on.
    const bool sandbox = sandboxAllowed() && qgetenv("TRIAL_SANDBOX") != "off";
    createWebView(sandbox);
    if (qEnvironmentVariableIsSet("WAYLAND_DISPLAY"))
        grabView = grabQtWindow; // XWayland leaves the whole screen black
    viewTrial(base, sandbox);
    bridgeTrial(base);
    focusTrial(base);
    baseUrlTrial();
    clipTrial(base);
    fileTrials(base);
    extras(base);

    if (qgetenv("TRIAL_CLOSE") == "window-first") {
        window.destroy();
        settle(1000);
        info("closed", QStringLiteral("window first, the program lives"));
        gtk_widget_destroy(top);
        settle(500);
        info("closed", QStringLiteral("then GTK, the program lives"));
    } else {
        gtk_widget_destroy(top);
        settle(500);
        info("closed", QStringLiteral("GTK first, then the window"));
    }
    return failures;
}
