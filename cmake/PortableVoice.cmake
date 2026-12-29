# Include only for a Windows/Linux window target or a standalone backend test.
# Existing imported or FetchContent targets can be supplied by the parent.
function(agent_world_add_portable_voice target)
    agent_world_add_voice_engine(${target})
    target_sources(${target} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../src/voice/sdl_capture.cpp")
endfunction()

# Also used by the real-time replay benchmark, which supplies its own microphone.
function(agent_world_add_voice_engine target)
    if(NOT TARGET whisper AND NOT TARGET whisper::whisper)
        find_package(whisper CONFIG REQUIRED)
    endif()
    if(TARGET whisper::whisper)
        set(whisper_target whisper::whisper)
    else()
        set(whisper_target whisper)
    endif()
    if(NOT TARGET SDL2::SDL2)
        find_package(SDL2 CONFIG REQUIRED)
    endif()
    if(NOT TARGET CURL::libcurl)
        find_package(CURL 7.85 REQUIRED)
    endif()
    if(NOT TARGET OpenSSL::Crypto)
        find_package(OpenSSL REQUIRED COMPONENTS Crypto)
    endif()
    find_package(Threads REQUIRED)

    set(src "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../src")
    target_sources(${target} PRIVATE
        "${src}/voice_input_portable.cpp" "${src}/voice/engine.cpp"
        "${src}/voice/model.cpp"
        "${src}/voice/whisper_engine.cpp")
    target_include_directories(${target} PRIVATE "${src}")
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_link_libraries(${target} PRIVATE ${whisper_target} SDL2::SDL2
        CURL::libcurl OpenSSL::Crypto Threads::Threads)
endfunction()
