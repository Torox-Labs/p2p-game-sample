add_executable(ran_turntable
    src/main.cpp
)

target_link_libraries(ran_turntable PRIVATE
    rox_viewer_common
)

if(MSVC)
    target_compile_options(ran_turntable PRIVATE /W3 /permissive-)
else()
    target_compile_options(ran_turntable PRIVATE -Wall -Wextra)
endif()

set_target_properties(ran_turntable PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)

rox_configure_executable(ran_turntable)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources")
    add_custom_command(TARGET ran_turntable POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/resources"
            "$<TARGET_FILE_DIR:ran_turntable>/resources"
        COMMENT "Copying .ran demo rig resources to ran_turntable output directory"
    )
endif()
