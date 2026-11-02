add_library(s2core STATIC
  core/vfs.cpp
  core/config.cpp
  core/text_encoding.cpp
)
target_include_directories(s2core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(s2core PRIVATE s2_warnings)

add_library(s2formats STATIC
  formats/bitmap.cpp
  formats/archive.cpp
  formats/bob.cpp
  formats/iff.cpp
  formats/map.cpp
  formats/text.cpp
)
target_include_directories(s2formats PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(s2formats PUBLIC s2core PRIVATE s2_warnings)

if(S2_BUILD_GAME)
  find_package(SDL3 REQUIRED CONFIG)
  add_executable(s2g app/main.cpp)
  target_link_libraries(s2g PRIVATE s2formats SDL3::SDL3 s2_warnings)
endif()
