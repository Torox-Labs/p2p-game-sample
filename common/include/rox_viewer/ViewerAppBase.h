#pragma once

#include "GizmoHelper.h"
#include "ImGuiRoxBackend.h"
#include "LogCapture.h"
#include "NativeToolWindow.h"
#include "OrbitCamera.h"
#include "PerfTracker.h"
#include "ResourceTree.h"
#include "TurntableGrid.h"

#include <RoxApp/RoxApp.h>
#include <RoxMath/RoxRay.h>
#include <RoxRender/RoxDebugDraw.h>
#include <RoxScene/RoxTexture.h>
#include <functional>
#include <imgui.h>
#include <string>
#include <vector>

namespace RoxViewer
{

struct ViewerLaunchConfig
{
    unsigned int width = 1920;
    unsigned int height = 1080;
    std::string resources_dir;
    std::vector<std::string> positional_args;
    unsigned int smoke_test_frames = 0;

    static ViewerLaunchConfig parseArgs(int argc, char** argv);
};

class ViewerAppBase : public RoxApp::RoxApp
{
public:
    ViewerAppBase(const ViewerLaunchConfig& config, const char* default_title, const char* short_name = nullptr);
    ~ViewerAppBase() override;

    const ViewerLaunchConfig& getLaunchConfig() const { return m_config; }

protected:
    // Subclass hooks
    virtual void onViewerInit() {}
    virtual void onViewerFree() {}
    virtual void onViewerUpdate(unsigned int dt_ms) { (void)dt_ms; }
    virtual void onViewerRender3D() {}
    virtual float onViewerViewportBottomHeight() const { return 0.0f; }
    virtual void onViewerViewportBottomBar() {}
    virtual void onViewerViewportGizmo(const ImVec2& vp_pos, const ImVec2& vp_size)
    {
        (void)vp_pos;
        (void)vp_size;
    }
    virtual void onViewerPick(const RoxMath::Ray& ray) { (void)ray; }
    virtual void onViewerDrawDebugPanel() {}
    virtual void onViewerDrawTreePanel() {}
    virtual void onViewerDrawFileMenuItems() {}
    virtual void onViewerDrawViewportToolbarExtras() {}
    virtual void onViewerTogglePlayback() { m_turntable_spin = !m_turntable_spin; }
    virtual void onViewerFrameSelection() { m_camera.reset(); }
    virtual const char* getViewerHelpText() const { return "3D Turntable Viewer"; }

    // Queue GPU / RoxScene resource mutations triggered from Window 2 or Window 3
    // so they execute safely while Window 1's OpenGL context is current.
    void deferMainContextAction(std::function<void()> action);
    void flushDeferredActions();

    // Shared helpers accessible to subclasses
    OrbitCamera& camera() { return m_camera; }
    const OrbitCamera& camera() const { return m_camera; }
    ResourceTree& resourceTree() { return m_resource_tree; }
    const ResourceTree& resourceTree() const { return m_resource_tree; }
    RoxScene::RoxTexture& whiteTexture() { return m_white_tex; }
    const RoxScene::RoxTexture& whiteTexture() const { return m_white_tex; }
    RoxScene::RoxTexture& flatNormalTexture() { return m_flat_normal_tex; }
    const RoxScene::RoxTexture& flatNormalTexture() const { return m_flat_normal_tex; }
    RoxScene::RoxTexture& blackTexture() { return m_black_tex; }
    const RoxScene::RoxTexture& blackTexture() const { return m_black_tex; }
    RoxRender::RoxDebugDraw& debugDraw() { return m_debug_draw; }

    float getTurntableAngleDeg() const { return m_turntable_angle_deg; }
    void setTurntableAngleDeg(float deg) { m_turntable_angle_deg = deg; }
    bool isTurntableSpinning() const { return m_turntable_spin; }
    void setTurntableSpinning(bool spin) { m_turntable_spin = spin; }
    float getTurntableSpeedDeg() const { return m_turntable_speed_deg; }
    void setTurntableSpeedDeg(float spd) { m_turntable_speed_deg = spd; }

    GizmoOp getGizmoOp() const { return m_gizmo_op; }
    void setGizmoOp(GizmoOp op) { m_gizmo_op = op; }
    GizmoSpace getGizmoSpace() const { return m_gizmo_space; }
    void setGizmoSpace(GizmoSpace space) { m_gizmo_space = space; }
    bool isGizmoSnapEnabled() const { return m_gizmo_snap; }
    float getGizmoSnapValue() const { return m_gizmo_snap_val; }
    bool isAabbVisible() const { return m_show_aabb; }

    unsigned int getMainWindowWidth() const { return m_window_w; }
    unsigned int getMainWindowHeight() const { return m_window_h; }
    const std::string& getResolvedResourcesPath() const { return m_resources_path; }
    void rescanResources();

private:
    enum class DragMode
    {
        None,
        Orbit,
        Pan,
        PickCandidate
    };

    // RoxApp overrides
    bool onSplash() override;
    void onInit() override;
    void onFrame(unsigned int dt) override;
    void onResize(unsigned int w, unsigned int h) override;
    void onSuspend() override;
    void onRestore() override;
    void onFree() override;

    // RoxInput overrides (Window 1 canvas)
    void onMouseMove(int x, int y) override;
    void onMouseButton(::RoxInput::MOUSE_BOTTON button, bool pressed) override;
    void onMouseScroll(int dx, int dy) override;
    void onKeyDown(unsigned int key, bool pressed) override;
    void onKeyUp(unsigned int key, bool pressed) override;
    void onCharcode(unsigned int key, bool pressed, bool autorepeat) override;

    void drawMainMenuBar();
    void drawCanvasHudOverlay();
    void drawDebugContents();
    void drawTreeContents();
    void drawHelpModal();
    void arrangeWindows();

    ViewerLaunchConfig m_config;
    std::string m_base_title;
    std::string m_short_name;
    std::string m_resources_path;

    ImGuiRoxBackend m_imgui;
    NativeToolWindow m_debug_window;
    NativeToolWindow m_tree_window;
    OrbitCamera m_camera;
    TurntableGrid m_turntable_grid;
    LogCapture m_log_capture;
    PerfTracker m_perf;
    ResourceTree m_resource_tree;
    RoxScene::RoxTexture m_white_tex;
    RoxScene::RoxTexture m_flat_normal_tex;
    RoxScene::RoxTexture m_black_tex;
    RoxRender::RoxDebugDraw m_debug_draw;

    std::vector<std::function<void()>> m_deferred_actions;

    unsigned int m_window_w;
    unsigned int m_window_h;
    bool m_show_help_popup;

    bool m_turntable_spin;
    float m_turntable_speed_deg;
    float m_turntable_angle_deg;

    bool m_show_grid;
    bool m_show_turntable;
    bool m_show_axes;
    bool m_show_aabb;
    bool m_frustum_cull;
    bool m_highlight_missing_tex;

    GizmoOp m_gizmo_op;
    GizmoSpace m_gizmo_space;
    bool m_gizmo_snap;
    float m_gizmo_snap_val;

    DragMode m_drag_mode;
    int m_mouse_x;
    int m_mouse_y;
    int m_press_x;
    int m_press_y;
    bool m_dragged_since_press;
    bool m_freed;
};

} // namespace RoxViewer
