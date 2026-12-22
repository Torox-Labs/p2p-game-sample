#include "rox_viewer/FileDialog.h"
#include "rox_viewer/ResourceTree.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <imgui.h>
#include <sstream>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#elif defined(__linux__)
#include <errno.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace RoxViewer
{

namespace
{
    namespace fs = std::filesystem;

    std::string toLowerAscii(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return s;
    }

    std::string pathToUtf8(const fs::path& p)
    {
        return p.generic_u8string();
    }

    fs::path utf8ToPath(const std::string& s)
    {
        return fs::u8path(s);
    }

    bool isDir(const fs::path& p)
    {
        std::error_code ec;
        return !p.empty() && fs::exists(p, ec) && fs::is_directory(p, ec);
    }

    bool isFile(const fs::path& p)
    {
        std::error_code ec;
        return !p.empty() && fs::exists(p, ec) && fs::is_regular_file(p, ec);
    }

    std::string getHomeDir()
    {
#ifdef _WIN32
        const char* up = std::getenv("USERPROFILE");
        if (up && up[0])
            return up;
        const char* hd = std::getenv("HOMEDRIVE");
        const char* hp = std::getenv("HOMEPATH");
        if (hd && hp)
            return std::string(hd) + hp;
#else
        const char* home = std::getenv("HOME");
        if (home && home[0])
            return home;
#endif
        std::error_code ec;
        return pathToUtf8(fs::current_path(ec));
    }

    void copyStrToBuf(char* dst, size_t cap, const std::string& src)
    {
        if (!dst || cap == 0)
            return;
        const size_t n = std::min(cap - 1, src.size());
        std::memcpy(dst, src.data(), n);
        dst[n] = '\0';
    }

    int filterToComboIndex(ImportFilterMode f)
    {
        switch (f)
        {
        case ImportFilterMode::AllRox:   return 0;
        case ImportFilterMode::RmsOnly:  return 1;
        case ImportFilterMode::RshOnly:  return 2;
        case ImportFilterMode::RanOnly:  return 3;
        case ImportFilterMode::AllFiles: return 4;
        }
        return 0;
    }

    ImportFilterMode comboIndexToFilter(int idx)
    {
        switch (idx)
        {
        case 0: return ImportFilterMode::AllRox;
        case 1: return ImportFilterMode::RmsOnly;
        case 2: return ImportFilterMode::RshOnly;
        case 3: return ImportFilterMode::RanOnly;
        case 4: return ImportFilterMode::AllFiles;
        default: return ImportFilterMode::AllRox;
        }
    }

    void badgeForEntry(const std::string& ext_lower, bool is_dir, const char*& tag, ImVec4& col)
    {
        if (is_dir)
        {
            tag = "[DIR]";
            col = ImVec4(0.96f, 0.84f, 0.42f, 1.0f);
            return;
        }
        switch (ResourceTree::classifyExtension(ext_lower))
        {
        case FileKind::Rms:
            tag = "[RMS]";
            col = ImVec4(0.36f, 0.78f, 1.00f, 1.0f);
            break;
        case FileKind::Ran:
            tag = "[RAN]";
            col = ImVec4(0.45f, 0.94f, 0.56f, 1.0f);
            break;
        case FileKind::Rsh:
            tag = "[RSH]";
            col = ImVec4(0.95f, 0.68f, 0.30f, 1.0f);
            break;
        case FileKind::MaterialTxt:
            tag = "[MAT]";
            col = ImVec4(0.86f, 0.60f, 0.96f, 1.0f);
            break;
        case FileKind::Texture:
            tag = "[TEX]";
            col = ImVec4(0.95f, 0.52f, 0.62f, 1.0f);
            break;
        case FileKind::Other:
            tag = "[FILE]";
            col = ImVec4(0.58f, 0.62f, 0.68f, 1.0f);
            break;
        }
    }

#if defined(_WIN32)
    std::wstring utf8ToWide(const std::string& s)
    {
        if (s.empty())
            return {};
        const int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        if (len <= 0)
            return {};
        std::wstring w(static_cast<size_t>(len), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), len);
        if (!w.empty() && w.back() == L'\0')
            w.pop_back();
        return w;
    }

    std::string wideToUtf8(const std::wstring& w)
    {
        if (w.empty())
            return {};
        const int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
        if (len <= 0)
            return {};
        std::string s(static_cast<size_t>(len), '\0');
        WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), len, nullptr, nullptr);
        if (!s.empty() && s.back() == '\0')
            s.pop_back();
        return s;
    }
