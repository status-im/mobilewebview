#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

#include "MobileWebView/mobilewebviewglobal.h"

/// Process-wide capability answers for this Backend.
///
/// What a Backend can do is a fact about the Backend — the engine it wraps and
/// the OS it runs on — not about any one Web View. Answering it needs no
/// instance, so a host must not have to construct one (or reach for a platform
/// check of its own) to find out. Every accessor here is static; the QObject
/// exists only so QML can read the same answers through a singleton.
///
/// The instance properties on MobileWebViewBackend keep working and stay the
/// convenient form inside a view; they delegate here rather than repeat a
/// version check, so there is exactly one answer per capability.
class MOBILEWEBVIEW_EXPORT MobileWebViewCapabilities : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool findSupported READ findSupported CONSTANT)
    Q_PROPERTY(bool hasNativeFindPanel READ hasNativeFindPanel CONSTANT)
    Q_PROPERTY(bool clearSiteDataSupported READ clearSiteDataSupported CONSTANT)
    Q_PROPERTY(bool inPageMediaPlaybackSupported READ inPageMediaPlaybackSupported CONSTANT)
    Q_PROPERTY(bool pdfViewerSupported READ pdfViewerSupported CONSTANT)
    Q_PROPERTY(bool playingAudioSupported READ playingAudioSupported CONSTANT)
    Q_PROPERTY(bool stateRestoreSupported READ stateRestoreSupported CONSTANT)
    Q_PROPERTY(bool terminateRendererSupported READ terminateRendererSupported CONSTANT)

public:
    explicit MobileWebViewCapabilities(QObject *parent = nullptr);

    /// Is there an engine on this machine that can show a page? Answering "no"
    /// means a MobileWebViewBackend stays blank and every other answer here is
    /// "no" too, so the host should browse with something else.
    static bool isAvailable();

    /// Can the engine search the loaded page for text (findText/stopFind)?
    static bool isFindSupported();

    /// Does the engine bring its own find UI? Answering "no" means the host
    /// must draw a find panel of its own to drive findText(). No instance twin:
    /// "has" already reads as a predicate, so the property reads this directly.
    static bool hasNativeFindPanel();

    /// Can the engine wipe every website data type for a single origin?
    /// Answering "no" leaves only the coarse profile-wide clears.
    static bool isClearSiteDataSupported();

    /// Can the engine decode and play audio/video inside a loaded page?
    /// Answering "no" means an in-page player would come up dead, so a host
    /// should hand the file to the OS instead.
    static bool isInPageMediaPlaybackSupported();

    /// Does a PDF handed to loadFileUrl() render inside the view? Answering
    /// "no" means the host should hand PDFs to the OS instead.
    static bool isPdfViewerSupported();
    /// Does MobileWebViewBackend::playingAudio follow the page?
    static bool isPlayingAudioSupported();

    /// Do saveState()/restoreState() hand back/forward history over?
    static bool isStateRestoreSupported();

    /// Can terminateRenderer() end a renderer process?
    static bool isTerminateRendererSupported();

    bool available() const { return isAvailable(); }
    bool findSupported() const { return isFindSupported(); }
    bool playingAudioSupported() const { return isPlayingAudioSupported(); }
    bool stateRestoreSupported() const { return isStateRestoreSupported(); }
    bool terminateRendererSupported() const { return isTerminateRendererSupported(); }
    bool clearSiteDataSupported() const { return isClearSiteDataSupported(); }
    bool inPageMediaPlaybackSupported() const { return isInPageMediaPlaybackSupported(); }
    bool pdfViewerSupported() const { return isPdfViewerSupported(); }
};
