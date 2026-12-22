#include "rox_viewer/TurntableGrid.h"

#include <RoxMath/RoxConstants.h>
#include <RoxRender/RoxRender.h>
#include <RoxScene/RoxCamera.h>
#include <cmath>

namespace RoxViewer
{

namespace
{
    void addCircle(RoxRender::RoxDebugDraw& dd, float radius, int segments, float y,
                   float angle_rad, const RoxMath::Vector4& color)
    {
        const float step = (RoxMath::Constants::pi * 2.0f) / static_cast<float>(segments);
        for (int i = 0; i < segments; ++i)
        {
            const float a0 = angle_rad + static_cast<float>(i) * step;
            const float a1 = angle_rad + static_cast<float>(i + 1) * step;
            dd.addLine(
                RoxMath::Vector3(std::sin(a0) * radius, y, std::cos(a0) * radius),
                RoxMath::Vector3(std::sin(a1) * radius, y, std::cos(a1) * radius),
                color);
        }
    }
}

TurntableGrid::TurntableGrid()
{
}

TurntableGrid::~TurntableGrid()
{
    release();
}

void TurntableGrid::draw(float turntable_angle_deg, bool show_grid, bool show_turntable, bool show_axes)
{
    if (!show_grid && !show_turntable && !show_axes)
        return;

    m_debug_draw.clear();

    if (show_grid)
    {
        const int half_extent = 10; // 0.5 step => -5.0 .. +5.0
        const float step = 0.5f;
        const RoxMath::Vector4 minor_col(0.22f, 0.25f, 0.30f, 1.0f);
        const RoxMath::Vector4 major_col(0.32f, 0.36f, 0.44f, 1.0f);

        for (int i = -half_extent; i <= half_extent; ++i)
        {
            const float p = static_cast<float>(i) * step;
            const bool is_major = (i % 2 == 0);
            const RoxMath::Vector4& col = is_major ? major_col : minor_col;

            m_debug_draw.addLine(
                RoxMath::Vector3(p, 0.0f, -half_extent * step),
                RoxMath::Vector3(p, 0.0f,  half_extent * step),
                col);
            m_debug_draw.addLine(
                RoxMath::Vector3(-half_extent * step, 0.0f, p),
                RoxMath::Vector3( half_extent * step, 0.0f, p),
                col);
        }
    }

    if (show_turntable)
    {
        const float angle_rad = turntable_angle_deg * (RoxMath::Constants::pi / 180.0f);
        const float y = 0.004f;

        const RoxMath::Vector4 outer_col(0.35f, 0.68f, 0.96f, 1.0f);
        const RoxMath::Vector4 inner_col(0.26f, 0.45f, 0.66f, 1.0f);
        const RoxMath::Vector4 hub_col(0.45f, 0.78f, 0.98f, 1.0f);
        const RoxMath::Vector4 spoke_col(0.30f, 0.50f, 0.72f, 1.0f);
        const RoxMath::Vector4 front_col(1.00f, 0.78f, 0.22f, 1.0f);

        addCircle(m_debug_draw, 1.60f, 64, y, angle_rad, outer_col);
        addCircle(m_debug_draw, 1.54f, 64, y, angle_rad, inner_col);
        addCircle(m_debug_draw, 1.00f, 48, y, angle_rad, inner_col);
        addCircle(m_debug_draw, 0.25f, 24, y, angle_rad, hub_col);

        const int spokes = 8;
        for (int i = 0; i < spokes; ++i)
        {
            const float a = angle_rad + static_cast<float>(i) * ((RoxMath::Constants::pi * 2.0f) / spokes);
            const float sx = std::sin(a);
            const float cz = std::cos(a);
            const bool is_front = (i == 0);
            const float r0 = is_front ? 0.0f : 0.25f;
            const float r1 = is_front ? 1.82f : 1.54f;

            m_debug_draw.addLine(
                RoxMath::Vector3(sx * r0, y + (is_front ? 0.004f : 0.0f), cz * r0),
                RoxMath::Vector3(sx * r1, y + (is_front ? 0.004f : 0.0f), cz * r1),
                is_front ? front_col : spoke_col);
        }
    }

    if (show_axes)
    {
        const float len = 1.2f;
        const float y = 0.008f;
        m_debug_draw.addLine(
            RoxMath::Vector3(0.0f, y, 0.0f),
            RoxMath::Vector3(len, y, 0.0f),
            RoxMath::Vector4(0.95f, 0.26f, 0.26f, 1.0f));
        m_debug_draw.addLine(
            RoxMath::Vector3(0.0f, 0.0f, 0.0f),
            RoxMath::Vector3(0.0f, len, 0.0f),
            RoxMath::Vector4(0.28f, 0.90f, 0.36f, 1.0f));
        m_debug_draw.addLine(
            RoxMath::Vector3(0.0f, y, 0.0f),
            RoxMath::Vector3(0.0f, y, len),
            RoxMath::Vector4(0.26f, 0.58f, 0.98f, 1.0f));
    }

    RoxRender::State st;
    st.depth_test = true;
    st.depth_comparison = RoxRender::DepthTest::NOT_GREATER;
    st.zwrite = true;
    st.blend = false;
    st.cull_face = false;
    RoxRender::setState(st);
    RoxRender::setModelViewMatrix(RoxScene::getCamera().getViewMatrix());
    m_debug_draw.draw();
}

void TurntableGrid::release()
{
    m_debug_draw.release();
}

} // namespace RoxViewer
