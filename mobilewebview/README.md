# MobileWebView

Cross-platform native WebView component for Qt/QML applications with WebChannel integration.

## Supported Platforms

- **Android** - Uses native Android WebView via JNI
- **iOS** - Uses WKWebView
- **macOS** - Uses WKWebView
- **Windows** - Uses WebView2, needs its Runtime 131 or newer
- **Linux** - Builds without an engine yet; `MobileWebViewCapabilities.available` is false

## Features

- Native WebView rendering on mobile platforms
- Qt WebChannel integration for JavaScript-to-C++ communication
- User scripts injection
- Origin-based security for message passing
- Seamless integration with Qt Quick
- Profile data clearing (`clearHttpCache`, `deleteAllCookies`, `clearDomStorage`, `clearProfileData`) and force reload (`reloadAndBypassCache`); full per-site wipe via `clearSiteData()` (gated by `clearSiteDataSupported`, see ADR 0004); completion signals and read-only `clearing` busy property for host UI
- Backend capabilities answerable without an instance via the `MobileWebViewCapabilities`
  statics — `isFindSupported()`, `hasNativeFindPanel()`, `isClearSiteDataSupported()` and
  `isInPageMediaPlaybackSupported()`, each mirrored as a property on both the singleton and
  `MobileWebViewBackend`
- `MobileWebViewCapabilities.available`: whether this machine has an engine at all. Without one a view stays
  blank and the host should browse with something else
- Renderer loss survives the app (Android): a dead renderer drops only its WebView, and
  `renderProcessGone(crashed, willRevive)` tells the host. The view comes back with its history when shown
  or reloaded; a load into a dead view starts it fresh, without the old history. A system kill under a shown
  view comes back at once, once per load or reload; a crash on screen waits for the host's reload. Hidden
  WebViews that are not playing audio leave their renderer's priority to the system. On Windows a dead
  renderer leaves the view as well, and a reload brings the page back
- `terminateRenderer()` ends the renderer shared by every WebView of the same storage profile in the process
  (all of them where WebView runs a single renderer), API 29+
- Back/forward history hand-over between views of one app process: `saveState()` / `restoreState()` (Android).
  The bytes are in-memory only, never to be persisted; for an off-the-record view they hold its private
  history
- `playingAudio`: whether the page plays audible media (Android, Windows). On Android Web Audio and media
  autoplaying inside a shadow root without `play()` are not seen
- Capabilities for the above: `isPlayingAudioSupported()`, `isStateRestoreSupported()`,
  `isTerminateRendererSupported()`

## Usage

### CMake Integration

```cmake
add_subdirectory(path/to/MobileWebView)
target_link_libraries(YourApp PRIVATE MobileWebView)
```

### QML Usage

```qml
import MobileWebView 1.0

MobileWebViewBackend {
    id: webView
    anchors.fill: parent
    url: "https://example.com"
    
    webChannel: WebChannel {
        id: channel
        registeredObjects: [myObject]
    }
    
    Component.onCompleted: {
        installMessageBridge("appBridge", ["https://example.com"], "invokeKey")
    }
}
```

## Building

### Requirements

- Qt 6.x with Core, Qml, Gui, Quick, WebChannel modules
- CMake 3.19+
- Platform-specific SDK (Xcode for Apple, Android NDK for Android)

### Build Options

| Option | Default | Description |
|--------|---------|-------------|
| `MOBILEWEBVIEW_STATIC_LIB` | OFF | Build as static library |
| `MOBILEWEBVIEW_SHADOW_BUILD` | ON | Bundle QML resources |

### Android Notes

For Android, you need to include the Java sources in your project. The path is exported as `MOBILEWEBVIEW_ANDROID_JAVA_DIR`.

## Architecture

```
MobileWebView/
├── include/MobileWebView/         # Public API
├── src/
│   ├── common/                    # Platform-independent code
│   ├── darwin/                    # iOS/macOS implementation (WKWebView)
│   ├── android/                   # Android implementation (JNI)
│   ├── windows/                   # Windows implementation (WebView2)
│   ├── unavailable/               # Stands in where there is no engine
│   └── js/                        # JavaScript bridge scripts
└── android/                       # Android Java sources
```

## License

Same as the parent project.
