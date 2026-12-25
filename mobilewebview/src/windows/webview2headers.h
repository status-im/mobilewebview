#pragma once

// Goes before every Qt header: Qt defines __has_attribute, and the headers of
// WebView2 then use attributes that MSVC does not know.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <shlwapi.h>
#include <wrl.h>

#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>