#elif defined(__linux__)
    std::string findExecutableOnPath(const char* name)
    {
        if (!name || !name[0])
            return {};
        const char* path_env = std::getenv("PATH");
        if (!path_env || !path_env[0])
            return {};

        std::stringstream ss(path_env);
        std::string dir;
        while (std::getline(ss, dir, ':'))
        {
            if (dir.empty())
                continue;
            const std::string candidate = dir + "/" + name;
            if (access(candidate.c_str(), X_OK) == 0)
                return candidate;
        }
        return {};
    }

    int runToolCaptureStdout(const std::vector<std::string>& args, std::string& out_stdout)
    {
        out_stdout.clear();
        if (args.empty())
            return -1;

        int pipe_fd[2] = { -1, -1 };
        if (pipe(pipe_fd) != 0)
            return -1;

        const pid_t pid = fork();
        if (pid < 0)
        {
            close(pipe_fd[0]);
            close(pipe_fd[1]);
            return -1;
        }

        if (pid == 0)
        {
            close(pipe_fd[0]);
            dup2(pipe_fd[1], STDOUT_FILENO);
            close(pipe_fd[1]);

            std::vector<char*> argv;
            argv.reserve(args.size() + 1);
            for (const std::string& a : args)
                argv.push_back(const_cast<char*>(a.c_str()));
            argv.push_back(nullptr);

            execv(argv[0], argv.data());
            _exit(127);
        }

        close(pipe_fd[1]);
        char buf[1024];
        for (;;)
        {
            const ssize_t n = read(pipe_fd[0], buf, sizeof(buf));
            if (n > 0)
                out_stdout.append(buf, static_cast<size_t>(n));
            else if (n < 0 && errno == EINTR)
                continue;
            else
                break;
        }
        close(pipe_fd[0]);

        int status = 0;
        while (waitpid(pid, &status, 0) < 0)
        {
            if (errno != EINTR)
                return -1;
        }

        if (WIFEXITED(status))
            return WEXITSTATUS(status);
        return -1;
    }

    void parseLinesToPaths(const std::string& text, std::vector<std::string>& out_paths)
    {
        out_paths.clear();
        std::stringstream ss(text);
        std::string line;
        while (std::getline(ss, line))
        {
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
                line.pop_back();
            if (!line.empty() && isFile(utf8ToPath(line)))
                out_paths.push_back(line);
        }
    }
#endif
} // namespace

