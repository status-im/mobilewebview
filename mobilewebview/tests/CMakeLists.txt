find_package(QT NAMES Qt6 REQUIRED COMPONENTS Core Test WebChannel)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Network Test WebChannel)

# The common code without an engine: the program that links it brings its own
# createPlatformBackend() and capability answers.
list(TRANSFORM MOBILEWEBVIEW_COMMON_SOURCES PREPEND "../" OUTPUT_VARIABLE common_sources)
add_library(mobilewebview_common STATIC
    ${common_sources}
    ../src/customwebview.qrc
)
target_compile_definitions(mobilewebview_common PUBLIC MOBILEWEBVIEW_STATIC)
target_include_directories(mobilewebview_common PUBLIC
    ../include
    ../src
    ../src/common
)
target_link_libraries(mobilewebview_common PUBLIC
    Qt::Core
    Qt::Gui
    Qt::Qml
    Qt::Quick
    Qt::WebChannel
)

add_executable(tst_unavailable_backend
    tst_unavailable_backend.cpp
    ../src/unavailable/unavailablebackend.cpp
    ../src/unavailable/mobilewebviewbackend_unavailable.cpp
    ../src/unavailable/mobilewebviewcapabilities_unavailable.cpp
)
target_link_libraries(tst_unavailable_backend PRIVATE
    mobilewebview_common
    Qt::Test
)
add_test(NAME tst_unavailable_backend COMMAND tst_unavailable_backend)

add_executable(tst_origin_utils
    tst_origin_utils.cpp
    ../src/common/origin_utils.cpp
)
target_include_directories(tst_origin_utils PRIVATE
    ../src/common
)
target_link_libraries(tst_origin_utils PRIVATE
    Qt::Core
    Qt::Test
)
add_test(NAME tst_origin_utils COMMAND tst_origin_utils)

add_executable(tst_bridgemessage
    tst_bridgemessage.cpp
    ../src/common/bridgemessage.cpp
    ../src/common/origin_utils.cpp
)
target_include_directories(tst_bridgemessage PRIVATE
    ../src/common
)
target_link_libraries(tst_bridgemessage PRIVATE
    Qt::Core
    Qt::Test
)
add_test(NAME tst_bridgemessage COMMAND tst_bridgemessage)

add_executable(tst_readgrant
    tst_readgrant.cpp
    filelinks.h
    ../src/common/readgrant.cpp
)
target_include_directories(tst_readgrant PRIVATE
    ../src/common
)
target_link_libraries(tst_readgrant PRIVATE
    Qt::Core
    Qt::Test
)
add_test(NAME tst_readgrant COMMAND tst_readgrant)

add_executable(tst_downloadpolicy
    tst_downloadpolicy.cpp
    ../src/common/downloadpolicy.cpp
)
target_include_directories(tst_downloadpolicy PRIVATE
    ../src/common
)
target_link_libraries(tst_downloadpolicy PRIVATE
    Qt::Core
    Qt::Test
)
add_test(NAME tst_downloadpolicy COMMAND tst_downloadpolicy)

add_executable(tst_inlinedownloadcodec
    tst_inlinedownloadcodec.cpp
    ../src/common/inlinedownloadcodec.cpp
)
target_include_directories(tst_inlinedownloadcodec PRIVATE
    ../src/common
)
target_link_libraries(tst_inlinedownloadcodec PRIVATE
    Qt::Core
    Qt::Test
)
add_test(NAME tst_inlinedownloadcodec COMMAND tst_inlinedownloadcodec)

add_executable(tst_inlinedownloadwriter
    tst_inlinedownloadwriter.cpp
    ../src/common/inlinedownloadwriter.cpp
)
target_include_directories(tst_inlinedownloadwriter PRIVATE
    ../src/common
)
target_link_libraries(tst_inlinedownloadwriter PRIVATE
    Qt::Core
    Qt::Test
)
add_test(NAME tst_inlinedownloadwriter COMMAND tst_inlinedownloadwriter)

