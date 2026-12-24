# 9. The Windows engine: WebView2

Date: 2026-12-23

## Status

Accepted

## Context

The library had no engine on Windows. The system offers one: the **WebView2
Runtime**, a Chromium that is a part of Windows 11, was rolled out to Windows 10
and updates itself. A program talks to it through COM and gets a view, which is a
window of another process inside a window of the program.

Four of its ways shape the code, because the engines of the other platforms do
not share them:

- Everything is asynchronous, the creation of a view too. Answers and events come
  as callbacks on the GUI thread, in which a program may neither close the view
  nor run an event loop.
- All views of a program share one browser process and one data folder; profiles
  in that folder keep their data apart.
- It acts as a browser until told otherwise: SmartScreen sends the addresses of
  pages to Microsoft, crash reports leave the machine, browser keys work and
  passwords are saved.
- It has no call for a part of what this library promises (scripts in an isolated
  world, the titles of the history, the data of one site). The DevTools Protocol
  of the view has.

## Decision

**Runtime.** The library uses the Runtime of the system, 131.0.2903 or newer: the
oldest one it was tested on. Without it `MobileWebViewCapabilities.available` is
false and a `MobileWebViewBackend` stays blank, so a host asks before it makes a
view. The loader is linked in, so a program ships no DLL for it.

**The start.** An empty page in the default profile opens the engine, and the views of
the host wait for it. The engine of Runtime 158 stands still for five seconds when its
first profile has a name: in one start of eight, and in each one when nothing of it is in
the file cache, as after a boot. A program with nothing but a WebView2 shows the same. The
empty page costs 0.1 s. In a new data folder the engine stands still after such a page, so
there is none.

**Storage Profiles** (ADR 0001). All data lies in `<local data of the app>/WebView2`,
or where `WEBVIEW2_USER_DATA_FOLDER`, a variable of WebView2 itself, says.
A partition is a WebView2 profile named by the UUIDv5 of `storageName`, the one
that Apple platforms use too. An incognito view is an InPrivate view with a random
profile name of its own, since InPrivate views of one name share their data. The
engine makes a folder for such a profile all the same. The library removes it when
the browser process ends, which is seconds after the last profile has closed, or
at the next start of the engine.

**A Storage Profile stays open** for 35 seconds after its last view. The engine writes
new cookies to the disk every 30 seconds and when it closes a profile, which it does with
the last view: a view that opens the profile again at once would miss the newest. So an
empty view, which comes up before the first one of the host and is never shown, keeps the
profile open. It costs one process more for each Storage Profile in use, with some 20 MB
of its own. Session cookies stay as long.

**An incognito profile** closes with its view, and all that it kept goes. Another
incognito view gets its name five seconds later, since the engine may need one to close a
profile. With a new name for each view the engine would hold 4 MB for every closed one.
And if it deletes the profile of a closed view, the page of the next one has to wait: over
3 s one time in seven, and a minute or more at worst.

**What a browser does by itself is shut** before the first load: SmartScreen, crash
reports, autofill, password saving, browser and zoom keys, swipe navigation, the
status bar, web messages and host objects. DevTools open only in a debug build of
the library.

**Bridge.** The bridge scripts run in the isolated world `MobileWebViewBridge`
through the DevTools Protocol, and a binding that only this world has carries the
messages. The `Runtime` domain stays off, because a page can tell that it is on.

**Loads.** HTML with an http(s) base URL is the answer to a request for that URL, so
the page gets its origin; other HTML goes through `NavigateToString`. In a private view
Runtime 131 makes https of http by itself, so the origin is https there. Every request
for a `file:` address is checked against the Read Grant (ADR 0007), and `loadUrl()`
refuses such an address.

**Downloads** (ADR 0005). A file of the page is held until the host accepts the
Download Request. An address that the host names is loaded in a hidden view of the
same Storage Profile that makes a file of the answer, so the request carries the
cookies and the HTTP User Agent of a page; it goes past service workers. An HTTP
error ends the Download as Interrupted, as on Android. The engine goes on with a
broken transfer by itself, up to five times and each time as a new download: the
library puts them together, so the host sees one Download all the while. Of several
with one address the one goes on that broke off at the byte where the new one starts.
When two break off at the same moment, the engine may forget one, or both, without a
word: 131 seldom does, 158 nearly always. So a broken Download that does not go on ends
as Interrupted after half a minute, and one that went on and stands after two.

**Window.** The view is a child window of the Quick window. Without one it waits in a
window that is never shown. A hidden view goes there for its Snapshot too, since
WebView2 draws only visible views. A native event filter keeps the Qt window active
while the page has the keyboard, and gives it back to the page when the user returns
to the program.

**A view without a page**, because the host closed it or changed its profile before the
first load, closes a second later. The engine of Runtime 131 can end when such a view
closes within some 0.3 s of its creation, and takes every other view with it; that of
Runtime 158 does not.

**Lost processes.** A lost renderer leaves the view: `renderProcessGone(true, false)`
is emitted, and a reload brings the page back. The end of the browser process takes
the view and the running Downloads with it, and the next load makes a new view.

## Consequences

- The engine changes without a release of ours. The tests run on the Runtimes that
  the two Windows images of the CI have, today 158 and 131.
- The Runtime still talks to Microsoft for itself: in a new data folder it first asks
  `config.edge.skype.com` for its configuration, with an id and the versions of itself
  and of Windows, but with no address of a page. WebView2 has no option against that.
  The policy `ExperimentationAndConfigurationServiceControl` of an administrator stops
  it, and so does the browser flag `--disable-background-networking`.
- Find in page needs Runtime 139; `findSupported` tells.
- Left to the engine: the context menu, dialogs of scripts and of HTTP
  authentication, permission prompts, error pages (on the one for a bad certificate
  the user can go on), the question before another program opens, zoom by a pinch
  and the rule when a page may play sound without a click. The text size that the
  user sets in Windows is not followed.
- A program that ends gives the engine ten seconds to write the newest cookies. On a
  machine that stalls for longer they are lost.
- A held Download already receives: until the host answers, the bytes lie in a
  temporary file in the data folder, for an incognito view too.
- `clearSiteData()` clears the host of the page and the cookies it is sent; other
  hosts of the domain keep the rest. The HTTP cache cannot be cleared for one site,
  so it goes for the whole Storage Profile.
- HTML without an http(s) base URL is limited to 2 MB. HTML with one is known by its
  address: a step back to a page of the server at the same address shows the HTML.
- User scripts may run before `document.documentElement` exists. One that is only for
  the main frame runs inside a block: `let`, `const` and `class` at its top level
  stay in it, and a `"use strict"` at its start does nothing.
- A page can tell that it is in a WebView2: `chrome.webview` is there even with web
  messages shut.
- QML shortcuts do not fire while the page has the keyboard, as on macOS.
- The first view of a program takes longest, since it starts the browser process: on a CI
  machine 0.7 s, some 3 s as after a boot, and 25 s the most if it had never run the engine.
  A next one takes some 0.1 s, an incognito one 0.2 s, or 1 to 2 s if its profile is new.
