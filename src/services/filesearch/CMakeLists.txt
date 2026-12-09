winq_add_service(FileSearch FileSearch.cpp FileSearch.h)
target_link_libraries(winq_service_FileSearch PRIVATE ole32 oledb shell32)