NativeDialogStatus openNativeFileDialog(ImportFilterMode filter,
                                        const std::string& initial_dir,
                                        std::vector<std::string>& out_paths)
{
    out_paths.clear();

#if defined(_WIN32)
    static constexpr size_t kBufChars = 65536;
    std::vector<wchar_t> file_buf(kBufChars, L'\0');

    const wchar_t* filter_str = L"Rox Assets (*.rms;*.rsh;*.ran)\0*.rms;*.rsh;*.ran\0All Files (*.*)\0*.*\0\0";
    switch (filter)
    {
    case ImportFilterMode::AllRox:
        filter_str = L"Rox Assets (*.rms;*.rsh;*.ran)\0*.rms;*.rsh;*.ran\0Meshes (*.rms)\0*.rms\0Shaders (*.rsh)\0*.rsh\0Animations (*.ran)\0*.ran\0All Files (*.*)\0*.*\0\0";
        break;
    case ImportFilterMode::RmsOnly:
        filter_str = L"Rox Meshes (*.rms)\0*.rms\0Rox Assets (*.rms;*.rsh;*.ran)\0*.rms;*.rsh;*.ran\0All Files (*.*)\0*.*\0\0";
        break;
    case ImportFilterMode::RshOnly:
        filter_str = L"Rox Shaders (*.rsh)\0*.rsh\0Rox Assets (*.rms;*.rsh;*.ran)\0*.rms;*.rsh;*.ran\0All Files (*.*)\0*.*\0\0";
        break;
    case ImportFilterMode::RanOnly:
        filter_str = L"Rox Animations (*.ran)\0*.ran\0Rox Assets (*.rms;*.rsh;*.ran)\0*.rms;*.rsh;*.ran\0All Files (*.*)\0*.*\0\0";
        break;
    case ImportFilterMode::AllFiles:
        filter_str = L"All Files (*.*)\0*.*\0Rox Assets (*.rms;*.rsh;*.ran)\0*.rms;*.rsh;*.ran\0\0";
        break;
    }

    std::wstring init_dir_w = utf8ToWide(initial_dir);

    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFilter = filter_str;
    ofn.lpstrFile = file_buf.data();
    ofn.nMaxFile = static_cast<DWORD>(file_buf.size());
    ofn.lpstrInitialDir = init_dir_w.empty() ? nullptr : init_dir_w.c_str();
    ofn.lpstrTitle = L"Import Rox Assets (.rms / .rsh / .ran)";
    ofn.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (!GetOpenFileNameW(&ofn))
    {
        if (CommDlgExtendedError() == 0)
            return NativeDialogStatus::Cancelled;
        return NativeDialogStatus::Unavailable;
    }

    const wchar_t* p = file_buf.data();
    const std::wstring first = p;
    p += first.size() + 1;
    if (*p == L'\0')
    {
        out_paths.push_back(wideToUtf8(first));
    }
    else
    {
        const fs::path base_dir(first);
        while (*p != L'\0')
        {
            const std::wstring name = p;
            p += name.size() + 1;
            out_paths.push_back(pathToUtf8(base_dir / name));
        }
    }
    return out_paths.empty() ? NativeDialogStatus::Cancelled : NativeDialogStatus::Selected;

#elif defined(__linux__)
    const char* display = std::getenv("DISPLAY");
    const char* wayland = std::getenv("WAYLAND_DISPLAY");
    if ((!display || !display[0]) && (!wayland || !wayland[0]))
        return NativeDialogStatus::Unavailable;

    const std::string zenity = findExecutableOnPath("zenity");
    if (!zenity.empty())
    {
        std::vector<std::string> args = {
            zenity,
            "--file-selection",
            "--multiple",
            "--separator=\n",
            "--title=Import Rox Assets (.rms / .rsh / .ran)"
        };
        if (!initial_dir.empty() && isDir(utf8ToPath(initial_dir)))
        {
            std::string dir_arg = initial_dir;
            if (dir_arg.back() != '/')
                dir_arg.push_back('/');
            args.push_back("--filename=" + dir_arg);
        }
        switch (filter)
        {
        case ImportFilterMode::AllRox:
            args.push_back("--file-filter=Rox Assets (*.rms *.rsh *.ran) | *.rms *.rsh *.ran *.RMS *.RSH *.RAN");
            args.push_back("--file-filter=All Files | *");
            break;
        case ImportFilterMode::RmsOnly:
            args.push_back("--file-filter=Rox Meshes (*.rms) | *.rms *.RMS");
            args.push_back("--file-filter=All Files | *");
            break;
        case ImportFilterMode::RshOnly:
            args.push_back("--file-filter=Rox Shaders (*.rsh) | *.rsh *.RSH");
            args.push_back("--file-filter=All Files | *");
            break;
        case ImportFilterMode::RanOnly:
            args.push_back("--file-filter=Rox Animations (*.ran) | *.ran *.RAN");
            args.push_back("--file-filter=All Files | *");
            break;
        case ImportFilterMode::AllFiles:
            args.push_back("--file-filter=All Files | *");
            break;
        }

        std::string stdout_text;
        const int rc = runToolCaptureStdout(args, stdout_text);
        if (rc == 127 || rc < 0)
            return NativeDialogStatus::Unavailable;
        if (rc != 0)
            return NativeDialogStatus::Cancelled;

        parseLinesToPaths(stdout_text, out_paths);
        return out_paths.empty() ? NativeDialogStatus::Cancelled : NativeDialogStatus::Selected;
    }

    const std::string kdialog = findExecutableOnPath("kdialog");
    if (!kdialog.empty())
    {
        std::string kfilter = "*.rms *.rsh *.ran *.RMS *.RSH *.RAN | Rox Assets";
        switch (filter)
        {
        case ImportFilterMode::AllRox:   kfilter = "*.rms *.rsh *.ran *.RMS *.RSH *.RAN | Rox Assets"; break;
        case ImportFilterMode::RmsOnly:  kfilter = "*.rms *.RMS | Rox Meshes"; break;
        case ImportFilterMode::RshOnly:  kfilter = "*.rsh *.RSH | Rox Shaders"; break;
        case ImportFilterMode::RanOnly:  kfilter = "*.ran *.RAN | Rox Animations"; break;
        case ImportFilterMode::AllFiles: kfilter = "* | All Files"; break;
        }

        const std::string start = (!initial_dir.empty() && isDir(utf8ToPath(initial_dir)))
            ? initial_dir
            : getHomeDir();

        std::vector<std::string> args = {
            kdialog,
            "--title", "Import Rox Assets (.rms / .rsh / .ran)",
            "--getopenfilename",
            "--multiple",
            "--separate-output",
            start,
            kfilter
        };

        std::string stdout_text;
        const int rc = runToolCaptureStdout(args, stdout_text);
        if (rc == 127 || rc < 0)
            return NativeDialogStatus::Unavailable;
        if (rc != 0)
            return NativeDialogStatus::Cancelled;

        parseLinesToPaths(stdout_text, out_paths);
        return out_paths.empty() ? NativeDialogStatus::Cancelled : NativeDialogStatus::Selected;
    }

    return NativeDialogStatus::Unavailable;
#else
    (void)filter;
    (void)initial_dir;
    return NativeDialogStatus::Unavailable;
#endif
}

