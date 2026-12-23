cmake_minimum_required(VERSION 3.19)
project(MobileWebView LANGUAGES CXX)

option(MOBILEWEBVIEW_STATIC_LIB "Build MobileWebView as a static library" OFF)
option(MOBILEWEBVIEW_SHADOW_BUILD "Bundle QML resources into the library" ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(CMAKE_SYSTEM_NAME MATCHES "Darwin" AND NOT CMAKE_SYSTEM_NAME MATCHES "iOS"
        AND (NOT CMAKE_OSX_DEPLOYMENT_TARGET OR CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS "14.0"))
    message(STATUS "MobileWebView: raising macOS deployment target "
        "'${CMAKE_OSX_DEPLOYMENT_TARGET}' to 14.0 for its own targets")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0")
endif()

include(CTest)

if(WIN32 AND PROJECT_IS_TOP_LEVEL)
    # Windows looks for MobileWebView.dll next to the program that needs it.
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

find_package(QT NAMES Qt6 REQUIRED COMPONENTS Core)
find_package(Qt${QT_VERSION_MAJOR} COMPONENTS
    Core Qml Gui Quick WebChannel REQUIRED)

# Determine library type
if(MOBILEWEBVIEW_STATIC_LIB)
    set(LIB_TYPE STATIC)
else()
    set(LIB_TYPE SHARED)
endif()

# iOS apps link static libraries into the app bundle. Building this target as a
# shared library on iOS pulls in Qt's iOS platform plugin into libMobileWebView
# and can fail to link with unresolved `_main`.
if(CMAKE_SYSTEM_NAME MATCHES "iOS")
    set(LIB_TYPE STATIC)
endif()

if(MOBILEWEBVIEW_SHADOW_BUILD)
    set(MOBILEWEBVIEW_QRC_COMPILED src/customwebview.qrc)
endif()

set(MOBILEWEBVIEW_COMMON_SOURCES
    include/MobileWebView/mobilewebviewbackend.h
    include/MobileWebView/mobilewebviewcapabilities.h
    include/MobileWebView/mobilewebviewdownload.h
    include/MobileWebView/mobilewebviewglobal.h
    src/common/mobilewebviewbackend.cpp
    src/common/mobilewebviewcapabilities.cpp
    src/common/mobilewebviewdownload.cpp
    src/common/mobilewebviewbackend_p.h
    src/common/snapshotitem.h
    src/common/snapshotitem.cpp
    src/common/snapshotimageprovider.h
    src/common/snapshotimageprovider.cpp
    src/common/bridgemessage.h
    src/common/bridgemessage.cpp
    src/common/origin_utils.h
    src/common/origin_utils.cpp
    src/common/readgrant.h
    src/common/readgrant.cpp
    src/common/focus_policy.cpp
    src/common/inlinedownloadcodec.h
    src/common/inlinedownloadcodec.cpp
    src/common/inlinedownloadmessage.h
    src/common/inlinedownloadmessage.cpp
    src/common/inlinedownloadwriter.h
    src/common/inlinedownloadwriter.cpp
    src/common/downloadtransfer.h
    src/common/downloadpolicy.h
    src/common/downloadpolicy.cpp
    src/common/downloadregistry.h
    src/common/downloadregistry.cpp
    src/common/freezecontroller.h
    src/common/freezecontroller.cpp
    src/common/userscript_utils.h
    src/common/userscript_utils.cpp
    src/common/pagescripts.h
    src/common/pagescripts.cpp
    src/common/webchanneltransport.h
    src/common/webchanneltransport.cpp
    src/common/storage_profile_utils.h
    src/common/storage_profile_utils.cpp
    src/common/android_js_result.h
    src/common/android_js_result.cpp
)

set(MOBILEWEBVIEW_DARWIN_SOURCES
    src/darwin/mobilewebviewbackend_darwin.mm
    src/darwin/mobilewebviewcapabilities_darwin.mm
    src/darwin/navigationdelegate.h
    src/darwin/navigationdelegate.mm
    src/darwin/downloaddelegate.h
    src/darwin/downloaddelegate.mm
    src/darwin/dataclearops.h
    src/darwin/dataclearops.mm
    src/darwin/snapshotcapture.h
    src/darwin/snapshotcapture.mm
    src/darwin/userscripts.h
    src/darwin/userscripts.mm
    src/darwin/origin_utils.h
    src/darwin/origin_utils.mm
    src/darwin/dispatch_utils.h
)

set(MOBILEWEBVIEW_PLATFORM_SOURCES "")
set(MOBILEWEBVIEW_PLATFORM_LIBS "")

if(CMAKE_SYSTEM_NAME MATCHES "Darwin")
    find_library(Foundation Foundation REQUIRED)
    find_library(WebKit WebKit REQUIRED)
    list(APPEND MOBILEWEBVIEW_PLATFORM_SOURCES ${MOBILEWEBVIEW_DARWIN_SOURCES})
    list(APPEND MOBILEWEBVIEW_PLATFORM_LIBS ${Foundation} ${WebKit})

elseif(CMAKE_SYSTEM_NAME MATCHES "iOS")
    list(APPEND MOBILEWEBVIEW_PLATFORM_SOURCES ${MOBILEWEBVIEW_DARWIN_SOURCES})
    # Link by framework name (not absolute SDK path) so switching between
    # iphoneos and iphonesimulator does not retain stale framework locations.
    list(APPEND MOBILEWEBVIEW_PLATFORM_LIBS
        "-framework UIKit"
        "-framework Foundation"
        "-framework WebKit"
    )

elseif(CMAKE_SYSTEM_NAME MATCHES "Android")
    list(APPEND MOBILEWEBVIEW_PLATFORM_SOURCES
        src/android/mobilewebviewbackend_android.cpp
        src/android/mobilewebviewcapabilities_android.cpp
    )

elseif(MSVC)
    include(cmake/WebView2.cmake)
    list(APPEND MOBILEWEBVIEW_PLATFORM_LIBS WebView2Loader)
    list(APPEND MOBILEWEBVIEW_PLATFORM_SOURCES
        src/unavailable/unavailablebackend.h
        src/unavailable/unavailablebackend.cpp
        src/windows/hostwindow.h
        src/windows/hostwindow.cpp
        src/windows/mobilewebviewbackend_windows.cpp
        src/windows/mobilewebviewcapabilities_windows.cpp
        src/windows/webview2bridge.h
        src/windows/webview2bridge.cpp
        src/windows/webview2content.h
        src/windows/webview2content.cpp
        src/windows/webview2devtools.h
        src/windows/webview2devtools.cpp
        src/windows/webview2downloads.h
        src/windows/webview2downloads.cpp
        src/windows/webview2find.h
        src/windows/webview2find.cpp
        src/windows/webview2headers.h
        src/windows/webview2navigation.h
        src/windows/webview2navigation.cpp
        src/windows/webview2runtime.h
        src/windows/webview2runtime.cpp
        src/windows/webview2sitedata.h
        src/windows/webview2sitedata.cpp
        src/windows/webview2support.h
        src/windows/webview2view.h
        src/windows/webview2view.cpp
    )

else()
    # No engine here yet: the library builds, and isAvailable() says no.
    list(APPEND MOBILEWEBVIEW_PLATFORM_SOURCES
        src/unavailable/unavailablebackend.h
        src/unavailable/unavailablebackend.cpp
        src/unavailable/mobilewebviewbackend_unavailable.cpp
        src/unavailable/mobilewebviewcapabilities_unavailable.cpp
    )
endif()

add_library(MobileWebView ${LIB_TYPE}
    ${MOBILEWEBVIEW_QRC_COMPILED}
    ${MOBILEWEBVIEW_COMMON_SOURCES}
    ${MOBILEWEBVIEW_PLATFORM_SOURCES}
)

if(CMAKE_SYSTEM_NAME MATCHES "iOS")
    # Only the final app target needs signing on iOS.
    set_target_properties(MobileWebView PROPERTIES
        XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED NO
        XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED NO
    )
endif()

target_compile_features(MobileWebView PRIVATE cxx_std_17)

if(LIB_TYPE STREQUAL "STATIC")
    target_compile_definitions(MobileWebView PUBLIC MOBILEWEBVIEW_STATIC)
else()
    target_compile_definitions(MobileWebView PRIVATE MOBILEWEBVIEW_LIBRARY)
endif()

target_link_libraries(MobileWebView PUBLIC
    Qt::Core
    Qt::Qml
    Qt::Gui
    Qt::Quick
    Qt::WebChannel
)

if(MOBILEWEBVIEW_PLATFORM_LIBS)
    target_link_libraries(MobileWebView PRIVATE ${MOBILEWEBVIEW_PLATFORM_LIBS})
endif()

target_include_directories(MobileWebView PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_include_directories(MobileWebView PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(CMAKE_SYSTEM_NAME MATCHES "Android")
    set(MOBILEWEBVIEW_ANDROID_JAVA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
        CACHE PATH "Path to MobileWebView Android sources")
    if(NOT PROJECT_IS_TOP_LEVEL)
        set(MOBILEWEBVIEW_ANDROID_JAVA_DIR "${MOBILEWEBVIEW_ANDROID_JAVA_DIR}" PARENT_SCOPE)
    endif()
endif()

install(TARGETS MobileWebView
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)
install(DIRECTORY include/MobileWebView DESTINATION include)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
