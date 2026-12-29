# The release script uses the tools in this same digest-checked SDK.
set(sparkle_version 2.11.1)
set(sparkle_sha d1ab0b72bb04127d1bc3c530a65521a69399149c772d18937e4b5a18a73ade98)
set(sdk "${CMAKE_BINARY_DIR}/sparkle-sdk")
set(archive "${CMAKE_BINARY_DIR}/Sparkle-${sparkle_version}.tar.xz")
file(DOWNLOAD
    "https://github.com/sparkle-project/Sparkle/releases/download/${sparkle_version}/Sparkle-${sparkle_version}.tar.xz"
    "${archive}" EXPECTED_HASH "SHA256=${sparkle_sha}" TLS_VERIFY ON)
file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${sdk}")
set(AW_SPARKLE_PLIST [=[
    <key>LSMinimumSystemVersion</key><string>13.0</string>
    <key>SUFeedURL</key><string>https://github.com/6missedcalls/agent-world/releases/latest/download/appcast.xml</string>
    <key>SUPublicEDKey</key><string>EAAZPiyQ7KWWlRva2w4B2gU9fe6XGuCksIEzy5eleSE=</string>
    <key>SURequireSignedFeed</key><true/>
    <key>SURequireFeedBundleIdentifier</key><true/>
    <key>SUVerifyUpdateBeforeExtraction</key><true/>
    <key>SUAllowsKeyRotationBeforeExtraction</key><false/>
    <key>SUAllowsPackageUpdates</key><false/>
    <key>SUEnableAutomaticChecks</key><false/>
    <key>SUScheduledCheckInterval</key><integer>86400</integer>
    <key>SUAllowsAutomaticUpdates</key><false/>
    <key>SUAutomaticallyUpdate</key><false/>]=])

set_source_files_properties("${sdk}/LICENSE" PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/Licenses/Sparkle")
target_sources(agent-world-window PRIVATE "${sdk}/LICENSE")
target_compile_definitions(agent-world-window PRIVATE AGENT_WORLD_SPARKLE=1)
function(aw_embed_sparkle target)
    target_sources(${target} PRIVATE src/apple/updater.mm)
    target_link_libraries(${target} PRIVATE "${sdk}/Sparkle.framework")
    set_target_properties(${target} PROPERTIES
        BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "@executable_path/../Frameworks")
    set(framework "$<TARGET_BUNDLE_DIR:${target}>/Contents/Frameworks/Sparkle.framework")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND /usr/bin/ditto "${sdk}/Sparkle.framework" "${framework}"
        VERBATIM)
endfunction()
aw_embed_sparkle(agent-world-window)

if(BUILD_TESTING)
    add_executable(agent-world-sparkle-test MACOSX_BUNDLE tests/sparkle.mm)
    aw_target(agent-world-sparkle-test)
    target_link_libraries(agent-world-sparkle-test PRIVATE "${COCOA}")
    set_target_properties(agent-world-sparkle-test PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/src/apple/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "Agent World Update Tests"
        MACOSX_BUNDLE_GUI_IDENTIFIER "local.agent-world.sparkle-tests"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
    aw_embed_sparkle(agent-world-sparkle-test)
    add_test(NAME agent-world-sparkle COMMAND agent-world-sparkle-test)
    add_test(NAME agent-world-sparkle-feed COMMAND "${Python3_EXECUTABLE}" -IB
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/sparkle_feed.py" "$<TARGET_BUNDLE_DIR:agent-world-window>" "${sdk}/bin")
    set_tests_properties(agent-world-sparkle-feed PROPERTIES TIMEOUT 120)
endif()
