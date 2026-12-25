"use strict";

// Tells whose wallet the page has got and when, through an attribute that every world can read.
// In the address, #late=<ms>: the first message to the app leaves that much later.
// #pause=<ms>: right after the page is born, the app does nothing else for that long.
// #frame=1: puts a frame of the same site on the page and says whose wallet it has got.
// #assign=1: puts a wallet of its own into window.ethereum as strict code does, and says what came of it.
(() => {
    // The library may run the scripts of a page twice.
    if (window.top !== window)
        return;
    if (window.standProbe) {
        window.standProbe.ranAgain = [...(window.standProbe.ranAgain ?? []), Math.round(performance.now())];
        return;
    }
    const wanted = new URLSearchParams(location.hash.slice(1));
    const late = Number(wanted.get("late"));
    const pause = Number(wanted.get("pause"));
    const now = () => Math.round(performance.now());
    const seen = { hash: location.hash, born: performance.timeOrigin, start: now(), owners: [], announced: [] };
    window.standProbe = seen;
    if (document.readyState === "complete")
        seen.load = seen.start;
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
    // The first request goes out the moment our wallet is there.
    const ask = () => {
        if (seen.early || !window.ethereum?.isStatus)
            return;
        const early = seen.early = { asked: now() };
        window.ethereum.request({ method: "eth_chainId" }).then(
            (result) => Object.assign(early, { got: now(), result }),
            (error) => Object.assign(early, { got: now(), error })).then(tell);
    };
    setTimeout(() => {
        const later = seen.later = { asked: now(), owner: whose(window.ethereum) };
        window.ethereum?.request({ method: "eth_chainId" }).then(
            (result) => Object.assign(later, { got: now(), result }),
            (error) => Object.assign(later, { got: now(), error })).then(tell);
    }, 1500);
    // Both wallets send this once they are on window.ethereum.
    window.addEventListener("ethereum#initialized", () => {
        seen.owners.push([now(), whose(window.ethereum)]);
        ask();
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
        if (wanted.get("assign") === "1")
            setTimeout(() => {
                seen.assign = { before: whose(window.ethereum) };
                try {
                    window.ethereum = { isAnother: true };
                } catch (error) {
                    seen.assign.error = String(error);
                }
                seen.assign.after = whose(window.ethereum);
                tell();
            }, 1000);
        tell();
        if (wanted.get("frame") !== "1")
            return;
        const frame = document.createElement("iframe");
        frame.src = location.pathname + "?frame";
        frame.onload = () => {
            const inside = () => [whose(frame.contentWindow.ethereum), Boolean(frame.contentWindow.ethereumProvider)];
            const atLoad = inside();
            setTimeout(() => {
                seen.frame = { atLoad, later: inside() };
                tell();
            }, 5000);
        };
        document.body.append(frame);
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
