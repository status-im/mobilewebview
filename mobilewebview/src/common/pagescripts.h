#pragma once

#include "userscript_utils.h"

#include <QList>
#include <QString>

/// A script that runs in every new document before the scripts of the page.
struct PageScript
{
    QString source;
    bool mainFrameOnly = true;
    bool bridgeWorld = false; // in the isolated world of the bridge, not in the page's own
};

/// The scripts of the bridge and then those of the host, in the order they must
/// run. A script of the host that cannot be read is left out; empty when a
/// script of the library itself is missing.
QList<PageScript> pageScripts(const QString &ns, const QString &invokeKey,
                              const QString &webChannelScriptPath,
                              const QList<UserScriptInfo> &userScripts);

/// Runs in the bridge world: hands a message of the host to the page.
QString pushMessageScript(const QString &json);

/// Gives the address of the icon the page names last, or an empty string.
QString pageIconScript();
