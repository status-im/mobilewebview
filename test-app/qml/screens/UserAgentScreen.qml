import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MobileWebViewTest

ScreenScaffold {
    id: root

    required property var stackView

    title: "User-Agent"
    initialUrl: _site.url + "/headers"
    webViewHeight: 420

    property alias agent: agentField.text

    readonly property var agentActions: ({
        "apply": function() { root.apply(root.agent) },
        "reset": function() { root.apply("") }
    })

    onBackRequested: stackView.pop()

    function apply(agent) {
        root.webView.httpUserAgent = agent
        root.webView.reload()
    }

    ColumnLayout {
        width: parent.width
        spacing: Theme.spacingSm

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSm
            text: "The engine's own: " + (root.webView ? root.webView.defaultHttpUserAgent : "")
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingXs

            AppTextField {
                id: agentField
                Layout.fillWidth: true
                compact: true
                text: "Test-App/1.0"
                onEditingFocusChanged: function(focused) { root.contentInputFocused = focused }
            }
            AppButton {
                label: "Apply and reload"
                accent: true
                onClicked: root.agentActions.apply()
            }
            AppButton {
                label: "Reset"
                onClicked: root.agentActions.reset()
            }
        }
    }
}
