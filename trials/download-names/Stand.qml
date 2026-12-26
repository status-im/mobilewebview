import QtQuick
import QtQuick.Window
import MobileWebView 1.0
import "Server.js" as Server

// The list of downloads of status-app on the real library: its files before the repair, and after it.
Window {
    id: root

    property int agentPort: 0
    property string version: ""
    property var store: null
    property var record: null
    property int requests: 0
    property var steps: []
    property var step: null

    readonly property var states: ["requested", "in progress", "completed", "cancelled", "interrupted", "paused"]

    visible: true
    width: 400
    height: 700
    title: "Names of downloads"

    function say(what) { console.warn("STAND " + JSON.stringify(what)) }

    // How the server hands out the files that follow.
    function mode(name, then) {
        const request = new XMLHttpRequest()
        request.onreadystatechange = () => {
            if (request.readyState === XMLHttpRequest.DONE)
                then()
        }
        request.open("GET", Server.base + "/mode/" + name)
        request.send()
    }

    function link(name) {
        return () => view.runJavaScript("location.href = '" + Server.base + "/file/" + version + "-" + name + ".zip'")
    }

    // retryRecord() of BrowserDownloadsContext.qml
    function retry() {
        view.downloadUrl(store.sourceUrlString(record), record.fileName || "", store.armRetry(record))
    }

    function begin(which) {
        version = which
        const component = Qt.createComponent(Qt.resolvedUrl("../../" + which + "/DownloadsStore.qml"))
        if (component.status !== Component.Ready) {
            say({ version, error: component.errorString() })
            return
        }
        const folder = _downloadTest.downloadsDir
        store = component.createObject(root, {
            downloadsDirectory: folder,
            platform: {
                fileExists: path => _downloadTest.fileExists(path),
                ensureDirectory: () => _downloadTest.ensureDownloadsDir()
            }
        })
        for (const name of ["whole", "broken", "stopped"])
            for (const more of ["", " (1)", " (2)", " (1) (1)"])
                _downloadTest.removeFile(folder + "/" + which + "-" + name + more + ".zip")
        steps = [
            { mode: "whole", act: link("whole"), to: 2, what: "whole" },
            { mode: "whole", act: link("whole"), to: 2, what: "whole, once more" },
            { mode: "break", act: link("broken"), to: 4, what: "broken" },
            { mode: "break", act: retry, to: 4, what: "broken, retried" },
            { mode: "whole", act: retry, to: 2, what: "broken, retried twice" },
            { mode: "hold", act: link("stopped"), to: 1, what: "held by the server" },
            { mode: "hold", act: () => record.cancel(), to: 3, what: "cancelled", sameRequest: true },
            { mode: "whole", act: retry, to: 2, what: "cancelled, retried" }
        ]
        next()
    }

    function next() {
        step = steps.shift()
        if (!step) {
            const files = {}
            for (const name of ["whole", "broken", "stopped"])
                for (const more of ["", " (1)", " (2)", " (1) (1)"]) {
                    const path = _downloadTest.downloadsDir + "/" + version + "-" + name + more + ".zip"
                    if (_downloadTest.fileExists(path))
                        files[name + more + ".zip"] = _downloadTest.fileSize(path)
                }
            say({ version, files })
            if (version === "before")
                begin("after")
            else
                say({ done: true })
            return
        }
        mode(step.mode, () => {
            step.since = Date.now()
            step.request = requests + (step.sameRequest ? 0 : 1)
            step.act()
            watch.start()
        })
    }

    Timer {
        id: watch

        interval: 200
        repeat: true
        onTriggered: {
            const there = root.requests >= root.step.request && root.record.state === root.step.to
            if (!there && Date.now() - root.step.since < 40000)
                return
            stop()
            root.say({ version: root.version, what: root.step.what, late: !there, name: root.record?.fileName,
                       state: root.states[root.record?.state], onDisk: _downloadTest.fileExists(root.record?.targetPath ?? "") })
            root.next()
        }
    }

    MobileWebViewBackend {
        id: view

        anchors.fill: parent
        onDownloadRequested: (download, token) => {
            const suggested = download.suggestedFileName
            root.record = root.store.attachDownload(download, view, token || "")
            root.requests += 1
            root.say({ version: root.version, suggested, retry: !!token, chosen: root.record.fileName })
        }
        onLoadedChanged: {
            if (loaded && !root.version)
                root.begin("before")
        }
    }

    Timer {
        running: true
        interval: 1500
        onTriggered: view.loadUrl(Server.base + "/page")
    }
}
