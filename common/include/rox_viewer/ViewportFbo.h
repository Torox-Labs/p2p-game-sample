#pragma once

#include <RoxRender/RoxFBO.h>
#include <RoxRender/RoxTexture.h>

namespace RoxViewer
{

class ViewportFbo
{
public:
    ViewportFbo();
    ~ViewportFbo();

    ViewportFbo(const ViewportFbo&) = delete;
    ViewportFbo& operator=(const ViewportFbo&) = delete;

    bool ensureSize(unsigned int w, unsigned int h);
    void bind() const;
    void unbind() const;
    void release();

    unsigned int getColorGlTexId() const { return m_color_tex.getGlTexID(); }
    unsigned int getWidth() const { return m_width; }
    unsigned int getHeight() const { return m_height; }
    bool isComplete() const { return m_complete; }

private:
    RoxRender::RoxFBO m_fbo;
    RoxRender::RoxTexture m_color_tex;
    RoxRender::RoxTexture m_depth_tex;
    unsigned int m_width;
    unsigned int m_height;
    bool m_complete;
    bool m_created;
};

} // namespace RoxViewer
