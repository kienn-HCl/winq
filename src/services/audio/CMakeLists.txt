winq_add_service(Audio Audio.cpp Audio.h AudioSession.cpp AudioSession.h)
target_link_libraries(winq_service_Audio PRIVATE ole32 version)
