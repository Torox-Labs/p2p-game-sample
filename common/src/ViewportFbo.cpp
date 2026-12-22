#include "rox_viewer/ViewportFbo.h"

#include <RoxLogger/RoxLogger.h>
#include <RoxRender/RoxRender.h>
#include <algorithm>
#include <cstdio>
#include <imgui_impl_opengl3_loader.h>

namespace RoxViewer
{

namespace
{
    constexpr unsigned int kGlFramebuffer = 0x8D40u;
    constexpr unsigned int kGlFramebufferComplete = 0x8CD5u;
    using GlCheckFramebufferStatusFn = unsigned int (*)(unsigned int);

    unsigned int checkFramebufferStatus()
    {
        static GlCheckFramebufferStatusFn fn =
            reinterpret_cast<GlCheckFramebufferStatusFn>(imgl3wGetProcAddress("glCheckFramebufferStatus"));
        return fn ? fn(kGlFramebuffer) : kGlFramebufferComplete;
    }
}

ViewportFbo::ViewportFbo()
    : m_width(0),
      m_height(0),
      m_complete(false),
      m_created(false)
{
}

ViewportFbo::~ViewportFbo()
{
    release();
}

bool ViewportFbo::ensureSize(unsigned int w, unsigned int h)
{
    w = std::clamp(w, 64u, 4096u);
    h = std::clamp(h, 64u, 4096u);

    if (m_created && m_width == w && m_height == h)
        return m_complete;

    release();

    const bool color_ok = m_color_tex.buildTexture(
        nullptr, w, h, RoxRender::RoxTexture::COLOR_RGBA, 1);
    m_color_tex.setFilter(
        RoxRender::RoxTexture::FILTER_LINEAR,
        RoxRender::RoxTexture::FILTER_LINEAR,
        RoxRender::RoxTexture::FILTER_NEAREST);
    m_color_tex.setWrap(
        RoxRender::RoxTexture::WRAP_CLAMP,
        RoxRender::RoxTexture::WRAP_CLAMP);

    const bool depth_ok = m_depth_tex.buildTexture(
        nullptr, w, h, RoxRender::RoxTexture::DEPTH24, 1);
    m_depth_tex.setFilter(
        RoxRender::RoxTexture::FILTER_NEAREST,
        RoxRender::RoxTexture::FILTER_NEAREST,
        RoxRender::RoxTexture::FILTER_NEAREST);
    m_depth_tex.setWrap(
        RoxRender::RoxTexture::WRAP_CLAMP,
        RoxRender::RoxTexture::WRAP_CLAMP);

    if (!color_ok || !depth_ok)
    {
        RoxLogger::log() << "[ViewportFbo] ERROR: Failed to build offscreen textures "
                         << w << "x" << h << " (color=" << color_ok << ", depth=" << depth_ok << ")\n";
        release();
        return false;
    }

    m_fbo.setColorTarget(m_color_tex, 0, 1);
    m_fbo.setDepthTarget(m_depth_tex);

    m_fbo.bind();
    RoxRender::setViewport(0, 0, static_cast<int>(w), static_cast<int>(h));
    RoxRender::clear(true, true);

    const unsigned int status = checkFramebufferStatus();
    m_complete = (status == kGlFramebufferComplete);
    if (!m_complete)
    {
        char hex_buf[32];
        std::snprintf(hex_buf, sizeof(hex_buf), "0x%X", status);
        RoxLogger::log() << "[ViewportFbo] ERROR: Framebuffer incomplete (status="
                         << hex_buf << ") at " << w << "x" << h << "\n";
    }

    RoxRender::RoxFBO::unbind();

    m_width = w;
    m_height = h;
    m_created = true;
    return m_complete;
}

void ViewportFbo::bind() const
{
    if (m_created)
        m_fbo.bind();
}

void ViewportFbo::unbind() const
{
    RoxRender::RoxFBO::unbind();
}

void ViewportFbo::release()
{
    if (m_created)
    {
        m_fbo.release();
        m_color_tex.release();
        m_depth_tex.release();
    }
    m_width = 0;
    m_height = 0;
    m_complete = false;
    m_created = false;
}

} // namespace RoxViewer
