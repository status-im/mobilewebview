cmake_minimum_required(VERSION 3.21)
project(BareWebView2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(WEBVIEW2 "${CMAKE_BINARY_DIR}/webview2")
file(DOWNLOAD "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.4402.50" "${WEBVIEW2}.zip"
    EXPECTED_HASH SHA256=ce932a5fc2e49a050839434eec3d31f8ff0b7cb8e2ffcc79cb541b256f4b1f2b)
file(ARCHIVE_EXTRACT INPUT "${WEBVIEW2}.zip" DESTINATION "${WEBVIEW2}")

add_executable(bare main.cpp)
target_include_directories(bare PRIVATE "${WEBVIEW2}/build/native/include")
target_link_libraries(bare PRIVATE "${WEBVIEW2}/build/native/x64/WebView2LoaderStatic.lib" shlwapi version advapi32 ole32 user32)
