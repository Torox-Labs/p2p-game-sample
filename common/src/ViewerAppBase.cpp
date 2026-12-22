#include "rox_viewer/ViewerAppBase.h"

#include <imgui.h>
#include <ImGuizmo.h>
#include <RoxInput/RoxButtonCodes.h>
#include <RoxLogger/RoxLogger.h>
#include <RoxRender/RoxRender.h>
#include <RoxRender/RoxStatistics.h>
#include <RoxResources/RoxResources.h>
#include <RoxScene/RoxCamera.h>
#include <RoxScene/RoxMaterial.h>
#include <RoxScene/RoxMesh.h>
#include <RoxSystem/RoxSystem.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <imgui_internal.h>
#include <iostream>
#include <sstream>

namespace RoxViewer
{

ViewerLaunchConfig ViewerLaunchConfig::parseArgs(int argc, char** argv)
{
    ViewerLaunchConfig cfg;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--width" && i + 1 < argc)
        {
            const int v = std::atoi(argv[++i]);
            if (v >= 320 && v <= 7680)
                cfg.width = static_cast<unsigned int>(v);
        }
        else if (arg == "--height" && i + 1 < argc)
        {
            const int v = std::atoi(argv[++i]);
            if (v >= 240 && v <= 4320)
                cfg.height = static_cast<unsigned int>(v);
        }
        else if (arg == "--resources" && i + 1 < argc)
        {
            cfg.resources_dir = argv[++i];
        }
        else if (arg == "--smoke-test-frames" && i + 1 < argc)
        {
            const int v = std::atoi(argv[++i]);
            if (v > 0)
                cfg.smoke_test_frames = static_cast<unsigned int>(v);
        }
        else if (arg.rfind("--", 0) != 0)
        {
            cfg.positional_args.push_back(arg);
        }
    }
    return cfg;
}

ViewerAppBase::ViewerAppBase(const ViewerLaunchConfig& config, const char* default_title)
    : m_config(config),
      m_base_title(default_title ? default_title : "Rox Viewer"),
      m_window_w(config.width),
      m_window_h(config.height),
      m_vp_w(1080),
      m_vp_h(960),
      m_vp_screen_pos(0.0f, 0.0f),
      m_vp_screen_size(1080.0f, 960.0f),
      m_viewport_hovered(false),
      m_show_viewport(true),
      m_show_debug(true),
      m_show_tree(true),
      m_show_help_popup(false),
      m_reset_dock_layout(true),
      m_turntable_spin(true),
      m_turntable_speed_deg(22.0f),
      m_turntable_angle_deg(0.0f),
      m_show_grid(true),
      m_show_turntable(true),
      m_show_axes(true),
      m_show_aabb(true),
      m_frustum_cull(true),
      m_highlight_missing_tex(false),
      m_gizmo_op(GizmoOp::Translate),
      m_gizmo_space(GizmoSpace::Local),
      m_gizmo_snap(false),
      m_gizmo_snap_val(0.25f),
      m_drag_mode(DragMode::None),
      m_mouse_x(0),
      m_mouse_y(0),
      m_press_x(0),
      m_press_y(0),
      m_dragged_since_press(false),
      m_freed(false)
{
    setTitle(m_base_title.c_str());
}

ViewerAppBase::~ViewerAppBase()
{
    // Safety net if destruction happens without onFree()
    if (!m_freed)
        m_log_capture.uninstall();
}

void ViewerAppBase::rescanResources()
{
    m_resource_tree.scan(m_resources_path);
}

bool ViewerAppBase::onSplash()
{
    RoxRender::setClearColor(0.09f, 0.11f, 0.14f, 1.0f);
    RoxRender::clear(true, true);
    return true;
}