add_executable(tst_inlinedownloadmessage
    tst_inlinedownloadmessage.cpp
    ../src/common/inlinedownloadmessage.cpp
)
target_include_directories(tst_inlinedownloadmessage PRIVATE
    ../src/common
)
target_link_libraries(tst_inlinedownloadmessage PRIVATE
    Qt::Core
    Qt::Test
)
add_test(NAME tst_inlinedownloadmessage COMMAND tst_inlinedownloadmessage)

add_executable(tst_freezecontroller
    tst_freezecontroller.cpp
    ../src/common/freezecontroller.cpp
)
target_include_directories(tst_freezecontroller PRIVATE
    ../src/common
)
target_link_libraries(tst_freezecontroller PRIVATE
    Qt::Core
    Qt::Gui
    Qt::Test
)
add_test(NAME tst_freezecontroller COMMAND tst_freezecontroller)

add_executable(tst_downloadregistry
    tst_downloadregistry.cpp
    ../include/MobileWebView/mobilewebviewdownload.h
    ../src/common/downloadregistry.cpp
    ../src/common/downloadpolicy.cpp
    ../src/common/mobilewebviewdownload.cpp
    ../src/common/inlinedownloadcodec.cpp
    ../src/common/inlinedownloadwriter.cpp
)
target_compile_definitions(tst_downloadregistry PRIVATE MOBILEWEBVIEW_STATIC)
target_include_directories(tst_downloadregistry PRIVATE
    ../include
    ../src/common
)
target_link_libraries(tst_downloadregistry PRIVATE
    Qt::Core
    Qt::Qml
    Qt::Test
)
add_test(NAME tst_downloadregistry COMMAND tst_downloadregistry)

add_executable(tst_webchanneltransport
    tst_webchanneltransport.cpp
    ../src/common/origin_utils.cpp
    ../src/common/webchanneltransport.cpp
)
target_include_directories(tst_webchanneltransport PRIVATE
    ../src/common
)
target_link_libraries(tst_webchanneltransport PRIVATE
    Qt::Core
    Qt::Test
    Qt::WebChannel
)
add_test(NAME tst_webchanneltransport COMMAND tst_webchanneltransport)

add_executable(tst_userscript_utils
    tst_userscript_utils.cpp
    ../src/common/userscript_utils.cpp
)
target_include_directories(tst_userscript_utils PRIVATE
    ../src/common
)
target_link_libraries(tst_userscript_utils PRIVATE
    Qt::Core
    Qt::Test
)
add_test(NAME tst_userscript_utils COMMAND tst_userscript_utils)

add_executable(tst_pagescripts
    tst_pagescripts.cpp
)
target_link_libraries(tst_pagescripts PRIVATE
    mobilewebview_common
    Qt::Test
)
add_test(NAME tst_pagescripts COMMAND tst_pagescripts)

add_executable(tst_storage_profile_utils
    tst_storage_profile_utils.cpp
    ../src/common/storage_profile_utils.cpp
)
target_include_directories(tst_storage_profile_utils PRIVATE
    ../src/common
)
target_link_libraries(tst_storage_profile_utils PRIVATE
    Qt::Core
    Qt::Test
)
add_test(NAME tst_storage_profile_utils COMMAND tst_storage_profile_utils)

add_executable(tst_android_js_result
    tst_android_js_result.cpp
    ../src/common/android_js_result.cpp
)
target_include_directories(tst_android_js_result PRIVATE
    ../src/common
)
target_link_libraries(tst_android_js_result PRIVATE
    Qt::Core
    Qt::Test
)
add_test(NAME tst_android_js_result COMMAND tst_android_js_result)

