import QtQuick
import QtQuick.Window
import "provider/qml" as Status
import "Plan.js" as Plan

// Opens the test dApp of MetaMask over and over, as a new tab of status-app does, and says whose wallet its page
// has got. provider/ is the folder of status-app as it is; only the way to status-go is a stand-in.
Window {
    id: root

    property int agentPort: 0
    readonly property var visits: Plan.visits(engine.canPause)
    readonly property var sites: ({ dapp: "https://metamask.github.io/test-dapp/", light: "https://example.com/" })
    property int number: -1
    readonly property var visit: visits[number] ?? null
    property var tab: null
    property var tabsBefore: []
    property double since: 0
    // When the page before was born.
    property double before: 0

    readonly property string statusButton:
        "[...document.querySelectorAll('#providers button')].find((button) => button.textContent === 'Use Status')"

    visible: true
    width: 1000
    height: 720
    title: "Wallet stand"

    function say(what) { console.log("STAND " + JSON.stringify(what)) }

    function later(ms, act) {
        const timer = timers.createObject(root, { interval: ms })
        timer.triggered.connect(() => {
            timer.destroy()
            act()
        })
        timer.start()
    }

    function next() {
        number += 1
        if (!visit) {
            say({ done: true })
            return
        }
        later(50, open)
    }

    function open() {
        connector.asked = []
        if (!visit.keep)
            connector.approved = false
        since = Date.now()
        const address = sites[visit.site] + (visit.how === "link" ? "?page=" + number : "")
            + "#visit=" + number + "&late=" + visit.late + "&pause=" + visit.pause + "&frame=" + visit.frame
            + "&download=" + visit.download
        if (visit.how === "reload") {
            tab.view.reload()
        } else if (visit.how === "back") {
            tab.view.goBack()
        } else if (visit.how === "link") {
            tab.view.ask("(() => { location.assign('" + address + "'); return true })()", () => {})
        } else {
            if (tab)
                tabsBefore.push(tab)
            if (visit.beside)
                tab.visible = false
            else
                tabsBefore.splice(0).forEach(one => one.destroy())
            tab = tabs.createObject(root.contentItem)
            tab.view.open(address)
        }
        watch.start()
    }

    function look(text) {
        if (!watch.running)
            return
        const seen = text ? JSON.parse(text) : {}
        const isNew = !!seen.born && seen.born !== before
        const asked = visit.how === "back" ? seen.again : visit.download ? seen.stayed : { got: 1 }
        // After the answer of the app, its script tries for 1.5 s to get onto window.ethereum.
        const settled = isNew && !!asked && (!!asked.got || !!asked.gaveUp) && !!seen.load && !!seen.answered
            && seen.now - Math.max(seen.load, seen.answered) > 2500 && (!visit.frame || !!seen.frame)
        if (!settled && Date.now() - since < 45000)
            return
        watch.stop()
        if (isNew)
            before = seen.born
        if (settled && visit.press)
            connect(seen)
        else
            finish(isNew ? seen : null, null)
    }

    // What a person does who wants to connect with Status.
    function connect(seen) {
        connector.asked = []
        tab.view.ask("(() => { const button = " + statusButton + "; button?.click(); return !!button })()", found => {
            later(2500, () => tab.view.ask(
                "(() => { document.getElementById('connectButton').click(); return true })()", () => {
                later(6000, () => tab.view.ask(
                    "({ active: document.getElementById('activeProviderName').textContent,"
                    + " accounts: document.getElementById('accounts').textContent,"
                    + " windows: [...document.querySelectorAll('*')].map((element) => element.localName)"
                    + "     .filter((name) => name.startsWith('mm-')) })", shown => {
                    const name = "visit-" + number
                    say({ picture: name })
                    engine.takePicture(root.contentItem, name)
                    later(4000, () => finish(seen, Object.assign({ found, asked: connector.asked }, shown)))
                }))
            }))
        })
    }

    function finish(seen, pressed) {
        say({ visit: visit.name, number: number, seen: seen, pressed: pressed, asked: connector.asked.length, askedTwice: 0 })
        next()
    }

    Component.onCompleted: later(1000, next)

    Engine {
        id: engine

        // The order of BrowserConfig.qml, after the probe.
        scripts: [
            { path: Qt.resolvedUrl("probe.js"), runOnSubFrames: false },
            { path: Qt.resolvedUrl("provider/js/webengine_runtime_guard.js"), runOnSubFrames: true },
            { path: Qt.resolvedUrl("provider/js/qwebchannel.js"), runOnSubFrames: true },
            { path: Qt.resolvedUrl("provider/js/ethereum_wrapper.js"), runOnSubFrames: true },
            { path: Qt.resolvedUrl("provider/js/eip6963_announcer.js"), runOnSubFrames: false },
            { path: Qt.resolvedUrl("provider/js/ethereum_injector.js"), runOnSubFrames: true }
        ]
    }

    Timer {
        id: watch

        interval: 200
        repeat: true
        onTriggered: root.tab.view.ask("document.documentElement.getAttribute('data-stand')", text => root.look(text))
    }

    Component {
        id: timers

        Timer {}
    }

    Component {
        id: tabs

        Item {
            id: tabItem

            property var view: null

            anchors.fill: parent
            Component.onCompleted: view = engine.tab.createObject(tabItem, { webChannel: bridge.channel })

            Status.ConnectorBridge {
                id: bridge

                connectorController: connector
                tabUrl: tabItem.view?.url ?? ""
                tabTitle: tabItem.view?.title ?? ""
                tabIncognito: false
            }
        }
    }

    // In status-app: shared_modules/connector/controller.nim, and status-go behind it.
    QtObject {
        id: connector

        readonly property string address: "0xf39fd6e51aad88f6f4ce6ab8827279cfffb92266"
        property bool approved: false
        property var asked: []

        signal connected(string payload)
        signal disconnected(string payload)
        signal connectRequested(string requestId, string dappJson)
        signal sendTransaction(string requestId, string dappJson)
        signal sign(string requestId, string dappJson)
        signal connectorCallRPCResult(int requestId, string payload)
        signal chainIdSwitched(string payload)
        signal accountChanged(string payload)

        function connectorCallRPC(requestId, json) {
            const request = JSON.parse(json)
            asked = asked.concat([request.method])
            if (request.method === "personal_sign") { // The person thinks for five seconds, then says yes
                root.later(5000, () => connectorCallRPCResult(requestId, JSON.stringify(
                    { jsonrpc: "2.0", id: requestId, result: "0x5160" })))
                return
            }
            Qt.callLater(() => {
                if (request.method === "eth_requestAccounts") {
                    approved = true
                    connected(JSON.stringify({ url: request.url, sharedAccount: address, chainId: 1,
                                               clientId: request.clientId }))
                }
                const results = {
                    "eth_requestAccounts": [address],
                    "eth_accounts": approved ? [address] : [],
                    "eth_chainId": "0x1",
                    "net_version": "1"
                }
                const answer = request.method in results
                    ? { jsonrpc: "2.0", id: requestId, result: results[request.method] }
                    : { jsonrpc: "2.0", id: requestId, error: { code: 4200, message: "Not in the stand" } }
                connectorCallRPCResult(requestId, JSON.stringify(answer))
            })
        }
    }
}
