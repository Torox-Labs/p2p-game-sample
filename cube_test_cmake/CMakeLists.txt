cmake_minimum_required(VERSION 3.21)
project(cube_test LANGUAGES C CXX)

# ====== Set C++ Standard ======
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ====== Platform Detection ======
if(WIN32)
    message(STATUS "Building for Windows")
    set(PLATFORM_WINDOWS TRUE)
elseif(APPLE)
    message(STATUS "Building for macOS")
    set(PLATFORM_MACOS TRUE)
elseif(UNIX AND NOT ANDROID)
    message(STATUS "Building for Linux")
    set(PLATFORM_LINUX TRUE)
else()
    message(FATAL_ERROR "Unsupported platform")
endif()

# ====== Build Type Configuration ======
get_property(_is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT CMAKE_BUILD_TYPE AND NOT _is_multi_config)
    set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "Choose the type of build." FORCE)
endif()

# ====== Rox Engine Integration ======
option(ROX_INCLUDE_ENGINE "Include and build the rox-engine CMake project as part of this solution" ON)
option(ROX_FETCH_ENGINE "Automatically fetch rox-engine from GitHub if ROX_ENGINE_PATH is not found locally" ON)
set(ROX_ENGINE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../../rox-engine" CACHE PATH "Path to local rox-engine source directory")
set(ROX_ENGINE_GIT_REPOSITORY "https://github.com/Torox-Labs/rox-engine.git" CACHE STRING "Git repository URL for rox-engine fallback fetch")
set(ROX_ENGINE_GIT_TAG "master" CACHE STRING "Git branch/tag/commit for rox-engine fallback fetch")

if(ROX_INCLUDE_ENGINE)
    if(EXISTS "${ROX_ENGINE_PATH}/CMakeLists.txt")
        message(STATUS "Including local rox-engine project from: ${ROX_ENGINE_PATH}")
        set(ROX_ENGINE_SOURCE_DIR "${ROX_ENGINE_PATH}")
        add_subdirectory("${ROX_ENGINE_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/rox-engine")
    elseif(ROX_FETCH_ENGINE)
        message(STATUS "Local rox-engine not found at ${ROX_ENGINE_PATH}; fetching from ${ROX_ENGINE_GIT_REPOSITORY} (${ROX_ENGINE_GIT_TAG})")
        include(FetchContent)
        FetchContent_Declare(
            rox_engine
            GIT_REPOSITORY "${ROX_ENGINE_GIT_REPOSITORY}"
            GIT_TAG        "${ROX_ENGINE_GIT_TAG}"
            GIT_SHALLOW    TRUE
        )
        FetchContent_MakeAvailable(rox_engine)
        set(ROX_ENGINE_SOURCE_DIR "${rox_engine_SOURCE_DIR}")
    else()
        message(FATAL_ERROR
            "rox-engine not found at '${ROX_ENGINE_PATH}'. "
            "Clone Torox-Labs/rox-engine there, pass -DROX_ENGINE_PATH=<path>, "
            "enable -DROX_FETCH_ENGINE=ON, or pass -DROX_INCLUDE_ENGINE=OFF "
            "with -DROX_ENGINE_BUILD_PATH=<path> to link a pre-built engine."
        )
    endif()
else()
    set(ROX_ENGINE_SOURCE_DIR "${ROX_ENGINE_PATH}")
    if(NOT DEFINED ROX_ENGINE_BUILD_PATH)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../rox-engine-build")
            set(_default_rox_build "${CMAKE_CURRENT_SOURCE_DIR}/../../rox-engine-build")
        elseif(EXISTS "${ROX_ENGINE_PATH}/build")
            set(_default_rox_build "${ROX_ENGINE_PATH}/build")
        else()
            set(_default_rox_build "${CMAKE_CURRENT_SOURCE_DIR}/../../rox-engine-build")
        endif()
        set(ROX_ENGINE_BUILD_PATH "${_default_rox_build}" CACHE PATH "Path to pre-built rox-engine build directory")
    endif()
endif()

# ====== Source and Include Directories ======
set(SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src")
set(INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/include")
set(SHADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
set(RESOURCES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/resources")

# ====== Automatically Collect Source Files ======
# Collect all C++ source files
file(GLOB_RECURSE CPP_SOURCES 
    "${SOURCE_DIR}/*.cpp"
    "${SOURCE_DIR}/*.cxx"
    "${SOURCE_DIR}/*.cc"
    "${SOURCE_DIR}/*.c"
)

# Collect all header files (both from src and include directories)
file(GLOB_RECURSE HEADER_FILES 
    "${SOURCE_DIR}/*.h"
    "${SOURCE_DIR}/*.hpp"
    "${SOURCE_DIR}/*.hxx"
)

# Add include directory headers if the directory exists
if(EXISTS "${INCLUDE_DIR}")
    file(GLOB_RECURSE INCLUDE_HEADERS 
        "${INCLUDE_DIR}/*.h"
        "${INCLUDE_DIR}/*.hpp"
        "${INCLUDE_DIR}/*.hxx"
    )
    list(APPEND HEADER_FILES ${INCLUDE_HEADERS})
endif()

# Collect shader files for IDE integration
file(GLOB_RECURSE SHADER_FILES 
    "${SHADERS_DIR}/*.glsl"
    "${SHADERS_DIR}/*.vert"
    "${SHADERS_DIR}/*.frag"
    "${SHADERS_DIR}/*.geom"
    "${SHADERS_DIR}/*.comp"
    "${SHADERS_DIR}/*.txt"
    "${SHADERS_DIR}/*.vs"
    "${SHADERS_DIR}/*.fs"
)

# Collect resource files for IDE integration
file(GLOB_RECURSE RESOURCE_FILES 
    "${RESOURCES_DIR}/*.rms"
    "${RESOURCES_DIR}/*.ran"
    "${RESOURCES_DIR}/*.txt"
    "${RESOURCES_DIR}/*.dds"
    "${RESOURCES_DIR}/*.tga"
    "${RESOURCES_DIR}/*.jpg"
    "${RESOURCES_DIR}/*.png"
    "${RESOURCES_DIR}/*.bmp"
    "${RESOURCES_DIR}/*.obj"
    "${RESOURCES_DIR}/*.mtl"
    "${RESOURCES_DIR}/*.fbx"
    "${RESOURCES_DIR}/*.dae"
    "${RESOURCES_DIR}/*.wav"
    "${RESOURCES_DIR}/*.ogg"
    "${RESOURCES_DIR}/*.mp3"
    "${RESOURCES_DIR}/*.rsh"
)

# Debug output for found files
list(LENGTH CPP_SOURCES NUM_CPP)
list(LENGTH HEADER_FILES NUM_HEADERS)
list(LENGTH SHADER_FILES NUM_SHADERS)
list(LENGTH RESOURCE_FILES NUM_RESOURCES)

message(STATUS "Found ${NUM_CPP} C++ source files")
message(STATUS "Found ${NUM_HEADERS} header files")
message(STATUS "Found ${NUM_SHADERS} shader files")
message(STATUS "Found ${NUM_RESOURCES} resource files")

# ====== Create the executable ======
add_executable(${PROJECT_NAME} 
    ${CPP_SOURCES} 
    ${HEADER_FILES}
    ${SHADER_FILES}
    ${RESOURCE_FILES}
)

# ====== Include Directories ======
# Add include directories
if(EXISTS "${INCLUDE_DIR}")
    target_include_directories(${PROJECT_NAME} PRIVATE ${INCLUDE_DIR})
endif()

target_include_directories(${PROJECT_NAME} PRIVATE ${SOURCE_DIR})

# Add Rox Engine include directories
target_include_directories(${PROJECT_NAME} PRIVATE
    ${ROX_ENGINE_SOURCE_DIR}/Engine
    ${ROX_ENGINE_SOURCE_DIR}/Engine/RoxCore
    ${ROX_ENGINE_SOURCE_DIR}/Engine/RoxGraphics
)

# ====== Link Rox Engine Libraries ======
if(ROX_INCLUDE_ENGINE)
    message(STATUS "Linking against in-tree rox-engine CMake targets")
    # Link the engine static module targets in topological order.
    # The empty rox_engine SHARED target is still part of the solution/ALL_BUILD,
    # but is not linked directly here because rox_engine.h checks ROX_ENGINE_EXPORTS
    # (not CMake's rox_engine_EXPORTS), so MSVC produces no rox_engine.lib import library.
    target_link_libraries(${PROJECT_NAME} PRIVATE
        RoxApp
        RoxScene
        RoxInput
        RoxRender
        RoxResources
        RoxFormats
        RoxSystem
        RoxMath
        RoxMemory
        RoxLogger
    )
else()
    if(_is_multi_config)
        set(ROX_LIB_DIR "${ROX_ENGINE_BUILD_PATH}/lib/$<CONFIG>")
        set(ROX_BIN_DIR "${ROX_ENGINE_BUILD_PATH}/bin/$<CONFIG>")
    else()
        set(ROX_LIB_DIR "${ROX_ENGINE_BUILD_PATH}/lib/${CMAKE_BUILD_TYPE}")
        set(ROX_BIN_DIR "${ROX_ENGINE_BUILD_PATH}/bin/${CMAKE_BUILD_TYPE}")
    endif()

    message(STATUS "CMAKE_BUILD_TYPE: ${CMAKE_BUILD_TYPE}")
    message(STATUS "ROX_LIB_DIR: ${ROX_LIB_DIR}")
    message(STATUS "ROX_ENGINE_BUILD_PATH: ${ROX_ENGINE_BUILD_PATH}")

    if(PLATFORM_WINDOWS)
        if(MSVC)
            set(LIB_PREFIX "")
            set(STATIC_LIB_EXT ".lib")
        else()
            set(LIB_PREFIX "lib")
            set(STATIC_LIB_EXT ".a")
        endif()
    else()
        set(LIB_PREFIX "lib")
        set(STATIC_LIB_EXT ".a")
    endif()

    target_link_libraries(${PROJECT_NAME} PRIVATE
        # High-level libraries
        ${ROX_LIB_DIR}/${LIB_PREFIX}RoxApp${STATIC_LIB_EXT}
        ${ROX_LIB_DIR}/${LIB_PREFIX}RoxScene${STATIC_LIB_EXT}
        ${ROX_LIB_DIR}/${LIB_PREFIX}RoxInput${STATIC_LIB_EXT}

        # Mid-level libraries
        ${ROX_LIB_DIR}/${LIB_PREFIX}RoxRender${STATIC_LIB_EXT}
        ${ROX_LIB_DIR}/${LIB_PREFIX}RoxResources${STATIC_LIB_EXT}
        ${ROX_LIB_DIR}/${LIB_PREFIX}RoxFormats${STATIC_LIB_EXT}
        ${ROX_LIB_DIR}/${LIB_PREFIX}RoxSystem${STATIC_LIB_EXT}

        # Core libraries last
        ${ROX_LIB_DIR}/${LIB_PREFIX}RoxMath${STATIC_LIB_EXT}
        ${ROX_LIB_DIR}/${LIB_PREFIX}RoxMemory${STATIC_LIB_EXT}
        ${ROX_LIB_DIR}/${LIB_PREFIX}RoxLogger${STATIC_LIB_EXT}
    )
endif()

# ====== Platform-Specific System Libraries and Flags ======
if(PLATFORM_WINDOWS)
    target_link_libraries(${PROJECT_NAME} PRIVATE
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
        target_compile_definitions(${PROJECT_NAME} PRIVATE
            _CRT_SECURE_NO_WARNINGS
            WIN32_LEAN_AND_MEAN
            NOMINMAX
        )
        target_compile_options(${PROJECT_NAME} PRIVATE
            /W3
            /permissive-
        )
    endif()
elseif(PLATFORM_LINUX)
    # OpenGL/GLX is loaded at runtime via dlopen in RoxLinuxAdapter
    find_package(X11 REQUIRED)
    find_package(Threads REQUIRED)
    target_link_libraries(${PROJECT_NAME} PRIVATE
        ${X11_LIBRARIES}
        ${CMAKE_DL_LIBS}
        Threads::Threads
    )
    if(NOT ROX_INCLUDE_ENGINE)
        set_target_properties(${PROJECT_NAME} PROPERTIES
            BUILD_RPATH "${ROX_LIB_DIR}"
            INSTALL_RPATH "$ORIGIN/../lib"
        )
    endif()
elseif(PLATFORM_MACOS)
    find_library(COCOA_FRAMEWORK Cocoa)
    find_library(OPENGL_FRAMEWORK OpenGL)
    find_library(IOKIT_FRAMEWORK IOKit)
    find_library(COREVIDEO_FRAMEWORK CoreVideo)

    target_link_libraries(${PROJECT_NAME} PRIVATE
        ${COCOA_FRAMEWORK}
        ${OPENGL_FRAMEWORK}
        ${IOKIT_FRAMEWORK}
        ${COREVIDEO_FRAMEWORK}
    )
    if(NOT ROX_INCLUDE_ENGINE)
        set_target_properties(${PROJECT_NAME} PROPERTIES
            BUILD_RPATH "${ROX_LIB_DIR}"
            INSTALL_RPATH "@executable_path/../lib"
        )
    endif()
endif()

# ====== Organize Files in IDE ======
set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT ${PROJECT_NAME})
# Create source groups for better organization in Visual Studio/other IDEs
source_group("Source Files" FILES ${CPP_SOURCES})
source_group("Header Files" FILES ${HEADER_FILES})
source_group("Shader Files" FILES ${SHADER_FILES})
source_group("Resource Files" FILES ${RESOURCE_FILES})

# Create more specific source groups for better organization
foreach(source ${CPP_SOURCES})
    get_filename_component(source_path "${source}" PATH)
    file(RELATIVE_PATH source_path_rel "${SOURCE_DIR}" "${source_path}")
    string(REPLACE "/" "\\" group_path "${source_path_rel}")
    source_group("Source Files\\${group_path}" FILES "${source}")
endforeach()

foreach(header ${HEADER_FILES})
    get_filename_component(header_path "${header}" PATH)
    if("${header}" MATCHES "${INCLUDE_DIR}")
        file(RELATIVE_PATH header_path_rel "${INCLUDE_DIR}" "${header_path}")
    else()
        file(RELATIVE_PATH header_path_rel "${SOURCE_DIR}" "${header_path}")
    endif()
    string(REPLACE "/" "\\" group_path "${header_path_rel}")
    source_group("Header Files\\${group_path}" FILES "${header}")
endforeach()

# Organize shader files in IDE
foreach(shader ${SHADER_FILES})
    get_filename_component(shader_path "${shader}" PATH)
    file(RELATIVE_PATH shader_path_rel "${SHADERS_DIR}" "${shader_path}")
    string(REPLACE "/" "\\" group_path "${shader_path_rel}")
    if(group_path STREQUAL "")
        source_group("Shader Files" FILES "${shader}")
    else()
        source_group("Shader Files\\${group_path}" FILES "${shader}")
    endif()
endforeach()

# Organize resource files in IDE
foreach(resource ${RESOURCE_FILES})
    get_filename_component(resource_path "${resource}" PATH)
    file(RELATIVE_PATH resource_path_rel "${RESOURCES_DIR}" "${resource_path}")
    string(REPLACE "/" "\\" group_path "${resource_path_rel}")
    if(group_path STREQUAL "")
        source_group("Resource Files" FILES "${resource}")
    else()
        source_group("Resource Files\\${group_path}" FILES "${resource}")
    endif()
endforeach()

# ====== Create Asset Targets for IDE Integration ======
# Create separate targets for shaders and resources to ensure they appear in IDE
# if(SHADER_FILES)
#     add_custom_target(${PROJECT_NAME}_Shaders
#         SOURCES ${SHADER_FILES}
#     )
    
#     # Organize shader files in folders
#     foreach(shader ${SHADER_FILES})
#         get_filename_component(shader_path "${shader}" PATH)
#         file(RELATIVE_PATH shader_path_rel "${SHADERS_DIR}" "${shader_path}")
#         string(REPLACE "/" "\\" group_path "${shader_path_rel}")
#         if(group_path STREQUAL "")
#             source_group("Shader Files" FILES "${shader}")
#         else()
#             source_group("Shader Files\\${group_path}" FILES "${shader}")
#         endif()
#     endforeach()
    
#     # Set folder properties for Visual Studio
#     set_target_properties(${PROJECT_NAME}_Shaders PROPERTIES FOLDER "Assets")
# endif()

# if(RESOURCE_FILES)
#     add_custom_target(${PROJECT_NAME}_Resources
#         SOURCES ${RESOURCE_FILES}
#     )
    
#     # Organize resource files in folders
#     foreach(resource ${RESOURCE_FILES})
#         get_filename_component(resource_path "${resource}" PATH)
#         file(RELATIVE_PATH resource_path_rel "${RESOURCES_DIR}" "${resource_path}")
#         string(REPLACE "/" "\\" group_path "${resource_path_rel}")
#         if(group_path STREQUAL "")
#             source_group("Resource Files" FILES "${resource}")
#         else()
#             source_group("Resource Files\\${group_path}" FILES "${resource}")
#         endif()
#     endforeach()
    
#     # Set folder properties for Visual Studio
#     set_target_properties(${PROJECT_NAME}_Resources PROPERTIES FOLDER "Assets")
# endif()

# ====== Set Folder Properties for Visual Studio ======
# set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER "Applications")

# Create a combined assets target that includes both shaders and resources
# if(SHADER_FILES OR RESOURCE_FILES)
#     add_custom_target(${PROJECT_NAME}_AllAssets
#         SOURCES ${SHADER_FILES} ${RESOURCE_FILES}
#     )
    
#     # Organize all asset files
#     foreach(asset ${SHADER_FILES} ${RESOURCE_FILES})
#         get_filename_component(asset_path "${asset}" PATH)
#         get_filename_component(asset_name "${asset}" NAME)
        
#         if("${asset}" MATCHES "${SHADERS_DIR}")
#             file(RELATIVE_PATH asset_path_rel "${SHADERS_DIR}" "${asset_path}")
#             if(asset_path_rel STREQUAL "")
#                 source_group("Shaders" FILES "${asset}")
#             else()
#                 string(REPLACE "/" "\\" group_path "${asset_path_rel}")
#                 source_group("Shaders\\${group_path}" FILES "${asset}")
#             endif()
#         elseif("${asset}" MATCHES "${RESOURCES_DIR}")
#             file(RELATIVE_PATH asset_path_rel "${RESOURCES_DIR}" "${asset_path}")
#             if(asset_path_rel STREQUAL "")
#                 source_group("Resources" FILES "${asset}")
#             else()
#                 string(REPLACE "/" "\\" group_path "${asset_path_rel}")
#                 source_group("Resources\\${group_path}" FILES "${asset}")
#             endif()
#         endif()
#     endforeach()
    
#     set_target_properties(${PROJECT_NAME}_AllAssets PROPERTIES FOLDER "Assets")
    
#     # Make the main target depend on the assets
#     add_dependencies(${PROJECT_NAME} ${PROJECT_NAME}_AllAssets)
#     if(TARGET ${PROJECT_NAME}_Shaders)
#         add_dependencies(${PROJECT_NAME} ${PROJECT_NAME}_Shaders)
#     endif()
#     if(TARGET ${PROJECT_NAME}_Resources)
#         add_dependencies(${PROJECT_NAME} ${PROJECT_NAME}_Resources)
#     endif()
# endif()

# ====== Copy Resources ======
# Copy resources directory if it exists
if(EXISTS "${RESOURCES_DIR}")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${RESOURCES_DIR}
        $<TARGET_FILE_DIR:${PROJECT_NAME}>/resources
        COMMENT "Copying resources to output directory"
    )
endif()

# Copy shaders directory if it exists
if(EXISTS "${SHADERS_DIR}")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${SHADERS_DIR}
        $<TARGET_FILE_DIR:${PROJECT_NAME}>/shaders
        COMMENT "Copying shaders to output directory"
    )
endif()

# ====== Windows-specific DLL copying ======
if(PLATFORM_WINDOWS AND NOT ROX_INCLUDE_ENGINE)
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

# ====== Installation (Optional) ======
install(TARGETS ${PROJECT_NAME}
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)

# Install resources if they exist
if(EXISTS "${RESOURCES_DIR}")
    install(DIRECTORY ${RESOURCES_DIR}
        DESTINATION bin
        FILES_MATCHING PATTERN "*"
    )
endif()

# Install shaders if they exist
if(EXISTS "${SHADERS_DIR}")
    install(DIRECTORY ${SHADERS_DIR}
        DESTINATION bin
        FILES_MATCHING PATTERN "*"
    )
endif()

# ====== Auto-regenerate on CMakeLists.txt change ======
# This ensures that when you add new files, CMake will automatically detect them
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${SOURCE_DIR}
    ${INCLUDE_DIR}
    ${SHADERS_DIR}
    ${RESOURCES_DIR}
)