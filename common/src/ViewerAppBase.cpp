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
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <sstream>

namespace RoxViewer
{

namespace
{
    namespace fs = std::filesystem;

    std::string toLowerAscii(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return s;
    }
} // namespace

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

ViewerAppBase::ViewerAppBase(const ViewerLaunchConfig& config, const char* default_title, const char* short_name)
    : m_config(config),
      m_base_title(default_title ? default_title : "Rox Viewer"),
      m_short_name(short_name ? short_name : m_base_title),
      m_toast_is_error(false),
      m_toast_timer_sec(0.0f),
      m_window_w(config.width),
      m_window_h(config.height),
      m_show_help_popup(false),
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
    if (!m_freed)
        m_log_capture.uninstall();
}

void ViewerAppBase::deferMainContextAction(std::function<void()> action)
{
    if (action)
        m_deferred_actions.push_back(std::move(action));
}

void ViewerAppBase::flushDeferredActions()
{
    if (m_deferred_actions.empty())
        return;

    std::vector<std::function<void()>> batch;
    batch.swap(m_deferred_actions);
    for (auto& fn : batch)
    {
        if (fn)
            fn();
    }
}

void ViewerAppBase::rescanResources()
{
    m_resource_tree.scan(m_resources_path);

    const std::vector<ImportedFileEntry> imported = m_resource_provider.getImportedEntries();
    std::vector<FileEntry> tree_entries;
    tree_entries.reserve(imported.size());
    for (const ImportedFileEntry& imp : imported)
    {
        FileEntry fe;
        fe.name = imp.name;
        fe.relative_path = imp.virtual_path;
        fe.extension_lower = imp.extension_lower;
        fe.byte_size = imp.byte_size;
        fe.kind = imp.kind;
        fe.is_imported = true;
        fe.auto_imported = imp.auto_imported;
        tree_entries.push_back(std::move(fe));
    }
    m_resource_tree.setImportedFiles(tree_entries);
    onViewerResourcesRescanned();
}

void ViewerAppBase::showStatusToast(const std::string& msg, bool is_error, float duration_sec)
{
    m_toast_message = msg;
    m_toast_is_error = is_error;
    m_toast_timer_sec = duration_sec;
}

bool ViewerAppBase::isExternalDiskFile(const std::string& path) const
{
    if (path.empty())
        return false;
    std::error_code ec;
    const fs::path p = fs::u8path(path);
    if (!fs::exists(p, ec) || !fs::is_regular_file(p, ec))
        return false;
    return !m_resource_provider.hasInBaseFolder(path);
}

void ViewerAppBase::triggerImportDialog(ImportFilterMode filter, bool add_mode, bool force_in_app_browser)
{
    const std::string start_dir = !m_last_import_dir.empty() ? m_last_import_dir : m_resources_path;
    if (!force_in_app_browser && m_config.smoke_test_frames == 0)
    {
        std::vector<std::string> paths;
        const NativeDialogStatus st = openNativeFileDialog(filter, start_dir, paths);
        if (st == NativeDialogStatus::Selected && !paths.empty())
        {
            importSelectedPaths(paths, add_mode);
            return;
        }
        if (st == NativeDialogStatus::Cancelled)
            return;
    }

    m_file_dialog.open(filter, start_dir, add_mode, supportsAddToStageImport());
}

void ViewerAppBase::importSelectedPaths(const std::vector<std::string>& paths, bool add_mode)
{
    if (paths.empty())
        return;

    std::vector<std::string> rms_paths;
    std::vector<std::string> rsh_paths;
    std::vector<std::string> ran_paths;
    std::vector<std::string> other_paths;

    for (const std::string& p : paths)
    {
        const std::string ext = toLowerAscii(fs::u8path(p).extension().generic_u8string());
        if (ext == ".rms")
            rms_paths.push_back(p);
        else if (ext == ".rsh")
            rsh_paths.push_back(p);
        else if (ext == ".ran")
            ran_paths.push_back(p);
        else
            other_paths.push_back(p);
    }

    for (size_t i = 0; i < rms_paths.size(); ++i)
        importExternalPath(rms_paths[i], supportsAddToStageImport() ? (add_mode || i > 0) : false);
    for (const std::string& p : ran_paths)
        importExternalPath(p, false);
    for (const std::string& p : rsh_paths)
        importExternalPath(p, false);
    for (const std::string& p : other_paths)
        importExternalPath(p, add_mode);
}

