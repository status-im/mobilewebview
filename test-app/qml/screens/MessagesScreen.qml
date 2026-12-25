import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MobileWebViewTest

ScreenScaffold {
    id: root

    required property var stackView

    title: "Messages"
    autoLoad: false
    webViewHeight: 420

    property alias message: messageField.text
    property var received: []

    property bool _bridgeInstalled: false

    readonly property var agentActions: ({
        "send": function() { root.webView.postMessageToJavaScript(JSON.stringify({ text: root.message })) },
        "load_page": function() { root.webView.loadUrl(_site.url + "/messages.html") },
        "load_other_site": function() { root.webView.loadUrl(_site.otherUrl + "/messages.html") },
        "clear": function() { root.received = [] }
    })

    onBackRequested: stackView.pop()

    Component.onCompleted: start()

    function start() {
        if (root._bridgeInstalled || !root.webView
                || !root.webView.installMessageBridge("qt", [_site.url], "test-key"))
            return
        root._bridgeInstalled = true
        root.agentActions.load_page()
    }

    function agentState() {
        return { received: root.received }
    }

    // There is no native view to take the bridge right away.
    Timer {
        interval: 50
        repeat: true
        running: !root._bridgeInstalled
        onTriggered: root.start()
    }

    Connections {
        target: root.webView
        function onWebMessageReceived(message, origin, isMainFrame) {
            root.received = root.received.concat([
                { message: JSON.parse(message).data, origin: origin, isMainFrame: isMainFrame }
            ])
        }
    }

    ColumnLayout {
        width: parent.width
        spacing: Theme.spacingSm

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingXs

            AppTextField {
                id: messageField
                Layout.fillWidth: true
                compact: true
                text: "from the app"
                onEditingFocusChanged: function(focused) { root.contentInputFocused = focused }
            }
            AppButton {
                label: "Send to the page"
                accent: true
                onClicked: root.agentActions.send()
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: Theme.spacingSm

            AppButton {
                label: "This site"
                onClicked: root.agentActions.load_page()
            }
            AppButton {
                label: "Another site"
                onClicked: root.agentActions.load_other_site()
            }
            AppButton {
                label: "Clear"
                onClicked: root.agentActions.clear()
            }
        }

        Label {
            readonly property var last: root.received[root.received.length - 1]

            Layout.fillWidth: true
            wrapMode: Text.WrapAnywhere
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSm
            text: last ? "Received \"" + last.message + "\" from " + last.origin : "Nothing received yet"
        }
    }
}
