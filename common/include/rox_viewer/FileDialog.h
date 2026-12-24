#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace RoxViewer
{

enum class ImportFilterMode
{
    AllRox,
    RmsOnly,
    RshOnly,
    RanOnly,
    AllFiles
};

enum class NativeDialogStatus
{
    Selected,
    Cancelled,
    Unavailable
};

NativeDialogStatus openNativeFileDialog(ImportFilterMode filter,
                                        const std::string& initial_dir,
                                        std::vector<std::string>& out_paths);

class ImGuiFileDialog
{
public:
    ImGuiFileDialog();

    void open(ImportFilterMode filter,
              const std::string& start_dir,
              bool add_mode = false,
              bool allow_add_toggle = false);
    void close();
    bool isOpen() const { return m_open; }

    // Returns true when the user confirmed one or more paths.
    bool draw(std::vector<std::string>& out_selected_paths,
              bool& out_add_mode,
              const std::string& resources_dir);

private:
    struct DirEntry
    {
        std::string name;
        std::string full_path;
        bool is_dir = false;
        uint64_t byte_size = 0;
        std::string ext_lower;
    };

    void navigateTo(const std::string& dir_path);
    void refreshEntries();
    bool matchesFilter(const DirEntry& ent) const;

    bool m_open;
    bool m_needs_open_popup;
    ImportFilterMode m_filter;
    bool m_add_mode;
    bool m_allow_add_toggle;

    std::string m_current_dir;
    char m_path_buf[1024];
    char m_search_buf[128];
    std::string m_status_error;

    std::vector<DirEntry> m_entries;
    std::vector<std::string> m_selected_paths;
};

} // namespace RoxViewer
