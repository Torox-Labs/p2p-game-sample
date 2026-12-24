#include "rox_viewer/ResourceTree.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <iomanip>
#include <imgui.h>
#include <sstream>

namespace RoxViewer
{

namespace
{
    namespace fs = std::filesystem;

    std::string toLower(const std::string& s)
    {
        std::string out = s;
        std::transform(out.begin(), out.end(), out.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return out;
    }

    void badgeForKind(FileKind kind, const char*& out_tag, ImVec4& out_color)
    {
        switch (kind)
        {
        case FileKind::Rms:
            out_tag = "[RMS]";
            out_color = ImVec4(0.36f, 0.78f, 1.00f, 1.0f);
            break;
        case FileKind::Ran:
            out_tag = "[RAN]";
            out_color = ImVec4(0.45f, 0.94f, 0.56f, 1.0f);
            break;
        case FileKind::Rsh:
            out_tag = "[RSH]";
            out_color = ImVec4(0.95f, 0.68f, 0.30f, 1.0f);
            break;
        case FileKind::MaterialTxt:
            out_tag = "[MAT]";
            out_color = ImVec4(0.86f, 0.60f, 0.96f, 1.0f);
            break;
        case FileKind::Texture:
            out_tag = "[TEX]";
            out_color = ImVec4(0.95f, 0.52f, 0.62f, 1.0f);
            break;
        case FileKind::Other:
            out_tag = "[FILE]";
            out_color = ImVec4(0.58f, 0.62f, 0.68f, 1.0f);
            break;
        }
    }
} // namespace

std::string ResourceTree::normalizeRelPath(const std::string& path)
{
    std::string out = path;
    std::replace(out.begin(), out.end(), '\\', '/');
    while (!out.empty() && out.front() == '/')
        out.erase(out.begin());
    return out;
}

FileKind ResourceTree::classifyExtension(const std::string& ext_lower)
{
    if (ext_lower == ".rms")
        return FileKind::Rms;
    if (ext_lower == ".ran")
        return FileKind::Ran;
    if (ext_lower == ".rsh")
        return FileKind::Rsh;
    if (ext_lower == ".txt" || ext_lower == ".mtl")
        return FileKind::MaterialTxt;
    if (ext_lower == ".tga" || ext_lower == ".dds" || ext_lower == ".ktx" ||
        ext_lower == ".jpg" || ext_lower == ".jpeg" || ext_lower == ".png" || ext_lower == ".bmp")
        return FileKind::Texture;
    return FileKind::Other;
}

std::string ResourceTree::formatBytes(uint64_t bytes)
{
    if (bytes == 0)
        return "0 B (empty)";
    if (bytes < 1024)
        return std::to_string(bytes) + " B";

    std::ostringstream os;
    os << std::fixed << std::setprecision(1);
    if (bytes < 1024ull * 1024ull)
    {
        os << (static_cast<double>(bytes) / 1024.0) << " KB";
        return os.str();
    }
    os << (static_cast<double>(bytes) / (1024.0 * 1024.0)) << " MB";
    return os.str();
}

void ResourceTree::scan(const std::string& root_dir)
{
    m_root_dir = root_dir;
    m_root = FolderNode();
    m_root.name = "resources";
    m_root.relative_path.clear();
    m_all_files.clear();

    std::error_code ec;
    if (root_dir.empty() || !fs::exists(root_dir, ec) || !fs::is_directory(root_dir, ec))
        return;

    scanFolder(root_dir, "", m_root);
}

void ResourceTree::scanFolder(const std::string& abs_dir, const std::string& rel_prefix, FolderNode& out_node)
{
    std::error_code ec;
    fs::directory_iterator it(abs_dir, fs::directory_options::skip_permission_denied, ec);
    if (ec)
        return;

    for (const fs::directory_entry& dir_ent : it)
    {
        std::error_code ent_ec;
        const std::string name = dir_ent.path().filename().string();
        if (name.empty() || name == "." || name == "..")
            continue;

        const std::string rel = rel_prefix.empty() ? name : (rel_prefix + "/" + name);
        if (dir_ent.is_directory(ent_ec))
        {
            FolderNode child;
            child.name = name;
            child.relative_path = rel;
            scanFolder(dir_ent.path().string(), rel, child);
            out_node.folders.push_back(std::move(child));
        }
        else if (dir_ent.is_regular_file(ent_ec))
        {
            FileEntry entry;
            entry.name = name;
            entry.relative_path = normalizeRelPath(rel);
            entry.extension_lower = toLower(dir_ent.path().extension().string());
            entry.kind = classifyExtension(entry.extension_lower);
            entry.byte_size = dir_ent.file_size(ent_ec);
            if (ent_ec)
                entry.byte_size = 0;

            out_node.files.push_back(entry);
            m_all_files.push_back(entry);
        }
    }

    sortFolderRecursive(out_node);
}

void ResourceTree::sortFolderRecursive(FolderNode& node)
{
    auto ci_less = [](const std::string& a, const std::string& b) {
        return toLower(a) < toLower(b);
    };

    std::sort(node.folders.begin(), node.folders.end(),
        [&](const FolderNode& a, const FolderNode& b) { return ci_less(a.name, b.name); });
    std::sort(node.files.begin(), node.files.end(),
        [&](const FileEntry& a, const FileEntry& b) {
            if (a.kind != b.kind)
                return static_cast<int>(a.kind) < static_cast<int>(b.kind);
            return ci_less(a.name, b.name);
        });

    for (FolderNode& sub : node.folders)
        sortFolderRecursive(sub);
}

void ResourceTree::setImportedFiles(const std::vector<FileEntry>& imported_files)
{
    m_imported_files = imported_files;
    m_imported_root = FolderNode();
    m_imported_root.name = "imported";
    m_imported_root.relative_path = "imported";

    for (const FileEntry& raw : m_imported_files)
    {
        FileEntry entry = raw;
        entry.is_imported = true;
        entry.relative_path = normalizeRelPath(entry.relative_path);

        std::string sub_path = entry.relative_path;
        if (toLower(sub_path).rfind("imported/", 0) == 0)
            sub_path = sub_path.substr(9);

        FolderNode* cur = &m_imported_root;
        size_t pos = 0;
        std::string rel_acc = "imported";
        for (;;)
        {
            const size_t slash = sub_path.find('/', pos);
            if (slash == std::string::npos)
                break;

            const std::string seg = sub_path.substr(pos, slash - pos);
            pos = slash + 1;
            if (seg.empty())
                continue;

            rel_acc += "/" + seg;
            FolderNode* next = nullptr;
            for (FolderNode& child : cur->folders)
            {
                if (toLower(child.name) == toLower(seg))
                {
                    next = &child;
                    break;
                }
            }
            if (!next)
            {
                FolderNode child;
                child.name = seg;
                child.relative_path = rel_acc;
                cur->folders.push_back(std::move(child));
                next = &cur->folders.back();
            }
            cur = next;
        }

        cur->files.push_back(std::move(entry));
    }

    sortFolderRecursive(m_imported_root);
}

std::vector<FileEntry> ResourceTree::findFilesByKind(FileKind kind) const
{
    std::vector<FileEntry> result;
    std::set<std::string> seen;

    for (const FileEntry& f : m_imported_files)
    {
        if (f.kind == kind && seen.insert(toLower(normalizeRelPath(f.relative_path))).second)
            result.push_back(f);
    }
    for (const FileEntry& f : m_all_files)
    {
        if (f.kind == kind && seen.insert(toLower(normalizeRelPath(f.relative_path))).second)
            result.push_back(f);
    }
    return result;
}

bool ResourceTree::findFile(const std::string& relative_path, FileEntry& out_entry) const
{
    const std::string target_low = toLower(normalizeRelPath(relative_path));
    for (const FileEntry& f : m_imported_files)
    {
        if (toLower(normalizeRelPath(f.relative_path)) == target_low)
        {
            out_entry = f;
            return true;
        }
    }
    for (const FileEntry& f : m_all_files)
    {
        if (toLower(normalizeRelPath(f.relative_path)) == target_low)
        {
            out_entry = f;
            return true;
        }
    }
    return false;
}

bool ResourceTree::folderMatchesFilter(const FolderNode& folder, const std::string& filter_lower) const
{
    if (filter_lower.empty())
        return true;

    for (const FileEntry& f : folder.files)
    {
        if (toLower(f.relative_path).find(filter_lower) != std::string::npos)
            return true;
    }
    for (const FolderNode& sub : folder.folders)
    {
        if (folderMatchesFilter(sub, filter_lower))
            return true;
    }
    return false;
}

void ResourceTree::drawResourceBrowser(const std::set<std::string>& active_files,
                                       const char* filter_text,
                                       bool allow_add_rms,
                                       bool allow_add_ran,
                                       const ClickCallback& on_click,
                                       bool allow_apply_rsh) const
{
    std::set<std::string> active_lower;
    for (const std::string& s : active_files)
        active_lower.insert(toLower(normalizeRelPath(s)));

    const std::string filter_low = filter_text ? toLower(filter_text) : std::string();

    if (m_imported_files.empty() && m_all_files.empty())
    {
        ImGui::TextDisabled("No files found in: %s", m_root_dir.c_str());
        return;
    }

    if (!m_imported_files.empty())
    {
        drawFolderRecursive(
            m_imported_root, active_lower, filter_low, allow_add_rms, allow_add_ran, allow_apply_rsh, true, on_click);
    }

    if (!m_all_files.empty())
    {
        drawFolderRecursive(
            m_root, active_lower, filter_low, allow_add_rms, allow_add_ran, allow_apply_rsh, false, on_click);
    }
}

void ResourceTree::drawFolderRecursive(const FolderNode& folder,
                                       const std::set<std::string>& active_files_lower,
                                       const std::string& filter_lower,
                                       bool allow_add_rms,
                                       bool allow_add_ran,
                                       bool allow_apply_rsh,
                                       bool is_imported_root,
                                       const ClickCallback& on_click) const
{
    if (!folderMatchesFilter(folder, filter_lower))
        return;

    const ImGuiTreeNodeFlags dir_flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (is_imported_root)
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.88f, 1.0f, 1.0f));
    const std::string node_id = (is_imported_root ? "imp:" : "res:") + folder.relative_path + "/" + folder.name;
    const bool open = ImGui::TreeNodeEx(
        node_id.c_str(), dir_flags, is_imported_root ? "%s/ (in-session)" : "%s/", folder.name.c_str());
    if (is_imported_root)
        ImGui::PopStyleColor();
    if (!open)
        return;

