
# The stress as a program, and both tests as apps for the simulator.
if(IOS)
    foreach(one files stress)
        qt_add_executable(ios_${one} MANUAL_FINALIZATION tst_download_${one}.mm)
        set_target_properties(ios_${one} PROPERTIES
            MACOSX_BUNDLE TRUE
            MACOSX_BUNDLE_BUNDLE_NAME "download ${one}"
            MACOSX_BUNDLE_GUI_IDENTIFIER org.example.download${one}
            MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/ios-files.plist.in
            XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER org.example.download${one})
        target_include_directories(ios_${one} PRIVATE ../include)
        target_link_libraries(ios_${one} PRIVATE MobileWebView Qt::Core Qt::Gui Qt::Network Qt::Qml Qt::Quick Qt::Test "-framework WebKit")
        qt_finalize_executable(ios_${one})
    endforeach()
else()
    add_executable(tst_download_stress tst_download_stress.mm)
    target_include_directories(tst_download_stress PRIVATE ../include)
    target_link_libraries(tst_download_stress PRIVATE MobileWebView Qt::Core Qt::Gui Qt::Network Qt::Qml Qt::Quick Qt::Test "-framework WebKit")
endif()
