add_library(s2core STATIC
  core/vfs.cpp
  core/config.cpp
  core/text_encoding.cpp
  core/exe_tables.cpp
)
target_include_directories(s2core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(s2core PRIVATE s2_warnings)
# iOS before 13 has no std::filesystem: ghc::filesystem (same interface) instead.
if(CMAKE_SYSTEM_NAME STREQUAL "iOS" AND CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS 13.0)
  target_compile_definitions(s2core PUBLIC S2_GHC_FILESYSTEM)
  target_include_directories(s2core SYSTEM PUBLIC ${PROJECT_SOURCE_DIR}/third_party)
endif()

add_library(s2formats STATIC
  formats/bitmap.cpp
  formats/archive.cpp
  formats/bob.cpp
  formats/iff.cpp
  formats/map.cpp
  formats/original_save.cpp
  formats/text.cpp
  formats/smacker.cpp
  formats/xmidi.cpp
  formats/anim.cpp
  formats/rtx.cpp
  formats/cd_image.cpp
)
target_include_directories(s2formats PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(s2formats PUBLIC s2core PRIVATE s2_warnings)

# Decoded assets and world model; no SDL.
add_library(s2world STATIC
  assets/rgba.cpp
  assets/landscape.cpp
  world/terrain.cpp
  world/map_objects.cpp
)
target_include_directories(s2world PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(s2world PUBLIC s2formats PRIVATE s2_warnings)

# The CD music import (MP3 through the shine encoder); no SDL.
file(GLOB S2_SHINE_SOURCES ${PROJECT_SOURCE_DIR}/third_party/shine/*.c)
add_library(s2shine STATIC ${S2_SHINE_SOURCES})
target_include_directories(s2shine PUBLIC ${PROJECT_SOURCE_DIR}/third_party/shine)
add_library(s2audio STATIC audio/cd_music.cpp)
target_include_directories(s2audio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(s2audio PUBLIC s2formats PRIVATE s2shine s2_warnings)

# Deterministic game simulation; no SDL.
add_library(s2sim STATIC
  sim/world.cpp
  sim/build_quality.cpp
  sim/roads.cpp
  sim/network.cpp
  sim/game.cpp
  sim/game_original.cpp
  sim/ai.cpp
  sim/road_plan.cpp
  sim/game_economy.cpp
  sim/game_production.cpp
  sim/game_animals.cpp
  sim/game_military.cpp
  sim/game_attack.cpp
  sim/game_mission.cpp
  sim/game_geologist.cpp
  sim/building_types.cpp
  sim/territory.cpp
  sim/figures.cpp
  sim/settings.cpp
  sim/game_statistics.cpp
  sim/game_ships.cpp
  sim/classic_ai.cpp
  editor/edit_map.cpp
)
target_include_directories(s2sim PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(s2sim PUBLIC s2world PRIVATE s2_warnings)

# Network play: the lockstep engine (no sockets) and TCP connections.
add_library(s2net STATIC net/lockstep.cpp net/transport_tcp.cpp net/discovery_udp.cpp net/discovery_bonjour.cpp net/session.cpp)
target_include_directories(s2net PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(s2net PUBLIC s2sim PRIVATE s2_warnings)
if(WIN32)
  target_link_libraries(s2net PRIVATE ws2_32 iphlpapi)
endif()

if(S2_BUILD_GAME)
  find_package(SDL3 REQUIRED CONFIG)
  # As a framework the game uses the SDL of the app that embeds it (one SDL
  # per process), so it links the shared library and holds no copy of SDL.
  set(S2_SDL SDL3::SDL3)
  if(S2_IOS_FRAMEWORK AND CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(S2_SDL SDL3::SDL3-shared)
  endif()
  add_library(s2render STATIC
    render/sprite_cache.cpp
    render/map_view.cpp
    render/minimap.cpp
    render/ui.cpp
    render/action_window.cpp
    render/info_window.cpp
    render/menu_bar.cpp
    render/sound.cpp
    render/message_window.cpp
    render/campaign_window.cpp
  render/settings_window.cpp
  render/statistics_window.cpp
  render/overview_windows.cpp
  render/start_screens.cpp
  render/editor_screen.cpp
  render/intro_player.cpp
  render/observation_window.cpp
  render/port_texts.cpp
  )
  target_include_directories(s2render PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(s2render PUBLIC s2sim s2net ${S2_SDL} PRIVATE s2_warnings)

  # Music: the system synthesizer where there is one, else the port's own
  # (which Apple builds have too, for --soft-synth).
  if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    enable_language(OBJCXX)
    add_library(s2platform STATIC platform/music_apple.cpp platform/music_synth.cpp platform/music_mp3.cpp platform/app_icon_apple.mm platform/share_none.cpp platform/audio_session_none.cpp)
    set_source_files_properties(platform/app_icon_apple.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(s2platform PUBLIC s2core SDL3::SDL3 PRIVATE "-framework AudioToolbox" "-framework CoreFoundation" "-framework AppKit")
  elseif(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    # iOS: the share sheet for saved games (UIKit).
    enable_language(OBJCXX)
    add_library(s2platform STATIC platform/music_none.cpp platform/music_synth.cpp platform/music_mp3.cpp platform/app_icon_none.cpp platform/share_ios.mm platform/audio_session_ios.mm)
    set_source_files_properties(platform/share_ios.mm platform/audio_session_ios.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(s2platform PUBLIC s2core ${S2_SDL} PRIVATE "-framework Foundation" "-framework UIKit" "-framework AVFoundation")
  else()
    add_library(s2platform STATIC platform/music_none.cpp platform/music_synth.cpp platform/music_mp3.cpp platform/app_icon_none.cpp platform/share_none.cpp platform/audio_session_none.cpp)
    target_link_libraries(s2platform PUBLIC s2core SDL3::SDL3)
  endif()
  target_include_directories(s2platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} PRIVATE ${PROJECT_SOURCE_DIR}/third_party/minimp3)
  target_compile_definitions(s2platform PRIVATE MINIMP3_NO_SIMD=1)

  if(S2_IOS_FRAMEWORK AND CMAKE_SYSTEM_NAME STREQUAL "iOS")
    # iOS, S2_IOS_FRAMEWORK: the game as a framework (S2G_Port.framework) for
    # embedding in another app. That app provides SDL3 (shared), loads the
    # framework and calls its SDL main callbacks, the only symbols exported;
    # it also signs the framework when embedding it.
    set(S2_IOS_BUNDLE_ID "org.s2g.port" CACHE STRING "The iOS app's bundle identifier (must be unique per Apple ID)")
    add_library(s2g SHARED app/main.cpp)
    set_target_properties(s2g PROPERTIES
      FRAMEWORK TRUE
      OUTPUT_NAME S2G_Port
      MACOSX_FRAMEWORK_IDENTIFIER "${S2_IOS_BUNDLE_ID}.framework"
      MACOSX_FRAMEWORK_SHORT_VERSION_STRING "${PROJECT_VERSION}"
      MACOSX_FRAMEWORK_BUNDLE_VERSION "${PROJECT_VERSION}"
      XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${S2_IOS_BUNDLE_ID}.framework"
      XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
      XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO")
    target_compile_definitions(s2g PRIVATE SDL_MAIN_NOIMPL)
    target_link_options(s2g PRIVATE "-Wl,-exported_symbols_list,${PROJECT_SOURCE_DIR}/ios/framework.exports")
  elseif(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    # iOS: the app bundle itself (signed by Xcode with S2_IOS_TEAM).
    set(S2_IOS_TEAM "" CACHE STRING "Apple development team id for signing the iOS app")
    set(S2_IOS_BUNDLE_ID "org.s2g.port" CACHE STRING "The iOS app's bundle identifier (must be unique per Apple ID)")
    # The home screen icon, made from the user's own game files by tools/ios_icon.sh (never in the repository).
    set(S2_IOS_ICON_DIR "" CACHE PATH "Folder with Icon76.png, Icon76@2x.png, Icon83.5@2x.png (iPad), Icon60@2x.png and Icon60@3x.png (iPhone)")
    set(S2_IOS_ICON_FILES "")
    set(S2_IOS_ICON_PLIST "")
    if(S2_IOS_ICON_DIR AND EXISTS "${S2_IOS_ICON_DIR}/Icon76@2x.png")
      foreach(f Icon76.png Icon76@2x.png Icon83.5@2x.png Icon60@2x.png Icon60@3x.png)
        if(EXISTS "${S2_IOS_ICON_DIR}/${f}")
          list(APPEND S2_IOS_ICON_FILES "${S2_IOS_ICON_DIR}/${f}")
        endif()
      endforeach()
      set_source_files_properties(${S2_IOS_ICON_FILES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
      set(S2_IOS_ICON_PLIST "<key>CFBundleIcons</key>
    <dict>
        <key>CFBundlePrimaryIcon</key>
        <dict>
            <key>CFBundleIconFiles</key>
            <array>
                <string>Icon60</string>
            </array>
        </dict>
    </dict>
    <key>CFBundleIcons~ipad</key>
    <dict>
        <key>CFBundlePrimaryIcon</key>
        <dict>
            <key>CFBundleIconFiles</key>
            <array>
                <string>Icon76</string>
                <string>Icon83.5</string>
            </array>
        </dict>
    </dict>")
    endif()
    add_executable(s2g MACOSX_BUNDLE app/main.cpp ${S2_IOS_ICON_FILES})
    set_target_properties(s2g PROPERTIES
      OUTPUT_NAME S2G_Port
      MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/app/Info.ios.plist.in
      MACOSX_BUNDLE_BUNDLE_NAME "S2G_Port"
      MACOSX_BUNDLE_GUI_IDENTIFIER "${S2_IOS_BUNDLE_ID}"
      MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
      MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
      XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${S2_IOS_BUNDLE_ID}"
      XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
      XCODE_ATTRIBUTE_COMBINE_HIDPI_IMAGES "NO"
      XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Automatic"
      XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${S2_IOS_TEAM}")
  else()
    add_executable(s2g app/main.cpp)
  endif()
  target_link_libraries(s2g PRIVATE s2render s2platform s2audio s2_warnings)
  # The rules' hash (build_id.h): network play lets only devices with the same rules play together.
  file(GLOB S2_RULE_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/sim/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/sim/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/net/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/net/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/core/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/core/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/formats/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/formats/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/editor/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/editor/*.h)
  string(REPLACE ";" "\n" S2_RULE_LIST "${S2_RULE_SOURCES}")
  file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/rule_sources.txt "${S2_RULE_LIST}\n")
  add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/build_id.h
    COMMAND ${CMAKE_COMMAND} -DLIST=${CMAKE_CURRENT_BINARY_DIR}/rule_sources.txt -DOUT=${CMAKE_CURRENT_BINARY_DIR}/generated/build_id.h
            -P ${PROJECT_SOURCE_DIR}/cmake/build_id.cmake
    DEPENDS ${S2_RULE_SOURCES} ${PROJECT_SOURCE_DIR}/cmake/build_id.cmake
    COMMENT "The rules' hash")
  add_custom_target(s2_build_id DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/generated/build_id.h)
  add_dependencies(s2g s2_build_id)
  target_include_directories(s2g PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)

  # On macOS also an application bundle to start from the Finder, with SDL3
  # inside it (the game folder is asked for on the first start).
  if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    # The game (S2G_Port.app) and, as the game's editor was a program of its
    # own, the map editor (S2G_Editor.app: the same program starting in it).
    foreach(app s2g_app s2g_editor_app)
      add_executable(${app} MACOSX_BUNDLE app/main.cpp)
      target_link_libraries(${app} PRIVATE s2render s2platform s2audio s2_warnings)
      add_dependencies(${app} s2_build_id)
      target_include_directories(${app} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
      set_target_properties(${app} PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/app/Info.plist.in
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")
      if(S2_BUNDLE_SDL)
        add_custom_command(TARGET ${app} POST_BUILD
          COMMAND ${CMAKE_SOURCE_DIR}/tools/bundle_sdl.sh $<TARGET_FILE:${app}> $<TARGET_LINKER_FILE:SDL3::SDL3>
          VERBATIM)
      else()
        # Signed again as a whole (ad hoc), as the bundling step does.
        add_custom_command(TARGET ${app} POST_BUILD
          COMMAND codesign --force -s - $<TARGET_BUNDLE_DIR:${app}>
          VERBATIM)
      endif()
    endforeach()
    set_target_properties(s2g_app PROPERTIES OUTPUT_NAME S2G_Port MACOSX_BUNDLE_BUNDLE_NAME "S2G_Port"
      MACOSX_BUNDLE_GUI_IDENTIFIER "org.s2g.port")
    set_target_properties(s2g_editor_app PROPERTIES OUTPUT_NAME S2G_Editor MACOSX_BUNDLE_BUNDLE_NAME "S2G_Editor"
      MACOSX_BUNDLE_GUI_IDENTIFIER "org.s2g.editor")
    target_compile_definitions(s2g_editor_app PRIVATE S2_EDITOR_APP=1)
  endif()
endif()
