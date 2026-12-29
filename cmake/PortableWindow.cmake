# A window-only build must also provide the relay beside the executable.
add_dependencies(agent-world-window agent-world)
find_package(libuv CONFIG QUIET)
if(TARGET libuv::uv_a)
    set(uv_target libuv::uv_a)
elseif(TARGET libuv::uv)
    set(uv_target libuv::uv)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBUV REQUIRED IMPORTED_TARGET libuv)
    set(uv_target PkgConfig::LIBUV)
endif()
target_sources(agent-world-characters PRIVATE src/portable/character_data.cpp src/portable/provider.cpp)
target_link_libraries(agent-world-characters PRIVATE agent-world-json ${uv_target})

# SDL's static-only vcpkg triplet may export only the suffixed target.
find_package(SDL2 CONFIG REQUIRED)
if(NOT TARGET SDL2::SDL2 AND TARGET SDL2::SDL2-static)
    add_library(SDL2::SDL2 ALIAS SDL2::SDL2-static)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT TARGET CURL::libcurl)
    # pkg-config includes the TLS/compression libraries of static curl builds.
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(HTTPS REQUIRED IMPORTED_TARGET "libcurl>=7.85")
    add_library(CURL::libcurl ALIAS PkgConfig::HTTPS)
endif()
include("${CMAKE_CURRENT_LIST_DIR}/PortableVoice.cmake")
add_library(agent-world-voice STATIC)
aw_target(agent-world-voice)
agent_world_add_portable_voice(agent-world-voice)
target_link_libraries(agent-world-window PRIVATE agent-world-voice)
target_sources(agent-world-window PRIVATE src/portable/desktop.cpp)

# Embed the window icon so launching from a different directory or a path
# outside the Windows ANSI code page cannot lose the taskbar icon.
set(window_icon "${AW_ASSETS}/icons/agent-world.png")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${window_icon}")
file(READ "${window_icon}" icon_hex HEX)
string(REGEX REPLACE "(................)" "\\1\n" icon_hex "${icon_hex}")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," icon_bytes "${icon_hex}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/agent_world_icon.inc" CONTENT "${icon_bytes}\n")
target_include_directories(agent-world-window PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
if(WIN32)
    enable_language(RC)
    configure_file(src/portable/agent-world.rc.in agent-world.rc @ONLY)
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/agent-world.rc" PROPERTIES
        OBJECT_DEPENDS "${AW_ASSETS}/icons/agent-world.ico")
    target_sources(agent-world-window PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/agent-world.rc")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    install(FILES "${window_icon}" DESTINATION share/icons/hicolor/256x256/apps COMPONENT game)
    install(FILES src/portable/agent-world-window.desktop DESTINATION share/applications COMPONENT game)
endif()

add_custom_command(TARGET agent-world-window POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${AW_ASSETS}/Jersey10-Regular.ttf" "$<TARGET_FILE_DIR:agent-world-window>"
    VERBATIM)
install(TARGETS agent-world-window RUNTIME DESTINATION bin COMPONENT game)
install(FILES "${AW_ASSETS}/Jersey10-Regular.ttf" DESTINATION bin COMPONENT game)
install(FILES assets/OFL.txt DESTINATION licenses/Jersey10 COMPONENT game)
if(WIN32 AND DEFINED VCPKG_INSTALLED_DIR)
    install(DIRECTORY "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/"
        DESTINATION licenses/vcpkg COMPONENT game FILES_MATCHING PATTERN copyright)
endif()

include("${CMAKE_CURRENT_LIST_DIR}/ChatMarkdown.cmake")

add_library(agent-world-portable-chat OBJECT src/portable/chat_files.cpp src/portable/chat_fonts.cpp src/portable/chat_layout.cpp
    src/portable/chat_links.cpp src/portable/chat_paint.cpp src/portable/chat_view.cpp src/portable/chat_viewport.cpp)
aw_target(agent-world-portable-chat)
target_link_libraries(agent-world-portable-chat PUBLIC agent-world-raylib Threads::Threads)
if(WIN32)
    target_link_libraries(agent-world-portable-chat PUBLIC shell32)
endif()
target_link_libraries(agent-world-window PRIVATE agent-world-portable-chat)
if(BUILD_TESTING)
    add_executable(agent-world-portable-chat-test tests/portable_chat.cpp)
    aw_target(agent-world-portable-chat-test)
    target_link_libraries(agent-world-portable-chat-test PRIVATE agent-world-portable-chat agent-world-markdown)
    add_test(NAME agent-world-portable-chat COMMAND agent-world-portable-chat-test)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_program(XVFB_RUN xvfb-run)
        if(XVFB_RUN)
            add_test(NAME agent-world-chat-window COMMAND "${XVFB_RUN}" -a
                "$<TARGET_FILE:agent-world-portable-chat-test>" --window "${CMAKE_CURRENT_BINARY_DIR}/chat-captures")
            set_tests_properties(agent-world-chat-window PROPERTIES TIMEOUT 40 ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1")
        endif()
    endif()
endif()
