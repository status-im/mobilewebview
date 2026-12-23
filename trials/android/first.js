NativeBridge.postMessage(JSON.stringify({ invokeKey: 'guess', data: 'direct ' + location.port }));
qt.webChannelTransport.send('bridged ' + location.port);
