.pragma library

const ROUNDS = 20

// The kinds of visits take turns, so that a slow minute of the machine hits them all.
function visits(canPause, canForget) {
    const plan = []
    const add = (name, more) =>
        plan.push(Object.assign({ name, late: 0, pause: 0, again: false, cold: false, press: false }, more))
    for (let round = 0; round < ROUNDS; ++round) {
        add("new tab")
        add("reload", { again: true })
        for (const ms of [50, 100, 200, 400])
            add("answer " + ms + " ms later", { late: ms })
        add("new tab")
        if (canPause)
            for (const ms of [100, 200, 400])
                add("app busy for " + ms + " ms", { pause: ms })
        if (round % 2)
            add("answer 3000 ms later", { late: 3000 })
        else if (canForget)
            add("new tab, empty cache", { cold: true })
    }
    for (let turn = 0; turn < 5; ++turn) {
        add("new tab, then connect", { press: true })
        add("answer 3000 ms later, then connect", { late: 3000, press: true })
    }
    return plan
}