bool ViewerAppBase::importExternalPath(const std::string& path, bool add_mode)
{
    const ImportResult res = AssetImporter::importFile(m_resource_provider, path);
    if (!res.ok)
    {
        const std::string err = res.error.empty() ? ("Failed to import: " + path) : res.error;
        RoxLogger::log() << "[Import] ERROR: " << err << "\n";
        showStatusToast(err, true, 6.0f);
        return false;
    }

    const fs::path parent = fs::u8path(res.primary_abs_path).parent_path();
    if (!parent.empty())
        m_last_import_dir = parent.generic_u8string();

    AssetImporter::reloadCachedResources(res);
    rescanResources();

    const std::string summary = AssetImporter::formatImportSummary(res);
    RoxLogger::log() << "[Import] " << summary << "\n";
    showStatusToast(summary, false, 5.5f);

    onViewerAssetsImported(res, add_mode);
    return true;
}

void ViewerAppBase::clearImportedAssets()
{
    m_resource_provider.clearImported();
    rescanResources();
    onViewerImportedCleared();
    RoxLogger::log() << "[Import] Cleared all in-session imported files.\n";
    showStatusToast("Cleared all imported files", false, 3.5f);
}

void ViewerAppBase::arrangeWindows()
{
    m_tree_window.setPosition(40, 60);
    m_tree_window.focus();
    m_debug_window.setPosition(1420, 60);
    m_debug_window.focus();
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

    namespace fs = std::filesystem;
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

    // Normalize positional args that point to existing files inside m_resources_path
    // while leaving truly external paths untouched so importExternalPath() runs.
    if (!m_config.positional_args.empty())
    {
        std::error_code ec;
        fs::path abs_res = fs::weakly_canonical(fs::path(m_resources_path), ec);
        if (ec)
        {
            ec.clear();
            abs_res = fs::absolute(fs::path(m_resources_path), ec);
        }
        if (!ec)
        {
            for (std::string& arg : m_config.positional_args)
            {
                std::error_code arg_ec;
                const fs::path p(arg);
                if (!fs::is_regular_file(p, arg_ec))
                    continue;
                fs::path abs_p = fs::weakly_canonical(p, arg_ec);
                if (arg_ec)
                {
                    arg_ec.clear();
                    abs_p = fs::absolute(p, arg_ec);
                }
                if (arg_ec)
                    continue;
                const fs::path rel = fs::relative(abs_p, abs_res, arg_ec);
                if (arg_ec || rel.empty())
                    continue;
                const std::string rel_str = ResourceTree::normalizeRelPath(rel.generic_string());
                if (!rel_str.empty() && rel_str != ".." && rel_str.rfind("../", 0) != 0)
                    arg = rel_str;
            }
        }
    }

    m_last_import_dir = m_resources_path;
    m_resource_provider.setBaseFolder(m_resources_path);
    RoxResources::setResourcesProvider(&m_resource_provider);
    rescanResources();

    RoxLogger::log() << "[Viewer] Resources path: " << m_resources_path
                     << " (" << m_resource_tree.getAllFiles().size() << " files)\n";

    const unsigned char white_pixel[4] = { 255, 255, 255, 255 };
    m_white_tex.build(white_pixel, 1, 1, RoxRender::RoxTexture::COLOR_RGBA);
    const unsigned char flat_normal_pixel[4] = { 128, 128, 255, 255 };
    m_flat_normal_tex.build(flat_normal_pixel, 1, 1, RoxRender::RoxTexture::COLOR_RGBA);
    const unsigned char black_pixel[4] = { 0, 0, 0, 255 };
    m_black_tex.build(black_pixel, 1, 1, RoxRender::RoxTexture::COLOR_RGBA);

    RoxScene::RoxMesh::registerLoadFunction(RoxScene::RoxMesh::loadRms);
    RoxScene::RoxMaterial::highlightMissingTextures(m_highlight_missing_tex);
    RoxScene::RoxMesh::setFrustumCull(m_frustum_cull);

    if (!m_imgui.init(m_window_w, m_window_h, true))
    {
        RoxLogger::log() << "[Viewer] ERROR: Failed to initialize main canvas ImGui backend\n";
        finish();
        return;
    }

    RoxLogger::log() << "[Viewer] OpenGL: " << m_imgui.getGlVendor()
                     << " | " << m_imgui.getGlRenderer()
                     << " | " << m_imgui.getGlVersion() << "\n";

    // Open standalone native OS tool windows alongside the main FHD 3D canvas
    const std::string tree_title = "Included Files & Scene Tree - " + m_short_name;
    const std::string debug_title = "Debugging & Performance - " + m_short_name;

    const bool tree_ok = m_tree_window.create(tree_title.c_str(), 40, 60, 400, 920);
    const bool debug_ok = m_debug_window.create(debug_title.c_str(), 1420, 60, 480, 920);

    RoxLogger::log() << "[Viewer] Window 2 (Debug): created=" << debug_ok
                     << " handle=" << m_debug_window.getNativeHandle()
                     << " size=" << m_debug_window.getWidth() << "x" << m_debug_window.getHeight() << "\n";
    RoxLogger::log() << "[Viewer] Window 3 (Tree):  created=" << tree_ok
                     << " handle=" << m_tree_window.getNativeHandle()
                     << " size=" << m_tree_window.getWidth() << "x" << m_tree_window.getHeight() << "\n";

    onViewerInit();
}

