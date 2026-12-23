/* eslint-disable no-undef */
// Runs in PAGE world (injected as a user script). It seeds page-world globals
// and a DOM marker, then reacts to the isolated-world probe via the shared DOM:
// when data-probe-nonce changes it records what the page world can observe.
(function () {
  "use strict";

  window.__pageVar = "PAGE";
  window.__userscriptVar = "USERSCRIPT";

  function respond(root, nonce) {
    root.setAttribute("data-page-sees-bridge", typeof window.__bridgeVar);
    root.setAttribute("data-page-sees-userscript", typeof window.__userscriptVar);
    var apple = window.webkit && window.webkit.messageHandlers;
    root.setAttribute("data-page-sees-native", typeof window.qtbridge + " " + typeof (apple && apple.qtbridge));
    root.setAttribute("data-page-dom-marker", root.getAttribute("data-bridge-marker") || "null");
    root.setAttribute("data-page-nonce", nonce || "");
  }

  function look() {
    // In some engines the document is still empty when a user script runs.
    var root = document.documentElement;
    if (!root) {
      return;
    }
    root.setAttribute("data-userscript-var", "set");
    var nonce = root.getAttribute("data-probe-nonce");
    if (nonce && nonce !== root.getAttribute("data-page-nonce")) {
      respond(root, nonce);
    }
  }

  new MutationObserver(look).observe(document, {
    childList: true,
    subtree: true,
    attributes: true,
    attributeFilter: ["data-probe-nonce"],
  });
  look();
})();
