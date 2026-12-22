#include "rox_viewer/LogCapture.h"

#include <RoxLogger/RoxStdoutLog.h>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <imgui.h>
#include <iostream>

namespace RoxViewer
{

namespace
{
    std::string toLowerCopy(const std::string& s)
    {
        std::string out = s;
        std::transform(out.begin(), out.end(), out.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return out;
    }

    RoxLogger::RoxLoggerBase& fallbackStdoutLogger()
    {
        static RoxLogger::RoxStdoutLog s_stdout;
        return s_stdout;
    }
}

LogCapture::LogCapture()
    : m_installed(false),
      m_auto_scroll(true)
{
    std::memset(m_filter, 0, sizeof(m_filter));
}

LogCapture::~LogCapture()
{
    uninstall();
}

void LogCapture::install()
{
    if (m_installed)
        return;

    m_installed = true;
    RoxLogger::setLogger(this);
}

void LogCapture::uninstall()
{
    if (!m_installed)
        return;

    // Restore a function-local static logger so RoxLogger never holds a dangling pointer on exit
    RoxLogger::setLogger(&fallbackStdoutLogger());
    m_installed = false;

    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_partial.empty())
    {
        pushLineLocked(m_partial);
        m_partial.clear();
    }
}

void LogCapture::clear()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_entries.clear();
    m_partial.clear();
}

LogCapture::Level LogCapture::classifyLine(const std::string& line)
{
    const std::string low = toLowerCopy(line);
    if (low.find("error") != std::string::npos ||
        low.find("failed") != std::string::npos ||
        low.find("unable to") != std::string::npos)
    {
        return Level::Error;
    }
    if (low.find("warning") != std::string::npos ||
        low.find("warn") != std::string::npos ||
        low.find("missing") != std::string::npos)
    {
        return Level::Warning;
    }
    return Level::Info;
}

void LogCapture::pushLineLocked(const std::string& line)
{
    if (line.empty())
        return;

    if (m_entries.size() >= kMaxLines)
        m_entries.pop_front();

    Entry e;
    e.level = classifyLine(line);
    e.text = line;
    m_entries.push_back(std::move(e));
}

void LogCapture::output(const char* string)
{
    if (!string || !string[0])
        return;

    std::lock_guard<std::mutex> lock(m_mutex);
    std::cout << string << std::flush;

    for (const char* p = string; *p; ++p)
    {
        if (*p == '\r')
            continue;
        if (*p == '\n')
        {
            pushLineLocked(m_partial);
            m_partial.clear();
        }
        else
        {
            m_partial.push_back(*p);
        }
    }
}

void LogCapture::drawImGuiConsole()
{
    if (ImGui::Button("Clear##log"))
        clear();
    ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &m_auto_scroll);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##log_filter", "Filter log...", m_filter, sizeof(m_filter));

    const std::string filter_low = toLowerCopy(m_filter);

    if (ImGui::BeginChild("EngineLogRegion", ImVec2(0.0f, 190.0f), true, ImGuiWindowFlags_HorizontalScrollbar))
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const Entry& e : m_entries)
        {
            if (!filter_low.empty())
            {
                const std::string line_low = toLowerCopy(e.text);
                if (line_low.find(filter_low) == std::string::npos)
                    continue;
            }

            ImVec4 color(0.84f, 0.87f, 0.91f, 1.0f);
            if (e.level == Level::Error)
                color = ImVec4(1.00f, 0.42f, 0.38f, 1.0f);
            else if (e.level == Level::Warning)
                color = ImVec4(1.00f, 0.80f, 0.32f, 1.0f);

            ImGui::PushStyleColor(ImGuiCol_Text, color);
            ImGui::TextUnformatted(e.text.c_str());
            ImGui::PopStyleColor();
        }

        if (!m_partial.empty())
            ImGui::TextDisabled("%s", m_partial.c_str());

        if (m_auto_scroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
            ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
}

} // namespace RoxViewer
