#include "unavailablebackend.h"

#include "MobileWebView/mobilewebviewbackend.h"
#include "common/mobilewebviewbackend_p.h"

#include <QImage>
#include <QMetaObject>

namespace {

// Stands in on a system without an engine: pages never load, and whatever a
// host waits for is answered with a failure.
class UnavailableBackendPrivate final : public MobileWebViewBackendPrivate
{
public:
    explicit UnavailableBackendPrivate(MobileWebViewBackend *q)
        : MobileWebViewBackendPrivate(q)
    {
        qWarning("MobileWebViewBackend: no web engine on this system, pages will not load");
    }

    bool initNativeView() override { return false; }
    void destroyNativeView() override {}
    void setupNativeViewImpl() override {}
    void loadUrlImpl(const QUrl &) override {}
    void loadHtmlImpl(const QString &, const QUrl &) override {}
    void goBackImpl() override {}
    void goForwardImpl() override {}
    void goBackOrForwardImpl(int) override {}
    void reloadImpl() override {}
    void reloadAndBypassCacheImpl() override {}
    void stopImpl() override {}
    void clearHistoryImpl() override {}
    void updateNativeGeometry(const QRectF &) override {}
    void updateNativeVisibility(bool) override {}

    void evaluateJavaScript(const QString &) override
    {
        QMetaObject::invokeMethod(q_ptr, [q = q_ptr]() {
            emit q->javaScriptResult(QVariant(), QStringLiteral("No web engine on this system"));
        }, Qt::QueuedConnection);
    }

    void captureSnapshotImpl(quint64 requestId) override
    {
        QMetaObject::invokeMethod(q_ptr, [this, requestId]() {
            notifySnapshotReady(requestId, QImage());
        }, Qt::QueuedConnection);
    }
};

} // namespace

MobileWebViewBackendPrivate *createUnavailableBackend(MobileWebViewBackend *q)
{
    return new UnavailableBackendPrivate(q);
}
