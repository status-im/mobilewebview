// Android bridge bootstrap (runs in page world)
// Uses NativeBridge.postMessage() instead of webkit.messageHandlers
(function(invokeKey, origins) {
  'use strict';

  // The bridge belongs to the page, not to the frames inside it.
  if (window !== window.top) {
    return;
  }

  var TAG = '[QtBridge/android]';

  // The origins the host listed, null without a list. A page off the list gets no
  // bridge and no key. A page outside the web goes by its scheme, as in
  // locationOrigin() of origin_utils.h. Operators only: a page that ran first may
  // have replaced any function.
  var scheme = location.protocol;
  var web = scheme === 'https:' || scheme === 'http:' || scheme === 'blob:';
  if (origins && !isListed(web ? location.origin : scheme + '//')) {
    return;
  }

  function isListed(origin) {
    for (var i = 0; i < origins.length; i++) {
      if (matches(origins[i], origin)) {
        return true;
      }
    }
    return false;
  }

  // '*' stands for any run of characters.
  function matches(pattern, text) {
    var p = 0, t = 0, star = -1, resume = 0;
    while (t < text.length) {
      if (p < pattern.length && pattern[p] === '*') {
        star = p++;
        resume = t;
      } else if (p < pattern.length && pattern[p] === text[t]) {
        p++;
        t++;
      } else if (star >= 0) {
        p = star + 1;
        t = ++resume;
      } else {
        return false;
      }
    }
    while (p < pattern.length && pattern[p] === '*') {
      p++;
    }
    return p === pattern.length;
  }

  // Test if NativeBridge is available
  var bridgeAvailable = typeof NativeBridge !== 'undefined' &&
                        typeof NativeBridge.postMessage === 'function';
  
  if (!bridgeAvailable) {
    console.error(TAG, 'NativeBridge not available');
    return;
  }

  // Listen for requests from page world
  // Note: On Android we don't have content world isolation, so we use custom events
  document.addEventListener('__sq_req__', function(e) {
    if (typeof e.detail !== 'string') {
      console.error(TAG, 'Expected string detail, got:', typeof e.detail);
      return;
    }

    var packet = JSON.stringify({
      invokeKey: invokeKey,
      data: e.detail
    });
    
    try {
      NativeBridge.postMessage(packet);
    } catch (error) {
      console.error(TAG, 'Failed to post message:', error);
    }
  });

  // document.documentElement may be null when the script runs after onPageStarted
  (function poll(n) {
    var el = document.documentElement || document.querySelector('html');
    if (el) el.dataset.sqBridgeReady = '1';
    else if (n) setTimeout(poll, 5, n - 1);
    else console.error(TAG, 'Bridge ready timeout: DOM did not appear');
  })(200);
})('%INVOKE_KEY%', %ORIGINS%);