void ViewerAppBase::onInit()
{
    m_freed = false;
    m_log_capture.install();

    RoxLogger::log() << "[Viewer] Initializing " << m_base_title << " ("
                     << m_window_w << "x" << m_window_h << ")\n";

    RoxRender::setClearColor(0.11f, 0.13f, 0.17f, 1.0f);
    RoxRender::setClearDepth(1.0f);
    RoxRender::DepthTest::enable(RoxRender::DepthTest::LESS);

    if (!m_config.resources_dir.empty())
    {
        m_resources_path = m_config.resources_dir;
    }
    else
    {
        const char* app_path = RoxSystem::getAppPath();
        m_resources_path = (app_path && app_path[0])
            ? (std::string(app_path) + "resources/")
            : "resources/";
    }

    if (!m_resources_path.empty() && m_resources_path.back() != '/' && m_resources_path.back() != '\\')
        m_resources_path.push_back('/');

    RoxResources::setResourcesPath(m_resources_path.c_str());
    rescanResources();

    RoxLogger::log() << "[Viewer] Resources path: " << m_resources_path
                     << " (" << m_resource_tree.getAllFiles().size() << " files)\n";

    const unsigned char white_pixel[4] = { 255, 255, 255, 255 };
    m_white_tex.build(white_pixel, 1, 1, RoxRender::RoxTexture::COLOR_RGBA);

    RoxScene::RoxMesh::registerLoadFunction(RoxScene::RoxMesh::loadRms);
    RoxScene::RoxMaterial::highlightMissingTextures(m_highlight_missing_tex);
    RoxScene::RoxMesh::setFrustumCull(m_frustum_cull);

    if (!m_imgui.init(m_window_w, m_window_h))
    {
        RoxLogger::log() << "[Viewer] ERROR: Failed to initialize Dear ImGui OpenGL3 backend\n";
        finish();
        return;
    }

    RoxLogger::log() << "[Viewer] OpenGL: " << m_imgui.getGlVendor()
                     << " | " << m_imgui.getGlRenderer()
                     << " | " << m_imgui.getGlVersion() << "\n";

    onViewerInit();
}

void ViewerAppBase::onFrame(unsigned int dt)
{
    m_perf.beginFrame();

    const unsigned int clamped_dt = (dt > 100u) ? 100u : dt;
    if (m_turntable_spin)
    {
        m_turntable_angle_deg += (static_cast<float>(clamped_dt) * 0.001f) * m_turntable_speed_deg;
        while (m_turntable_angle_deg >= 360.0f)
            m_turntable_angle_deg -= 360.0f;
        while (m_turntable_angle_deg < 0.0f)
            m_turntable_angle_deg += 360.0f;
    }

    onViewerUpdate(clamped_dt);
    m_perf.markUpdateEnd();

    // Render 3D scene into offscreen ViewportFbo at current viewport size
    m_viewport_fbo.ensureSize(m_vp_w, m_vp_h);

    RoxRender::Statistics::beginFrame();
    if (m_viewport_fbo.isComplete())
    {
        m_viewport_fbo.bind();
        RoxRender::setViewport(0, 0, static_cast<int>(m_vp_w), static_cast<int>(m_vp_h));
        RoxRender::setClearColor(0.11f, 0.13f, 0.17f, 1.0f);
        RoxRender::clear(true, true);

        const float aspect = static_cast<float>(m_vp_w) / static_cast<float>(std::max(1u, m_vp_h));
        m_camera.applyTo(RoxScene::getCamera(), aspect);

        m_turntable_grid.draw(m_turntable_angle_deg, m_show_grid, m_show_turntable, m_show_axes);
        onViewerRender3D();

        m_viewport_fbo.unbind();
    }
    m_perf.snapshotRenderStats(RoxRender::Statistics::get());
    m_perf.markSceneRenderEnd();

    // Begin Dear ImGui + ImGuizmo frame and build the 3 dockable windows
    m_imgui.newFrame(dt, m_window_w, m_window_h);
    drawMenuBarAndDockSpace();

    if (m_show_tree)
        drawTreeWindow();
    if (m_show_viewport)
        drawViewportWindow();
    if (m_show_debug)
        drawDebugWindow();
    drawHelpModal();

    // Present Dear ImGui to main window backbuffer
    RoxRender::setViewport(0, 0, static_cast<int>(m_window_w), static_cast<int>(m_window_h));
    RoxRender::setClearColor(0.08f, 0.09f, 0.11f, 1.0f);
    RoxRender::clear(true, false);
    m_imgui.renderDrawData();

    // CRITICAL: invalidate RoxRenderOpengl cached GL state after ImGui draws directly with GL
    RoxRender::applyState(true);

    m_perf.endFrame(dt);

    if (m_config.smoke_test_frames > 0 && m_perf.getFrameCount() >= m_config.smoke_test_frames)
    {
        const RoxRender::Statistics& st = m_perf.getRenderStats();
        std::cout << "[SMOKE] frames=" << m_perf.getFrameCount()
                  << " win=" << m_window_w << "x" << m_window_h
                  << " vp=" << m_vp_w << "x" << m_vp_h
                  << " fbo_complete=" << (m_viewport_fbo.isComplete() ? 1 : 0)
                  << " draws=" << st.draw_count
                  << " verts=" << st.verts_count
                  << " opaque_polys=" << st.opaque_poly_count
                  << " transp_polys=" << st.transparent_poly_count
                  << " gl=\"" << m_imgui.getGlVersion() << "\""
                  << std::endl;
        finish();
    }
}

