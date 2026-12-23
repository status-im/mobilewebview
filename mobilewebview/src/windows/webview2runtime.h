#pragma once

#include "webview2headers.h"

#include <QString>

#include <functional>

/// The WebView2 Runtime on this machine, and the environment that all views of
/// the process share. GUI thread only.
namespace WebView2Runtime {

/// Version of the Runtime; empty when there is none or only a too old one.
QString version();

/// Holds the profiles of the views. WEBVIEW2_USER_DATA_FOLDER replaces it.
QString dataFolder();

/// A name for the profile of one private view. What a crash leaves of it on the
/// disk goes with the next start of the engine.
QString newPrivateProfile();

/// Gives the environment, now or when it is created, or null and the reason.
void withEnvironment(std::function<void(HRESULT, ICoreWebView2Environment10 *)> ready);

/// Forgets this environment: after its browser process ended it creates no views.
void dropEnvironment(ICoreWebView2Environment10 *ended);

} // namespace WebView2Runtime
