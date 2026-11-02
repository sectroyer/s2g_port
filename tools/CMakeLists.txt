add_executable(s2dump s2dump/main.cpp s2dump/png.cpp)
target_include_directories(s2dump PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
target_link_libraries(s2dump PRIVATE s2formats s2_warnings)
