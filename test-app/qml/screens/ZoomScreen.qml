import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MobileWebViewTest

ScreenScaffold {
    id: root

    required property var stackView

    title: "Zoom"
    webViewHeight: 460

    readonly property var agentActions: ({
        "zoom_out": function() { root.setZoom(root.webView.zoomFactor - 0.25) },
        "zoom_in": function() { root.setZoom(root.webView.zoomFactor + 0.25) },
        "reset": function() { root.setZoom(1.0) }
    })

    onBackRequested: stackView.pop()

    function setZoom(factor) {
        if (root.webView)
            root.webView.zoomFactor = Math.max(0.25, Math.min(factor, 5.0))
    }

    ColumnLayout {
        width: parent.width
        spacing: Theme.spacingSm

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingSm

            AppButton {
                label: "\u2212"
                onClicked: root.agentActions.zoom_out()
            }
            Label {
                Layout.preferredWidth: 64
                horizontalAlignment: Text.AlignHCenter
                text: root.webView ? Math.round(root.webView.zoomFactor * 100) + "%" : "100%"
                font.pixelSize: Theme.fontLg
                font.bold: true
            }
            AppButton {
                label: "+"
                onClicked: root.agentActions.zoom_in()
            }
            AppButton {
                label: "Reset"
                onClicked: root.agentActions.reset()
            }
            AppButton {
                label: "Reload"
                onClicked: {
                    if (root.webView)
                        root.webView.reload()
                }
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSm
            text: "Adjust zoom, reload the page, and confirm the zoom factor persists."
        }
    }
}
