# Each service is its own QML module (import Winq.Services.<Name>), registered as a static plugin.
# A singleton is only constructed when a shell actually uses it, so unused services cost nothing.
function(winq_add_service name)
    qt_add_qml_module(winq_service_${name}
        STATIC
        URI Winq.Services.${name}
        VERSION 1.0
        SOURCES ${ARGN}
    )
    target_link_libraries(winq_service_${name} PRIVATE winqcommon Qt6::Core Qt6::Gui Qt6::Qml)
    set_property(GLOBAL APPEND PROPERTY WINQ_SERVICE_TARGETS winq_service_${name} winq_service_${name}plugin)
endfunction()

add_subdirectory(emakiwm)
add_subdirectory(activewindow)
add_subdirectory(power)
add_subdirectory(audio)
add_subdirectory(media)
add_subdirectory(network)
add_subdirectory(systemtheme)
add_subdirectory(apps)
add_subdirectory(filesearch)
add_subdirectory(bluetooth)
add_subdirectory(systemtray)
add_subdirectory(systemstats)