void ViewerAppBase::onFrame(unsigned int dt)
{
    m_perf.beginFrame();

    // Run deferred GPU/scene actions on Window 1's OpenGL context
    flushDeferredActions();

    const unsigned int clamped_dt = (dt > 100u) ? 100u : dt;
    if (m_toast_timer_sec > 0.0f)
    {
        m_toast_timer_sec -= static_cast<float>(clamped_dt) * 0.001f;
        if (m_toast_timer_sec <= 0.0f)
        {
            m_toast_timer_sec = 0.0f;
            m_toast_message.clear();
        }
    }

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

    // Direct full-FHD 3D rendering onto Window 1 backbuffer
    RoxRender::Statistics::beginFrame();
    RoxRender::setViewport(0, 0, static_cast<int>(m_window_w), static_cast<int>(m_window_h));
    RoxRender::setClearColor(0.11f, 0.13f, 0.17f, 1.0f);
    RoxRender::clear(true, true);

    const float aspect = static_cast<float>(m_window_w) / static_cast<float>(std::max(1u, m_window_h));
    m_camera.applyTo(RoxScene::getCamera(), aspect);

    m_turntable_grid.draw(m_turntable_angle_deg, m_show_grid, m_show_turntable, m_show_axes);
    onViewerRender3D();

    m_perf.snapshotRenderStats(RoxRender::Statistics::get());
    m_perf.markSceneRenderEnd();

    // Window 1 lightweight HUD + full-canvas ImGuizmo overlay
    m_imgui.newFrame(dt, m_window_w, m_window_h);
    drawMainMenuBar();
    drawCanvasHudOverlay();

    const ImVec2 canvas_pos(0.0f, 0.0f);
    const ImVec2 canvas_size(static_cast<float>(m_window_w), static_cast<float>(m_window_h));
    onViewerViewportGizmo(canvas_pos, canvas_size);
    GizmoHelper::drawViewCube(m_camera, RoxScene::getCamera(), canvas_pos, canvas_size);

    drawHelpModal();
    m_imgui.renderDrawData();
    m_perf.markMainUiEnd();

    // Window 2 & Window 3: independent standalone native OS windows
    m_debug_window.render(dt, [this]() { drawDebugContents(); });
    m_tree_window.render(dt, [this]() { drawTreeContents(); });

    // Restore/invalidate RoxRenderOpengl cached GL state after ImGui & tool window draws
    RoxRender::applyState(true);
    m_perf.endFrame(dt);

    if (m_config.smoke_test_frames > 0 && m_perf.getFrameCount() >= m_config.smoke_test_frames)
    {
        const RoxRender::Statistics& st = m_perf.getRenderStats();
        std::cout << "[SMOKE] frames=" << m_perf.getFrameCount()
                  << " win1=" << m_window_w << "x" << m_window_h
                  << " win2=" << m_debug_window.getWidth() << "x" << m_debug_window.getHeight()
                  << "(open=" << (m_debug_window.isVisible() ? 1 : 0) << ")"
                  << " win3=" << m_tree_window.getWidth() << "x" << m_tree_window.getHeight()
                  << "(open=" << (m_tree_window.isVisible() ? 1 : 0) << ")"
                  << " draws=" << st.draw_count
                  << " verts=" << st.verts_count
                  << " opaque_polys=" << st.opaque_poly_count
                  << " transp_polys=" << st.transparent_poly_count
                  << " gl=\"" << m_imgui.getGlVersion() << "\""
                  << std::endl;
        finish();
    }
}

