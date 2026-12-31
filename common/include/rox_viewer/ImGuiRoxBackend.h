#pragma once

#include <RoxInput/RoxInput.h>
#include <string>

struct ImGuiContext;

namespace RoxViewer
{

class ImGuiRoxBackend
{
public:
    ImGuiRoxBackend();
    ~ImGuiRoxBackend();

    ImGuiRoxBackend(const ImGuiRoxBackend&) = delete;
    ImGuiRoxBackend& operator=(const ImGuiRoxBackend&) = delete;

    bool init(unsigned int width, unsigned int height, bool enable_guizmo = false);
    void shutdown();

    void newFrame(unsigned int dt_ms, unsigned int win_w, unsigned int win_h);
    void renderDrawData();

#ifdef __APPLE__
    void newFrameMetal(unsigned int dt_ms, unsigned int win_w, unsigned int win_h, void* mtl_render_pass_desc);
    void renderDrawDataMetal(void* mtl_command_buffer, void* mtl_render_command_encoder);
#endif

    void onMouseMove(int x, int y);
    void onMouseButton(::RoxInput::MOUSE_BOTTON button, bool pressed);
    void onMouseScroll(int dx, int dy);
    void onKey(unsigned int key, bool pressed);
    void onCharcode(unsigned int codepoint, bool pressed, bool autorepeat);
    void clearInputState();

    bool wantCaptureMouse() const;
    bool wantCaptureKeyboard() const;
    bool wantTextInput() const;

    ImGuiContext* getContext() const { return m_ctx; }
    void makeCurrent() const;

    bool isInitialized() const { return m_initialized; }
    bool isShiftDown() const { return m_shift_l || m_shift_r; }
    bool isCtrlDown() const { return m_ctrl_l || m_ctrl_r; }
    bool isAltDown() const { return m_alt_l || m_alt_r; }

    const std::string& getGlVendor() const { return m_gl_vendor; }
    const std::string& getGlRenderer() const { return m_gl_renderer; }
    const std::string& getGlVersion() const { return m_gl_version; }

private:
    void applyStudioTheme();
    void updateModifierEvents();

    ImGuiContext* m_ctx;
    bool m_enable_guizmo;
    bool m_initialized;
    bool m_shift_l;
    bool m_shift_r;
    bool m_ctrl_l;
    bool m_ctrl_r;
    bool m_alt_l;
    bool m_alt_r;

    std::string m_gl_vendor;
    std::string m_gl_renderer;
    std::string m_gl_version;
};

} // namespace RoxViewer
