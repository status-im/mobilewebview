cmake_minimum_required(VERSION 3.21)

project(MobileWebViewTest VERSION 1.0.0 LANGUAGES CXX)

if(APPLE)
    enable_language(OBJCXX)
endif()

if(CMAKE_SYSTEM_NAME MATCHES "Darwin" AND NOT CMAKE_SYSTEM_NAME MATCHES "iOS"
        AND (NOT CMAKE_OSX_DEPLOYMENT_TARGET OR CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS "14.0"))
    set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(QT NAMES Qt6 REQUIRED COMPONENTS Core)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Gui Qml Quick WebChannel Network HttpServer)

if(NOT APPLE AND NOT ANDROID)
    # Windows looks for MobileWebView.dll next to the program that needs it; on
    # Linux the program would share its name with the QML module's directory.
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

if(POLICY QTP0002)
    qt_policy(SET QTP0002 NEW)
endif()
if(POLICY QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../mobilewebview
                 ${CMAKE_CURRENT_BINARY_DIR}/mobilewebview)

qt_add_executable(MobileWebViewTest
    main.cpp
    agentcontrol.h
    agentcontrol.cpp
    downloadtestsupport.h
    downloadtestsupport.cpp
    openedfileintake.h
    openedfileintake_p.h
    openedfileintake.cpp
    samplefiles.h
    samplefiles.cpp
    testsite.h
    testsite.cpp
    viewjournal.h
    viewjournal.cpp
)

if(APPLE)
    target_sources(MobileWebViewTest PRIVATE openedfileintake_apple.mm)
elseif(ANDROID)
    target_sources(MobileWebViewTest PRIVATE openedfileintake_android.cpp)
else()
    target_sources(MobileWebViewTest PRIVATE openedfileintake_desktop.cpp)
endif()

qt_add_qml_module(MobileWebViewTest
    URI MobileWebViewTest
    VERSION 1.0
    RESOURCE_PREFIX /
    QML_FILES
        qml/main.qml
        qml/HomeScreen.qml
        qml/components/AppButton.qml
        qml/components/AppTextField.qml
        qml/components/FeatureCard.qml
        qml/components/ScreenScaffold.qml
        qml/components/VerdictBadge.qml
        qml/components/WebViewHost.qml
        qml/helpers/ProbeUtils.js
        qml/helpers/Theme.js
        qml/screens/NavigationScreen.qml
        qml/screens/FindScreen.qml
        qml/screens/ZoomScreen.qml
        qml/screens/CookiesScreen.qml
        qml/screens/LocalStorageScreen.qml
        qml/screens/ProfileIsolationScreen.qml
        qml/screens/DataClearingScreen.qml
        qml/screens/OriginScreen.qml
        qml/screens/ScriptsScreen.qml
        qml/screens/UserAgentScreen.qml
        qml/screens/RenderingScreen.qml
        qml/screens/DownloadsScreen.qml
        qml/screens/OpenedFileScreen.qml
        qml/screens/MessagesScreen.qml
        qml/screens/LinksScreen.qml
        qml/screens/MediaScreen.qml
        qml/screens/LocalFilesScreen.qml
        qml/screens/WalletScreen.qml
        qml/screens/CapabilitiesScreen.qml
    RESOURCES
        web/test_webchannel.html
        web/storage_profile_test.html
        web/local/page.html
        web/local/sibling.js
        web/site/archive.zip
        web/site/clip.mp4
        web/site/dapp.html
        web/site/dapp.js
        web/site/downloads.html
        web/site/form.html
        web/site/frame.html
        web/site/frames.html
        web/site/icon.png
        web/site/index.html
        web/site/kept.png
        web/site/media.html
        web/site/messages.html
        web/site/messages.js
        web/site/notes.txt
        web/site/page.pdf
        web/site/site.css
        web/site/square.html
        web/site/windows.html
        js/test_script.js
        js/qwebchannel.js
        js/wallet.js
        js/isolation_probe_script.js
        js/frame_mark.js
        js/top_mark.js
)

target_link_libraries(MobileWebViewTest PRIVATE
    MobileWebView
    Qt::Core
    Qt::Gui
    Qt::Qml
    Qt::Quick
    Qt::WebChannel
    Qt::Network
    Qt::HttpServer
)

target_include_directories(MobileWebViewTest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../mobilewebview/include
)

set_target_properties(MobileWebViewTest PROPERTIES
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

if(CMAKE_SYSTEM_NAME MATCHES "iOS")
    set_target_properties(MobileWebViewTest PROPERTIES
        XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED YES
        XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED YES
        XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic
        # Registers the app for "Open with" (Opened file screen).
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist.in"
    )
    if(DEFINED CMAKE_XCODE_ATTRIBUTE_DEVELOPMENT_TEAM)
        set_target_properties(MobileWebViewTest PROPERTIES
            XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${CMAKE_XCODE_ATTRIBUTE_DEVELOPMENT_TEAM}"
        )
    endif()
endif()

if(ANDROID)
    # The test-app manifest (VIEW filters for "Open with") and activity; the
    # library's org.mobilewebview sources are copied in by `make` (android.mk).
    set_property(TARGET MobileWebViewTest APPEND PROPERTY
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
    )
endif()
