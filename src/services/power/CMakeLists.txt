winq_add_service(Power Power.cpp Power.h)
target_link_libraries(winq_service_Power PRIVATE powrprof setupapi)
