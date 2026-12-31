include_guard(GLOBAL)

# ====== Rox Engine Source & Build Paths ======
set(ROX_ENGINE_PATH "${CMAKE_SOURCE_DIR}/../rox-engine" CACHE PATH "Path to rox-engine source directory")

if(NOT DEFINED ROX_ENGINE_BUILD_PATH)
    set(_rox_cfg_lower "debug")
    if(CMAKE_BUILD_TYPE)
        string(TOLOWER "${CMAKE_BUILD_TYPE}" _rox_cfg_lower)
    endif()

    set(_rox_is_universal FALSE)
    if(APPLE AND CMAKE_OSX_ARCHITECTURES)
        list(LENGTH CMAKE_OSX_ARCHITECTURES _rox_arch_count)
        if(_rox_arch_count GREATER 1)
            set(_rox_is_universal TRUE)
        endif()
    endif()

    set(_rox_build_candidates "${CMAKE_SOURCE_DIR}/../rox-engine-build")
    if(_rox_is_universal)
        list(APPEND _rox_build_candidates
            "${ROX_ENGINE_PATH}/build/macos-universal-${_rox_cfg_lower}"
            "${ROX_ENGINE_PATH}/build/macos-universal-release"
            "${ROX_ENGINE_PATH}/build/macos-universal-debug"
        )
    endif()
    list(APPEND _rox_build_candidates
        "${ROX_ENGINE_PATH}/build/${_rox_cfg_lower}"
        "${ROX_ENGINE_PATH}/build/debug"
        "${ROX_ENGINE_PATH}/build/release"
        "${ROX_ENGINE_PATH}/build"
    )

    set(_default_rox_build "${ROX_ENGINE_PATH}/build")
    foreach(_cand IN LISTS _rox_build_candidates)
        if(EXISTS "${_cand}/lib" OR EXISTS "${_cand}/RoxEnginePlatformDeps.cmake")
            set(_default_rox_build "${_cand}")
            break()
        endif()
    endforeach()
    set(ROX_ENGINE_BUILD_PATH "${_default_rox_build}" CACHE PATH "Path to rox-engine build directory")
endif()

# ====== Platform Detection ======
if(WIN32)
    set(ROX_PLATFORM_WINDOWS TRUE)
elseif(APPLE)
    set(ROX_PLATFORM_MACOS TRUE)
elseif(UNIX AND NOT ANDROID)
    set(ROX_PLATFORM_LINUX TRUE)
else()
    message(FATAL_ERROR "Unsupported platform for rox::engine target")
endif()

# ====== Build Type / Config Directories ======
get_property(_rox_is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(_rox_is_multi_config OR CMAKE_CONFIGURATION_TYPES)
    set(ROX_LIB_DIR "${ROX_ENGINE_BUILD_PATH}/lib/$<CONFIG>")
    set(ROX_BIN_DIR "${ROX_ENGINE_BUILD_PATH}/bin/$<CONFIG>")
else()
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "Choose the type of build." FORCE)
    endif()
    set(ROX_LIB_DIR "${ROX_ENGINE_BUILD_PATH}/lib/${CMAKE_BUILD_TYPE}")
    set(ROX_BIN_DIR "${ROX_ENGINE_BUILD_PATH}/bin/${CMAKE_BUILD_TYPE}")
endif()

# ====== Platform-Specific Library Naming ======
if(ROX_PLATFORM_WINDOWS)
    if(MSVC)
        set(_ROX_LIB_PREFIX "")
        set(_ROX_STATIC_EXT ".lib")
        set(_ROX_ENGINE_LIB "${ROX_LIB_DIR}/rox_engine.lib")
    else()
        set(_ROX_LIB_PREFIX "lib")
        set(_ROX_STATIC_EXT ".a")
        set(_ROX_ENGINE_LIB "${ROX_LIB_DIR}/librox_engine.a")
    endif()
elseif(ROX_PLATFORM_LINUX)
    set(_ROX_LIB_PREFIX "lib")
    set(_ROX_STATIC_EXT ".a")
    set(_ROX_ENGINE_LIB "${ROX_LIB_DIR}/librox_engine.so")
elseif(ROX_PLATFORM_MACOS)
    set(_ROX_LIB_PREFIX "lib")
    set(_ROX_STATIC_EXT ".a")
    set(_ROX_ENGINE_LIB "${ROX_LIB_DIR}/librox_engine.dylib")
endif()

message(STATUS "ROX_ENGINE_PATH: ${ROX_ENGINE_PATH}")
message(STATUS "ROX_ENGINE_BUILD_PATH: ${ROX_ENGINE_BUILD_PATH}")
message(STATUS "ROX_LIB_DIR: ${ROX_LIB_DIR}")

