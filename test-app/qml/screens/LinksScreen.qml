import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MobileWebViewTest

ScreenScaffold {
    id: root

    required property var stackView

    title: "Links & windows"
    initialUrl: _site.url + "/windows.html"
    webViewHeight: 420

    property var requests: []
    property var longPresses: []

    readonly property var agentActions: ({
        "open_last": function() {
            if (root.requests.length > 0)
                root.webView.loadUrl(root.requests[root.requests.length - 1].url)
        },
        "clear": function() {
            root.requests = []
            root.longPresses = []
        }
    })

    onBackRequested: stackView.pop()

    function agentState() {
        return { requests: root.requests, longPresses: root.longPresses }
    }

    Connections {
        target: root.webView
        function onNewWindowRequested(url, userInitiated) {
            root.requests = root.requests.concat([{ url: url.toString(), userInitiated: userInitiated }])
        }
        function onLinkLongPressed(linkUrl, imageUrl, position) {
            root.longPresses = root.longPresses.concat([
                { link: linkUrl.toString(), image: imageUrl.toString(), x: position.x, y: position.y }
            ])
        }
    }

    ColumnLayout {
        width: parent.width
        spacing: Theme.spacingSm

        Flow {
            Layout.fillWidth: true
            spacing: Theme.spacingSm

            AppButton {
                label: "Open the last one here"
                accent: true
                onClicked: root.agentActions.open_last()
            }
            AppButton {
                label: "Clear"
                onClicked: root.agentActions.clear()
            }
        }

        Label {
            readonly property var last: root.requests[root.requests.length - 1]

            Layout.fillWidth: true
            wrapMode: Text.WrapAnywhere
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSm
            text: last ? "New window: " + last.url + (last.userInitiated ? " (by the user)" : " (by the page)")
                       : "No new window requested yet"
        }

        Label {
            readonly property var last: root.longPresses[root.longPresses.length - 1]

            Layout.fillWidth: true
            wrapMode: Text.WrapAnywhere
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSm
            text: last ? "Long press: link " + last.link + ", image " + last.image
                         + " at " + Math.round(last.x) + ", " + Math.round(last.y)
                       : "No long press yet"
        }
    }
}
