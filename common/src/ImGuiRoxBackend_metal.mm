#include "rox_viewer/ImGuiRoxBackend.h"

#ifdef __APPLE__

#include <RoxInput/RoxButtonCodes.h>
#include <RoxRender/RoxRenderMetal.h>

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <algorithm>
#include <imgui.h>
#include <ImGuizmo.h>
#include <imgui_impl_metal.h>

namespace RoxViewer
{

namespace
{
    class ScopedImGuiContext
    {
    public:
        explicit ScopedImGuiContext(ImGuiContext* ctx)
            : m_prev(ImGui::GetCurrentContext()),
              m_active(ctx)
        {
            if (m_active)
                ImGui::SetCurrentContext(m_active);
        }

        ~ScopedImGuiContext()
        {
            ImGui::SetCurrentContext(m_prev);
        }

        ScopedImGuiContext(const ScopedImGuiContext&) = delete;
        ScopedImGuiContext& operator=(const ScopedImGuiContext&) = delete;

    private:
        ImGuiContext* m_prev;
        ImGuiContext* m_active;
    };

    ImGuiKey translateRoxKey(unsigned int key)
    {
        if (key >= ::RoxInput::KEY_A && key <= ::RoxInput::KEY_Z)
            return static_cast<ImGuiKey>(ImGuiKey_A + (key - ::RoxInput::KEY_A));

        if (key >= ::RoxInput::KEY_0 && key <= ::RoxInput::KEY_9)
            return static_cast<ImGuiKey>(ImGuiKey_0 + (key - ::RoxInput::KEY_0));

        if (key >= ::RoxInput::KEY_F1 && key <= ::RoxInput::KEY_F12)
            return static_cast<ImGuiKey>(ImGuiKey_F1 + (key - ::RoxInput::KEY_F1));

        switch (key)
        {
        case ::RoxInput::KEY_TAB:           return ImGuiKey_Tab;
        case ::RoxInput::KEY_LEFT:          return ImGuiKey_LeftArrow;
        case ::RoxInput::KEY_RIGHT:         return ImGuiKey_RightArrow;
        case ::RoxInput::KEY_UP:            return ImGuiKey_UpArrow;
        case ::RoxInput::KEY_DOWN:          return ImGuiKey_DownArrow;
        case ::RoxInput::KEY_PAGE_UP:       return ImGuiKey_PageUp;
        case ::RoxInput::KEY_PAGE_DOWN:     return ImGuiKey_PageDown;
        case ::RoxInput::KEY_HOME:          return ImGuiKey_Home;
        case ::RoxInput::KEY_END:           return ImGuiKey_End;
        case ::RoxInput::KEY_INSERT:        return ImGuiKey_Insert;
        case ::RoxInput::KEY_DELETE:        return ImGuiKey_Delete;
        case ::RoxInput::KEY_BACKSPACE:     return ImGuiKey_Backspace;
        case ::RoxInput::KEY_BACK:          return ImGuiKey_Backspace;
        case ::RoxInput::KEY_SPACE:         return ImGuiKey_Space;
        case ::RoxInput::KEY_RETURN:        return ImGuiKey_Enter;
        case ::RoxInput::KEY_ESCAPE:        return ImGuiKey_Escape;
        case ::RoxInput::KEY_SHIFT:         return ImGuiKey_LeftShift;
        case ::RoxInput::KEY_SHIFT_R:       return ImGuiKey_RightShift;
        case ::RoxInput::KEY_CONTROL:       return ImGuiKey_LeftCtrl;
        case ::RoxInput::KEY_CONTROL_R:     return ImGuiKey_RightCtrl;
        case ::RoxInput::KEY_ALT:           return ImGuiKey_LeftAlt;
        case ::RoxInput::KEY_ALT_R:         return ImGuiKey_RightAlt;
        case ::RoxInput::KEY_CAPITAL:       return ImGuiKey_CapsLock;
        case ::RoxInput::KEY_PAUSE:         return ImGuiKey_Pause;
        case ::RoxInput::KEY_COMMA:         return ImGuiKey_Comma;
        case ::RoxInput::KEY_PERIOD:        return ImGuiKey_Period;
        case ::RoxInput::KEY_BRACKET_LEFT:  return ImGuiKey_LeftBracket;
        case ::RoxInput::KEY_BRACKET_RIGHT: return ImGuiKey_RightBracket;
        default:                            return ImGuiKey_None;
        }
    }
} // namespace

ImGuiRoxBackend::ImGuiRoxBackend()
    : m_ctx(nullptr),
      m_enable_guizmo(false),
      m_initialized(false),
      m_shift_l(false),
      m_shift_r(false),
      m_ctrl_l(false),
      m_ctrl_r(false),
      m_alt_l(false),
      m_alt_r(false)
{
}

ImGuiRoxBackend::~ImGuiRoxBackend()
{
    shutdown();
}

bool ImGuiRoxBackend::init(unsigned int width, unsigned int height, bool enable_guizmo)
{
    if (m_initialized)
        return true;

    id<MTLDevice> device = (__bridge id<MTLDevice>)RoxRender::RoxRenderMetal::get().getMetalDevice();
    if (!device)
        return false;

    IMGUI_CHECKVERSION();

    ImGuiContext* prev = ImGui::GetCurrentContext();
    m_ctx = ImGui::CreateContext();
    m_enable_guizmo = enable_guizmo;
    ImGui::SetCurrentContext(m_ctx);

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(static_cast<float>(std::max(1u, width)),
                            static_cast<float>(std::max(1u, height)));
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    io.BackendPlatformName = "rox_macos_metal_backend";

    applyStudioTheme();

    if (!ImGui_ImplMetal_Init(device))
    {
        ImGui::DestroyContext(m_ctx);
        m_ctx = nullptr;
        ImGui::SetCurrentContext(prev);
        return false;
    }

    if (m_enable_guizmo)
        ImGuizmo::SetImGuiContext(m_ctx);

    const char* name = [[device name] UTF8String];
    m_gl_vendor = "Apple Metal";
    m_gl_renderer = name ? name : "Metal Device";
    m_gl_version = RoxRender::RoxRenderMetal::get().isUnifiedMemory()
                       ? "Metal (Unified Memory)"
                       : "Metal (Discrete Memory)";
    m_initialized = true;

    if (prev != nullptr)
        ImGui::SetCurrentContext(prev);

    return true;
}

void ImGuiRoxBackend::shutdown()
{
    if (!m_initialized || !m_ctx)
        return;

    ImGuiContext* prev = ImGui::GetCurrentContext();
    ImGuiContext* doomed = m_ctx;

    ImGui::SetCurrentContext(doomed);
    ImGui_ImplMetal_Shutdown();
    ImGui::DestroyContext(doomed);

    m_ctx = nullptr;
    m_initialized = false;
    m_enable_guizmo = false;

    ImGui::SetCurrentContext((prev != doomed) ? prev : nullptr);
}

void ImGuiRoxBackend::makeCurrent() const
{
    if (m_ctx)
        ImGui::SetCurrentContext(m_ctx);
}

void ImGuiRoxBackend::applyStudioTheme()
{
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 3.0f;
    style.ChildRounding = 2.0f;
    style.FrameRounding = 3.0f;
    style.PopupRounding = 3.0f;
    style.ScrollbarRounding = 3.0f;
    style.GrabRounding = 2.0f;
    style.TabRounding = 3.0f;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.WindowPadding = ImVec2(8.0f, 8.0f);
    style.FramePadding = ImVec2(6.0f, 4.0f);
    style.ItemSpacing = ImVec2(7.0f, 5.0f);
    style.IndentSpacing = 16.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_WindowBg]             = ImVec4(0.11f, 0.12f, 0.15f, 1.00f);
    c[ImGuiCol_ChildBg]              = ImVec4(0.09f, 0.10f, 0.12f, 1.00f);
    c[ImGuiCol_PopupBg]              = ImVec4(0.12f, 0.13f, 0.17f, 0.98f);
    c[ImGuiCol_Border]               = ImVec4(0.24f, 0.27f, 0.34f, 0.70f);
    c[ImGuiCol_FrameBg]              = ImVec4(0.16f, 0.18f, 0.23f, 1.00f);
    c[ImGuiCol_FrameBgHovered]       = ImVec4(0.22f, 0.26f, 0.33f, 1.00f);
    c[ImGuiCol_FrameBgActive]        = ImVec4(0.26f, 0.32f, 0.42f, 1.00f);
    c[ImGuiCol_TitleBg]              = ImVec4(0.08f, 0.09f, 0.11f, 1.00f);
    c[ImGuiCol_TitleBgActive]        = ImVec4(0.12f, 0.15f, 0.20f, 1.00f);
    c[ImGuiCol_MenuBarBg]            = ImVec4(0.10f, 0.11f, 0.14f, 1.00f);
    c[ImGuiCol_Header]               = ImVec4(0.20f, 0.33f, 0.50f, 0.70f);
    c[ImGuiCol_HeaderHovered]        = ImVec4(0.26f, 0.44f, 0.67f, 0.80f);
    c[ImGuiCol_HeaderActive]         = ImVec4(0.28f, 0.50f, 0.76f, 1.00f);
    c[ImGuiCol_Button]               = ImVec4(0.19f, 0.24f, 0.32f, 1.00f);
    c[ImGuiCol_ButtonHovered]        = ImVec4(0.26f, 0.39f, 0.56f, 1.00f);
    c[ImGuiCol_ButtonActive]         = ImVec4(0.22f, 0.48f, 0.74f, 1.00f);
    c[ImGuiCol_Tab]                  = ImVec4(0.12f, 0.14f, 0.18f, 1.00f);
    c[ImGuiCol_TabHovered]           = ImVec4(0.26f, 0.42f, 0.62f, 0.85f);
    c[ImGuiCol_TabActive]            = ImVec4(0.19f, 0.32f, 0.49f, 1.00f);
    c[ImGuiCol_TabUnfocused]         = ImVec4(0.10f, 0.11f, 0.14f, 1.00f);
    c[ImGuiCol_TabUnfocusedActive]   = ImVec4(0.15f, 0.20f, 0.28f, 1.00f);
    c[ImGuiCol_CheckMark]            = ImVec4(0.32f, 0.72f, 0.98f, 1.00f);
    c[ImGuiCol_SliderGrab]           = ImVec4(0.28f, 0.60f, 0.88f, 1.00f);
    c[ImGuiCol_SliderGrabActive]     = ImVec4(0.38f, 0.74f, 1.00f, 1.00f);
    c[ImGuiCol_PlotLines]            = ImVec4(0.35f, 0.82f, 0.96f, 1.00f);
    c[ImGuiCol_PlotLinesHovered]     = ImVec4(1.00f, 0.76f, 0.24f, 1.00f);
    c[ImGuiCol_SeparatorHovered]     = ImVec4(0.32f, 0.58f, 0.88f, 0.78f);
    c[ImGuiCol_SeparatorActive]      = ImVec4(0.38f, 0.68f, 0.98f, 1.00f);
}

