#pragma once

#include <RoxRender/RoxDebugDraw.h>

namespace RoxViewer
{

class TurntableGrid
{
public:
    TurntableGrid();
    ~TurntableGrid();

    TurntableGrid(const TurntableGrid&) = delete;
    TurntableGrid& operator=(const TurntableGrid&) = delete;

    void draw(float turntable_angle_deg, bool show_grid, bool show_turntable, bool show_axes);
    void release();

private:
    RoxRender::RoxDebugDraw m_debug_draw;
};

} // namespace RoxViewer
