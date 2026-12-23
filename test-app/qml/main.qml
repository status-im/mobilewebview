import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import MobileWebViewTest

ApplicationWindow {
    id: root

    visible: true
    width: Math.min(Screen.width, 960)
    height: Math.min(Screen.height, 900)
    title: "Mobile WebView Test"

    property string statusText: "Ready"
    property bool incognitoActive: false
    property int agentPort: 0

    color: Theme.background

    function agentListScreens() {
        return homeScreen.features.map(function(f) {
            return { id: f.screenId, title: f.title, subtitle: f.subtitle }
        })
    }

    function agentOpenScreen(id) {
        var features = homeScreen.features
        for (var i = 0; i < features.length; ++i) {
            if (features[i].screenId === id) {
                // Without the transition: it would move the places of all items.
                stack.pop(null, StackView.Immediate)
                stack.push(features[i].screen, { stackView: stack }, StackView.Immediate)
                return { ok: true, id: id, title: features[i].title }
            }
        }
        return { ok: false, error: "unknown screen id: " + id }
    }

    // A file handed over through "Open with" lands on the Opened file screen.
    function openReceipt(receipt) {
        var item = stack.currentItem
        if (!item || !item.isOpenedFileScreen) {
            agentOpenScreen("opened-file")
            item = stack.currentItem
        }
        item.runProbes(receipt)
    }

    Connections {
        target: _openedFile
        function onReceived(receipt) {
            root.openReceipt(receipt)
        }
    }

    Component.onCompleted: {
        var receipts = _openedFile.receipts()
        if (receipts.length > 0)
            openReceipt(receipts[receipts.length - 1])
    }

    function agentGoHome() {
        stack.pop(null, StackView.Immediate)
        return { ok: true }
    }

    function agentPressBack() {
        var item = stack.currentItem
        if (!item || stack.depth <= 1)
            return { ok: false, error: "already at home" }
        if (typeof item.goBack === "function")
            item.goBack()
        else if (typeof item.backRequested === "undefined")
            stack.pop()
        else
            item.backRequested()
        return { ok: true }
    }

    function agentWebView() {
        var item = stack.currentItem
        if (!item)
            return null
        if (item.webView)
            return item.webView
        return null
    }

    function agentInvoke(action) {
        var item = stack.currentItem
        if (!item)
            return { ok: false, error: "no current screen" }
        if (!item.agentActions || item.agentActions[action] === undefined)
            return { ok: false, error: "unknown action: " + action
                     + (item.agentActions
                        ? (" (have: " + Object.keys(item.agentActions).join(", ") + ")")
                        : " (screen has no agentActions)") }
        return { ok: true, action: action, value: item.agentActions[action]() }
    }

    function agentSetProp(name, value) {
        var item = stack.currentItem
        if (!item)
            return { ok: false, error: "no current screen" }
        if (item[name] === undefined)
            return { ok: false, error: "unknown property: " + name }
        item[name] = value
        return { ok: true, name: name, value: item[name] }
    }

    // AgentControl adds the site, the window and the webView.
    function agentState() {
        var item = stack.currentItem
        var screenId = ""
        var screenTitle = ""
        if (item === homeScreen) {
            screenId = "home"
            screenTitle = "Home"
        } else if (item && item.title) {
            screenTitle = item.title
            var features = homeScreen.features
            for (var i = 0; i < features.length; ++i) {
                if (features[i].title === item.title) {
                    screenId = features[i].screenId
                    break
                }
            }
        }

        var actions = []
        if (item && item.agentActions) {
            actions = Object.keys(item.agentActions)
        }

        var screenState = {}
        if (item && typeof item.agentState === "function")
            screenState = item.agentState()

        return {
            agentPort: root.agentPort,
            statusText: root.statusText,
            stackDepth: stack.depth,
            screenId: screenId,
            screenTitle: screenTitle,
            actions: actions,
            screen: screenState
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        StackView {
            id: stack
            Layout.fillWidth: true
            Layout.fillHeight: true
            initialItem: HomeScreen {
                id: homeScreen
                stackView: stack
            }

            onCurrentItemChanged: {
                if (currentItem && currentItem.statusMessage) {
                    currentItem.statusMessage.connect(function(message) {
                        root.statusText = message
                    })
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.statusBarHeight
            color: root.incognitoActive ? Theme.statusBarIncognito : Theme.statusBar

            Label {
                anchors.fill: parent
                anchors.leftMargin: Theme.spacingSm
                anchors.rightMargin: Theme.spacingSm
                text: (root.agentPort > 0 ? ("agent :" + root.agentPort + " · ") : "")
                      + root.statusText
                color: Theme.textSecondary
                font.pixelSize: Theme.fontXs
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
}
