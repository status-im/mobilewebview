(() => {
  window.__runs = (window.__runs || 0) + 1;
  const call = location.port + ' run ' + window.__runs + ';';
  NativeBridge.postMessage(JSON.stringify({ invokeKey: 'guess', data: 'direct ' + call }));
  qt.webChannelTransport.send('bridged ' + call);
})();
