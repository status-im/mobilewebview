import QtQuick
import QtWebEngine
import "adapters/UserAgentUtils.js" as UserAgentUtils

// Qt WebEngine, set up as in ProfileManager.qml and WebViewAdapter.qml of status-app.
Item {
    id: root

    required property var scripts
    readonly property bool canPause: true
    readonly property bool canForget: true
    property var profile: null

    function forget() { profile.clearHttpCache() }

    function takePicture(item, name) {
        item.grabToImage(result => result.saveToFile(standPictures + "/" + name + ".png"))
    }

    Component.onCompleted: {
        const made = prototype.instance()
        made.httpUserAgent = UserAgentUtils.honestUserAgent(made.httpUserAgent, Qt.application.version)
        made.userScripts.collection = scripts.map(script => ({
            name: script.path.toString().split("/").pop(),
            sourceUrl: script.path,
            injectionPoint: WebEngineScript.DocumentCreation,
            worldId: WebEngineScript.MainWorld,
            runsOnSubFrames: script.runOnSubFrames
        }))
        console.log("user agent:", made.httpUserAgent)
        profile = made
    }

    WebEngineProfilePrototype {
        id: prototype

        storageName: "Profile_stand"
    }

    readonly property Component tab: Component {
        WebEngineView {
            anchors.fill: parent
            profile: root.profile

            function open(address) { url = address }
            function ask(script, answer) { runJavaScript(script, answer) }

            onJavaScriptConsoleMessage: (level, message) => {
                const pause = /^stand: pause (\d+)$/.exec(message)
                if (pause) {
                    const end = Date.now() + Number(pause[1])
                    while (Date.now() < end) {}
                } else if (/Ethereum|EIP-6963/.test(message)) {
                    console.log("page:", message)
                }
            }
        }
    }
}