void ImGuiRoxBackend::newFrame(unsigned int dt_ms, unsigned int win_w, unsigned int win_h)
{
    void* rp = RoxRender::RoxRenderMetal::get().getActiveRenderPassDescriptor();
    newFrameMetal(dt_ms, win_w, win_h, rp);
}

void ImGuiRoxBackend::newFrameMetal(unsigned int dt_ms, unsigned int win_w, unsigned int win_h,
                                    void* mtl_render_pass_desc)
{
    if (!m_initialized || !m_ctx)
        return;

    ImGui::SetCurrentContext(m_ctx);

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(std::max(1u, win_w)),
                            static_cast<float>(std::max(1u, win_h)));
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    io.DeltaTime = std::clamp(static_cast<float>(dt_ms) * 0.001f, 0.001f, 0.1f);

    MTLRenderPassDescriptor* rp = (__bridge MTLRenderPassDescriptor*)mtl_render_pass_desc;
    if (rp)
        ImGui_ImplMetal_NewFrame(rp);

    ImGui::NewFrame();
    if (m_enable_guizmo)
    {
        ImGuizmo::SetImGuiContext(m_ctx);
        ImGuizmo::BeginFrame();
    }
}

void ImGuiRoxBackend::renderDrawData()
{
    void* cb = RoxRender::RoxRenderMetal::get().getActiveCommandBuffer();
    void* enc = RoxRender::RoxRenderMetal::get().getActiveRenderCommandEncoder();
    renderDrawDataMetal(cb, enc);
}