void ViewerAppBase::drawMenuBarAndDockSpace()
{
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);

    const ImGuiWindowFlags host_flags =
        ImGuiWindowFlags_MenuBar |
        ImGuiWindowFlags_NoDocking |
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoNavFocus |
        ImGuiWindowFlags_NoBackground;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("DockSpaceHost", nullptr, host_flags);
    ImGui::PopStyleVar(3);

    if (ImGui::BeginMenuBar())
    {
        if (ImGui::BeginMenu("File"))
        {
            onViewerDrawFileMenuItems();
            if (ImGui::MenuItem("Rescan Resources"))
                rescanResources();
            ImGui::Separator();
            if (ImGui::MenuItem("Exit", "Esc"))
                finish();
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("View"))
        {
            ImGui::MenuItem("3D Viewport", nullptr, &m_show_viewport);
            ImGui::MenuItem("Debugging & Performance", nullptr, &m_show_debug);
            ImGui::MenuItem("Included Files & Scene Tree", nullptr, &m_show_tree);
            ImGui::Separator();
            ImGui::MenuItem("Floor Grid", nullptr, &m_show_grid);
            ImGui::MenuItem("Turntable Ring", nullptr, &m_show_turntable);
            ImGui::MenuItem("World Axes", nullptr, &m_show_axes);
            ImGui::MenuItem("Selection AABB", nullptr, &m_show_aabb);
            ImGui::Separator();
            if (ImGui::MenuItem("Reset 3-Window Layout"))
                m_reset_dock_layout = true;
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Camera"))
        {
            if (ImGui::MenuItem("Frame Selection", "F"))
                onViewerFrameSelection();
            if (ImGui::MenuItem("Reset Camera"))
                m_camera.reset();
            ImGui::Separator();
            if (ImGui::MenuItem("Front", "1"))  m_camera.setPreset(CameraPreset::Front);
            if (ImGui::MenuItem("Back"))        m_camera.setPreset(CameraPreset::Back);
            if (ImGui::MenuItem("Left"))        m_camera.setPreset(CameraPreset::Left);
            if (ImGui::MenuItem("Right", "3"))  m_camera.setPreset(CameraPreset::Right);
            if (ImGui::MenuItem("Top", "7"))    m_camera.setPreset(CameraPreset::Top);
            if (ImGui::MenuItem("Isometric", "0")) m_camera.setPreset(CameraPreset::Iso);
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Gizmo"))
        {
            if (ImGui::MenuItem("Select / None", "Q", m_gizmo_op == GizmoOp::None))      m_gizmo_op = GizmoOp::None;
            if (ImGui::MenuItem("Translate", "W", m_gizmo_op == GizmoOp::Translate))     m_gizmo_op = GizmoOp::Translate;
            if (ImGui::MenuItem("Rotate", "E", m_gizmo_op == GizmoOp::Rotate))           m_gizmo_op = GizmoOp::Rotate;
            if (ImGui::MenuItem("Scale", "R", m_gizmo_op == GizmoOp::Scale))             m_gizmo_op = GizmoOp::Scale;
            ImGui::Separator();
            if (ImGui::MenuItem("Local Space", nullptr, m_gizmo_space == GizmoSpace::Local)) m_gizmo_space = GizmoSpace::Local;
            if (ImGui::MenuItem("World Space", nullptr, m_gizmo_space == GizmoSpace::World)) m_gizmo_space = GizmoSpace::World;
            ImGui::Separator();
            ImGui::MenuItem("Snap", nullptr, &m_gizmo_snap);
            ImGui::SetNextItemWidth(90.0f);
            ImGui::DragFloat("Snap Step", &m_gizmo_snap_val, 0.05f, 0.05f, 5.0f, "%.2f");
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Help"))
        {
            if (ImGui::MenuItem("Controls & Shortcuts"))
                m_show_help_popup = true;
            ImGui::EndMenu();
        }

        // Right-aligned live summary in menu bar
        std::ostringstream status;
        status.precision(1);
        status << std::fixed << m_perf.getFps() << " FPS | "
               << m_perf.getLastFrameMs() << " ms | VP "
               << m_vp_w << "x" << m_vp_h;
        const std::string status_str = status.str();
        const float text_w = ImGui::CalcTextSize(status_str.c_str()).x;
        const float target_x = ImGui::GetWindowWidth() - text_w - 14.0f;
        if (target_x > ImGui::GetCursorPosX() + 12.0f)
        {
            ImGui::SetCursorPosX(target_x);
            ImGui::TextDisabled("%s", status_str.c_str());
        }

        ImGui::EndMenuBar();
    }

    const ImGuiID dockspace_id = ImGui::GetID("RoxViewerDockSpace");
    if (m_reset_dock_layout)
    {
        m_reset_dock_layout = false;
        ImGui::DockBuilderRemoveNode(dockspace_id);
        ImGui::DockBuilderAddNode(dockspace_id, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspace_id, viewport->WorkSize);

        ImGuiID dock_main = dockspace_id;
        ImGuiID dock_left = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Left, 0.20f, nullptr, &dock_main);
        ImGuiID dock_right = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Right, 0.30f, nullptr, &dock_main);

        ImGui::DockBuilderDockWindow("Included Files & Scene Tree", dock_left);
        ImGui::DockBuilderDockWindow("3D Viewport", dock_main);
        ImGui::DockBuilderDockWindow("Debugging & Performance", dock_right);
        ImGui::DockBuilderFinish(dockspace_id);
    }

    ImGui::DockSpace(dockspace_id, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_None);
    ImGui::End();
}

