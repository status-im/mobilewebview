import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MobileWebViewTest

ScreenScaffold {
    id: root

    required property var stackView

    title: "Media"
    initialUrl: _site.url + "/media.html"
    webViewHeight: 420

    readonly property var agentActions: ({
        "play": function() { root.webView.runJavaScript("document.getElementById('video').play(); null") },
        "pause": function() { root.webView.runJavaScript("document.getElementById('video').pause(); null") }
    })

    onBackRequested: stackView.pop()

    ColumnLayout {
        width: parent.width
        spacing: Theme.spacingSm

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingSm

            AppButton {
                label: "Play"
                accent: true
                onClicked: root.agentActions.play()
            }
            AppButton {
                label: "Pause"
                onClicked: root.agentActions.pause()
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WrapAnywhere
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSm
            text: "In-page playback supported: " + (root.webView && root.webView.inPageMediaPlaybackSupported ? "yes" : "no")
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WrapAnywhere
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSm
            text: "Playing audio: " + (root.webView && root.webView.playingAudio ? "yes" : "no")
        }
    }
}