    for (const FolderNode& sub : folder.folders)
        drawFolderRecursive(sub, active_files_lower, filter_lower, allow_add_rms, allow_add_ran, allow_apply_rsh, false, on_click);

    for (const FileEntry& f : folder.files)
    {
        if (!filter_lower.empty() && toLower(f.relative_path).find(filter_lower) == std::string::npos)
            continue;

        const bool is_active = active_files_lower.count(toLower(normalizeRelPath(f.relative_path))) > 0;
        const bool can_add = (allow_add_rms && f.kind == FileKind::Rms) ||
                             (allow_add_ran && f.kind == FileKind::Ran);
        const bool clickable = (f.kind == FileKind::Rms || f.kind == FileKind::Ran ||
                                (allow_apply_rsh && f.kind == FileKind::Rsh));

        const char* tag = nullptr;
        ImVec4 tag_col;
        badgeForKind(f.kind, tag, tag_col);

        ImGui::PushID(f.relative_path.c_str());

        if (can_add)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f, 1.0f));
            if (ImGui::SmallButton("+"))
            {
                if (on_click)
                    on_click(f, true);
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Add %s to canvas", f.name.c_str());
            ImGui::PopStyleVar();
            ImGui::SameLine(0.0f, 4.0f);
        }

        ImGui::TextColored(tag_col, "%s", tag);
        ImGui::SameLine(0.0f, 4.0f);

        const std::string size_str = formatBytes(f.byte_size);
        const std::string label = f.name + "##file";
        if (clickable)
        {
            if (ImGui::Selectable(label.c_str(), is_active, 0, ImVec2(0.0f, 0.0f)))
            {
                if (on_click)
                    on_click(f, false);
            }
        }
        else
        {
            ImGui::TextUnformatted(f.name.c_str());
        }

        if (ImGui::IsItemHovered())
        {
            ImGui::BeginTooltip();
            ImGui::Text("Path: %s", f.relative_path.c_str());
            ImGui::Text("Size: %s", size_str.c_str());
            if (f.is_imported)
            {
                ImGui::TextColored(ImVec4(0.45f, 0.88f, 1.0f, 1.0f),
                                   f.auto_imported ? "Auto-imported companion (in-session)" : "Imported (in-session)");
            }
            if (is_active)
                ImGui::TextColored(ImVec4(0.35f, 0.95f, 0.55f, 1.0f), "Included on canvas");
            if (clickable)
            {
                if (f.kind == FileKind::Rsh)
                    ImGui::TextDisabled("Click to apply shader");
                else
                    ImGui::TextDisabled("Click to load%s", can_add ? " (+ to add)" : "");
            }
            ImGui::EndTooltip();
        }

        if (f.auto_imported)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("[auto]");
        }

        if (is_active)
        {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.35f, 0.95f, 0.55f, 1.0f), "[ON]");
        }

        const float avail_x = ImGui::GetContentRegionAvail().x;
        const float size_w = ImGui::CalcTextSize(size_str.c_str()).x;
        if (avail_x > size_w + 10.0f)
        {
            ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - size_w);
            ImGui::TextDisabled("%s", size_str.c_str());
        }

        ImGui::PopID();
    }

    ImGui::TreePop();
}

} // namespace RoxViewer