add_executable(tst_mobilewebviewbackend_common
    tst_mobilewebviewbackend_common.cpp
    ../src/unavailable/mobilewebviewcapabilities_unavailable.cpp
)
target_link_libraries(tst_mobilewebviewbackend_common PRIVATE
    mobilewebview_common
    Qt::Test
)
add_test(NAME tst_mobilewebviewbackend_common COMMAND tst_mobilewebviewbackend_common)

add_executable(tst_capabilities
    tst_capabilities.cpp
)
target_link_libraries(tst_capabilities PRIVATE
    MobileWebView
    Qt::Test
)
add_test(NAME tst_capabilities COMMAND tst_capabilities)

# Tests that drive the engine of this machine (see enginetest.h).
add_library(mobilewebview_enginetest STATIC
    enginetest.h
    enginetest.cpp
)
target_link_libraries(mobilewebview_enginetest PUBLIC
    MobileWebView
    Qt::Network
    Qt::Test
)
foreach(engine_test IN ITEMS
    tst_mobilewebview_e2e
    tst_navigation
    tst_storage_profiles
    tst_default_user_agent_first_load
    tst_data_clearing
    tst_world_isolation
    tst_bridge
    tst_downloads
    tst_local_files
    tst_view
)
    add_executable(${engine_test} ${engine_test}.cpp)
    target_link_libraries(${engine_test} PRIVATE mobilewebview_enginetest)
    add_test(NAME ${engine_test} COMMAND ${engine_test})
    set_tests_properties(${engine_test} PROPERTIES
        SKIP_REGULAR_EXPRESSION "No web engine on this system"
    )
endforeach()

if(APPLE)
    # Tests of the Apple classes behind the view.
    set(apple_tests
        tst_userscripts_manager
        tst_navigation_delegate
        tst_data_clearing_darwin
    )
    if(NOT IOS)
        list(APPEND apple_tests tst_native_geometry)
    endif()
    foreach(apple_test IN LISTS apple_tests)
        add_executable(${apple_test} ${apple_test}.mm)
        target_include_directories(${apple_test} PRIVATE
            ../src
            ../src/common
            ../src/darwin
        )
        target_link_libraries(${apple_test} PRIVATE
            MobileWebView
            Qt::Network
            Qt::Test
            "-framework Foundation"
            "-framework WebKit"
        )
        add_test(NAME ${apple_test} COMMAND ${apple_test})
    endforeach()
    if(NOT IOS)
        target_link_libraries(tst_native_geometry PRIVATE "-framework AppKit")
    endif()
endif()

if(MSVC)
    # What only the engine of Windows has.
    foreach(windows_test IN ITEMS
        tst_windows_window
        tst_windows_data
        tst_windows_first_view
        tst_windows_processes
        tst_windows_no_runtime
    )
        add_executable(${windows_test} ${windows_test}.cpp)
        target_link_libraries(${windows_test} PRIVATE mobilewebview_enginetest)
        add_test(NAME ${windows_test} COMMAND ${windows_test})
        set_tests_properties(${windows_test} PROPERTIES
            SKIP_REGULAR_EXPRESSION "No web engine on this system"
        )
    endforeach()
    target_link_libraries(tst_windows_window PRIVATE user32)
    target_link_libraries(tst_windows_no_runtime PRIVATE advapi32)
endif()

add_executable(tst_focus_policy
    tst_focus_policy.cpp
    ../src/common/focus_policy.cpp
)
target_include_directories(tst_focus_policy PRIVATE
    ../src/common
)
target_link_libraries(tst_focus_policy PRIVATE
    Qt::Core
    Qt::Gui
    Qt::Test
)
add_test(NAME tst_focus_policy COMMAND tst_focus_policy)

if(WIN32)
    # Without a console QtTest writes to the debugger, where ctest finds neither
    # the skips nor the reasons of a failure.
    get_directory_property(all_tests TESTS)
    set_property(TEST ${all_tests} APPEND PROPERTY ENVIRONMENT QT_FORCE_STDERR_LOGGING=1)
endif()
