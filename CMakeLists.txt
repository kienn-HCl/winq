cmake_minimum_required(VERSION 3.28)

project(winq VERSION 0.4.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
    message(FATAL_ERROR "winq targets Windows only")
endif()

find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Qml Quick)
qt_standard_project_setup(REQUIRES 6.12)

add_compile_definitions(
    UNICODE _UNICODE
    WIN32_LEAN_AND_MEAN NOMINMAX
    WINQ_VERSION="${PROJECT_VERSION}"
)
if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
endif()

add_subdirectory(src/common)
add_subdirectory(src/winq)
add_subdirectory(src/services)
add_subdirectory(src/app)
add_subdirectory(src/cli)