# ====== Interface Target: rox::engine ======
if(NOT TARGET rox::engine)
    add_library(rox_engine_interface INTERFACE)
    add_library(rox::engine ALIAS rox_engine_interface)

    target_include_directories(rox_engine_interface INTERFACE
        "${ROX_ENGINE_PATH}/Engine"
        "${ROX_ENGINE_PATH}/Engine/RoxCore"
        "${ROX_ENGINE_PATH}/Engine/RoxGraphics"
    )

    target_link_libraries(rox_engine_interface INTERFACE
        "${_ROX_ENGINE_LIB}"
        "${ROX_LIB_DIR}/${_ROX_LIB_PREFIX}RoxApp${_ROX_STATIC_EXT}"
        "${ROX_LIB_DIR}/${_ROX_LIB_PREFIX}RoxScene${_ROX_STATIC_EXT}"
        "${ROX_LIB_DIR}/${_ROX_LIB_PREFIX}RoxInput${_ROX_STATIC_EXT}"
        "${ROX_LIB_DIR}/${_ROX_LIB_PREFIX}RoxRender${_ROX_STATIC_EXT}"
        "${ROX_LIB_DIR}/${_ROX_LIB_PREFIX}RoxResources${_ROX_STATIC_EXT}"
        "${ROX_LIB_DIR}/${_ROX_LIB_PREFIX}RoxFormats${_ROX_STATIC_EXT}"
        "${ROX_LIB_DIR}/${_ROX_LIB_PREFIX}RoxSystem${_ROX_STATIC_EXT}"
        "${ROX_LIB_DIR}/${_ROX_LIB_PREFIX}RoxMath${_ROX_STATIC_EXT}"
        "${ROX_LIB_DIR}/${_ROX_LIB_PREFIX}RoxMemory${_ROX_STATIC_EXT}"
        "${ROX_LIB_DIR}/${_ROX_LIB_PREFIX}RoxLogger${_ROX_STATIC_EXT}"
    )

    if(ROX_PLATFORM_WINDOWS)
        target_link_libraries(rox_engine_interface INTERFACE
            opengl32
            gdi32
            user32
            kernel32
            shell32
            ole32
            oleaut32
            uuid
            comdlg32
            advapi32
            winmm
        )
        if(MSVC)
            target_compile_definitions(rox_engine_interface INTERFACE
                _CRT_SECURE_NO_WARNINGS
                WIN32_LEAN_AND_MEAN
                NOMINMAX
            )
        endif()
    elseif(ROX_PLATFORM_LINUX)
        find_package(X11 REQUIRED)
        find_package(Threads REQUIRED)
        target_link_libraries(rox_engine_interface INTERFACE
            ${X11_LIBRARIES}
            ${CMAKE_DL_LIBS}
            Threads::Threads
        )
    elseif(ROX_PLATFORM_MACOS)
        if(EXISTS "${ROX_ENGINE_BUILD_PATH}/RoxEnginePlatformDeps.cmake")
            include("${ROX_ENGINE_BUILD_PATH}/RoxEnginePlatformDeps.cmake")
            if(ROX_ENGINE_PLATFORM_LIBS)
                target_link_libraries(rox_engine_interface INTERFACE ${ROX_ENGINE_PLATFORM_LIBS})
            endif()
        else()
            find_library(COCOA_FRAMEWORK Cocoa)
            find_library(QUARTZCORE_FRAMEWORK QuartzCore)
            find_library(METAL_FRAMEWORK Metal)
            find_library(COREGRAPHICS_FRAMEWORK CoreGraphics)
            find_library(FOUNDATION_FRAMEWORK Foundation)
            target_link_libraries(rox_engine_interface INTERFACE
                ${COCOA_FRAMEWORK}
                ${QUARTZCORE_FRAMEWORK}
                ${METAL_FRAMEWORK}
                ${COREGRAPHICS_FRAMEWORK}
                ${FOUNDATION_FRAMEWORK}
            )
        endif()
    endif()
endif()

# ====== Executable Configuration Helper (RPATH / Windows DLL Copy) ======
function(rox_configure_executable target_name)
    if(ROX_PLATFORM_LINUX)
        set_target_properties(${target_name} PROPERTIES
            BUILD_RPATH "${ROX_LIB_DIR}"
            INSTALL_RPATH "$ORIGIN/../lib"
        )
    elseif(ROX_PLATFORM_MACOS)
        set_target_properties(${target_name} PROPERTIES
            BUILD_RPATH "${ROX_LIB_DIR}"
            INSTALL_RPATH "@executable_path/../lib"
        )
    elseif(ROX_PLATFORM_WINDOWS)
        set(_copy_script "${CMAKE_BINARY_DIR}/copy_rox_dlls.cmake")
        if(NOT EXISTS "${_copy_script}")
            file(WRITE "${_copy_script}"
                "file(GLOB _dlls \"\${BIN_DIR}/*.dll\" \"\${LIB_DIR}/*.dll\")\n"
                "foreach(_dll IN LISTS _dlls)\n"
                "    execute_process(COMMAND \"\${CMAKE_COMMAND}\" -E copy_if_different \"\${_dll}\" \"\${OUT_DIR}\")\n"
                "endforeach()\n"
            )
        endif()
        add_custom_command(TARGET ${target_name} POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                "-DBIN_DIR=${ROX_BIN_DIR}"
                "-DLIB_DIR=${ROX_LIB_DIR}"
                "-DOUT_DIR=$<TARGET_FILE_DIR:${target_name}>"
                -P "${_copy_script}"
            COMMENT "Copying Rox Engine DLLs for ${target_name}"
        )
    endif()
endfunction()
