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
  test_cd_music.cpp
  test_editor.cpp
  test_lockstep.cpp
)
target_include_directories(s2tests PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
target_link_libraries(s2tests PRIVATE s2net s2audio)
if(TARGET s2platform)
  target_link_libraries(s2tests PRIVATE s2platform)
  target_compile_definitions(s2tests PRIVATE S2_HAVE_SYNTH=1)
endif()
add_test(NAME s2tests COMMAND s2tests)
