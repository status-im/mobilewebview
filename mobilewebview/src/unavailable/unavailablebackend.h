#pragma once

class MobileWebViewBackend;
class MobileWebViewBackendPrivate;

/// The backend for a machine without a web engine.
MobileWebViewBackendPrivate *createUnavailableBackend(MobileWebViewBackend *q);