ImGuiFileDialog::ImGuiFileDialog()
    : m_open(false),
      m_needs_open_popup(false),
      m_filter(ImportFilterMode::AllRox),
      m_add_mode(false),
      m_allow_add_toggle(false)
{
    std::memset(m_path_buf, 0, sizeof(m_path_buf));
    std::memset(m_search_buf, 0, sizeof(m_search_buf));
}

void ImGuiFileDialog::open(ImportFilterMode filter,
                           const std::string& start_dir,
                           bool add_mode,
                           bool allow_add_toggle)
{
    m_filter = filter;
    m_add_mode = add_mode;
    m_allow_add_toggle = allow_add_toggle;
    m_selected_paths.clear();
    m_status_error.clear();
    std::memset(m_search_buf, 0, sizeof(m_search_buf));

    std::string target = start_dir;
    if (target.empty() || !isDir(utf8ToPath(target)))
        target = getHomeDir();
    navigateTo(target);

    m_open = true;
    m_needs_open_popup = true;
}

void ImGuiFileDialog::close()
{
    m_open = false;
    m_needs_open_popup = false;
    m_selected_paths.clear();
    m_status_error.clear();
}

void ImGuiFileDialog::navigateTo(const std::string& dir_path)
{
    std::error_code ec;
    fs::path p = utf8ToPath(dir_path);
    if (!isDir(p))
    {
        m_status_error = "Directory not accessible: " + dir_path;
        return;
    }
    fs::path canon = fs::weakly_canonical(p, ec);
    if (ec || canon.empty())
        canon = p;

    m_current_dir = pathToUtf8(canon);
    copyStrToBuf(m_path_buf, sizeof(m_path_buf), m_current_dir);
    m_selected_paths.clear();
    m_status_error.clear();
    refreshEntries();
}

void ImGuiFileDialog::refreshEntries()
{
    m_entries.clear();
    if (m_current_dir.empty())
        return;

    std::error_code ec;
    fs::directory_iterator it(utf8ToPath(m_current_dir), fs::directory_options::skip_permission_denied, ec);
    if (ec)
    {
        m_status_error = "Unable to list directory: " + m_current_dir;
        return;
    }

    for (const fs::directory_entry& ent : it)
    {
        std::error_code ent_ec;
        DirEntry de;
        de.name = pathToUtf8(ent.path().filename());
        if (de.name.empty() || de.name == "." || de.name == "..")
            continue;
        de.full_path = pathToUtf8(ent.path());
        de.is_dir = ent.is_directory(ent_ec);
        if (!de.is_dir)
        {
            if (!ent.is_regular_file(ent_ec))
                continue;
            de.ext_lower = toLowerAscii(pathToUtf8(ent.path().extension()));
            de.byte_size = ent.file_size(ent_ec);
            if (ent_ec)
                de.byte_size = 0;
        }
        m_entries.push_back(std::move(de));
    }

    std::sort(m_entries.begin(), m_entries.end(),
        [](const DirEntry& a, const DirEntry& b) {
            if (a.is_dir != b.is_dir)
                return a.is_dir;
            return toLowerAscii(a.name) < toLowerAscii(b.name);
        });
}