void ImGuiRoxBackend::renderDrawDataMetal(void* mtl_command_buffer, void* mtl_render_command_encoder)
{
    if (!m_initialized || !m_ctx)
        return;

    ImGui::SetCurrentContext(m_ctx);
    ImGui::Render();

    id<MTLCommandBuffer> cb = (__bridge id<MTLCommandBuffer>)mtl_command_buffer;
    id<MTLRenderCommandEncoder> enc = (__bridge id<MTLRenderCommandEncoder>)mtl_render_command_encoder;
    if (cb && enc)
        ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), cb, enc);
}

void ImGuiRoxBackend::onMouseMove(int x, int y)
{
    if (!m_initialized || !m_ctx)
        return;

    ScopedImGuiContext guard(m_ctx);
    ImGui::GetIO().AddMousePosEvent(static_cast<float>(x), static_cast<float>(y));
}

void ImGuiRoxBackend::onMouseButton(::RoxInput::MOUSE_BOTTON button, bool pressed)
{
    if (!m_initialized || !m_ctx)
        return;

    // RoxInput::MOUSE_BOTTON is (LEFT=0, MIDDLE=1, RIGHT=2); ImGui is (LEFT=0, RIGHT=1, MIDDLE=2)
    int imgui_button = -1;
    switch (button)
    {
    case ::RoxInput::MOUSE_LEFT:   imgui_button = ImGuiMouseButton_Left;   break;
    case ::RoxInput::MOUSE_RIGHT:  imgui_button = ImGuiMouseButton_Right;  break;
    case ::RoxInput::MOUSE_MIDDLE: imgui_button = ImGuiMouseButton_Middle; break;
    }

    if (imgui_button >= 0)
    {
        ScopedImGuiContext guard(m_ctx);
        ImGui::GetIO().AddMouseButtonEvent(imgui_button, pressed);
    }
}