void ViewerAppBase::drawMainMenuBar()
{
    if (!ImGui::BeginMainMenuBar())
        return;

    if (ImGui::BeginMenu("File"))
    {
        if (ImGui::MenuItem("Import Asset (.rms / .rsh / .ran)...", "Ctrl+O"))
            triggerImportDialog(ImportFilterMode::AllRox);
        if (ImGui::MenuItem("Import Mesh (.rms)..."))
            triggerImportDialog(ImportFilterMode::RmsOnly);
        if (ImGui::MenuItem("Import Shader (.rsh)..."))
            triggerImportDialog(ImportFilterMode::RshOnly);
        if (ImGui::MenuItem("Import Animation (.ran)..."))
            triggerImportDialog(ImportFilterMode::RanOnly);
        if (ImGui::MenuItem("Browse Files (In-App)..."))
            triggerImportDialog(ImportFilterMode::AllRox, false, true);
        const bool has_imported = !m_resource_provider.getImportedEntries().empty();
        if (ImGui::MenuItem("Clear Imported Files", nullptr, false, has_imported))
            clearImportedAssets();
        ImGui::Separator();
        onViewerDrawFileMenuItems();
        if (ImGui::MenuItem("Rescan Resources"))
            rescanResources();
        ImGui::Separator();
        if (ImGui::MenuItem("Exit", "Esc"))
            finish();
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Windows"))
    {
        bool dbg_vis = m_debug_window.isVisible();
        if (ImGui::MenuItem("Debugging & Performance", "F2", &dbg_vis))
        {
            m_debug_window.setVisible(dbg_vis);
            if (dbg_vis)
                m_debug_window.focus();
        }

        bool tree_vis = m_tree_window.isVisible();
        if (ImGui::MenuItem("Included Files & Scene Tree", "F3", &tree_vis))
        {
            m_tree_window.setVisible(tree_vis);
            if (tree_vis)
                m_tree_window.focus();
        }

        ImGui::Separator();
        if (ImGui::MenuItem("Show All Windows"))
        {
            m_tree_window.focus();
            m_debug_window.focus();
        }
        if (ImGui::MenuItem("Arrange Windows"))
            arrangeWindows();
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("View"))
    {
        ImGui::MenuItem("Floor Grid", nullptr, &m_show_grid);
        ImGui::MenuItem("Turntable Ring", nullptr, &m_show_turntable);
        ImGui::MenuItem("World Axes", nullptr, &m_show_axes);
        ImGui::MenuItem("Selection AABB", nullptr, &m_show_aabb);
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Camera"))
    {
        if (ImGui::MenuItem("Frame Selection", "F"))
            onViewerFrameSelection();
        if (ImGui::MenuItem("Reset Camera"))
            m_camera.reset();
        ImGui::Separator();
        if (ImGui::MenuItem("Front", "1"))     m_camera.setPreset(CameraPreset::Front);
        if (ImGui::MenuItem("Back"))           m_camera.setPreset(CameraPreset::Back);
        if (ImGui::MenuItem("Left"))           m_camera.setPreset(CameraPreset::Left);
        if (ImGui::MenuItem("Right", "3"))     m_camera.setPreset(CameraPreset::Right);
        if (ImGui::MenuItem("Top", "7"))       m_camera.setPreset(CameraPreset::Top);
        if (ImGui::MenuItem("Isometric", "0")) m_camera.setPreset(CameraPreset::Iso);
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Gizmo"))
    {
        if (ImGui::MenuItem("Select / None", "Q", m_gizmo_op == GizmoOp::None))          m_gizmo_op = GizmoOp::None;
        if (ImGui::MenuItem("Translate", "W", m_gizmo_op == GizmoOp::Translate))         m_gizmo_op = GizmoOp::Translate;
        if (ImGui::MenuItem("Rotate", "E", m_gizmo_op == GizmoOp::Rotate))               m_gizmo_op = GizmoOp::Rotate;
        if (ImGui::MenuItem("Scale", "R", m_gizmo_op == GizmoOp::Scale))                 m_gizmo_op = GizmoOp::Scale;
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

    std::ostringstream status;
    status.precision(1);
    status << std::fixed << m_perf.getFps() << " FPS | "
           << m_perf.getLastFrameMs() << " ms | "
           << m_window_w << "x" << m_window_h
           << " | Win2:" << (m_debug_window.isVisible() ? "ON" : "OFF")
           << " Win3:" << (m_tree_window.isVisible() ? "ON" : "OFF");
    const std::string status_str = status.str();
    const float text_w = ImGui::CalcTextSize(status_str.c_str()).x;
    const float target_x = ImGui::GetWindowWidth() - text_w - 14.0f;
    if (target_x > ImGui::GetCursorPosX() + 12.0f)
    {
        ImGui::SetCursorPosX(target_x);
        ImGui::TextDisabled("%s", status_str.c_str());
    }

    ImGui::EndMainMenuBar();
}

void ViewerAppBase::drawCanvasHudOverlay()
{
    // Compact translucent toolbar pill in top-left of the FHD canvas
    ImGui::SetNextWindowPos(ImVec2(12.0f, 32.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.80f);
    const ImGuiWindowFlags pill_flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav;

    if (ImGui::Begin("##CanvasToolbar", nullptr, pill_flags))
    {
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
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        if (ImGui::SmallButton("Import"))
            triggerImportDialog(ImportFilterMode::AllRox);

        onViewerDrawViewportToolbarExtras();
    }
    ImGui::End();

    // Optional bottom-edge HUD bar (used by ran_turntable and animated rms_turntable)
    const float bottom_h = onViewerViewportBottomHeight();
    if (bottom_h > 0.0f)
    {
        ImGui::SetNextWindowPos(ImVec2(0.0f, static_cast<float>(m_window_h) - bottom_h), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(static_cast<float>(m_window_w), bottom_h), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.88f);
        const ImGuiWindowFlags bar_flags =
            ImGuiWindowFlags_NoDecoration |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 6.0f));
        if (ImGui::Begin("##CanvasBottomBar", nullptr, bar_flags))
        {
            onViewerViewportBottomBar();
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    // Transient status toast banner (top-center)
    if (m_toast_timer_sec > 0.0f && !m_toast_message.empty())
    {
        const ImVec2 toast_pos(static_cast<float>(m_window_w) * 0.5f, 64.0f);
        ImGui::SetNextWindowPos(toast_pos, ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.90f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg,
                              m_toast_is_error ? ImVec4(0.45f, 0.12f, 0.12f, 0.92f)
                                               : ImVec4(0.11f, 0.24f, 0.34f, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_Border,
                              m_toast_is_error ? ImVec4(0.95f, 0.38f, 0.32f, 0.95f)
                                               : ImVec4(0.36f, 0.78f, 1.00f, 0.90f));
        const ImGuiWindowFlags toast_flags =
            ImGuiWindowFlags_NoDecoration |
            ImGuiWindowFlags_AlwaysAutoResize |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoFocusOnAppearing |
            ImGuiWindowFlags_NoNav |
            ImGuiWindowFlags_NoInputs;
        if (ImGui::Begin("##StatusToast", nullptr, toast_flags))
        {
            ImGui::TextColored(m_toast_is_error ? ImVec4(1.0f, 0.85f, 0.82f, 1.0f)
                                                : ImVec4(0.88f, 0.96f, 1.0f, 1.0f),
                               "%s", m_toast_message.c_str());
        }
        ImGui::End();
        ImGui::PopStyleColor(2);
    }

    // In-app file browser modal fallback
    std::vector<std::string> picked_paths;
    bool picked_add_mode = false;
    if (m_file_dialog.draw(picked_paths, picked_add_mode, m_resources_path))
        importSelectedPaths(picked_paths, picked_add_mode);

    const float hint_y = static_cast<float>(m_window_h) - bottom_h - 24.0f;
    ImGui::GetForegroundDrawList()->AddText(
        ImVec2(14.0f, hint_y),
        IM_COL32(210, 220, 235, 165),
        "MMB/RMB/Alt+LMB: Orbit | Shift+MMB/RMB: Pan | Scroll: Zoom | Ctrl+O: Import | F: Frame | Q/W/E/R: Gizmo | F2: Debug | F3: Tree");
}

void ViewerAppBase::drawDebugContents()
{
    ImGui::TextColored(ImVec4(0.40f, 0.78f, 1.0f, 1.0f), "Debugging & Performance");
    ImGui::SameLine();
    ImGui::TextDisabled("(%s)", m_short_name.c_str());
    ImGui::Separator();

    if (ImGui::CollapsingHeader("Performance", ImGuiTreeNodeFlags_DefaultOpen))
    {
        ImGui::Text("FPS: %.1f (%.2f ms/frame)", m_perf.getFps(), m_perf.getLastFrameMs());
        ImGui::Text("Min / Avg / Max: %.2f / %.2f / %.2f ms",
                    m_perf.getMinFrameMs(), m_perf.getAvgFrameMs(), m_perf.getMaxFrameMs());
        ImGui::Text("CPU: upd %.2f | 3D %.2f | HUD %.2f | Tools %.2f ms",
                    m_perf.getUpdateMs(), m_perf.getSceneRenderMs(),
                    m_perf.getUiRenderMs(), m_perf.getToolWindowsMs());
        ImGui::Text("Frames Rendered: %llu", static_cast<unsigned long long>(m_perf.getFrameCount()));

        float history[PerfTracker::kHistorySize];
        m_perf.copyHistory(history);
        const float plot_max = std::max(33.3f, m_perf.getMaxFrameMs() * 1.15f);
        ImGui::PlotLines("Frame ms", history, static_cast<int>(PerfTracker::kHistorySize),
                         0, nullptr, 0.0f, plot_max, ImVec2(-1.0f, 68.0f));
    }

    if (ImGui::CollapsingHeader("Windows & OpenGL", ImGuiTreeNodeFlags_DefaultOpen))
    {
        const RoxRender::Statistics& st = m_perf.getRenderStats();
        ImGui::Text("Draw Calls: %u | Vertices: %u", st.draw_count, st.verts_count);
        ImGui::Text("Opaque Polys: %u | Transp Polys: %u",
                    st.opaque_poly_count, st.transparent_poly_count);
        ImGui::Separator();
        ImGui::Text("Win1 (Canvas): %ux%u (direct backbuffer)", m_window_w, m_window_h);
        ImGui::Text("Win2 (Debug):  %ux%u (id=0x%llx)",
                    m_debug_window.getWidth(), m_debug_window.getHeight(),
                    static_cast<unsigned long long>(m_debug_window.getNativeHandle()));
        ImGui::Text("Win3 (Tree):   %ux%u (id=0x%llx)",
                    m_tree_window.getWidth(), m_tree_window.getHeight(),
                    static_cast<unsigned long long>(m_tree_window.getNativeHandle()));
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
}

void ViewerAppBase::drawTreeContents()
{
    ImGui::TextColored(ImVec4(0.45f, 0.92f, 0.62f, 1.0f), "Included Files & Scene Tree");
    ImGui::SameLine();
    ImGui::TextDisabled("(%s)", m_short_name.c_str());
    ImGui::Separator();
    onViewerDrawTreePanel();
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
        ImGui::BulletText("F2: Toggle Debugging & Performance Window");
        ImGui::BulletText("F3: Toggle Included Files & Scene Tree Window");
        ImGui::BulletText("Ctrl+O: Import .rms / .rsh / .ran (with auto-imported companions)");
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
    m_deferred_actions.clear();
    m_tree_window.destroy();
    m_debug_window.destroy();
    onViewerFree();
    RoxResources::setResourcesPath(m_resources_path.c_str());
    m_debug_draw.release();
    m_turntable_grid.release();
    m_white_tex.unload();
    m_flat_normal_tex.unload();
    m_black_tex.unload();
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
        m_camera.pan(static_cast<float>(dx), static_cast<float>(dy), static_cast<float>(m_window_h));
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

    const bool blocked = m_imgui.wantCaptureMouse() || GizmoHelper::isGizmoBlockingCanvas();
    const bool shift = m_imgui.isShiftDown();
    const bool alt = m_imgui.isAltDown();

    if (pressed)
    {
        m_press_x = m_mouse_x;
        m_press_y = m_mouse_y;
        m_dragged_since_press = false;

        if (blocked)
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
            !blocked &&
            m_window_w > 1u &&
            m_window_h > 1u)
        {
            const RoxMath::Ray ray = RoxScene::getCamera().screenToRay(
                static_cast<float>(m_mouse_x),
                static_cast<float>(m_mouse_y),
                static_cast<float>(m_window_w),
                static_cast<float>(m_window_h));
            onViewerPick(ray);
        }
        m_drag_mode = DragMode::None;
    }
}

void ViewerAppBase::onMouseScroll(int dx, int dy)
{
    m_imgui.onMouseScroll(dx, dy);

    if (!m_imgui.wantCaptureMouse() && !GizmoHelper::isGizmoBlockingCanvas())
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
        if (m_file_dialog.isOpen())
        {
            m_file_dialog.close();
            return;
        }
        finish();
        return;
    }

    if (m_file_dialog.isOpen() || m_imgui.wantTextInput())
        return;

    if (m_imgui.isCtrlDown() && key == ::RoxInput::KEY_O)
    {
        triggerImportDialog(ImportFilterMode::AllRox);
        return;
    }

    switch (key)
    {
    case ::RoxInput::KEY_SPACE: onViewerTogglePlayback(); break;
    case ::RoxInput::KEY_Q:     m_gizmo_op = GizmoOp::None; break;
    case ::RoxInput::KEY_W:     m_gizmo_op = GizmoOp::Translate; break;
    case ::RoxInput::KEY_E:     m_gizmo_op = GizmoOp::Rotate; break;
    case ::RoxInput::KEY_R:     m_gizmo_op = GizmoOp::Scale; break;
    case ::RoxInput::KEY_F:     onViewerFrameSelection(); break;
    case ::RoxInput::KEY_F2:
    {
        const bool next = !m_debug_window.isVisible();
        m_debug_window.setVisible(next);
        if (next) m_debug_window.focus();
        break;
    }
    case ::RoxInput::KEY_F3:
    {
        const bool next = !m_tree_window.isVisible();
        m_tree_window.setVisible(next);
        if (next) m_tree_window.focus();
        break;
    }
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
