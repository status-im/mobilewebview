import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtWebChannel
import MobileWebViewTest

ScreenScaffold {
    id: root

    required property var stackView

    title: "Wallet"
    initialUrl: _site.url + "/dapp.html"
    webViewHeight: 420

    // The first account of Hardhat. Everybody knows its private key, so nothing of value is ever there.
    readonly property string account: "0xf39fd6e51aad88f6f4ce6ab8827279cfffb92266"
    // By message, all that it can sign: "hello" of dapp.html and what the test dApp of MetaMask asks for.
    readonly property var signatures: ({
        "0x68656c6c6f":
            "0xf16ea9a3478698f695fd1401bfe27e9e4a7e8e3da94aa72b021125e31fa899cc"
            + "573c48ea3fe1d4ab61a9db10c19032026e3ed2dbccba5a178235ac27f94504311c",
        "0x4578616d706c652060706572736f6e616c5f7369676e60206d657373616765":
            "0xf95b3efc808585303e20573e960993cde30c7f5a0f1c25cfab0379d5a14311d1"
            + "7898199814c8ebe66ec80b2b11690f840bde539f862ff4f04468d2a40f15178a1b"
    })

    // Some dApps speak to MetaMask only. The next page gets the new name.
    property bool isMetaMask: false
    // What a person decides on. The wallet answers the rest by itself.
    readonly property var forThePerson: ["eth_requestAccounts", "personal_sign", "wallet_requestSnaps"]
    // {id, method, params, site} of what waits for the person.
    property var requests: []
    readonly property var unsupported: ({ code: 4200, message: "This wallet cannot do that" })
    property var connectedSites: []

    readonly property var agentActions: ({
        "approve": function() { root.approve() },
        "reject": function() { root.answer({ error: { code: 4001, message: "The person has refused" } }) }
    })

    function agentState() {
        return { account: root.account, signatures: root.signatures, requests: root.requests }
    }

    userScripts: [
        { "path": "qrc:/MobileWebViewTest/js/qwebchannel.js", "runOnSubFrames": false },
        { "path": "qrc:/MobileWebViewTest/js/wallet.js", "runOnSubFrames": false }
    ]
    webChannel: WebChannel {
        registeredObjects: [wallet]
    }

    onBackRequested: stackView.pop()

    // The other side of js/wallet.js.
    QtObject {
        id: wallet

        WebChannel.id: "wallet"
        readonly property string name: root.isMetaMask ? "MetaMask" : "Test wallet"
        readonly property string rdns: root.isMetaMask ? "io.metamask" : "org.mobilewebview.test"

        signal answered(string answer)
        signal accountsChanged(var accounts)

        // The page before has nobody left to answer.
        function start() { root.requests = [] }

        function ask(text) {
            const request = JSON.parse(text)
            request.site = root.webView.url.toString().split("/", 3).join("/")
            const signature = request.params[1]
            const known = {
                "eth_accounts": root.connectedSites.includes(request.site) ? [root.account] : [],
                "eth_chainId": "0x1",
                "net_version": "1",
                // It knows no signatures but its own.
                "personal_ecRecover": signature && signature === root.signatures[request.params[0]]
                    ? root.account : null
            }
            if (request.method in known)
                wallet.answered(JSON.stringify({ id: request.id, result: known[request.method] }))
            else if (root.forThePerson.includes(request.method))
                root.requests = root.requests.concat([request])
            else
                wallet.answered(JSON.stringify({ id: request.id, error: root.unsupported }))
        }
    }

    function approve() {
        const request = root.requests[0]
        // It has the key of its own account only.
        const isOwn = String(request.params[1]).toLowerCase() === root.account
        const signature = isOwn ? root.signatures[request.params[0]] : ""
        if (request.method === "eth_requestAccounts") {
            if (!root.connectedSites.includes(request.site)) {
                root.connectedSites = root.connectedSites.concat([request.site])
                wallet.accountsChanged([root.account])
            }
            root.answer({ result: [root.account] })
        } else if (request.method === "personal_sign" && signature) {
            root.answer({ result: signature })
        } else {
            root.answer({ error: root.unsupported })
        }
    }

    function answer(reply) {
        const request = root.requests[0]
        root.requests = root.requests.slice(1)
        wallet.answered(JSON.stringify(Object.assign({ id: request.id }, reply)))
    }

    ColumnLayout {
        width: parent.width
        spacing: Theme.spacingSm

        Label {
            readonly property var request: root.requests[0]

            Layout.fillWidth: true
            wrapMode: Text.WrapAnywhere
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSm
            text: request ? request.site + " asks for " + request.method + " " + JSON.stringify(request.params)
                          : "No dApp asks for anything"
        }

        Flow {
            Layout.fillWidth: true
            spacing: Theme.spacingSm

            AppButton {
                label: "Approve"
                accent: true
                enabled: root.requests.length > 0
                onClicked: root.agentActions.approve()
            }
            AppButton {
                label: "Reject"
                enabled: root.requests.length > 0
                onClicked: root.agentActions.reject()
            }
            AppButton {
                label: "Be MetaMask"
                highlighted: root.isMetaMask
                onClicked: {
                    root.isMetaMask = !root.isMetaMask
                    root.webView.reload()
                }
            }
        }
    }
}
