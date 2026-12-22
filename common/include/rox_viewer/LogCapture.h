#pragma once

#include <RoxLogger/RoxLogger.h>
#include <deque>
#include <mutex>
#include <string>

namespace RoxViewer
{

class LogCapture : public RoxLogger::RoxLoggerBase
{
public:
    enum class Level
    {
        Info,
        Warning,
        Error
    };

    struct Entry
    {
        Level level;
        std::string text;
    };

    LogCapture();
    ~LogCapture() override;

    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;

    void install();
    void uninstall();
    void clear();

    void drawImGuiConsole();

protected:
    void output(const char* string) override;

private:
    void pushLineLocked(const std::string& line);
    static Level classifyLine(const std::string& line);

    static constexpr size_t kMaxLines = 500;

    std::mutex m_mutex;
    std::string m_partial;
    std::deque<Entry> m_entries;
    bool m_installed;
    bool m_auto_scroll;
    char m_filter[128];
};

} // namespace RoxViewer
