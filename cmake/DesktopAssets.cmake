# Keep inputs outside the checkout. Only the four runtime files enter the build.
find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
set(AW_ASSETS "${CMAKE_CURRENT_BINARY_DIR}/desktop-assets")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/manifest.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/script/desktop_assets.py")
execute_process(COMMAND "${Python3_EXECUTABLE}" -IB "${CMAKE_CURRENT_SOURCE_DIR}/script/desktop_assets.py"
    "${AW_ASSETS}" RESULT_VARIABLE asset_result)
if(NOT asset_result EQUAL 0)
    message(FATAL_ERROR "Cannot prepare verified desktop resources. See assets/icons/README.md")
endif()
