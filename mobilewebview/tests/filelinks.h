#pragma once

#include <QDir>
#include <QFile>
#include <QProcess>

/// A link to a directory as the system makes them for a user without special
/// rights: a junction on Windows, a symlink elsewhere.
inline bool linkDirectory(const QString &target, const QString &link)
{
#ifdef Q_OS_WIN
    return QProcess::execute(QStringLiteral("cmd"),
                             {QStringLiteral("/c"), QStringLiteral("mklink"), QStringLiteral("/J"),
                              QDir::toNativeSeparators(link), QDir::toNativeSeparators(target)}) == 0;
#else
    return QFile::link(target, link);
#endif
}
