winq_add_service(Apps Apps.cpp Apps.h)
target_link_libraries(winq_service_Apps PRIVATE ole32 shell32)
