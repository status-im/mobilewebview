# The tests of the engine as apps for the simulator.
if(IOS)
    add_custom_target(ios_all)
    foreach(one IN ITEMS mobilewebview_e2e navigation storage_profiles default_user_agent_first_load data_clearing
            world_isolation bridge downloads local_files view userscripts_manager navigation_delegate
            data_clearing_darwin download_files page_on_show)
        set(source tst_${one}.cpp)
        if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${source})
            set(source tst_${one}.mm)
        endif()
        string(REPLACE "_" "" id ${one})
        qt_add_executable(ios_${one} MANUAL_FINALIZATION ${source})
        set_target_properties(ios_${one} PROPERTIES
            MACOSX_BUNDLE TRUE
            MACOSX_BUNDLE_BUNDLE_NAME ${id}
            MACOSX_BUNDLE_GUI_IDENTIFIER org.example.${id}
            MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/ios-files.plist.in
            XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER org.example.${id})
        target_compile_options(ios_${one} PRIVATE "SHELL:-include ${CMAKE_CURRENT_LIST_DIR}/in_app.h")
        target_include_directories(ios_${one} PRIVATE ../include ../src ../src/common ../src/darwin)
        target_link_libraries(ios_${one} PRIVATE mobilewebview_enginetest MobileWebView
            Qt::Core Qt::Gui Qt::Network Qt::Qml Qt::Quick Qt::Test Qt::WebChannel "-framework WebKit")
        qt_finalize_executable(ios_${one})
        add_dependencies(ios_all ios_${one})
    endforeach()
endif()
