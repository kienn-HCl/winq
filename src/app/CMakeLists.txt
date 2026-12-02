qt_add_executable(winq
    main.cpp
    ShellLocator.cpp
    ShellLocator.h
    ShellRuntime.cpp
    ShellRuntime.h
    IpcServer.cpp
    IpcServer.h
    ErrorOverlay.cpp
    ErrorOverlay.h
)

get_property(winq_service_targets GLOBAL PROPERTY WINQ_SERVICE_TARGETS)
target_link_libraries(winq PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick
    winqmodule winqmoduleplugin winqcommon
    ${winq_service_targets}
)

# Debug builds keep the console so logs are visible; release builds are GUI apps.
if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
    set_target_properties(winq PROPERTIES WIN32_EXECUTABLE ON)
endif()
