# Trials for issue 38

Small programs that answer the open questions about Windows and Linux backends
on GitHub runners: does the engine show a page inside a Qt Quick window, does the
bridge stay hidden from the page, does `loadHtml` keep its base URL, does H.264 play.

This branch is never merged. Nothing here is library code.

- `windows/`: WebView2
- `linux/`: WebKitGTK 4.1 over X11
- `run.py`: serves the pages, starts a program with several settings, prints PASS and FAIL
- `repeats/`: runs a test many times and says how often it failed. `traced/` holds
  sources with traces and variants that only these runs use
- `mingw-check/`: compiles the Windows sources on a Mac or on Linux without a result,
  to find mistakes before a runner does:

```bash
docker build -t mwv-mingw-check trials/mingw-check
curl -sSLo /tmp/sdk.zip https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.4402.50
unzip -q /tmp/sdk.zip -d /tmp/webview2-sdk
docker run --rm -v "$PWD":/src:ro -v /tmp/webview2-sdk:/sdk:ro -v "$PWD/trials/mingw-check":/check:ro -w /src \
  -e EXTRA='-DQT_GUI_LIB -I/src/mobilewebview/include -I/src/mobilewebview/src' \
  mwv-mingw-check bash /check/check.sh c++17 mobilewebview/src/windows/*.cpp
```
