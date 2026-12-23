#include "MobileWebView/mobilewebviewcapabilities.h"

// The static accessors live in the platform sources next to the engine they
// describe (src/<platform>/mobilewebviewcapabilities_<platform>). Only the
// QObject shell is common: it carries the moc metadata that lets QML register
// this as a singleton, and holds no state of its own.
MobileWebViewCapabilities::MobileWebViewCapabilities(QObject *parent)
    : QObject(parent)
{
}
