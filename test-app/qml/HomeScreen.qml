import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MobileWebViewTest

Item {
    id: root

    required property var stackView

    readonly property var features: [
        {
            screenId: "navigation",
            title: "Navigation & History",
            subtitle: "Address bar, back/forward, reload, progress, history",
            screen: Qt.resolvedUrl("screens/NavigationScreen.qml")
        },
        {
            screenId: "find",
            title: "Find in page",
            subtitle: "Search, next/prev, case sensitivity, match count",
            screen: Qt.resolvedUrl("screens/FindScreen.qml")
        },
        {
            screenId: "zoom",
            title: "Zoom",
            subtitle: "Zoom factor controls and reload persistence",
            screen: Qt.resolvedUrl("screens/ZoomScreen.qml")
        },
        {
            screenId: "cookies",
            title: "Cookies",
            subtitle: "Write/read cookies with max-age",
            screen: Qt.resolvedUrl("screens/CookiesScreen.qml")
        },
        {
            screenId: "localstorage",
            title: "localStorage",
            subtitle: "Write/read localStorage values",
            screen: Qt.resolvedUrl("screens/LocalStorageScreen.qml")
        },
        {
            screenId: "profile-isolation",
            title: "Profile isolation",
            subtitle: "3 profiles, persistence after recreate",
            screen: Qt.resolvedUrl("screens/ProfileIsolationScreen.qml")
        },
        {
            screenId: "data-clearing",
            title: "Data clearing",
            subtitle: "Clear browsing data + clear current site data",
            screen: Qt.resolvedUrl("screens/DataClearingScreen.qml")
        },
        {
            screenId: "origin",
            title: "Origin",
            subtitle: "Same partition, different origins",
            screen: Qt.resolvedUrl("screens/OriginScreen.qml")
        },
        {
            screenId: "user-agent",
            title: "User-Agent",
            subtitle: "The agent of the host instead of the engine's own",
            screen: Qt.resolvedUrl("screens/UserAgentScreen.qml")
        },
        {
            screenId: "messages",
            title: "Messages",
            subtitle: "Messages between the app and a page, by origin",
            screen: Qt.resolvedUrl("screens/MessagesScreen.qml")
        },
        {
            screenId: "links",
            title: "Links & windows",
            subtitle: "What a page opens in a new window, long press on a link",
            screen: Qt.resolvedUrl("screens/LinksScreen.qml")
        },
        {
            screenId: "media",
            title: "Media",
            subtitle: "Video and sound of a page",
            screen: Qt.resolvedUrl("screens/MediaScreen.qml")
        },
        {
            screenId: "local-files",
            title: "Local files",
            subtitle: "Files of the app under a Read Grant",
            screen: Qt.resolvedUrl("screens/LocalFilesScreen.qml")
        },
        {
            screenId: "scripts",
            title: "Scripts & isolation",
            subtitle: "WebChannel bridge and JS world isolation",
            screen: Qt.resolvedUrl("screens/ScriptsScreen.qml")
        },
        {
            screenId: "wallet",
            title: "Wallet",
            subtitle: "A dApp asks the wallet of the app for an account and a signature",
            screen: Qt.resolvedUrl("screens/WalletScreen.qml")
        },
        {
            screenId: "rendering",
            title: "Snapshot & Freeze",
            subtitle: "requestSnapshot preview and freeze mode",
            screen: Qt.resolvedUrl("screens/RenderingScreen.qml")
        },
        {
            screenId: "downloads",
            title: "Downloads",
            subtitle: "downloadUrl, page/inline, pause/resume, retry, profiles",
            screen: Qt.resolvedUrl("screens/DownloadsScreen.qml")
        },
        {
            screenId: "opened-file",
            title: "Opened file",
            subtitle: "“Open with” receipt, in-place read, copy, Web View load",
            screen: Qt.resolvedUrl("screens/OpenedFileScreen.qml")
        },
        {
            screenId: "capabilities",
            title: "Capabilities",
            subtitle: "What the engine of this platform can do",
            screen: Qt.resolvedUrl("screens/CapabilitiesScreen.qml")
        }
    ]

    ScrollView {
        id: homeScroll
        anchors.fill: parent
        anchors.margins: Theme.spacingLg
        clip: true

        ColumnLayout {
            width: homeScroll.availableWidth
            spacing: Theme.spacingLg

            Label {
                Layout.fillWidth: true
                text: "MobileWebView Test Harness"
                font.pixelSize: 24
                font.bold: true
                color: Theme.textPrimary
            }

            Label {
                Layout.fillWidth: true
                text: "Pick a feature to open an isolated test screen."
                font.pixelSize: Theme.fontMd
                color: Theme.textSecondary
                wrapMode: Text.WordWrap
            }

            GridLayout {
                Layout.fillWidth: true
                columns: width > Theme.contentMaxWidth ? 3 : (width > 480 ? 2 : 1)
                columnSpacing: Theme.spacingMd
                rowSpacing: Theme.spacingMd

                Repeater {
                    model: root.features

                    FeatureCard {
                        Layout.fillWidth: true
                        title: modelData.title
                        subtitle: modelData.subtitle
                        onClicked: {
                            root.stackView.push(modelData.screen, {
                                stackView: root.stackView
                            })
                        }
                    }
                }
            }
        }
    }
}
