#include "openedfileintake_p.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QUuid>

namespace OpenedFilePlatform {

QVariantMap describe(const QString &url)
{
    const QFileInfo info(QUrl(url).toLocalFile());
    return {
        {QStringLiteral("ok"), true},
        {QStringLiteral("path"), info.filePath()},
        {QStringLiteral("exists"), info.exists()},
        {QStringLiteral("size"), info.size()},
    };
}

QVariantMap read(const QString &url)
{
    QElapsedTimer timer;
    timer.start();
    QVariantMap out;
    QFile file(QUrl(url).toLocalFile());
    if (file.open(QIODevice::ReadOnly)) {
        const QByteArray head = file.read(8);
        out.insert(QStringLiteral("head"), QString::fromLatin1(head.toHex()));
        out.insert(QStringLiteral("size"), file.size());
        out.insert(QStringLiteral("seekable"), file.seek(file.size() / 2));
        out.insert(QStringLiteral("ok"), !head.isEmpty());
    } else {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("error"), file.errorString());
    }
    out.insert(QStringLiteral("ms"), timer.elapsed());
    return out;
}

QVariantMap startAccess(const QString &, bool)
{
    return {{QStringLiteral("supported"), false}};
}

QVariantMap copyToCache(const QString &url)
{
    QElapsedTimer timer;
    timer.start();
    QVariantMap out;
    const QString source = QUrl(url).toLocalFile();
    const QString dir = QDir::tempPath() + QStringLiteral("/opened/")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString destination = dir + QLatin1Char('/') + QFileInfo(source).fileName();
    QFile file(source);
    const bool copied = QDir().mkpath(dir) && file.copy(destination);
    out.insert(QStringLiteral("ok"), copied);
    if (copied) {
        out.insert(QStringLiteral("url"),
                   QUrl::fromLocalFile(destination).toString(QUrl::FullyEncoded));
        out.insert(QStringLiteral("bytes"), QFileInfo(destination).size());
    } else {
        out.insert(QStringLiteral("error"), file.errorString());
    }
    out.insert(QStringLiteral("ms"), timer.elapsed());
    return out;
}

QVariantMap pdfPages(const QString &)
{
    return {{QStringLiteral("supported"), false}};
}

QVariantList inboxFiles()
{
    return {};
}

QVariantList nativeContexts()
{
    return {};
}

QString drainIntents()
{
    return QStringLiteral("[]");
}

void setNativeReceiver(std::function<void(const QString &)>)
{
}

} // namespace OpenedFilePlatform
