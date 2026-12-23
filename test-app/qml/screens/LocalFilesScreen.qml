import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MobileWebViewTest

ScreenScaffold {
    id: root

    required property var stackView

    title: "Local files"
    autoLoad: false
    webViewHeight: 420

    readonly property var agentActions: ({
        "open_page_with_folder": function() { root.webView.loadFileUrl(root.sample("page.html")) },
        "open_page_alone": function() {
            root.webView.loadFileUrl(root.sample("page.html"), root.sample("page.html"))
        },
        "open_pdf": function() { root.webView.loadFileUrl(root.sample("page.pdf"), root.sample("page.pdf")) },
        "open_text": function() { root.webView.loadFileUrl(root.sample("notes.txt"), root.sample("notes.txt")) },
        "open_by_address": function() { root.webView.loadUrl(root.sample("page.html")) }
    })

    onBackRequested: stackView.pop()

    Component.onCompleted: agentActions.open_page_with_folder()

    function sample(name) {
        return _samples.url(name).toString()
    }

    ColumnLayout {
        width: parent.width
        spacing: Theme.spacingSm

        Flow {
            Layout.fillWidth: true
            spacing: Theme.spacingSm

            AppButton {
                label: "Page with its folder"
                accent: true
                onClicked: root.agentActions.open_page_with_folder()
            }
            AppButton {
                label: "Page alone"
                onClicked: root.agentActions.open_page_alone()
            }
            AppButton {
                label: "PDF"
                onClicked: root.agentActions.open_pdf()
            }
            AppButton {
                label: "Text"
                onClicked: root.agentActions.open_text()
            }
            AppButton {
                label: "Page by address"
                onClicked: root.agentActions.open_by_address()
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSm
            text: "The page says \"read\" when the script beside it was read. By address it should not open."
        }
    }
}
