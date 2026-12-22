#pragma once
// How WebKitGTK turns the text of a file URL (already parsed by the engine) into a path:
// URL::fileSystemPath() decodes every valid %XX and copies the rest, String::fromUTF8 gives a null
// string for bytes that are no UTF-8, utf8().data() ends at NUL, g_file_new_for_path removes ".." as text.
#include <QByteArray>
#include <QFile>
#include <QList>
#include <QString>
#include <QUtf8StringView>
#include <climits>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

inline int hexOf(char c) { return (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1; }

inline QByteArray percentDecoded(const QByteArray &in)
{
    QByteArray out;
    for (int i = 0; i < in.size();) {
        if (in[i] == '%' && i + 2 < in.size() && hexOf(in[i + 1]) >= 0 && hexOf(in[i + 2]) >= 0) { out += char(hexOf(in[i + 1]) * 16 + hexOf(in[i + 2])); i += 3; }
        else out += in[i++];
    }
    return out;
}
// Path of a canonical file URL: without scheme, host, query, fragment.
inline QByteArray pathOfHref(const QByteArray &href)
{
    if (!href.startsWith("file://")) return {};
    QByteArray rest = href.mid(7);
    for (char c : {'#', '?'}) { const int at = rest.indexOf(c); if (at >= 0) rest.truncate(at); }
    const int slash = rest.indexOf('/');
    return slash < 0 ? QByteArray() : rest.mid(slash);
}
inline QByteArray glibCanonical(const QByteArray &p)
{
    QList<QByteArray> out;
    for (const QByteArray &part : p.split('/')) {
        if (part.isEmpty() || part == ".") continue;
        if (part == "..") { if (!out.isEmpty()) out.removeLast(); continue; }
        out << part;
    }
    return "/" + out.join('/');
}
// Empty when the engine opens nothing.
inline QByteArray webkitGtkPath(const QByteArray &href)
{
    QByteArray decoded = percentDecoded(pathOfHref(href));
    if (!QUtf8StringView(decoded).isValidUtf8()) return {};
    const int nul = decoded.indexOf(char(0));
    if (nul >= 0) decoded.truncate(nul);
    if (decoded.isEmpty()) return {};
    return glibCanonical(decoded);
}
// Where the kernel ends up for a path, links followed; the missing tail is kept.
inline QByteArray reallyAt(QByteArray path)
{
    QByteArray rest;
    char buffer[PATH_MAX];
    while (!realpath(path.constData(), buffer)) {
        const int slash = path.lastIndexOf('/');
        if (slash <= 0) return path + rest;
        rest.prepend(path.mid(slash));
        path.truncate(slash);
    }
    QByteArray real(buffer);
    return real == "/" ? (rest.isEmpty() ? real : rest) : real + rest;
}
inline QByteArray contentOf(const QByteArray &path)
{
    const int fd = path.isEmpty() ? -1 : ::open(path.constData(), O_RDONLY);
    if (fd < 0) return {};
    char buffer[256];
    const ssize_t n = ::read(fd, buffer, sizeof buffer);
    ::close(fd);
    return n > 0 ? QByteArray(buffer, int(n)) : QByteArray();
}
