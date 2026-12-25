"use strict";

// Tells whose wallet the page has got and when, through an attribute that every world can read.
// In the address, #late=<ms>: the first message to the app leaves that much later.
// #pause=<ms>: right after the page is born, the app does nothing else for that long.
(() => {
    // The library may run the scripts of a page twice.
    if (window.top !== window || window.standProbe)
        return;
    window.standProbe = true;
    const wanted = new URLSearchParams(location.hash.slice(1));
    const late = Number(wanted.get("late"));
    const pause = Number(wanted.get("pause"));
    const now = () => Math.round(performance.now());
    const seen = { hash: location.hash, born: performance.timeOrigin, start: now(), owners: [], announced: [] };
    const whose = (provider) =>
        !provider ? "nobody" : provider.isStatus ? "Status" : provider.isMetaMask ? "MetaMask SDK" : "another";
    const tell = () => {
        seen.owner = whose(window.ethereum);
        seen.accounts = document.getElementById("accounts")?.textContent;
        seen.now = now();
        document.documentElement?.setAttribute("data-stand", JSON.stringify(seen));
    };

    // ethereum_injector.js puts the object of the web channel here, once the app has answered.
    let provider;
    Object.defineProperty(window, "ethereumProvider", {
        configurable: true,
        enumerable: true,
        get: () => provider,
        set(value) {
            provider = value;
            seen.answered ??= now();
            tell();
        },
    });
    // Both wallets send this once they are on window.ethereum.
    window.addEventListener("ethereum#initialized", () => {
        seen.owners.push([now(), whose(window.ethereum)]);
        tell();
    });
    window.addEventListener("eip6963:announceProvider", ({ detail }) => {
        seen.announced.push([now(), detail.info.name, whose(detail.provider)]);
        tell();
    });
    document.addEventListener("DOMContentLoaded", () => {
        seen.parsed = now();
        seen.ownerAtParsed = whose(window.ethereum);
        tell();
    });
    window.addEventListener("load", () => {
        seen.load = now();
        seen.ownerAtLoad = whose(window.ethereum);
        tell();
    });
    window.addEventListener("pageshow", ({ persisted }) => {
        seen.restored = persisted;
        tell();
    });
    setInterval(tell, 200);

    if (pause)
        console.log("stand: pause " + pause);
    if (late) {
        const transport = window.qt?.webChannelTransport;
        seen.late = transport ? late : "no transport yet";
        let first = true;
        if (transport)
            window.qt.webChannelTransport = {
                send(message) {
                    if (!first)
                        return transport.send(message);
                    first = false;
                    setTimeout(() => transport.send(message), late);
                },
                get onmessage() { return transport.onmessage; },
                set onmessage(listener) { transport.onmessage = listener; },
            };
    }
    tell();
})();
