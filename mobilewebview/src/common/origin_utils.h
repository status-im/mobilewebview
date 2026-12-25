#pragma once

#include <QString>
#include <QStringList>
#include <QUrl>

// Shared origin utility functions for WebView implementations
// These functions are identical across Android and Darwin platforms

// Extracts the origin string from a QUrl (format: "protocol://host" or "protocol://host:port")
QString extractOrigin(const QUrl &url);

// location.origin of a web page at this URL, as the page itself reads it; for a blob: URL that
// is the origin of the page that made it. A page outside the web goes by its scheme, "file://":
// engines disagree on the origin of such pages.
QString locationOrigin(const QUrl &url);

// An entry of a host's origin list in the spellings a page may be reported in:
// "https://Example.com/" is "https://example.com". A pattern only loses its capitals.
QStringList originSpellings(const QString &entry);

// Checks if an origin is in the allowed origins list (supports exact matches and wildcard patterns like "*.example.com", "*")
bool isOriginAllowed(const QString &origin, const QStringList &allowedOrigins);
