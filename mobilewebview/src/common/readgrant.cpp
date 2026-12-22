#include "readgrant.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>

#ifdef Q_OS_WIN
#include <qt_windows.h>

#include <string>
#endif

namespace {

#ifdef Q_OS_WIN

const wchar_t *wide(const QString &text)
{
    return reinterpret_cast<const wchar_t *>(text.utf16());
}

// The text of a function that fills a buffer, or tells the size when it is too small.
template <typename Fill>
QString filledBy(Fill fill)
{
    std::wstring buffer(fill(nullptr, 0), L'\0');
    if (!buffer.empty())
        buffer.resize(fill(buffer.data(), DWORD(buffer.size())));
    return QString::fromStdWString(buffer);
}

// "C:" or "\\server\share"; empty for a device or a path relative to something.
QString volumeOf(const QString &path)
{
    static const QRegularExpression volume(
        QStringLiteral(R"(^(?:[A-Za-z]:(?=\\)|\\\\[^\\?.][^\\]*\\[^\\]+))"));
    return volume.match(path).captured();
}

// The path the system would open: it drops trailing dots and spaces and turns
// names like COM1 into devices. Empty when that is no file on a drive or a share.
QString fullPath(const QString &path)
{
    const QString named = QDir::toNativeSeparators(path);
    if (volumeOf(named).isEmpty())
        return {};
    QString full = filledBy([&named](wchar_t *buffer, DWORD size) {
        return GetFullPathNameW(wide(named), size, buffer, nullptr);
    });

    const QString volume = volumeOf(full);
    while (full.size() > volume.size() + 1 && full.endsWith(QLatin1Char('\\')))
        full.chop(1);
    // Any colon but the drive's names a stream inside a file, and a shortcut
    // makes Chromium open whatever it points to.
    if (volume.isEmpty() || full.indexOf(QLatin1Char(':'), 2) >= 0)
        return {};
    return full.replace(0, volume.size(), volume.toLower());
}

// The file system's own name of an open file: links, short names and letter case
// are resolved. It starts with the device, so a drive needs no letter.
QString nameOf(HANDLE file)
{
    const auto nameAs = [file](DWORD form) {
        return filledBy([file, form](wchar_t *buffer, DWORD size) {
            return GetFinalPathNameByHandleW(file, buffer, size, form | VOLUME_NAME_NT);
        });
    };
    QString name = nameAs(FILE_NAME_NORMALIZED);
    // On a share this fails when the user may not open one of the directories above.
    while (name.endsWith(QLatin1Char('\\')))
        name.chop(1);
    return name;
}

// The path with links resolved as far as it exists. Empty when the system does
// not let us look, or for a link to nowhere: its target may appear later.
QString resolvedPath(const QString &path)
{
    const qsizetype volumeSize = volumeOf(path).size();
    QString existing = path;
    QString rest;
    while (true) {
        // The prefix lifts the limit on the length and stops further rewriting.
        QString opened = existing.startsWith(QLatin1String("\\\\"))
            ? QLatin1String("\\\\?\\UNC") + existing.mid(1)
            : QLatin1String("\\\\?\\") + existing;
        if (existing.size() == volumeSize)
            opened += QLatin1Char('\\');
        const HANDLE file = CreateFileW(wide(opened), 0,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
            const QString name = nameOf(file);
            CloseHandle(file);
            return name.isEmpty() ? QString() : name + rest;
        }

        const DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND)
            return {};
        // A link to nowhere cannot be opened, but has attributes of its own.
        if (existing.size() == volumeSize)
            return {};
        const qsizetype slash = existing.lastIndexOf(QLatin1Char('\\'));
        rest.prepend(existing.mid(slash));
        existing.truncate(slash);
    }
}

#else

QString volumeOf(const QString &)
{
    return {};
}

// QUrl puts the name of a server in front of the path, an engine drops it: they
// would mean different files.
QString fullPath(const QString &path)
{
    const bool local = path.startsWith(QLatin1Char('/')) && !path.startsWith(QLatin1String("//"));
    return local ? QDir::cleanPath(path) : QString();
}

// The path with symlinks resolved as far as it exists (/var and /private/var
// are one directory on Darwin). Empty when the system does not let us look, or
// for a link to nowhere: its target may appear later.
QString resolvedPath(const QString &path)
{
    QString existing = path;
    QString rest;
    while (!QFileInfo::exists(existing)) {
        if (QFileInfo(existing).isSymLink()) {
            return {};
        }
        const qsizetype slash = existing.lastIndexOf(QLatin1Char('/'));
        if (slash <= 0) {
            return path;
        }
        rest.prepend(existing.mid(slash));
        existing.truncate(slash);
    }
    const QString canonical = QFileInfo(existing).canonicalFilePath();
    return canonical.isEmpty() ? QString() : canonical + rest;
}

#endif

// "localhost" in a file URL is this machine.
QUrl withoutLocalhost(const QString &text)
{
    QUrl url(text);
    if (url.host() == QLatin1String("localhost"))
        url.setHost(QString());
    return url;
}

// The path an engine would open for the URL; empty when it names no file.
QString localPath(const QString &text)
{
    // What QUrl reads unlike an engine: a "%" that starts no code, a backslash,
    // a line break, a space at the end.
    static const QRegularExpression broken(
        QStringLiteral("%(?![0-9A-Fa-f]{2})|[\\x00-\\x1f\\\\]| $"));
    const QUrl url = withoutLocalhost(text);
    // On Windows QUrl takes webdavs: for a local file too.
    if (text.contains(broken) || !url.isValid() || url.scheme() != QLatin1String("file"))
        return {};
    const QString path = url.toLocalFile();
    // QUrl puts the replacement character for bytes that are no UTF-8.
    if (path.contains(QChar::Null) || path.contains(QChar::ReplacementCharacter))
        return {};
    return fullPath(path);
}

} // namespace

bool ReadGrant::namesFile(const QString &url)
{
    return !localPath(url).isEmpty();
}

QString ReadGrant::directoryOf(const QString &fileUrl)
{
    const QString path = withoutLocalhost(fileUrl).toLocalFile();
    return QUrl::fromLocalFile(QFileInfo(path).absolutePath()).toString(QUrl::FullyEncoded);
}

bool ReadGrant::covers(const QString &grantUrl, const QString &fileUrl)
{
    const QString grantPath = localPath(grantUrl);
    const QString filePath = localPath(fileUrl);
    if (grantPath.isEmpty() || filePath.isEmpty() || volumeOf(grantPath) != volumeOf(filePath))
        return false;
    if (filePath == grantPath)
        return true;

    const QString root = resolvedPath(grantPath);
    const QString file = resolvedPath(filePath);
    const QChar separator = QDir::separator();
    return !root.isEmpty()
        && (file == root || file.startsWith(root.endsWith(separator) ? root : root + separator));
}
