cmake_minimum_required(VERSION 3.21)
project(GSMBridge LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets SerialPort Test)
qt_standard_project_setup()

# Demo modu Arduino'daki kodun aynısını bilgisayarda çalıştırır.
set(FIRMWARE ${CMAKE_CURRENT_SOURCE_DIR}/..)
add_library(core STATIC
  src/BridgeClient.cpp src/BridgeClient.h
  src/DemoDevice.cpp src/DemoDevice.h
  src/History.cpp src/History.h
  src/MainWindow.cpp src/MainWindow.h
  src/Sms.cpp src/Sms.h
  src/Theme.cpp src/Theme.h
  ${FIRMWARE}/lib/GsmBridge/Protocol.cpp
  ${FIRMWARE}/lib/GsmBridge/Sim800.cpp)
target_include_directories(core PUBLIC src PRIVATE ${FIRMWARE}/lib/GsmBridge ${FIRMWARE}/test/shim)
target_link_libraries(core PUBLIC Qt6::Widgets Qt6::SerialPort)
target_compile_options(core PRIVATE -Wall -Wextra)

qt_add_executable(GSMBridge MACOSX_BUNDLE src/main.cpp)
set_target_properties(GSMBridge PROPERTIES MACOSX_BUNDLE_GUI_IDENTIFIER local.gsmbridge)
target_link_libraries(GSMBridge PRIVATE core)
# Geçmiş proje klasöründe durur; proje taşınırsa build klasörünü silip yeniden derle.
target_compile_definitions(GSMBridge PRIVATE HISTORY_FILE="${CMAKE_CURRENT_SOURCE_DIR}/data/history.json")

enable_testing()
qt_add_executable(desktop_test tests/test_desktop.cpp)
set_target_properties(desktop_test PROPERTIES MACOSX_BUNDLE OFF)
target_link_libraries(desktop_test PRIVATE core Qt6::Test)
add_test(NAME desktop COMMAND desktop_test)
