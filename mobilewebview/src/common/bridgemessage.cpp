#include "bridgemessage.h"

#include "origin_utils.h"

#include <QUrl>

std::optional<BridgeMessage> parseBridgeMessage(QString message)
{
    const qsizetype originEnd = message.indexOf(QLatin1Char('\n'));
    const qsizetype frameEnd = message.indexOf(QLatin1Char('\n'), originEnd + 1);
    if (originEnd < 0 || frameEnd < 0) {
        return std::nullopt;
    }

    const QString frame = message.mid(originEnd + 1, frameEnd - originEnd - 1);
    const bool isMainFrame = frame == QLatin1String("main");
    if (!isMainFrame && frame != QLatin1String("sub")) {
        return std::nullopt;
    }

    BridgeMessage result;
    result.origin = extractOrigin(QUrl(message.left(originEnd)));
    result.isMainFrame = isMainFrame;
    // An inline download brings tens of megabytes: cut the head, do not copy the rest.
    message.remove(0, frameEnd + 1);
    result.body = std::move(message);
    return result;
}
