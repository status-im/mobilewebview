cmake_minimum_required(VERSION 3.21)
project(WalletStand LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Gui Qml Quick WebChannel WebEngineCore WebEngineQuick)
qt_standard_project_setup()
qt_add_executable(WalletStand main.cpp)
target_link_libraries(WalletStand PRIVATE Qt6::Gui Qt6::Qml Qt6::Quick Qt6::WebChannel Qt6::WebEngineCore
                                          Qt6::WebEngineQuick)
