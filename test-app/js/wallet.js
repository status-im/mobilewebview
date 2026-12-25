// The wallet of the app on the pages of dApps: window.ethereum (EIP-1193), and an announcement for those
// that look for wallets (EIP-6963). The app answers over the web channel.
(() => {
  'use strict';

  function start(channel) {
    const wallet = channel.objects.wallet;
    const waiting = new Map();
    const listeners = new Map();
    const listenersOf = (event) => listeners.get(event) || [];
    let last = 0;

    const provider = {
      isMetaMask: wallet.name === 'MetaMask',
      request: ({ method, params = [] }) => new Promise((resolve, reject) => {
        waiting.set(++last, { resolve, reject });
        wallet.ask(JSON.stringify({ id: last, method, params }));
      }),
      // As EventEmitter of Node.js.
      on: (event, listener) => {
        listeners.set(event, [...listenersOf(event), listener]);
        return provider;
      },
      removeListener: (event, listener) => {
        const place = listenersOf(event).lastIndexOf(listener);
        listeners.set(event, listenersOf(event).filter((one, index) => index !== place));
        return provider;
      },
    };

    // The only event: the chain never changes.
    wallet.accountsChanged.connect((accounts) => {
      listenersOf('accountsChanged').forEach((listener) => listener(accounts));
    });

    wallet.answered.connect((answer) => {
      const { id, result, error } = JSON.parse(answer);
      const { resolve, reject } = waiting.get(id);
      waiting.delete(id);
      if (error) reject(Object.assign(new Error(error.message), error));
      else resolve(result);
    });
    wallet.start();

    const info = {
      uuid: '5b2c1c8e-0f3d-4f43-9d0c-7a4f0c1f6e52',
      name: wallet.name,
      icon: 'data:image/svg+xml,<svg xmlns="http://www.w3.org/2000/svg"/>',
      rdns: wallet.rdns,
    };
    const announce = () => window.dispatchEvent(
      new CustomEvent('eip6963:announceProvider', { detail: Object.freeze({ info, provider }) }));
    window.ethereum = provider;
    window.addEventListener('eip6963:requestProvider', announce);
    announce();
  }

  const connect = () => new QWebChannel(window.qt.webChannelTransport, start);
  if (window.qt && window.qt.webChannelTransport) connect();
  else window.addEventListener('qtWebChannelReady', connect, { once: true });
})();
