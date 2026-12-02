# Helpers shared by the runtime and services (not a QML module).
add_library(winqcommon STATIC
    HiddenWindow.cpp HiddenWindow.h
    Threading.h
    WindowInfo.h
)
target_include_directories(winqcommon PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(winqcommon PUBLIC Qt6::Core user32)
