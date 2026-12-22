#pragma once

#include "ResourceTree.h"

#include <RoxResources/RoxFileResourcesProvider.h>
#include <RoxResources/RoxResources.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace RoxViewer
{

struct ImportedFileEntry
{
    std::string virtual_path;
    std::string abs_path;
    std::string name;
    std::string extension_lower;
    uint64_t byte_size = 0;
    FileKind kind = FileKind::Other;
    bool auto_imported = false;
};

class ViewerResourceProvider : public RoxResources::IRoxResourcesProvider
{
public:
    class ScopedLoadDir
    {
    public:
        ScopedLoadDir(ViewerResourceProvider& provider, const std::filesystem::path& dir);
        ~ScopedLoadDir();

        ScopedLoadDir(const ScopedLoadDir&) = delete;
        ScopedLoadDir& operator=(const ScopedLoadDir&) = delete;

    private:
        ViewerResourceProvider& m_provider;
        bool m_pushed;
    };

    ViewerResourceProvider();
    ~ViewerResourceProvider() = default;

    void setBaseFolder(const std::string& folder);
    const std::string& getBaseFolder() const { return m_base_folder; }

    std::string registerFile(const std::filesystem::path& abs_path,
                             const std::string& preferred_virtual_path = "",
                             bool auto_imported = false,
                             bool* out_already_existed = nullptr);

    void mountSearchDir(const std::filesystem::path& dir);
    void clearImported();

    std::vector<ImportedFileEntry> getImportedEntries() const;
    bool isVirtualPath(const std::string& resource_name) const;
    std::string resolveAbsPath(const std::string& resource_name) const;
    bool hasInBaseFolder(const std::string& resource_name) const;

    // RoxResources::IRoxResourcesProvider overrides
    RoxResources::IRoxResourceData* access(const char* resource_name) override;
    bool has(const char* resource_name) override;
    int getResourcesCount() override;
    const char* getResourceName(int idx) override;
    void lock() override;

private:
    friend class ScopedLoadDir;

    void pushLoadDir(const std::filesystem::path& dir);
    void popLoadDir();

    bool resolveFilePathUnlocked(const std::string& norm_name, std::filesystem::path& out_path) const;
    bool isVirtualPathClaimedByOtherUnlocked(const std::string& norm_virtual, const std::string& abs_key) const;
    void updateNamesUnlocked();

    mutable RoxMemory::RoxMutexRw m_virtual_mutex;
    mutable RoxResources::RoxFileResourcesProvider m_base_provider;
    std::string m_base_folder;

    std::map<std::string, std::string> m_virtual_to_abs;
    std::map<std::string, std::string> m_virtual_lower_to_abs;
    std::map<std::string, std::string> m_abs_to_virtual;
    std::vector<ImportedFileEntry> m_imported_entries;

    std::vector<std::filesystem::path> m_search_dirs;
    std::vector<std::filesystem::path> m_active_load_dirs;

    bool m_names_dirty;
    std::vector<std::string> m_all_names;
};

} // namespace RoxViewer
