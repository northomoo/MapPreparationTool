cmake_minimum_required(VERSION 3.16)

project(MapPreparationTool VERSION 0.5.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Prefer the local Qt 5.15 MinGW kit when CMAKE_PREFIX_PATH is unset.
if(NOT DEFINED CMAKE_PREFIX_PATH AND EXISTS "C:/Users/Norbert/Qt/5.15.2/mingw81_64")
  set(CMAKE_PREFIX_PATH "C:/Users/Norbert/Qt/5.15.2/mingw81_64")
endif()

find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets Network Gui)

add_subdirectory(core)
add_subdirectory(ui)

add_executable(MapPreparationTool
  app/main.cpp
)

target_link_libraries(MapPreparationTool
  PRIVATE
    MapPreparation::Ui
    MapPreparation::Core
    Qt5::Widgets
)

# Keep a console on Windows so --smoke-export logs are visible.

# Qt 5.15 MinGW was built against OpenSSL 1.1.1 — copy runtime DLLs next to the exe.
set(_OPENSSL_DIR "${CMAKE_SOURCE_DIR}/third_party/openssl-1.1/bin")
if(EXISTS "${_OPENSSL_DIR}/libssl-1_1-x64.dll")
  add_custom_command(TARGET MapPreparationTool POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${_OPENSSL_DIR}/libssl-1_1-x64.dll"
      "${_OPENSSL_DIR}/libcrypto-1_1-x64.dll"
      $<TARGET_FILE_DIR:MapPreparationTool>
    COMMENT "Copy OpenSSL 1.1 DLLs beside MapPreparationTool")
endif()
