(function () {
  "use strict";

  // User script is injected in page world and shares globals with the page.
  window.__userscriptVar = "USERSCRIPT";

  function mark() {
    document.documentElement.setAttribute("data-userscript-var", "set");
  }
  if (document.documentElement) {
    mark();
  } else {
    // Some engines run it before the document has an element.
    new MutationObserver(function (changes, observer) {
      if (!document.documentElement)
        return;
      observer.disconnect();
      mark();
    }).observe(document, { childList: true });
  }
})();
