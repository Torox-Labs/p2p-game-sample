#pragma once

#include <RoxRender/RoxStatistics.h>
#include <array>
#include <chrono>
#include <cstdint>

namespace RoxViewer
{

class PerfTracker
{
public:
    static constexpr size_t kHistorySize = 120;

    PerfTracker();

    void beginFrame();
    void markUpdateEnd();
    void markSceneRenderEnd();
    void markMainUiEnd();
    void snapshotRenderStats(const RoxRender::Statistics& stats);
    void endFrame(unsigned int dt_ms);

    float getFps() const { return m_smoothed_fps; }
    float getLastFrameMs() const { return m_last_frame_ms; }
    float getMinFrameMs() const { return m_min_frame_ms; }
    float getAvgFrameMs() const { return m_avg_frame_ms; }
    float getMaxFrameMs() const { return m_max_frame_ms; }

    float getUpdateMs() const { return m_update_ms; }
    float getSceneRenderMs() const { return m_scene_render_ms; }
    float getUiRenderMs() const { return m_ui_render_ms; }
    float getToolWindowsMs() const { return m_tool_windows_ms; }

    uint64_t getFrameCount() const { return m_frame_count; }
    const RoxRender::Statistics& getRenderStats() const { return m_render_stats; }

    void copyHistory(float out_values[kHistorySize]) const;

private:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    TimePoint m_frame_start;
    TimePoint m_after_update;
    TimePoint m_after_scene;
    TimePoint m_after_main_ui;

    std::array<float, kHistorySize> m_history;
    size_t m_history_idx;
    size_t m_history_count;

    float m_smoothed_fps;
    float m_last_frame_ms;
    float m_min_frame_ms;
    float m_avg_frame_ms;
    float m_max_frame_ms;

    float m_update_ms;
    float m_scene_render_ms;
    float m_ui_render_ms;
    float m_tool_windows_ms;

    uint64_t m_frame_count;
    RoxRender::Statistics m_render_stats;
};

} // namespace RoxViewer
