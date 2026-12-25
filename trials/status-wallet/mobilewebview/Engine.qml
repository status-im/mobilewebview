import QtQuick
import MobileWebView 1.0
import "adapters/UserAgentUtils.js" as UserAgentUtils

// MobileWebView, set up as in MobileWebViewAdapter.qml of status-app.
Item {
    id: root

    required property var scripts
    readonly property bool canPause: false
    readonly property bool canForget: false

    function forget() {}
    // drive.py takes the pictures.
    function takePicture(item, name) {}

    readonly property Component tab: Component {
        MobileWebViewBackend {
            id: view

            property int questions: 0
            property var waiting: ({})

            anchors.fill: parent
            storageName: "Profile_stand"
            userScripts: root.scripts
            httpUserAgent: UserAgentUtils.honestUserAgent(view.defaultHttpUserAgent, "2.39.0")

            function open(address) { loadUrl(address) }
            function ask(script, answer) {
                questions += 1
                waiting[questions] = answer
                runJavaScript("JSON.stringify([" + questions + ", " + script + "])")
            }

            onJavaScriptResult: (result, error) => {
                if (!result)
                    return
                const [number, value] = JSON.parse(result)
                const answer = waiting[number]
                delete waiting[number]
                if (answer)
                    answer(value)
            }
        }
    }
}
