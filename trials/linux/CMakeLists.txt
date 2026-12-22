cmake_minimum_required(VERSION 3.21)
project(TrialWebKitGTK LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 REQUIRED COMPONENTS Quick)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WEBKIT REQUIRED IMPORTED_TARGET webkit2gtk-4.1 gtk+-x11-3.0 x11 xcb)

qt_add_executable(trial main.cpp)
target_compile_definitions(trial PRIVATE QT_NO_KEYWORDS SCENE="${CMAKE_CURRENT_SOURCE_DIR}/../scene.qml")
target_link_libraries(trial PRIVATE Qt6::Quick PkgConfig::WEBKIT)
