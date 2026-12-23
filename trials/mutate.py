"""Breaks the Windows engine on purpose, to see that the tests notice it."""

import pathlib

SOURCES = pathlib.Path("mobilewebview/src/windows")

EDITS = {
    # A click in the scene does not tell that the page has lost the keyboard.
    "hostwindow.cpp": [("        it->page = nullptr;\n        if (IsChild(window, GetFocus()))\n", "        if (IsChild(window, GetFocus()))\n")],
    # stop() of a load that waits says that nothing is loaded.
    "mobilewebviewbackend_windows.cpp": [("            m_page->navigation.failLoad();\n        m_page->view->web->Stop();",
                                          "        {\n            setLoading(false);\n            setLoaded(false);\n            setLoadProgress(0);\n        }\n        m_page->view->web->Stop();")],
    # The host as people read it.
    "webview2sitedata.cpp": [("origin.host(QUrl::FullyEncoded)", "origin.host()")],
    # Scripts of an old installation stay.
    "webview2bridge.cpp": [("        else\n            remove(script); // others are there meanwhile\n", "")],
    # The folder is asked for at the end, and any folder goes.
    "webview2runtime.cpp": [("    if (QDir(folder).dirName().startsWith(kPrivateFolder))\n        shared()", "    shared()")],
    "webview2view.cpp": [("        WebView2Runtime::removeAfterEngine(endingFolder);",
                          "        WebView2Runtime::removeAfterEngine(textOf(profile.Get(), &ICoreWebView2Profile::get_ProfilePath));")],
}

for name, edits in EDITS.items():
    path = SOURCES / name
    text = path.read_bytes().decode().replace("\r\n", "\n")
    for old, new in edits:
        if text.count(old) != 1:
            raise SystemExit(f"{name}: found {text.count(old)} times: {old!r}")
        text = text.replace(old, new)
    path.write_bytes(text.encode())
    print("changed", name)
