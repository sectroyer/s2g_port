add_executable(s2tests
  test_main.cpp
  test_bitmap.cpp
  test_formats.cpp
  test_vfs.cpp
  test_game_files.cpp
  test_world.cpp
)
target_include_directories(s2tests PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
target_link_libraries(s2tests PRIVATE s2world)
add_test(NAME s2tests COMMAND s2tests)
