#include "samplefiles.h"

#include <QDir>
#include <QFile>
#include <QStandardPaths>

SampleFiles::SampleFiles(QObject *parent)
    : QObject(parent)
    // WebKit may always read the temporary files of the system and what is beside the program.
    , m_directory(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/local-files"))
{
    QDir().mkpath(m_directory);
    for (const char *source : {"web/local/page.html", "web/local/sibling.js", "web/site/page.pdf", "web/site/notes.txt"}) {
        const QString resource = QStringLiteral(":/MobileWebViewTest/") + QLatin1String(source);
        const QString copy = m_directory + resource.mid(resource.lastIndexOf(QLatin1Char('/')));
        QFile::remove(copy);
        if (!QFile::copy(resource, copy)
            || !QFile::setPermissions(copy, QFile::ReadOwner | QFile::WriteOwner))
            qWarning("SampleFiles: cannot write %s", qPrintable(copy));
    }
}

QUrl SampleFiles::url(const QString &name) const
{
    return QUrl::fromLocalFile(m_directory + QLatin1Char('/') + name);
}
