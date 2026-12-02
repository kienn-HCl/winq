qt_add_executable(winq
    main.cpp
    ShellLocator.cpp
    ShellLocator.h
    ShellRuntime.cpp
    ShellRuntime.h
)

target_link_libraries(winq PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick winqmodule winqmoduleplugin)

# Debug builds keep the console so logs are visible; release builds are GUI apps.
if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
    set_target_properties(winq PROPERTIES WIN32_EXECUTABLE ON)
endif()
