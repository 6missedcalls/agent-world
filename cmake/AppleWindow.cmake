find_library(AVFOUNDATION AVFoundation REQUIRED)
find_library(SPEECH Speech REQUIRED)
set_source_files_properties(LICENSE PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/Licenses/AgentWorld")
set_source_files_properties("${RAYLIB_LICENSE}" third_party/raylib/NOTICE.txt PROPERTIES
    MACOSX_PACKAGE_LOCATION "Resources/Licenses/raylib")
set_source_files_properties("${AW_ASSETS}/Jersey10-Regular.ttf" "${AW_ASSETS}/icons/AgentWorld.icns"
    PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
set_source_files_properties(assets/OFL.txt PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/Licenses/Jersey10")
target_sources(agent-world-characters PRIVATE src/apple/character_data.mm src/apple/provider_apple.mm
    src/apple/character_wire.mm src/apple/character_client.mm)
target_link_libraries(agent-world-characters PUBLIC "${FOUNDATION}")
add_executable(agent-world-runner src/apple/character_runner.mm)
aw_target(agent-world-runner)
target_link_libraries(agent-world-runner PRIVATE agent-world-characters)

target_sources(agent-world-window PRIVATE LICENSE "${AW_ASSETS}/icons/AgentWorld.icns" "${AW_ASSETS}/Jersey10-Regular.ttf" assets/OFL.txt
    src/apple/desktop_apple.mm src/apple/chat_view.mm src/apple/chat_format.mm src/apple/voice_input.mm
    "${RAYLIB_LICENSE}" third_party/raylib/NOTICE.txt)
target_link_libraries(agent-world-window PRIVATE "${IMAGEIO}" "${AVFOUNDATION}" "${SPEECH}")
if(BUILD_TESTING)
    add_executable(agent-world-update-guard-test tests/update_guard.cpp)
    aw_target(agent-world-update-guard-test)
    add_test(NAME agent-world-update-guard COMMAND agent-world-update-guard-test)
endif()
option(AGENT_WORLD_SPARKLE "Embed the signed macOS updater in the desktop app" OFF)
if(AGENT_WORLD_SPARKLE)
    include("${CMAKE_CURRENT_LIST_DIR}/Sparkle.cmake")
endif()
set_target_properties(agent-world-window PROPERTIES MACOSX_BUNDLE TRUE
    OUTPUT_NAME "Agent World"
    OBJCXX_STANDARD_REQUIRED YES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/src/apple/Info.plist.in"
    MACOSX_BUNDLE_BUNDLE_NAME "Agent World"
    MACOSX_BUNDLE_ICON_FILE "AgentWorld.icns"
    MACOSX_BUNDLE_GUI_IDENTIFIER "local.agent-world.viewer"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
# Both helpers travel inside the app. Replace each atomically so a rebuild
# cannot modify the executable mapped by a running hook or a detached runner.
set(helpers "$<TARGET_BUNDLE_DIR:agent-world-window>/Contents/Helpers")
add_custom_command(TARGET agent-world-window POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${helpers}"
    VERBATIM)
foreach(helper IN ITEMS agent-world agent-world-runner)
    add_dependencies(agent-world-window ${helper})
    set_property(TARGET agent-world-window APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:${helper}>")
    add_custom_command(TARGET agent-world-window POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:${helper}>" "${helpers}/${helper}.new"
        COMMAND "${CMAKE_COMMAND}" -E rename "${helpers}/${helper}.new" "${helpers}/${helper}"
        VERBATIM)
endforeach()
# Bind the privacy descriptions and bundle identifier to the local development build.
# The Xcode generator handles signing itself.
if(NOT CMAKE_GENERATOR STREQUAL "Xcode")
    set_property(TARGET agent-world-window APPEND PROPERTY LINK_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/md4c/LICENSE.md"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/apple/Info.plist.in"
        "${AW_ASSETS}/icons/AgentWorld.icns"
        "${AW_ASSETS}/Jersey10-Regular.ttf"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/OFL.txt" "${RAYLIB_LICENSE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/raylib/NOTICE.txt")
    add_custom_command(TARGET agent-world-window POST_BUILD
        COMMAND /usr/bin/codesign --force --sign - "${helpers}/agent-world"
        COMMAND /usr/bin/codesign --force --sign - "${helpers}/agent-world-runner"
        COMMAND /usr/bin/codesign --force --sign - "$<TARGET_BUNDLE_DIR:agent-world-window>"
        VERBATIM)
endif()
install(TARGETS agent-world-window BUNDLE DESTINATION . COMPONENT game)

include("${CMAKE_CURRENT_LIST_DIR}/ChatMarkdown.cmake")
