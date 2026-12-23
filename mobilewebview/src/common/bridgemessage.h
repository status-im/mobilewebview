#pragma once

#include <QString>

#include <optional>

/// What bootstrap_bridge.js sends from the isolated world. The page cannot run
/// code there, so origin and isMainFrame can be trusted; the body cannot.
struct BridgeMessage
{
    QString origin; // as extractOrigin() names it; empty when the page has none
    bool isMainFrame = false;
    QString body;
};

/// Nothing when the message does not come from bootstrap_bridge.js.
std::optional<BridgeMessage> parseBridgeMessage(const QString &message);
