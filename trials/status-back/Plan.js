.pragma library

// Pages that stay alive although they were left: one that "back" brings again, one with a link to a download.
function visits(canPause) {
    const plan = []
    const add = (name, more) => plan.push(Object.assign(
        { name, how: "tab", site: "light", beside: false, late: 0, pause: 0, frame: 0, download: 0, keep: false, press: false }, more))
    for (let round = 0; round < 3; ++round) {
        add("light page")
        add("link on the light page", { how: "link" })
        add("back to the light page", { how: "back" })
        add("light page, a download", { download: 1 })
    }
    return plan
}
