winq_add_service(Network Network.cpp Network.h)
target_link_libraries(winq_service_Network PRIVATE windowsapp wlanapi iphlpapi ws2_32 ole32)
