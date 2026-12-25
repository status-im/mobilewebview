.pragma library

const ROUNDS = 20

// The kinds of visits take turns, so that a slow minute of the machine hits them all.
function visits(canPause) {
    const plan = []
    const add = (name, more) => plan.push(Object.assign(
        { name, how: "tab", site: "dapp", beside: false, late: 0, pause: 0, keep: false, press: false }, more))
    for (let round = 0; round < ROUNDS; ++round) {
        add("new tab")
        add("reload", { how: "reload" })
        add("link within the site", { how: "link" })
        add("back", { how: "back" })
        add("second tab beside", { beside: true })
        if (canPause) {
            add("new tab, app busy for 100 ms", { pause: 100 })
            add("reload, app busy for 100 ms", { how: "reload", pause: 100 })
        } else {
            add("new tab, answer 100 ms later", { late: 100 })
        }
        add("light page", { site: "light" })
        add("light page, reload", { site: "light", how: "reload" })
    }
    for (let turn = 0; turn < 5; ++turn) {
        add("new tab, connect", { press: true })
        add("then reload, connect again", { how: "reload", keep: true, press: true })
    }
    return plan
}
