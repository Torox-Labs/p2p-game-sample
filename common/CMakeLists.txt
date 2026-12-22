add_library(rox_viewer_common STATIC
    include/rox_viewer/ImGuiRoxBackend.h
    include/rox_viewer/NativeToolWindow.h
    include/rox_viewer/OrbitCamera.h
    include/rox_viewer/GizmoHelper.h
    include/rox_viewer/TurntableGrid.h
    include/rox_viewer/LogCapture.h
    include/rox_viewer/PerfTracker.h
    include/rox_viewer/ResourceTree.h
    include/rox_viewer/ViewerAppBase.h

    src/ImGuiRoxBackend.cpp
    src/NativeToolWindow.cpp
    src/OrbitCamera.cpp
    src/GizmoHelper.cpp
    src/TurntableGrid.cpp
    src/LogCapture.cpp
    src/PerfTracker.cpp
    src/ResourceTree.cpp
    src/ViewerAppBase.cpp
)

target_include_directories(rox_viewer_common PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(rox_viewer_common PUBLIC
    rox::engine
    imguizmo
    imgui_docking
)

if(MSVC)
    target_compile_options(rox_viewer_common PRIVATE /W3 /permissive-)
else()
    target_compile_options(rox_viewer_common PRIVATE -Wall -Wextra)
endif()

set_target_properties(rox_viewer_common PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)