void ViewerAppBase::drawViewportWindow()
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 4.0f));
    const bool visible = ImGui::Begin("3D Viewport", &m_show_viewport, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();

    if (!visible)
    {
        m_viewport_hovered = false;
        ImGui::End();
        return;
    }

    // Compact toolbar at top of 3D canvas
    auto gizmoBtn = [&](const char* label, GizmoOp op) {
        const bool active = (m_gizmo_op == op);
        if (active)
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.52f, 0.80f, 1.0f));
        if (ImGui::SmallButton(label))
            m_gizmo_op = op;
        if (active)
            ImGui::PopStyleColor();
    };

    gizmoBtn("Q:Off", GizmoOp::None);
    ImGui::SameLine();
    gizmoBtn("W:Move", GizmoOp::Translate);
    ImGui::SameLine();
    gizmoBtn("E:Rot", GizmoOp::Rotate);
    ImGui::SameLine();
    gizmoBtn("R:Scale", GizmoOp::Scale);
    ImGui::SameLine();
    if (ImGui::SmallButton(m_gizmo_space == GizmoSpace::Local ? "Local" : "World"))
    {
        m_gizmo_space = (m_gizmo_space == GizmoSpace::Local) ? GizmoSpace::World : GizmoSpace::Local;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    if (ImGui::SmallButton(m_turntable_spin ? "Spin: ON" : "Spin: OFF"))
        m_turntable_spin = !m_turntable_spin;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(76.0f);
    ImGui::DragFloat("##spin_spd", &m_turntable_speed_deg, 1.0f, -180.0f, 180.0f, "%.0f deg/s");
    ImGui::SameLine();
    if (ImGui::SmallButton("Zero"))
        m_turntable_angle_deg = 0.0f;
    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    if (ImGui::SmallButton("Frame"))
        onViewerFrameSelection();
    ImGui::SameLine();
    if (ImGui::SmallButton("Reset Cam"))
        m_camera.reset();

    onViewerDrawViewportToolbarExtras();

    ImGui::Separator();

    const float bottom_h = onViewerViewportBottomHeight();
    ImVec2 avail = ImGui::GetContentRegionAvail();
    if (bottom_h > 0.0f)
        avail.y -= (bottom_h + 6.0f);

    avail.x = std::max(avail.x, 64.0f);
    avail.y = std::max(avail.y, 64.0f);

    m_vp_w = static_cast<unsigned int>(avail.x);
    m_vp_h = static_cast<unsigned int>(avail.y);

    m_vp_screen_pos = ImGui::GetCursorScreenPos();
    m_vp_screen_size = avail;

    if (m_viewport_fbo.isComplete())
    {
        const ImTextureID tex_id = static_cast<ImTextureID>(static_cast<uintptr_t>(m_viewport_fbo.getColorGlTexId()));
        // Flip V because OpenGL texture origin is bottom-left while ImGui is top-left
        ImGui::Image(tex_id, m_vp_screen_size, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    }
    else
    {
        ImGui::Dummy(m_vp_screen_size);
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(m_vp_screen_pos.x + 16.0f, m_vp_screen_pos.y + 16.0f),
            IM_COL32(255, 110, 100, 255),
            "Offscreen Viewport FBO incomplete — see Debugging & Performance log.");
    }

    m_viewport_hovered = ImGui::IsItemHovered();

    // Draw ImGuizmo object/bone manipulator + top-right orientation cube
    onViewerViewportGizmo(m_vp_screen_pos, m_vp_screen_size);
    GizmoHelper::drawViewCube(m_camera, RoxScene::getCamera(), m_vp_screen_pos, m_vp_screen_size);

    // Subtle hint overlay in bottom-left of the 3D canvas
    ImGui::GetWindowDrawList()->AddText(
        ImVec2(m_vp_screen_pos.x + 10.0f, m_vp_screen_pos.y + m_vp_screen_size.y - 22.0f),
        IM_COL32(210, 220, 235, 160),
        "MMB/RMB/Alt+LMB: Orbit  |  Shift+MMB/RMB: Pan  |  Scroll: Zoom  |  F: Frame  |  Q/W/E/R: Gizmo");

    if (bottom_h > 0.0f)
    {
        ImGui::Separator();
        onViewerViewportBottomBar();
    }

    ImGui::End();
}

