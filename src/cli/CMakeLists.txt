# winqc: plain Win32, no Qt (fast startup; spawned on every key press).
add_executable(winqc main.cpp)
target_include_directories(winqc PRIVATE ${CMAKE_SOURCE_DIR}/src/common)
target_link_libraries(winqc PRIVATE user32 kernel32)

# winqcw: the same without a console window, for key bindings and other launchers.
# A console program started with ShellExecute (e.g. emakiWM `spawn`) gets a console window;
# when that closes Windows re-activates the previous window and steals the focus from what
# winq just showed. Output and errors are discarded (exit code only).
add_executable(winqcw WIN32 main.cpp)
target_include_directories(winqcw PRIVATE ${CMAKE_SOURCE_DIR}/src/common)
target_link_libraries(winqcw PRIVATE user32 kernel32)
target_compile_definitions(winqcw PRIVATE WINQC_NO_CONSOLE)
target_link_options(winqcw PRIVATE /ENTRY:wmainCRTStartup)
