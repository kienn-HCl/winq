winq_add_service(SystemTray SystemTray.cpp SystemTray.h)
target_link_libraries(winq_service_SystemTray PRIVATE user32 shell32 shlwapi ole32)
