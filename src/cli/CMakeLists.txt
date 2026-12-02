# winqc: plain Win32, no Qt (fast startup; spawned on every key press).
add_executable(winqc main.cpp)
target_include_directories(winqc PRIVATE ${CMAKE_SOURCE_DIR}/src/common)
target_link_libraries(winqc PRIVATE user32 kernel32)
