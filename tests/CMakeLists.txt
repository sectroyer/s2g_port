add_executable(s2tests
  test_main.cpp
  test_bitmap.cpp
  test_formats.cpp
  test_vfs.cpp
  test_game_files.cpp
  test_world.cpp
  test_build_quality.cpp
  test_roads.cpp
  test_network.cpp
  test_game.cpp
  test_settings.cpp
  test_territory.cpp
)
target_include_directories(s2tests PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
target_link_libraries(s2tests PRIVATE s2sim)
add_test(NAME s2tests COMMAND s2tests)
