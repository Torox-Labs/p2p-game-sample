cmake_minimum_required(VERSION 3.21)

# Default macOS deployment target before project() so compiler checks match rox-engine.
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS deployment version")
endif()

project(p2p_game_sample LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_property(_p2p_is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _p2p_is_multi_config AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "Choose the type of build (Debug, Release, RelWithDebInfo, MinSizeRel)." FORCE)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(RoxEngineTarget)

if(APPLE)
    option(P2P_BUILD_VIEWERS "Build ImGui turntable viewers (common/rms/ran)" OFF)
else()
    option(P2P_BUILD_VIEWERS "Build ImGui turntable viewers (common/rms/ran)" ON)
endif()

if(P2P_BUILD_VIEWERS)
    include(ViewerDeps)
    add_subdirectory(common)
    add_subdirectory(rms_turntable)
    add_subdirectory(ran_turntable)
elseif(APPLE)
    message(STATUS "macOS: P2P_BUILD_VIEWERS=OFF (skipping OpenGL3/Win32/X11 viewers; building tps_shooter and cube_test)")
endif()

add_subdirectory(tps_shooter)

option(P2P_BUILD_CUBE_TEST "Build legacy cube_test_cmake sample" ON)
if(P2P_BUILD_CUBE_TEST)
    add_subdirectory(cube_test_cmake)
endif()
