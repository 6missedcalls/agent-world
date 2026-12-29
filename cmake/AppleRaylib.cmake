# The upstream macOS archive contains a universal static library and headers.
FetchContent_Declare(agent_world_raylib
    URL https://github.com/raysan5/raylib/releases/download/6.2/raylib-6.2_macos.tar.gz
    URL_HASH SHA256=100437734a44d56ed9d2a1c4b249dbfc6d6cc3477a45e306f9f56fe5f1e2b4ef)
FetchContent_MakeAvailable(agent_world_raylib)
add_library(agent-world-raylib STATIC IMPORTED)
set_target_properties(agent-world-raylib PROPERTIES
    IMPORTED_LOCATION "${agent_world_raylib_SOURCE_DIR}/lib/libraylib.a"
    INTERFACE_INCLUDE_DIRECTORIES "${agent_world_raylib_SOURCE_DIR}/include")

find_library(COCOA Cocoa REQUIRED)
find_library(IMAGEIO ImageIO REQUIRED)
find_library(IOKIT IOKit REQUIRED)
find_library(COREVIDEO CoreVideo REQUIRED)
find_library(OPENGL OpenGL REQUIRED)
find_library(QUARTZCORE QuartzCore REQUIRED)
target_link_libraries(agent-world-raylib INTERFACE
    "${COCOA}" "${IOKIT}" "${COREVIDEO}" "${OPENGL}" "${QUARTZCORE}")
set(RAYLIB_LICENSE "${agent_world_raylib_SOURCE_DIR}/LICENSE")
