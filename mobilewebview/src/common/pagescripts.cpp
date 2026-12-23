#include "pagescripts.h"

#include "inlinedownloadcodec.h"

#include <QDebug>
#include <QFile>

namespace {

QString readScript(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "MobileWebView: cannot read the script" << path << file.errorString();
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

} // namespace

QList<PageScript> pageScripts(const QString &ns, const QString &invokeKey,
                              const QString &webChannelScriptPath,
                              const QList<UserScriptInfo> &userScripts)
{
    QString page = readScript(QStringLiteral(":/CustomWebView/js/bootstrap_page.js"));
    QString inlineDownloads = readScript(QStringLiteral(":/CustomWebView/js/inline_download_interceptor.js"));
    QString bridge = readScript(QStringLiteral(":/CustomWebView/js/bootstrap_bridge.js"));
    if (page.isEmpty() || inlineDownloads.isEmpty() || bridge.isEmpty())
        return {};
    page.replace(QStringLiteral("%NS%"), ns);
    inlineDownloads.replace(QStringLiteral("%MAX_INLINE_BYTES%"),
                            QString::number(MobileWebView::InlineDownloadCodec::kMaxDecodedBytes));
    bridge.replace(QStringLiteral("%INVOKE_KEY%"), invokeKey);

    QList<PageScript> scripts{{page}, {inlineDownloads}, {bridge, true, true}};
    const auto addFromHost = [&scripts](const QString &path, bool mainFrameOnly) {
        const QString source = readScript(path);
        if (!source.isEmpty())
            scripts.append({source, mainFrameOnly});
    };
    if (!webChannelScriptPath.isEmpty())
        addFromHost(webChannelScriptPath, true);
    for (const UserScriptInfo &script : userScripts)
        addFromHost(script.path, !script.runOnSubFrames);
    return scripts;
}

QString pushMessageScript(const QString &json)
{
    return QStringLiteral("document.dispatchEvent(new CustomEvent('__sq_push__', { detail: '%1' }));")
        .arg(escapeJsonForJs(json));
}

QString pageIconScript()
{
    return QStringLiteral(
        "(function() {"
        "  var icons = document.querySelectorAll(\"link[rel~='icon'],link[rel~='shortcut']\");"
        "  for (var i = icons.length - 1; i >= 0; i--) {"
        "    if (icons[i].href) return icons[i].href;"
        "  }"
        "  return '';"
        "})()");
}
