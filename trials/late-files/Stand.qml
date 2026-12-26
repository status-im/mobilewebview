import QtQuick
import QtQuick.Window
import MobileWebView 1.0
import "Server.js" as Server

// Downloads in the list of status-app on the real library, stopped while the server holds its answer.
Window {
    id: root

    property int agentPort: 0
    property var store: null
    property var record: null
    property int requests: 0
    property int wantedRequests: 0
    property bool asking: false
    property string answer: ""

    property var scenarios: []
    property var scenario: null
    property var steps: []
    property var step: null
    property real since: 0
    property bool late: false
    property int left: 0

    readonly property var view: loader.item
    readonly property string folder: _downloadTest.downloadsDir
    readonly property int half: 200000
    readonly property int whole: 400000
    readonly property int big: 200000000
    readonly property var states: ["requested", "in progress", "completed", "cancelled", "interrupted", "paused"]
    readonly property int running: 1
    readonly property int completed: 2
    readonly property int cancelled: 3
    readonly property int interrupted: 4
    readonly property int paused: 5

    visible: true
    width: 400
    height: 700
    title: "Stopped downloads"

    function say(what) { console.warn("STAND " + JSON.stringify(what)) }

    function path(name) { return folder + "/" + name + ".bin" }

    function ask(what) {
        asking = true
        const request = new XMLHttpRequest()
        request.onreadystatechange = () => {
            if (request.readyState !== XMLHttpRequest.DONE)
                return
            answer = request.responseText
            asking = false
        }
        request.open("GET", Server.base + what)
        request.send()
    }

    // The steps of a scenario: something to do, and what to wait for.
    function server(what) { return { act: () => ask(what), until: () => !asking } }
    function held() {
        return {
            act: () => ask("/held"),
            until: () => {
                if (asking)
                    return false
                if (answer === "1")
                    return true
                ask("/held")
                return false
            }
        }
    }
    function link(name) {
        return {
            act: () => {
                wantedRequests = requests + 1
                view.runJavaScript("location.href = '" + Server.base + "/file/" + name + ".bin'")
            },
            until: () => requests === wantedRequests
        }
    }
    function state(one) { return { until: () => record.state === one } }
    function onDisk(size) { return { until: () => _downloadTest.fileSize(record.targetPath) === size } }
    function pause() { return { act: () => record.pause(), until: () => record.state === paused } }
    function resume() { return { act: () => record.resume() } }
    function pauseAndResume() { return { act: () => { record.pause(); record.resume() } } }
    function cancel() {
        return {
            act: () => {
                const file = record.targetPath
                record.cancel()
                left += _downloadTest.fileExists(file) ? 1 : 0
            },
            until: () => record.state === cancelled
        }
    }
    function clear() { return { act: () => store.clearDownloadHistory() } }
    // status-app keeps the name of a download whose view is gone; another host may not.
    function forget() { return { act: () => store.downloadModel = [] } }
    function wait(ms) { return { until: () => Date.now() - since >= ms } }
    function closeView() { return { act: () => loader.active = false, until: () => !loader.item } }
    function openView() { return { act: () => loader.active = true, until: () => loader.item && loader.item.loaded } }
    function any(most) { return Math.floor(Math.random() * most) }

    function plan() {
        const again = name => [clear(), server("/mode/whole"), link(name), state(completed)]
        const lateAnswer = how => [server("/go/" + how), wait(2500)]
        const list = [
            { what: "cancelled in the middle, the same link again; then the rest comes", files: ["a1"], wanted: "whole",
              steps: [server("/mode/half"), link("a1"), onDisk(half), cancel(), ...again("a1"), ...lateAnswer("rest")] },
            { what: "cancelled in the middle, the same link again; then the server hangs up", files: ["a2"], wanted: "whole",
              steps: [server("/mode/half"), link("a2"), onDisk(half), cancel(), ...again("a2"), ...lateAnswer("end")] },
            { what: "cancelled before the answer, the same link again; then the answer comes", files: ["a3"], wanted: "whole",
              steps: [server("/mode/head"), link("a3"), held(), cancel(), ...again("a3"), ...lateAnswer("rest")] },
            { what: "the view closed in the middle, a new one, the same link; then the rest comes", files: ["a4"], wanted: "whole",
              steps: [server("/mode/half"), link("a4"), onDisk(half), closeView(), openView(), forget(), ...again("a4"), ...lateAnswer("rest")] },
            { what: "paused before the answer, resumed to the end; then the first answer comes", files: ["b1"], wanted: "whole",
              steps: [server("/mode/head"), link("b1"), held(), pause(), server("/mode/whole"), resume(), state(completed), ...lateAnswer("rest")] },
            { what: "paused before the answer, 503 comes, resumed", files: ["b2"], wanted: "whole",
              steps: [server("/mode/head"), link("b2"), held(), pause(), ...lateAnswer("refuse"), server("/mode/whole"), resume(), state(completed)] },
            { what: "paused in the middle, resumed to the end; then the first rest comes", files: ["b3"], wanted: "whole",
              steps: [server("/mode/half"), link("b3"), onDisk(half), pause(), server("/mode/whole"), resume(), state(completed), ...lateAnswer("rest")] },
            { what: "paused in the middle, resumed, 503", files: ["b4"], wanted: "none",
              steps: [server("/mode/half"), link("b4"), onDisk(half), pause(), server("/mode/refuse"), resume(), state(interrupted), wait(500)] },
            { what: "paused and resumed after the last byte", files: ["big"], wanted: "whole",
              steps: [server("/mode/whole"), link("big"), { until: () => record.receivedBytes === big }, pauseAndResume(),
                      { until: () => record.isTerminal }, wait(500)] },
            { what: "cancelled in the middle", files: ["c1"], wanted: "none",
              steps: [server("/mode/half"), link("c1"), onDisk(half), cancel(), ...lateAnswer("rest")] },
            { what: "cancelled before the answer", files: ["c2"], wanted: "none",
              steps: [server("/mode/head"), link("c2"), held(), cancel(), ...lateAnswer("rest")] },
            { what: "the connection breaks", files: ["c3"], wanted: "none",
              steps: [server("/mode/break"), link("c3"), state(interrupted), wait(500)] },
            { what: "nothing happens", files: ["c4"], wanted: "whole",
              steps: [server("/mode/whole"), link("c4"), state(completed), wait(500)] }
        ]
        for (let i = 0; i < 20; ++i)
            list.push({ what: "cancelled at some moment, the same link at once", files: ["r" + i], wanted: "whole",
                        steps: [server("/mode/slow"), link("r" + i), wait(any(700)), cancel(), clear(), link("r" + i), state(completed), wait(100)] })
        for (let i = 0; i < 20; ++i)
            list.push({ what: "paused and resumed at five moments", files: ["p" + i], wanted: "whole",
                        steps: [server("/mode/slow"), link("p" + i), wait(any(300)), pauseAndResume(), wait(any(300)), pauseAndResume(),
                                wait(any(300)), pauseAndResume(), wait(any(300)), pauseAndResume(), wait(any(300)), pauseAndResume(),
                                { until: () => record.isTerminal }, wait(100)] })
        return list
    }

    function begin() {
        const component = Qt.createComponent(Qt.resolvedUrl("../../before/DownloadsStore.qml"))
        if (component.status !== Component.Ready) {
            say({ error: component.errorString() })
            return
        }
        store = component.createObject(root, {
            downloadsDirectory: folder,
            platform: {
                fileExists: path => _downloadTest.fileExists(path),
                ensureDirectory: () => _downloadTest.ensureDownloadsDir()
            }
        })
        scenarios = plan()
        for (const one of scenarios)
            for (const name of one.files)
                _downloadTest.removeFile(path(name))
        say({ folder })
        nextScenario()
    }

    function nextScenario() {
        if (record?.isTerminal === false)
            record.cancel()
        store.clearDownloadHistory()
        scenario = scenarios.shift()
        if (!scenario) {
            say({ done: true })
            return
        }
        late = false
        left = 0
        steps = [server("/go/end"), ...scenario.steps]
        nextStep()
    }

    function nextStep() {
        step = steps.shift()
        if (step) {
            since = Date.now()
            if (step.act)
                step.act()
            clock.start()
            return
        }
        say({ what: scenario.what, wanted: scenario.wanted, files: scenario.files, late, left, state: states[record?.state],
              error: record?.errorString, chosen: record?.fileName, sizes: scenario.files.map(name => _downloadTest.fileSize(path(name))) })
        nextScenario()
    }

    Timer {
        id: clock

        interval: 5
        repeat: true
        onTriggered: {
            root.late = Date.now() - root.since > 30000
            if (!root.late && root.step.until && !root.step.until())
                return
            stop()
            if (root.late)
                root.steps = []
            root.nextStep()
        }
    }

    Loader {
        id: loader

        anchors.fill: parent
        active: false
        sourceComponent: MobileWebViewBackend {
            id: backend

            onDownloadRequested: (download, token) => {
                root.record = root.store.attachDownload(download, backend, token || "")
                root.requests += 1
            }
            onLoadedChanged: {
                if (loaded && !root.store)
                    root.begin()
            }
            Component.onCompleted: loadUrl(Server.base + "/page")
        }
    }

    Timer {
        running: true
        interval: 1500
        onTriggered: loader.active = true
    }
}
