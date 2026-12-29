# Default to matching static raylib/Whisper sources. Offline packagers can
# provide unpacked FetchContent trees or matching installed CMake packages.
option(AGENT_WORLD_SYSTEM_RAYLIB "Use installed raylib 6.2" OFF)
option(AGENT_WORLD_SYSTEM_WHISPER "Use an installed whisper.cpp and ggml" OFF)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build bundled raylib and Whisper statically")
if(AGENT_WORLD_SYSTEM_RAYLIB)
    find_package(raylib 6.2 CONFIG REQUIRED)
else()
    set(BUILD_EXAMPLES OFF CACHE BOOL "")
    set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "Use X11 (or XWayland) on Linux")
    FetchContent_Declare(agent_world_raylib
        URL https://github.com/raysan5/raylib/archive/refs/tags/6.2.tar.gz
        URL_HASH SHA256=df7a13129b1bec9e73a6962efff170beba310ee6eab8f94cd000b7316b4db5ee)
    FetchContent_MakeAvailable(agent_world_raylib)
    if(WIN32)
        # Static SDL2 and User32 export these names too. Rename both the
        # bundled raylib definitions and the declarations its consumers see.
        target_compile_definitions(raylib PUBLIC
            CloseWindow=AW_RaylibCloseWindow
            MatrixIdentity=AW_RaylibMatrixIdentity
            MatrixMultiply=AW_RaylibMatrixMultiply)
    endif()
    install(FILES "${agent_world_raylib_SOURCE_DIR}/LICENSE" DESTINATION licenses/raylib COMPONENT game)
    install(FILES third_party/raylib/NOTICE.txt DESTINATION licenses/raylib COMPONENT game)
endif()
add_library(agent-world-raylib INTERFACE)
target_link_libraries(agent-world-raylib INTERFACE raylib)

if(NOT AGENT_WORLD_SYSTEM_WHISPER)
    foreach(flag WHISPER_BUILD_TESTS WHISPER_BUILD_EXAMPLES WHISPER_BUILD_SERVER
            GGML_NATIVE GGML_OPENMP GGML_BACKEND_DL GGML_AVX GGML_AVX2 GGML_FMA GGML_F16C GGML_BMI2)
        set(${flag} OFF CACHE BOOL "Portable CPU build")
    endforeach()
    FetchContent_Declare(agent_world_whisper
        URL https://github.com/ggml-org/whisper.cpp/archive/refs/tags/v1.9.5.tar.gz
        URL_HASH SHA256=ff1a9053feb509ff9d7729703355541ae9690073a6b1c40eb692c962e0dc1720)
    FetchContent_MakeAvailable(agent_world_whisper)
    install(FILES "${agent_world_whisper_SOURCE_DIR}/LICENSE" DESTINATION licenses/whisper.cpp COMPONENT game)
    install(FILES third_party/whisper.cpp/NOTICE.txt DESTINATION licenses/whisper.cpp COMPONENT game)
endif()