void ImGuiRoxBackend::onMouseScroll(int dx, int dy)
{
    if (!m_initialized || !m_ctx)
        return;

    const float sx = static_cast<float>(dx);
    const float sy = static_cast<float>(dy);
    ScopedImGuiContext guard(m_ctx);
    ImGui::GetIO().AddMouseWheelEvent(sx, sy);
}

void ImGuiRoxBackend::updateModifierEvents()
{
    ImGuiIO& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiMod_Shift, isShiftDown());
    io.AddKeyEvent(ImGuiMod_Ctrl, isCtrlDown());
    io.AddKeyEvent(ImGuiMod_Alt, isAltDown());
}

void ImGuiRoxBackend::onKey(unsigned int key, bool pressed)
{
    if (!m_initialized || !m_ctx)
        return;

    switch (key)
    {
    case ::RoxInput::KEY_SHIFT:     m_shift_l = pressed; break;
    case ::RoxInput::KEY_SHIFT_R:   m_shift_r = pressed; break;
    case ::RoxInput::KEY_CONTROL:   m_ctrl_l = pressed;  break;
    case ::RoxInput::KEY_CONTROL_R: m_ctrl_r = pressed;  break;
    case ::RoxInput::KEY_ALT:       m_alt_l = pressed;   break;
    case ::RoxInput::KEY_ALT_R:     m_alt_r = pressed;   break;
    default: break;
    }

    ScopedImGuiContext guard(m_ctx);
    updateModifierEvents();

    const ImGuiKey imgui_key = translateRoxKey(key);
    if (imgui_key != ImGuiKey_None)
        ImGui::GetIO().AddKeyEvent(imgui_key, pressed);
}

void ImGuiRoxBackend::onCharcode(unsigned int codepoint, bool pressed, bool autorepeat)
{
    (void)autorepeat;
    if (!m_initialized || !m_ctx || !pressed)
        return;

    if (codepoint >= 32 && codepoint != 127)
    {
        ScopedImGuiContext guard(m_ctx);
        ImGui::GetIO().AddInputCharacter(codepoint);
    }
}

void ImGuiRoxBackend::clearInputState()
{
    m_shift_l = m_shift_r = false;
    m_ctrl_l = m_ctrl_r = false;
    m_alt_l = m_alt_r = false;

    if (m_initialized && m_ctx)
    {
        ScopedImGuiContext guard(m_ctx);
        ImGuiIO& io = ImGui::GetIO();
        io.ClearInputKeys();
        io.ClearInputMouse();
    }
}

bool ImGuiRoxBackend::wantCaptureMouse() const
{
    if (!m_initialized || !m_ctx)
        return false;

    ScopedImGuiContext guard(m_ctx);
    return ImGui::GetIO().WantCaptureMouse;
}

bool ImGuiRoxBackend::wantCaptureKeyboard() const
{
    if (!m_initialized || !m_ctx)
        return false;

    ScopedImGuiContext guard(m_ctx);
    return ImGui::GetIO().WantCaptureKeyboard;
}

bool ImGuiRoxBackend::wantTextInput() const
{
    if (!m_initialized || !m_ctx)
        return false;

    ScopedImGuiContext guard(m_ctx);
    return ImGui::GetIO().WantTextInput;
}

} // namespace RoxViewer

#endif // __APPLE__
