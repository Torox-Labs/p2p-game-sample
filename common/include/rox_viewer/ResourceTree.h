#pragma once

#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace RoxViewer
{

enum class FileKind
{
    Rms,
    Ran,
    Rsh,
    MaterialTxt,
    Texture,
    Other
};

struct FileEntry
{
    std::string name;
    std::string relative_path;
    std::string extension_lower;
    uint64_t byte_size = 0;
    FileKind kind = FileKind::Other;
    bool is_imported = false;
    bool auto_imported = false;
};

struct FolderNode
{
    std::string name;
    std::string relative_path;
    std::vector<FolderNode> folders;
    std::vector<FileEntry> files;
};

class ResourceTree
{
public:
    using ClickCallback = std::function<void(const FileEntry& entry, bool add_action)>;

    void scan(const std::string& root_dir);
    void setImportedFiles(const std::vector<FileEntry>& imported_files);
    const std::string& getRootDir() const { return m_root_dir; }
    const FolderNode& getRoot() const { return m_root; }
    const FolderNode& getImportedRoot() const { return m_imported_root; }
    const std::vector<FileEntry>& getAllFiles() const { return m_all_files; }
    const std::vector<FileEntry>& getImportedFiles() const { return m_imported_files; }

    std::vector<FileEntry> findFilesByKind(FileKind kind) const;
    bool findFile(const std::string& relative_path, FileEntry& out_entry) const;
    std::string resolveRelativePath(const std::string& parent_rel, const std::string& ref_rel) const;

    void drawResourceBrowser(const std::set<std::string>& active_files,
                             const char* filter_text,
                             bool allow_add_rms,
                             bool allow_add_ran,
                             const ClickCallback& on_click,
                             bool allow_apply_rsh = false) const;

    static std::string formatBytes(uint64_t bytes);
    static FileKind classifyExtension(const std::string& ext_lower);
    static std::string normalizeRelPath(const std::string& path);

private:
    void scanFolder(const std::string& abs_dir, const std::string& rel_prefix, FolderNode& out_node);
    void sortFolderRecursive(FolderNode& node);
    void drawFolderRecursive(const FolderNode& folder,
                             const std::set<std::string>& active_files,
                             const std::string& filter_lower,
                             bool allow_add_rms,
                             bool allow_add_ran,
                             bool allow_apply_rsh,
                             bool is_imported_root,
                             const ClickCallback& on_click) const;
    bool folderMatchesFilter(const FolderNode& folder, const std::string& filter_lower) const;

    std::string m_root_dir;
    FolderNode m_root;
    FolderNode m_imported_root;
    std::vector<FileEntry> m_all_files;
    std::vector<FileEntry> m_imported_files;
};

} // namespace RoxViewer
