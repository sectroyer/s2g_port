add_executable(s2dump s2dump/main.cpp s2dump/png.cpp)
target_include_directories(s2dump SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
target_link_libraries(s2dump PRIVATE s2sim s2world s2audio s2_warnings)

add_executable(s2cdmusic s2cdmusic/main.cpp)
target_link_libraries(s2cdmusic PRIVATE s2audio s2_warnings)
