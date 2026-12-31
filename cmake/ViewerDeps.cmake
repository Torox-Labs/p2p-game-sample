include_guard(GLOBAL)

include(FetchContent)

# ====== Dear ImGui (Docking Branch) ======
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.9b-docking
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(imgui)

if(NOT TARGET imgui_docking)
    set(_imgui_sources
        "${imgui_SOURCE_DIR}/imgui.cpp"
        "${imgui_SOURCE_DIR}/imgui_draw.cpp"
        "${imgui_SOURCE_DIR}/imgui_tables.cpp"
        "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    )
    if(APPLE)
        list(APPEND _imgui_sources "${imgui_SOURCE_DIR}/backends/imgui_impl_metal.mm")
        set_source_files_properties("${imgui_SOURCE_DIR}/backends/imgui_impl_metal.mm"
            PROPERTIES COMPILE_OPTIONS "-fobjc-arc"
        )
    else()
        list(APPEND _imgui_sources "${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp")
    endif()

    add_library(imgui_docking STATIC ${_imgui_sources})
    target_include_directories(imgui_docking PUBLIC
        "${imgui_SOURCE_DIR}"
        "${imgui_SOURCE_DIR}/backends"
    )
    # Uses built-in imgui_impl_opengl3_loader.h (dlopen libGL.so.1 on Linux, opengl32 on Windows)
    # and native Metal backend (imgui_impl_metal.mm) on macOS.
    if(WIN32)
        target_link_libraries(imgui_docking PUBLIC opengl32)
    elseif(APPLE)
        find_library(METAL_FRAMEWORK Metal REQUIRED)
        find_library(QUARTZCORE_FRAMEWORK QuartzCore REQUIRED)
        find_library(FOUNDATION_FRAMEWORK Foundation REQUIRED)
        find_library(COCOA_FRAMEWORK Cocoa REQUIRED)
        target_link_libraries(imgui_docking PUBLIC
            ${METAL_FRAMEWORK}
            ${QUARTZCORE_FRAMEWORK}
            ${FOUNDATION_FRAMEWORK}
            ${COCOA_FRAMEWORK}
        )
    elseif(UNIX AND NOT APPLE)
        target_link_libraries(imgui_docking PUBLIC ${CMAKE_DL_LIBS})
    endif()

    if(MSVC)
        target_compile_options(imgui_docking PRIVATE /w)
    else()
        target_compile_options(imgui_docking PRIVATE -w)
    endif()
    set_target_properties(imgui_docking PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
endif()

# ====== ImGuizmo ======
# Raw commit SHA: do not pass GIT_SHALLOW TRUE
FetchContent_Declare(
    imguizmo
    GIT_REPOSITORY https://github.com/CedricGuillemet/ImGuizmo.git
    GIT_TAG 5b473bc30438dc128520b90b688745bca85c4a91
)
FetchContent_MakeAvailable(imguizmo)

if(NOT TARGET imguizmo)
    add_library(imguizmo STATIC
        "${imguizmo_SOURCE_DIR}/src/ImGuizmo.cpp"
    )
    target_include_directories(imguizmo PUBLIC
        "${imguizmo_SOURCE_DIR}/src"
    )
endif()

target_link_libraries(imguizmo PUBLIC imgui_docking)
if(MSVC)
    target_compile_options(imguizmo PRIVATE /w)
else()
    target_compile_options(imguizmo PRIVATE -w)
endif()
set_target_properties(imguizmo PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
