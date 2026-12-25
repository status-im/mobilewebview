# Building MobileWebView

## Library type: static vs dynamic

By default `MobileWebView` builds as a **shared** library, and as a **static** library on iOS (forced — iOS does not support dynamic libraries in app bundles).

| Platform | Default | Override |
|---|---|---|
| macOS | shared (`SHARED`) | `MOBILEWEBVIEW_STATIC_LIB=ON` → static |
| iOS | static (`STATIC`) | not overridable (always static) |
| Android | shared (`SHARED`) | `MOBILEWEBVIEW_STATIC_LIB=ON` → static |
| Windows, Linux | shared (`SHARED`) | `MOBILEWEBVIEW_STATIC_LIB=ON` → static |

### Build as static library

Pass `-DMOBILEWEBVIEW_STATIC_LIB=ON` to CMake:

```bash
qt-cmake -S test-app -B build/macos-static \
    -DCMAKE_BUILD_TYPE=Release \
    -DMOBILEWEBVIEW_STATIC_LIB=ON
cmake --build build/macos-static --parallel
```

### When to choose static vs dynamic

**Dynamic (default)**

- Smaller app binary if multiple targets share the library.
- On macOS, the `.dylib` is bundled inside the `.app`.
- On Android, the `.so` is packaged into the APK alongside Qt's own `.so` files.
- Easier to update the library without recompiling the host app.

**Static**

- Single self-contained binary — no `.dylib`/`.so` to deploy.
- Required on iOS.
- Slightly larger final binary but simpler deployment.
- On macOS, useful when distributing the app via a signed `.dmg` where dylib
  signing would otherwise need to be handled separately.

---

## QML resource embedding (`MOBILEWEBVIEW_SHADOW_BUILD`)

The `MOBILEWEBVIEW_SHADOW_BUILD` option (default `ON`) compiles the JavaScript bridge
scripts (`src/customwebview.qrc`) directly into the library binary via Qt's `AUTORCC`.
This means consumers do not need to ship separate resource files.

To disable (e.g. if you want to override the scripts at runtime):

```cmake
-DMOBILEWEBVIEW_SHADOW_BUILD=OFF
```

---

## Using MobileWebView in your own project

### Option 1 — add_subdirectory

The simplest approach. Copy (or `git submodule add`) the `mobilewebview/` directory
into your project, then:

```cmake
add_subdirectory(mobilewebview)

target_link_libraries(MyApp PRIVATE MobileWebView)
target_include_directories(MyApp PRIVATE mobilewebview/include)
```

On Android, also set the Java source directory on your app target:

```cmake
if(ANDROID)
    set_property(TARGET MyApp APPEND PROPERTY
        QT_ANDROID_PACKAGE_SOURCE_DIR "${MOBILEWEBVIEW_ANDROID_JAVA_DIR}"
    )
endif()
```

### Option 2 — install + find_package

Build and install the library to a prefix:

```bash
qt-cmake -S mobilewebview -B build/install \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/opt/MobileWebView
cmake --build build/install
cmake --install build/install
```

Then in your project:

```cmake
find_package(MobileWebView REQUIRED)
target_link_libraries(MyApp PRIVATE MobileWebView)
```

---

## Platform notes

### iOS

- Library type is **always** static regardless of `MOBILEWEBVIEW_STATIC_LIB`.
- Code signing is **not** applied to the library target; set signing attributes
  on the app target only.
- Requires Xcode generator (`-G Xcode`) and `CMAKE_SYSTEM_NAME=iOS`.
- Qt iOS kit requires `QT_HOST_PATH` pointing to the macOS tools kit.

### Android

- The library is compiled as a `.so` and packaged into the APK by `androiddeployqt`.
- `MobileWebView.java` (the JNI bridge) must be present in the Android build's
  Java source tree. `test-app/CMakeLists.txt` sets `QT_ANDROID_PACKAGE_SOURCE_DIR`
  to handle this automatically; replicate this in your own app's CMakeLists.
- `MOBILEWEBVIEW_ANDROID_JAVA_DIR` CMake variable is exported to the parent scope
  so the host app can reference it.
- Per-account storage and incognito mode require **WebView 113+** and the
  `androidx.webkit` artifact (MULTI_PROFILE). Incognito uses a named profile that
  is deleted on teardown; it is not fully in-memory like Apple off-the-record.
- Ensure your app's Gradle dependencies include `androidx.webkit:webkit` (1.11+).

### macOS

- Uses `WKWebView` via Objective-C++ (`src/darwin/`). Requires **macOS 14+**.
- The consumer's `CMAKE_OSX_DEPLOYMENT_TARGET` is respected and never written to
  its cache. If it is below 14.0, the library raises it to 14.0 for its own
  targets only. With `qt-cmake` and no explicit target, Qt's toolchain sets one
  (Qt 6.12: 14.4).
- Build trees configured before this behaviour may still cache 14.0 from the old
  forced value: reconfigure clean or pass `-DCMAKE_OSX_DEPLOYMENT_TARGET=<ver>`.
- Links `Foundation` and `WebKit` frameworks.
- Standard mode persists web data in a `WKWebsiteDataStore` keyed by `storageName`;
  incognito uses `nonPersistentDataStore`.

### Windows

- Uses WebView2 (`src/windows/`, [ADR 9](docs/adr/0009-windows-webview2.md)). Requires the
  **WebView2 Runtime 131+** on the user's machine: it is a part of Windows 11 and installed on most
  Windows 10. Without it `MobileWebViewCapabilities.available` is false and a
  `MobileWebViewBackend` stays blank. Find in page requires Runtime 139+.
- Build with MSVC 2022, and ship `MobileWebView.dll` next to the app. The test-app goes to `bin/` of
  the build directory:

```bash
cmake -S test-app -B build/windows -A x64 -DCMAKE_PREFIX_PATH=C:/Qt/6.12.1/msvc2022_64
cmake --build build/windows --config Release --parallel
```

- CMake downloads the WebView2 SDK, pinned by its hash. To build without a network, unpack the
  package yourself and pass `-DFETCHCONTENT_SOURCE_DIR_WEBVIEW2=<its directory>`.
- The loader of the SDK is linked in. Its license asks for its text (`LICENSE.txt` of the package)
  to be shipped with the app.
- Web data lies in `WebView2` under `QStandardPaths::AppLocalDataLocation`.

### Linux

- There is no engine yet: the library builds and links, `MobileWebViewCapabilities.available`
  is false, and a `MobileWebViewBackend` stays blank.
- The test-app goes to `bin/` of the build directory:

```bash
cmake -S test-app -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH=~/Qt/6.12.1/gcc_64
cmake --build build/linux --parallel
```

---

## Tests

`./run_tests.sh` runs everything on a Mac: the scripts (Node), the library (ctest) and the
Android Java code. On Windows and Linux configure with `-DBUILD_TESTING=ON` and run ctest in the
library's build directory:

```bash
ctest --test-dir build/linux/mobilewebview -C Release --output-on-failure
```

Tests that drive a live view derive from `EngineTest` (`mobilewebview/tests/enginetest.h`) and are
the same on every platform, but for those named after one (`tst_windows_*`). Without an engine they
are skipped, or fail when `MOBILEWEBVIEW_ENGINE_REQUIRED=1` says that there is one. What the engine
of one platform should do and does not yet stands in `mobilewebview/tests/engine_skips.txt` with the
reason.

The scenarios in `test-app/e2e` drive the whole test-app instead, on macOS and Windows. How to run
them and what they may do to the screen of your computer: [test-app/e2e/README.md](test-app/e2e/README.md).
