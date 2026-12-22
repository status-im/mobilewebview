# Trials for issue 38

Small programs that answer the open questions about Windows and Linux backends
on GitHub runners: does the engine show a page inside a Qt Quick window, does the
bridge stay hidden from the page, does `loadHtml` keep its base URL, does H.264 play.

This branch is never merged. Nothing here is library code.

- `windows/`: WebView2
- `linux/`: WebKitGTK 4.1 over X11
- `run.py`: serves the pages, starts a program with several settings, prints PASS and FAIL
