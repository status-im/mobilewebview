  #pragma once

#include <QList>
#include <QString>
#include <QVariant>
#include <QVariantList>

// UserScriptInfo - Information about a user script to inject
struct UserScriptInfo {
    QString path;
    bool runOnSubFrames;

    UserScriptInfo() : runOnSubFrames(false) {}
    UserScriptInfo(const QString &p, bool subframes = false)
        : path(p), runOnSubFrames(subframes) {}
};

// Normalizes URL-like script paths into QFile-compatible paths.
// Example: qrc:/CustomWebView/js/foo.js -> :/CustomWebView/js/foo.js
QString normalizeScriptPath(const QString &rawPath);

// Extracts script path from a user script variant.
// Supports QString values and QVariantMap with "path" or "sourceUrl".
QString extractUserScriptPath(const QVariant &scriptVariant);

// Parse user scripts from QVariantList to QList<UserScriptInfo>
// Supports QString (path only) or QVariantMap with "path" and "runOnSubFrames" keys
QList<UserScriptInfo> parseUserScripts(const QVariantList &scripts);

// Escape JSON string for embedding in JavaScript single-quoted string.
// Escapes: backslash, single quote, newline, carriage return.
QString escapeJsonForJs(const QString &json);