bool ImGuiFileDialog::matchesFilter(const DirEntry& ent) const
{
    if (m_search_buf[0] != '\0')
    {
        const std::string q = toLowerAscii(m_search_buf);
        if (toLowerAscii(ent.name).find(q) == std::string::npos)
            return false;
    }

    if (ent.is_dir)
        return true;

    switch (m_filter)
    {
    case ImportFilterMode::AllRox:
        return ent.ext_lower == ".rms" || ent.ext_lower == ".rsh" || ent.ext_lower == ".ran";
    case ImportFilterMode::RmsOnly:
        return ent.ext_lower == ".rms";
    case ImportFilterMode::RshOnly:
        return ent.ext_lower == ".rsh";
    case ImportFilterMode::RanOnly:
        return ent.ext_lower == ".ran";
    case ImportFilterMode::AllFiles:
        return true;
    }
    return true;
}

bool ImGuiFileDialog::draw(std::vector<std::string>& out_selected_paths,
                           bool& out_add_mode,
                           const std::string& resources_dir)
{
    out_selected_paths.clear();
    out_add_mode = m_add_mode;

    if (!m_open)
        return false;

    if (m_needs_open_popup)
    {
        ImGui::OpenPopup("Import Rox Assets");
        m_needs_open_popup = false;
    }

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 center = vp ? vp->GetCenter() : ImVec2(640.0f, 360.0f);
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(780.0f, 540.0f), ImGuiCond_Appearing);

    bool confirmed = false;
    bool open_flag = m_open;
    if (ImGui::BeginPopupModal("Import Rox Assets", &open_flag, ImGuiWindowFlags_NoCollapse))
    {
        // Top navigation bar
        if (ImGui::Button("Up"))
        {
            const fs::path parent = utf8ToPath(m_current_dir).parent_path();
            if (!parent.empty())
                navigateTo(pathToUtf8(parent));
        }
        ImGui::SameLine();
        if (ImGui::Button("Home"))
            navigateTo(getHomeDir());
        if (!resources_dir.empty())
        {
            ImGui::SameLine();
            if (ImGui::Button("Resources"))
                navigateTo(resources_dir);
        }
        ImGui::SameLine();
        if (ImGui::Button("Refresh"))
            refreshEntries();
        ImGui::SameLine();
        if (ImGui::Button("OS Dialog..."))
        {
            std::vector<std::string> native_paths;
            const NativeDialogStatus st = openNativeFileDialog(m_filter, m_current_dir, native_paths);
            if (st == NativeDialogStatus::Selected && !native_paths.empty())
            {
                out_selected_paths = std::move(native_paths);
                out_add_mode = m_add_mode;
                confirmed = true;
                ImGui::CloseCurrentPopup();
                m_open = false;
            }
            else if (st == NativeDialogStatus::Unavailable)
            {
                m_status_error = "Native OS dialog unavailable (install zenity/kdialog or use this browser).";
            }
        }

        // Editable path bar (accepts directory or direct file path)
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputText("##dlg_path", m_path_buf, sizeof(m_path_buf), ImGuiInputTextFlags_EnterReturnsTrue))
        {
            const std::string entered = m_path_buf;
            const fs::path ep = utf8ToPath(entered);
            if (isDir(ep))
            {
                navigateTo(entered);
            }
            else if (isFile(ep))
            {
                out_selected_paths.push_back(pathToUtf8(ep));
                out_add_mode = m_add_mode;
                confirmed = true;
                ImGui::CloseCurrentPopup();
                m_open = false;
            }
            else
            {
                m_status_error = "Path does not exist: " + entered;
            }
        }

        // Filter combo + filename search + optional Add-to-Stage checkbox
        static const char* kFilterLabels[] = {
            "All Rox (*.rms, *.rsh, *.ran)",
            "Meshes (*.rms)",
            "Shaders (*.rsh)",
            "Animations (*.ran)",
            "All Files (*)"
        };
        int f_idx = filterToComboIndex(m_filter);
        ImGui::SetNextItemWidth(250.0f);
        if (ImGui::Combo("##dlg_filter", &f_idx, kFilterLabels, IM_ARRAYSIZE(kFilterLabels)))
            m_filter = comboIndexToFilter(f_idx);

        ImGui::SameLine();
        ImGui::SetNextItemWidth(m_allow_add_toggle ? -145.0f : -1.0f);
        ImGui::InputTextWithHint("##dlg_search", "Search filename...", m_search_buf, sizeof(m_search_buf));

        if (m_allow_add_toggle)
        {
            ImGui::SameLine();
            ImGui::Checkbox("Add to Stage", &m_add_mode);
        }

        if (!m_status_error.empty())
            ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.40f, 1.0f), "%s", m_status_error.c_str());

        // Scrollable entry list
        const float footer_h = 38.0f;
        if (ImGui::BeginChild("##dlg_entries", ImVec2(0.0f, -footer_h), true))
        {
            const bool ctrl_held = ImGui::GetIO().KeyCtrl;
            for (const DirEntry& ent : m_entries)
            {
                if (!matchesFilter(ent))
                    continue;

                const bool is_sel = std::find(m_selected_paths.begin(), m_selected_paths.end(), ent.full_path)
                    != m_selected_paths.end();

                const char* tag = nullptr;
                ImVec4 tag_col;
                badgeForEntry(ent.ext_lower, ent.is_dir, tag, tag_col);

                ImGui::PushID(ent.full_path.c_str());
                ImGui::TextColored(tag_col, "%s", tag);
                ImGui::SameLine(52.0f);

                const std::string display = ent.is_dir ? (ent.name + "/") : ent.name;
                if (ImGui::Selectable(display.c_str(), is_sel, ImGuiSelectableFlags_AllowDoubleClick))
                {
                    if (ent.is_dir)
                    {
                        if (ImGui::IsMouseDoubleClicked(0))
                        {
                            navigateTo(ent.full_path);
                            ImGui::PopID();
                            break;
                        }
                        m_selected_paths.clear();
                    }
                    else
                    {
                        if (ImGui::IsMouseDoubleClicked(0))
                        {
                            out_selected_paths.push_back(ent.full_path);
                            out_add_mode = m_add_mode;
                            confirmed = true;
                            ImGui::PopID();
                            ImGui::CloseCurrentPopup();
                            m_open = false;
                            break;
                        }
                        if (ctrl_held)
                        {
                            auto it = std::find(m_selected_paths.begin(), m_selected_paths.end(), ent.full_path);
                            if (it != m_selected_paths.end())
                                m_selected_paths.erase(it);
                            else
                                m_selected_paths.push_back(ent.full_path);
                        }
                        else
                        {
                            m_selected_paths.clear();
                            m_selected_paths.push_back(ent.full_path);
                        }
                        copyStrToBuf(m_path_buf, sizeof(m_path_buf), ent.full_path);
                    }
                }

                if (!ent.is_dir)
                {
                    const std::string sz = ResourceTree::formatBytes(ent.byte_size);
                    const float sz_w = ImGui::CalcTextSize(sz.c_str()).x;
                    if (ImGui::GetContentRegionAvail().x > sz_w + 10.0f)
                    {
                        ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - sz_w);
                        ImGui::TextDisabled("%s", sz.c_str());
                    }
                }

                ImGui::PopID();
            }
        }
        ImGui::EndChild();

        // Footer buttons
        const std::string typed_path = m_path_buf;
        const bool typed_is_file = isFile(utf8ToPath(typed_path));
        const bool can_import = !m_selected_paths.empty() || typed_is_file;

        if (!m_selected_paths.empty())
            ImGui::TextDisabled("%zu selected (Ctrl+Click multi-select, double-click to open/import)", m_selected_paths.size());
        else
            ImGui::TextDisabled("Select .rms / .rsh / .ran file(s) (paired companions auto-import)");

        ImGui::SameLine(std::max(0.0f, ImGui::GetWindowContentRegionMax().x - 196.0f));
        ImGui::BeginDisabled(!can_import);
        if (ImGui::Button("Import", ImVec2(92.0f, 0.0f)))
        {
            if (!m_selected_paths.empty())
                out_selected_paths = m_selected_paths;
            else if (typed_is_file)
                out_selected_paths.push_back(pathToUtf8(utf8ToPath(typed_path)));
            out_add_mode = m_add_mode;
            confirmed = !out_selected_paths.empty();
            if (confirmed)
            {
                ImGui::CloseCurrentPopup();
                m_open = false;
            }
        }
        ImGui::EndDisabled();

        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(92.0f, 0.0f)))
        {
            ImGui::CloseCurrentPopup();
            m_open = false;
        }

        ImGui::EndPopup();
    }

    if (!open_flag)
        m_open = false;

    return confirmed;
}

} // namespace RoxViewer