void ViewerAppBase::drawDebugWindow()
{
    if (!ImGui::Begin("Debugging & Performance", &m_show_debug))
    {
        ImGui::End();
        return;
    }

    if (ImGui::CollapsingHeader("Performance", ImGuiTreeNodeFlags_DefaultOpen))
    {
        ImGui::Text("FPS: %.1f (%.2f ms/frame)", m_perf.getFps(), m_perf.getLastFrameMs());
        ImGui::Text("Min / Avg / Max: %.2f / %.2f / %.2f ms",
                    m_perf.getMinFrameMs(), m_perf.getAvgFrameMs(), m_perf.getMaxFrameMs());
        ImGui::Text("CPU Stages: update %.2f ms | 3D %.2f ms | UI %.2f ms",
                    m_perf.getUpdateMs(), m_perf.getSceneRenderMs(), m_perf.getUiRenderMs());
        ImGui::Text("Frames Rendered: %llu", static_cast<unsigned long long>(m_perf.getFrameCount()));

        float history[PerfTracker::kHistorySize];
        m_perf.copyHistory(history);
        const float plot_max = std::max(33.3f, m_perf.getMaxFrameMs() * 1.15f);
        ImGui::PlotLines("Frame ms", history, static_cast<int>(PerfTracker::kHistorySize),
                         0, nullptr, 0.0f, plot_max, ImVec2(-1.0f, 68.0f));
    }

    if (ImGui::CollapsingHeader("Render & OpenGL", ImGuiTreeNodeFlags_DefaultOpen))
    {
        const RoxRender::Statistics& st = m_perf.getRenderStats();
        ImGui::Text("Draw Calls: %u", st.draw_count);
        ImGui::Text("Vertices Submitted: %u", st.verts_count);
        ImGui::Text("Opaque Polygons: %u", st.opaque_poly_count);
        ImGui::Text("Transparent Polygons: %u", st.transparent_poly_count);
        ImGui::Separator();
        ImGui::Text("Host Window: %ux%u", m_window_w, m_window_h);
        ImGui::Text("Viewport FBO: %ux%u (%s)",
                    m_viewport_fbo.getWidth(),
                    m_viewport_fbo.getHeight(),
                    m_viewport_fbo.isComplete() ? "COMPLETE" : "INCOMPLETE");
        ImGui::TextWrapped("GL Vendor: %s", m_imgui.getGlVendor().c_str());
        ImGui::TextWrapped("GL Renderer: %s", m_imgui.getGlRenderer().c_str());
        ImGui::TextWrapped("GL Version: %s", m_imgui.getGlVersion().c_str());
        ImGui::Separator();

        if (ImGui::Checkbox("Frustum Culling", &m_frustum_cull))
            RoxScene::RoxMesh::setFrustumCull(m_frustum_cull);
        if (ImGui::Checkbox("Blink Missing Textures", &m_highlight_missing_tex))
            RoxScene::RoxMaterial::highlightMissingTextures(m_highlight_missing_tex);
        ImGui::Checkbox("Show Grid", &m_show_grid);
        ImGui::SameLine();
        ImGui::Checkbox("Turntable", &m_show_turntable);
        ImGui::SameLine();
        ImGui::Checkbox("Axes", &m_show_axes);
        ImGui::Checkbox("Show AABB", &m_show_aabb);
    }

    if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen))
    {
        const RoxMath::Vector3 pos = m_camera.getPosition();
        const RoxMath::Vector3& tgt = m_camera.getTarget();
        ImGui::Text("Position: (%.2f, %.2f, %.2f)", pos.x, pos.y, pos.z);
        ImGui::Text("Target:   (%.2f, %.2f, %.2f)", tgt.x, tgt.y, tgt.z);
        ImGui::Text("Yaw: %.1f deg | Pitch: %.1f deg | Dist: %.2f",
                    m_camera.getYaw() * 57.2957795f,
                    m_camera.getPitch() * 57.2957795f,
                    m_camera.getDistance());
        float fov = m_camera.getFovDeg();
        if (ImGui::SliderFloat("FOV (deg)", &fov, 20.0f, 95.0f))
            m_camera.setFovDeg(fov);
        ImGui::Text("Turntable Angle: %.1f deg", m_turntable_angle_deg);
    }

    onViewerDrawDebugPanel();

    if (ImGui::CollapsingHeader("Engine Log", ImGuiTreeNodeFlags_DefaultOpen))
        m_log_capture.drawImGuiConsole();

    ImGui::End();
}

