#include "rox_viewer/PerfTracker.h"

#include <algorithm>
#include <limits>

namespace RoxViewer
{

PerfTracker::PerfTracker()
    : m_history{},
      m_history_idx(0),
      m_history_count(0),
      m_smoothed_fps(0.0f),
      m_last_frame_ms(0.0f),
      m_min_frame_ms(0.0f),
      m_avg_frame_ms(0.0f),
      m_max_frame_ms(0.0f),
      m_update_ms(0.0f),
      m_scene_render_ms(0.0f),
      m_ui_render_ms(0.0f),
      m_tool_windows_ms(0.0f),
      m_frame_count(0)
{
    const TimePoint now = Clock::now();
    m_frame_start = now;
    m_after_update = now;
    m_after_scene = now;
    m_after_main_ui = now;
}

void PerfTracker::beginFrame()
{
    m_frame_start = Clock::now();
    m_after_update = m_frame_start;
    m_after_scene = m_frame_start;
    m_after_main_ui = m_frame_start;
}

void PerfTracker::markUpdateEnd()
{
    m_after_update = Clock::now();
    m_update_ms = std::chrono::duration<float, std::milli>(m_after_update - m_frame_start).count();
}

void PerfTracker::markSceneRenderEnd()
{
    m_after_scene = Clock::now();
    m_scene_render_ms = std::chrono::duration<float, std::milli>(m_after_scene - m_after_update).count();
}

void PerfTracker::markMainUiEnd()
{
    m_after_main_ui = Clock::now();
    m_ui_render_ms = std::chrono::duration<float, std::milli>(m_after_main_ui - m_after_scene).count();
}

void PerfTracker::snapshotRenderStats(const RoxRender::Statistics& stats)
{
    m_render_stats = stats;
}

void PerfTracker::endFrame(unsigned int dt_ms)
{
    const TimePoint now = Clock::now();
    m_tool_windows_ms = std::chrono::duration<float, std::milli>(now - m_after_main_ui).count();

    const float cpu_ms = std::chrono::duration<float, std::milli>(now - m_frame_start).count();
    const float frame_ms = (dt_ms > 0) ? static_cast<float>(dt_ms) : cpu_ms;
    m_last_frame_ms = std::max(frame_ms, 0.001f);

    const float inst_fps = 1000.0f / std::max(m_last_frame_ms, 0.1f);
    if (m_frame_count == 0)
        m_smoothed_fps = inst_fps;
    else
        m_smoothed_fps = m_smoothed_fps * 0.90f + inst_fps * 0.10f;

    m_history[m_history_idx] = m_last_frame_ms;
    m_history_idx = (m_history_idx + 1) % kHistorySize;
    if (m_history_count < kHistorySize)
        ++m_history_count;

    float min_v = std::numeric_limits<float>::max();
    float max_v = 0.0f;
    float sum_v = 0.0f;
    for (size_t i = 0; i < m_history_count; ++i)
    {
        const float v = m_history[i];
        min_v = std::min(min_v, v);
        max_v = std::max(max_v, v);
        sum_v += v;
    }

    m_min_frame_ms = (m_history_count > 0) ? min_v : 0.0f;
    m_max_frame_ms = max_v;
    m_avg_frame_ms = (m_history_count > 0) ? (sum_v / static_cast<float>(m_history_count)) : 0.0f;
    ++m_frame_count;
}

void PerfTracker::copyHistory(float out_values[kHistorySize]) const
{
    for (size_t i = 0; i < kHistorySize; ++i)
    {
        const size_t src = (m_history_idx + i) % kHistorySize;
        out_values[i] = m_history[src];
    }
}

} // namespace RoxViewer
