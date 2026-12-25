.pragma library

const ROUNDS = 20
const ONLY = ""

// The kinds of visits take turns, so that a slow minute of the machine hits them all.
function visits(canPause) {
    const plan = []
    const add = (name, more) => plan.push(Object.assign(
        { name, how: "tab", site: "dapp", beside: false, late: 0, pause: 0, frame: 0, assign: 0, keep: false, press: false },
        more))
    for (let round = 0; round < ROUNDS; ++round) {
        add("new tab")
        add("reload", { how: "reload" })
        add("link within the site", { how: "link" })
        add("second tab beside", { beside: true })
        if (canPause) {
            add("new tab, app busy for 100 ms", { pause: 100 })
            add("reload, app busy for 100 ms", { how: "reload", pause: 100 })
        } else {
            add("new tab, answer 100 ms later", { late: 100 })
        }
        if (round % 2 === 0)
            add("new tab, answer 3 s later", { late: 3000 })
        add("light page", { site: "light", frame: round < 3 ? 1 : 0, assign: 1 })
        add("light page, reload", { site: "light", how: "reload" })
        // From the light page. One that the app never hears takes 45 s.
        if (round % 4 === 0)
            add("link to another site", { how: "link" })
    }
    for (let turn = 0; turn < 5; ++turn) {
        add("new tab, connect", { press: true })
        add("then reload, connect again", { how: "reload", keep: true, press: true })
    }
    return plan.filter(({ name }) => name.startsWith(ONLY))
}
