.pragma library

// A page that starts to leave and stays, because the link is a download. Then it leaves.
function visits(canPause) {
    const plan = []
    const add = (name, more) => plan.push(Object.assign(
        { name, how: "tab", site: "light", beside: false, late: 0, pause: 0, frame: 0, download: 0, keep: false, press: false }, more))
    for (let round = 0; round < 10; ++round) {
        add("a page and a download", { download: 1 })
        add("a link after the download", { how: "link" })
    }
    return plan
}
