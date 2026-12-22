add_executable(rms_turntable
    src/main.cpp
)

target_link_libraries(rms_turntable PRIVATE
    rox_viewer_common
)

if(MSVC)
    target_compile_options(rms_turntable PRIVATE /W3 /permissive-)
else()
    target_compile_options(rms_turntable PRIVATE -Wall -Wextra)
endif()

set_target_properties(rms_turntable PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)

rox_configure_executable(rms_turntable)

# Reuse existing sample meshes/shaders/textures without duplicating assets in git
set(_rms_resources_src "${CMAKE_SOURCE_DIR}/cube_test_cmake/resources")
if(EXISTS "${_rms_resources_src}")
    add_custom_command(TARGET rms_turntable POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${_rms_resources_src}"
            "$<TARGET_FILE_DIR:rms_turntable>/resources"
        COMMENT "Copying .rms resources to rms_turntable output directory"
    )
endif()
