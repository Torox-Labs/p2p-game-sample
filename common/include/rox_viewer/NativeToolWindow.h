#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace RoxViewer
{

class NativeToolWindow
{
public:
    NativeToolWindow();
    ~NativeToolWindow();

    NativeToolWindow(const NativeToolWindow&) = delete;
    NativeToolWindow& operator=(const NativeToolWindow&) = delete;

    bool create(const char* title, int x, int y, unsigned int w, unsigned int h);
    void destroy();

    void setVisible(bool visible);
    bool isVisible() const { return m_visible; }
    bool isCreated() const { return m_created; }
    void focus();
    void setPosition(int x, int y);
    void setTitle(const char* title);

    unsigned int getWidth() const { return m_width; }
    unsigned int getHeight() const { return m_height; }
    uintptr_t getNativeHandle() const;

    // Polls events, switches to this window's GL + ImGui context, draws root ImGui panel,
    // swaps buffers (VSync=0), and restores the caller's previous GL + ImGui context.
    void render(unsigned int dt_ms, const std::function<void()>& draw_contents);

private:
    struct Impl;
    Impl* m_impl;
    std::string m_title;
    unsigned int m_width;
    unsigned int m_height;
    bool m_created;
    bool m_visible;
};

} // namespace RoxViewer
