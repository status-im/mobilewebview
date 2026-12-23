// Bridge-side bootstrap (runs in the isolated bridge world)
// Listens to DOM events from the page world and forwards them to the native handler
(function(invokeKey) {
  'use strict';

  var TAG = '[QtBridge/bridge]';

  // Native code parses this in bridgemessage.cpp. The page cannot reach this
  // world, so it cannot name another origin. self.origin, unlike the origin in
  // location, is "null" for a sandboxed document.
  function withSender(body) {
    var frame = window === window.top ? 'main' : 'sub';
    return self.origin + '\n' + frame + '\n' + body;
  }

  // WKWebView and WebKitGTK give a message handler. WebView2 adds a function to
  // the running world, and that works from the next microtask on.
  var handlers = typeof webkit !== 'undefined' && webkit.messageHandlers;
  var post = handlers && handlers.qtbridge
    ? function(message) { handlers.qtbridge.postMessage(message); }
    : window.qtbridge;
  var waiting = [];

  function flush() {
    while (post && waiting.length > 0) {
      post(waiting.shift());
    }
  }

  function send(body) {
    waiting.push(withSender(body));
    flush();
  }

  Object.defineProperty(window, 'qtbridge', {
    configurable: true,
    get: function() { return post; },
    set: function(added) {
      queueMicrotask(function() {
        post = added;
        flush();
      });
    }
  });

  function forward(eventType, toBody) {
    document.addEventListener(eventType, function(e) {
      if (typeof e.detail !== 'string') {
        console.error(TAG, 'Expected string detail of', eventType, 'got:', typeof e.detail);
        return;
      }
      send(toBody(e.detail));
    });
  }

  forward('__sq_req__', function(data) {
    return JSON.stringify({ invokeKey: invokeKey, data: data });
  });

  // Inline Download envelope from page world — forward as-is (no WebChannel invokeKey).
  forward('__mwv_download__', function(envelope) {
    return envelope;
  });

  // Signal to pageWorld that bridge is ready to receive messages
  // Using DOM attribute instead of event to avoid race conditions between content worlds
  function markReady() {
    var root = document.documentElement;
    if (root) {
      root.dataset.sqBridgeReady = '1';
    }
    return !!root;
  }

  // Chromium starts scripts before the root element exists.
  if (!markReady()) {
    new MutationObserver(function(records, observer) {
      if (markReady()) {
        observer.disconnect();
      }
    }).observe(document, { childList: true });
  }

  console.log(TAG, 'Listener ready');
})('%INVOKE_KEY%');