void ViewerAppBase::drawTreeWindow()
{
    if (!ImGui::Begin("Included Files & Scene Tree", &m_show_tree))
    {
        ImGui::End();
        return;
    }

    onViewerDrawTreePanel();
    ImGui::End();
}

void ViewerAppBase::drawHelpModal()
{
    if (m_show_help_popup)
    {
        ImGui::OpenPopup("Controls & Shortcuts");
        m_show_help_popup = false;
    }

    if (ImGui::BeginPopupModal("Controls & Shortcuts", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted(getViewerHelpText());
        ImGui::Separator();
        ImGui::BulletText("Orbit Camera: Middle-drag, Right-drag, or Alt + Left-drag");
        ImGui::BulletText("Pan Camera: Shift + Middle-drag, Shift + Right-drag, or Alt + Middle-drag");
        ImGui::BulletText("Zoom Camera: Mouse wheel");
        ImGui::BulletText("Orientation Cube: Click/drag top-right gizmo cube");
        ImGui::BulletText("Gizmo Modes: Q (None), W (Translate), E (Rotate), R (Scale)");
        ImGui::BulletText("Camera Presets: 1 (Front), 3 (Right), 7 (Top), 0 (Iso), F (Frame)");
        ImGui::BulletText("Space: Toggle playback / turntable spin");
        ImGui::BulletText("Esc: Exit application");
        ImGui::Separator();
        if (ImGui::Button("Close", ImVec2(120.0f, 0.0f)))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void ViewerAppBase::onResize(unsigned int w, unsigned int h)
{
    if (!w || !h)
        return;

    m_window_w = w;
    m_window_h = h;
}

void ViewerAppBase::onSuspend()
{
    m_drag_mode = DragMode::None;
    m_imgui.clearInputState();
}

void ViewerAppBase::onRestore()
{
    m_drag_mode = DragMode::None;
    m_imgui.clearInputState();
}

void ViewerAppBase::onFree()
{
    if (m_freed)
        return;

    m_freed = true;
    onViewerFree();
    m_debug_draw.release();
    m_turntable_grid.release();
    m_viewport_fbo.release();
    m_white_tex.unload();
    m_imgui.shutdown();
    m_log_capture.uninstall();
}

void ViewerAppBase::onMouseMove(int x, int y)
{
    const int dx = x - m_mouse_x;
    const int dy = y - m_mouse_y;
    m_mouse_x = x;
    m_mouse_y = y;

    m_imgui.onMouseMove(x, y);

    if (m_drag_mode == DragMode::Orbit)
    {
        m_camera.orbit(static_cast<float>(dx), static_cast<float>(dy));
    }
    else if (m_drag_mode == DragMode::Pan)
    {
        m_camera.pan(static_cast<float>(dx), static_cast<float>(dy), m_vp_screen_size.y);
    }
    else if (m_drag_mode == DragMode::PickCandidate)
    {
        const int dist_sq = (x - m_press_x) * (x - m_press_x) + (y - m_press_y) * (y - m_press_y);
        if (dist_sq > 25)
            m_dragged_since_press = true;
    }
}

void ViewerAppBase::onMouseButton(::RoxInput::MOUSE_BOTTON button, bool pressed)
{
    m_imgui.onMouseButton(button, pressed);

    const bool gizmo_active = ImGuizmo::IsOver() || ImGuizmo::IsUsing();
    const bool shift = m_imgui.isShiftDown();
    const bool alt = m_imgui.isAltDown();

    if (pressed)
    {
        m_press_x = m_mouse_x;
        m_press_y = m_mouse_y;
        m_dragged_since_press = false;

        if (!m_viewport_hovered || gizmo_active)
        {
            m_drag_mode = DragMode::None;
            return;
        }

        if (button == ::RoxInput::MOUSE_MIDDLE)
        {
            m_drag_mode = (shift || alt) ? DragMode::Pan : DragMode::Orbit;
        }
        else if (button == ::RoxInput::MOUSE_RIGHT)
        {
            m_drag_mode = shift ? DragMode::Pan : DragMode::Orbit;
        }
        else if (button == ::RoxInput::MOUSE_LEFT)
        {
            m_drag_mode = alt ? DragMode::Orbit : DragMode::PickCandidate;
        }
    }
    else
    {
        if (button == ::RoxInput::MOUSE_LEFT &&
            m_drag_mode == DragMode::PickCandidate &&
            !m_dragged_since_press &&
            m_viewport_hovered &&
            !gizmo_active &&
            m_vp_screen_size.x > 1.0f &&
            m_vp_screen_size.y > 1.0f)
        {
            const float lx = static_cast<float>(m_mouse_x) - m_vp_screen_pos.x;
            const float ly = static_cast<float>(m_mouse_y) - m_vp_screen_pos.y;
            if (lx >= 0.0f && ly >= 0.0f && lx <= m_vp_screen_size.x && ly <= m_vp_screen_size.y)
            {
                const RoxMath::Ray ray = RoxScene::getCamera().screenToRay(
                    lx, ly, m_vp_screen_size.x, m_vp_screen_size.y);
                onViewerPick(ray);
            }
        }
        m_drag_mode = DragMode::None;
    }
}

void ViewerAppBase::onMouseScroll(int dx, int dy)
{
    m_imgui.onMouseScroll(dx, dy);

    if (m_viewport_hovered && !ImGuizmo::IsUsing())
    {
#ifdef _WIN32
        const float wheel = static_cast<float>(dy) * 0.5f;
#else
        const float wheel = static_cast<float>(dy);
#endif
        m_camera.zoom(wheel);
    }
}

void ViewerAppBase::onKeyDown(unsigned int key, bool pressed)
{
    m_imgui.onKey(key, pressed);
    if (!pressed)
        return;

    if (key == ::RoxInput::KEY_ESCAPE)
    {
        finish();
        return;
    }

    if (ImGui::GetIO().WantTextInput)
        return;

    switch (key)
    {
    case ::RoxInput::KEY_SPACE: onViewerTogglePlayback(); break;
    case ::RoxInput::KEY_Q:     m_gizmo_op = GizmoOp::None; break;
    case ::RoxInput::KEY_W:     m_gizmo_op = GizmoOp::Translate; break;
    case ::RoxInput::KEY_E:     m_gizmo_op = GizmoOp::Rotate; break;
    case ::RoxInput::KEY_R:     m_gizmo_op = GizmoOp::Scale; break;
    case ::RoxInput::KEY_F:     onViewerFrameSelection(); break;
    case ::RoxInput::KEY_1:     m_camera.setPreset(CameraPreset::Front); break;
    case ::RoxInput::KEY_3:     m_camera.setPreset(CameraPreset::Right); break;
    case ::RoxInput::KEY_7:     m_camera.setPreset(CameraPreset::Top); break;
    case ::RoxInput::KEY_0:     m_camera.setPreset(CameraPreset::Iso); break;
    default: break;
    }
}

void ViewerAppBase::onKeyUp(unsigned int key, bool pressed)
{
    (void)pressed;
    m_imgui.onKey(key, false);
}

void ViewerAppBase::onCharcode(unsigned int key, bool pressed, bool autorepeat)
{
    m_imgui.onCharcode(key, pressed, autorepeat);
}

} // namespace RoxViewer
