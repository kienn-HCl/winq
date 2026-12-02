# The Winq QML module: window types, screens, Variants, taskbar control.
qt_add_qml_module(winqmodule
    STATIC
    URI Winq
    VERSION 1.0
    SOURCES
        AppBar.cpp AppBar.h
        PanelWindow.cpp PanelWindow.h
        ShellProcess.cpp ShellProcess.h
        Screens.cpp Screens.h
        ShellRoot.cpp ShellRoot.h
        ShellWindow.cpp ShellWindow.h
        SystemClock.cpp SystemClock.h
        Taskbar.cpp Taskbar.h
        Variants.cpp Variants.h
)

target_include_directories(winqmodule PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(winqmodule PUBLIC Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick)
target_link_libraries(winqmodule PRIVATE dwmapi shell32 user32)
