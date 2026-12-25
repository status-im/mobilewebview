#include "origin_utils.h"
#include <QUrl>
#include <QStringList>
#include <QRegularExpression>

static bool isBlob(const QUrl &url)
{
    return url.scheme() == QLatin1String("blob");
}

// A page at "blob:https://example.com/<id>" has the origin of the page that made it.
static QUrl originPage(const QUrl &url)
{
    return isBlob(url) ? QUrl(url.path(QUrl::FullyEncoded)) : url;
}

// The scheme, the host and the port, unless it is the default one of the scheme.
static QUrl originUrl(const QUrl &page)
{
    QUrl origin = page.adjusted(QUrl::RemoveUserInfo | QUrl::RemovePath | QUrl::RemoveQuery
                                | QUrl::RemoveFragment);
    const QString scheme = page.scheme();
    const int port = page.port();
    if ((port == 443 && scheme == QLatin1String("https"))
        || (port == 80 && scheme == QLatin1String("http"))) {
        origin.setPort(-1);
    }
    return origin;
}

QString extractOrigin(const QUrl &url)
{
    const QUrl page = originPage(url);
    if (!page.isValid() || page.scheme().isEmpty() || page.host().isEmpty()) {
        return QString();
    }
    return originUrl(page).toString();
}

QString locationOrigin(const QUrl &url)
{
    const QUrl page = originPage(url);
    const QString scheme = page.scheme();
    if (scheme.isEmpty()) {
        // "blob:null/<id>" was made by a page without an origin.
        return isBlob(url) ? QStringLiteral("null") : QString();
    }
    if (scheme != QLatin1String("https") && scheme != QLatin1String("http")) {
        return scheme + QStringLiteral("://");
    }
    return originUrl(page).toString(QUrl::FullyEncoded);
}

QStringList originSpellings(const QString &entry)
{
    const QUrl url(entry);
    const QString origin = extractOrigin(url);
    if (origin.isEmpty()) {
        return {entry.toLower()};
    }
    QStringList spellings{origin, locationOrigin(url)};
    spellings.removeDuplicates();
    return spellings;
}

bool isOriginAllowed(const QString &origin, const QStringList &allowedOrigins)
{
    // If no allowlist is set, reject all
    if (allowedOrigins.isEmpty()) {
        return false;
    }
    
    // Empty origin is never allowed
    if (origin.isEmpty()) {
        return false;
    }
    
    // Check for exact match first (including "*" wildcard)
    if (allowedOrigins.contains(origin) || allowedOrigins.contains(QLatin1String("*"))) {
        return true;
    }
    
    // Check for wildcard patterns (e.g., "*.example.com" or "*://example.com")
    for (const QString &pattern : allowedOrigins) {
        if (pattern.contains(QLatin1Char('*'))) {
            // Convert wildcard pattern to regex
            QString regexPattern = QRegularExpression::escape(pattern);
            regexPattern.replace(QStringLiteral("\\*"), QStringLiteral(".*"));
            regexPattern = QLatin1String("^") + regexPattern + QLatin1String("$");
            
            QRegularExpression regex(regexPattern, QRegularExpression::CaseInsensitiveOption);
            if (regex.match(origin).hasMatch()) {
                return true;
            }
        }
    }
    
    return false;
}
