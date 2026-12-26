
# The tests of the download files as an app for the simulator.
qt_add_executable(ios_files MANUAL_FINALIZATION tst_download_files.mm)
set_target_properties(ios_files PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "download files"
    MACOSX_BUNDLE_GUI_IDENTIFIER org.example.downloadfiles
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/ios-files.plist.in
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER org.example.downloadfiles)
target_include_directories(ios_files PRIVATE ../include)
target_link_libraries(ios_files PRIVATE MobileWebView Qt::Core Qt::Gui Qt::Network Qt::Qml Qt::Quick Qt::Test "-framework WebKit")
qt_finalize_executable(ios_files)
