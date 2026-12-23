# The WebView2 SDK as the target WebView2Loader. The loader is linked in, so a
# program needs no DLL beside it; the engine itself, the WebView2 Runtime, is a
# part of Windows 11 and installed on most Windows 10.
#
# To build without a network, unpack the package yourself and pass
# -DFETCHCONTENT_SOURCE_DIR_WEBVIEW2=<its directory>.
include(FetchContent)

FetchContent_Declare(webview2
    URL https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.4402.50
    URL_HASH SHA256=ce932a5fc2e49a050839434eec3d31f8ff0b7cb8e2ffcc79cb541b256f4b1f2b
    DOWNLOAD_NAME webview2.zip
)
FetchContent_MakeAvailable(webview2)

string(TOLOWER "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}" webview2_arch)
# Global, because a static MobileWebView passes it on to the program.
add_library(WebView2Loader STATIC IMPORTED GLOBAL)
set_target_properties(WebView2Loader PROPERTIES
    IMPORTED_LOCATION "${webview2_SOURCE_DIR}/build/native/${webview2_arch}/WebView2LoaderStatic.lib"
    INTERFACE_INCLUDE_DIRECTORIES "${webview2_SOURCE_DIR}/build/native/include"
    INTERFACE_LINK_LIBRARIES "advapi32;ole32;shlwapi;user32;version"
)
