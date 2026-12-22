cmake_minimum_required(VERSION 3.21)
project(tps_shooter CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
    set(PLATFORM_WINDOWS TRUE)
elseif(APPLE)
    set(PLATFORM_MACOS TRUE)
elseif(UNIX AND NOT ANDROID)
    set(PLATFORM_LINUX TRUE)
else()
    message(FATAL_ERROR "Unsupported platform")
endif()

set(ROX_ENGINE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../../rox-engine" CACHE PATH "Path to rox-engine source directory")
if(NOT DEFINED ROX_ENGINE_BUILD_PATH)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../rox-engine-build")
        set(_default_rox_build "${CMAKE_CURRENT_SOURCE_DIR}/../../rox-engine-build")
    elseif(EXISTS "${ROX_ENGINE_PATH}/build")
        set(_default_rox_build "${ROX_ENGINE_PATH}/build")
    else()
        set(_default_rox_build "${CMAKE_CURRENT_SOURCE_DIR}/../../rox-engine-build")
    endif()
    set(ROX_ENGINE_BUILD_PATH "${_default_rox_build}" CACHE PATH "Path to rox-engine build directory")
endif()

get_property(_is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT CMAKE_BUILD_TYPE AND NOT _is_multi_config AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "Choose the type of build." FORCE)
endif()

if(_is_multi_config OR CMAKE_CONFIGURATION_TYPES)
    set(ROX_LIB_DIR "${ROX_ENGINE_BUILD_PATH}/lib/$<CONFIG>")
    set(ROX_BIN_DIR "${ROX_ENGINE_BUILD_PATH}/bin/$<CONFIG>")
else()
    set(ROX_LIB_DIR "${ROX_ENGINE_BUILD_PATH}/lib/${CMAKE_BUILD_TYPE}")
    set(ROX_BIN_DIR "${ROX_ENGINE_BUILD_PATH}/bin/${CMAKE_BUILD_TYPE}")
endif()

if(PLATFORM_WINDOWS)
    if(MSVC)
        set(LIB_PREFIX "")
        set(STATIC_LIB_EXT ".lib")
        set(ENGINE_LIB_NAME "rox_engine")
    else()
        set(LIB_PREFIX "lib")
        set(STATIC_LIB_EXT ".a")
        set(ENGINE_LIB_NAME "librox_engine")
    endif()
    set(SHARED_LIB_EXT ".dll")
elseif(PLATFORM_LINUX)
    set(LIB_PREFIX "lib")
    set(STATIC_LIB_EXT ".a")
    set(SHARED_LIB_EXT ".so")
    set(ENGINE_LIB_NAME "librox_engine")
elseif(PLATFORM_MACOS)
    set(LIB_PREFIX "lib")
    set(STATIC_LIB_EXT ".a")
    set(SHARED_LIB_EXT ".dylib")
    set(ENGINE_LIB_NAME "librox_engine")
endif()

set(TPS_CORE_SOURCES
    src/InputState.cpp
    src/ThirdPersonCamera.cpp
    src/CharacterAnimator.cpp
    src/PlayerController.cpp
    src/WeaponSystem.cpp
    src/ArenaWorld.cpp
    src/DebugHudRenderer.cpp
)

add_library(tps_core STATIC ${TPS_CORE_SOURCES})
target_include_directories(tps_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${ROX_ENGINE_PATH}/Engine
    ${ROX_ENGINE_PATH}/Engine/RoxCore
    ${ROX_ENGINE_PATH}/Engine/RoxGraphics
)

function(link_rox_engine target_name)
    if(PLATFORM_WINDOWS)
        target_link_libraries(${target_name} PRIVATE
            ${ROX_LIB_DIR}/${ENGINE_LIB_NAME}${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxApp${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxScene${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxInput${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxRender${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxResources${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxFormats${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxSystem${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxMath${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxMemory${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxLogger${STATIC_LIB_EXT}
            opengl32 gdi32 user32 kernel32 shell32 ole32 oleaut32 uuid comdlg32 advapi32 winmm
        )
        if(MSVC)
            target_compile_definitions(${target_name} PRIVATE _CRT_SECURE_NO_WARNINGS WIN32_LEAN_AND_MEAN NOMINMAX)
            target_compile_options(${target_name} PRIVATE /W3 /permissive-)
        endif()
    else()
        target_link_libraries(${target_name} PRIVATE
            ${ROX_LIB_DIR}/${ENGINE_LIB_NAME}${SHARED_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxApp${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxScene${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxInput${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxRender${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxResources${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxFormats${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxSystem${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxMath${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxMemory${STATIC_LIB_EXT}
            ${ROX_LIB_DIR}/${LIB_PREFIX}RoxLogger${STATIC_LIB_EXT}
        )
        if(PLATFORM_LINUX)
            find_package(X11 REQUIRED)
            find_package(Threads REQUIRED)
            target_link_libraries(${target_name} PRIVATE
                ${X11_LIBRARIES}
                ${CMAKE_DL_LIBS}
                Threads::Threads
            )
            set_target_properties(${target_name} PROPERTIES
                BUILD_RPATH "${ROX_LIB_DIR}"
                INSTALL_RPATH "$ORIGIN/../lib"
            )
        elseif(PLATFORM_MACOS)
            find_library(COCOA_FRAMEWORK Cocoa REQUIRED)
            find_library(OPENGL_FRAMEWORK OpenGL REQUIRED)
            find_library(IOKIT_FRAMEWORK IOKit REQUIRED)
            find_library(COREVIDEO_FRAMEWORK CoreVideo REQUIRED)
            target_link_libraries(${target_name} PRIVATE
                ${COCOA_FRAMEWORK}
                ${OPENGL_FRAMEWORK}
                ${IOKIT_FRAMEWORK}
                ${COREVIDEO_FRAMEWORK}
            )
            set_target_properties(${target_name} PROPERTIES
                BUILD_RPATH "${ROX_LIB_DIR}"
                INSTALL_RPATH "@executable_path/../lib"
            )
        endif()
    endif()
endfunction()

add_executable(${PROJECT_NAME} src/main.cpp)
target_link_libraries(${PROJECT_NAME} PRIVATE tps_core)
link_rox_engine(${PROJECT_NAME})

set(RESOURCES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/resources")
if(EXISTS "${RESOURCES_DIR}")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${RESOURCES_DIR}
        $<TARGET_FILE_DIR:${PROJECT_NAME}>/resources
        COMMENT "Copying resources to output directory"
    )
endif()

if(PLATFORM_WINDOWS)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/copy_rox_dlls.cmake"
        "file(GLOB _dlls \"\${BIN_DIR}/*.dll\" \"\${LIB_DIR}/*.dll\")\n"
        "foreach(_dll IN LISTS _dlls)\n"
        "    execute_process(COMMAND \"\${CMAKE_COMMAND}\" -E copy_if_different \"\${_dll}\" \"\${OUT_DIR}\")\n"
        "endforeach()\n"
    )
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -DBIN_DIR=${ROX_BIN_DIR}
            -DLIB_DIR=${ROX_LIB_DIR}
            -DOUT_DIR=$<TARGET_FILE_DIR:${PROJECT_NAME}>
            -P "${CMAKE_CURRENT_BINARY_DIR}/copy_rox_dlls.cmake"
        COMMENT "Copying Rox Engine DLLs"
    )
endif()

enable_testing()
add_executable(tps_shooter_tests tests/test_tps_shooter.cpp)
target_link_libraries(tps_shooter_tests PRIVATE tps_core)
target_compile_definitions(tps_shooter_tests PRIVATE TPS_RESOURCES_DIR="${RESOURCES_DIR}/")
link_rox_engine(tps_shooter_tests)
add_test(NAME tps_shooter_tests COMMAND tps_shooter_tests)
