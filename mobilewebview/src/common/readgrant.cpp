#include "readgrant.h"

#include <QDir>
#include <QFileInfo>

namespace {

// The path with symlinks resolved as far as it exists (/var and /private/var
// are one directory on Darwin); the part that does not exist yet is only cleaned.
QString resolvedPath(const QString &path)
{
    QString existing = QDir::cleanPath(path);
    QString rest;
    while (!QFileInfo::exists(existing)) {
        const qsizetype slash = existing.lastIndexOf(QLatin1Char('/'));
        if (slash <= 0) {
            return QDir::cleanPath(path);
        }
        rest.prepend(existing.mid(slash));
        existing.truncate(slash);
    }
    const QString canonical = QFileInfo(existing).canonicalFilePath();
    return canonical.isEmpty() ? QDir::cleanPath(path) : canonical + rest;
}

} // namespace

bool ReadGrant::namesFile(const QUrl &url)
{
    return url.isLocalFile();
}

bool ReadGrant::covers(const QUrl &grantUrl, const QUrl &fileUrl)
{
    const QString root = resolvedPath(grantUrl.toLocalFile());
    const QString file = resolvedPath(fileUrl.toLocalFile());
    return file == root
        || file.startsWith(root.endsWith(QLatin1Char('/')) ? root : root + QLatin1Char('/'));
}
