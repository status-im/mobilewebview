import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MobileWebView 1.0
import MobileWebViewTest

ScreenScaffold {
    id: root

    required property var stackView

    title: "Capabilities"
    hasWebView: false
    showNavBar: false

    onBackRequested: stackView.pop()

    ColumnLayout {
        width: parent.width
        spacing: Theme.spacingSm

        Repeater {
            model: [
                "available",
                "findSupported",
                "hasNativeFindPanel",
                "clearSiteDataSupported",
                "inPageMediaPlaybackSupported",
                "pdfViewerSupported",
                "playingAudioSupported",
                "stateRestoreSupported",
                "terminateRendererSupported"
            ]

            RowLayout {
                id: row

                required property string modelData

                Layout.fillWidth: true
                spacing: Theme.spacingSm

                Label {
                    Layout.fillWidth: true
                    text: row.modelData
                    color: Theme.textPrimary
                    font.pixelSize: Theme.fontMd
                }
                Label {
                    text: MobileWebViewCapabilities[row.modelData] ? "yes" : "no"
                    color: MobileWebViewCapabilities[row.modelData] ? Theme.success : Theme.textSecondary
                    font.pixelSize: Theme.fontMd
                    font.bold: true
                }
            }
        }
    }
}
