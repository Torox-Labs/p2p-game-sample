#include "rox_viewer/ViewerResourceProvider.h"

#include <RoxLogger/RoxLogger.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <limits>
#include <set>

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
        std::string s = p.generic_u8string();
        return s;
    }

    fs::path utf8ToPath(const std::string& s)
    {
        return fs::u8path(s);
    }

    fs::path canonicalizePath(const fs::path& p)
    {
        std::error_code ec;
        fs::path out = fs::weakly_canonical(p, ec);
        if (ec || out.empty())
        {
            ec.clear();
            out = fs::absolute(p, ec);
            if (ec || out.empty())
                return p.lexically_normal();
        }
        return out;
    }

    std::string makeAbsKey(const fs::path& canonical_path)
    {
        std::string key = pathToUtf8(canonical_path);
#ifdef _WIN32
        key = toLowerAscii(std::move(key));
#endif
        return key;
    }

    std::string normalizeVirtualPath(const std::string& path)
    {
        std::string out = ResourceTree::normalizeRelPath(path);
        std::string collapsed;
        collapsed.reserve(out.size());
        char prev = 0;
        for (char ch : out)
        {
            if (prev == '/' && ch == '/')
                continue;
            collapsed.push_back(ch);
            prev = ch;
        }
        return collapsed;
    }

    std::string getBasename(const std::string& norm_path)
    {
        const size_t pos = norm_path.rfind('/');
        if (pos == std::string::npos)
            return norm_path;
        return norm_path.substr(pos + 1);
    }

    bool isRegularFileExists(const fs::path& p)
    {
        std::error_code ec;
        return !p.empty() && fs::exists(p, ec) && fs::is_regular_file(p, ec);
    }

    class DiskResourceData final : public RoxResources::IRoxResourceData
    {
    public:
        explicit DiskResourceData(const fs::path& path)
            : m_path(path), m_size(0)
        {
        }

        bool open()
        {
            m_stream.open(m_path, std::ios::binary | std::ios::ate);
            if (!m_stream.is_open())
                return false;

            const std::streampos end_pos = m_stream.tellg();
            if (end_pos < 0)
            {
                m_stream.close();
                return false;
            }
            m_size = static_cast<size_t>(end_pos);
            m_stream.seekg(0, std::ios::beg);
            return m_stream.good();
        }

        size_t getSize() override
        {
            return m_size;
        }

        bool readAll(void* data) override
        {
            if (m_size == 0)
                return true;
            if (!data || !m_stream.is_open())
                return false;

            m_stream.clear();
            m_stream.seekg(0, std::ios::beg);
            if (!m_stream.good())
                return false;

            m_stream.read(static_cast<char*>(data), static_cast<std::streamsize>(m_size));
            return m_stream.gcount() == static_cast<std::streamsize>(m_size);
        }

        bool readChunk(void* data, size_t size, size_t offset) override
        {
            if (!data || !m_stream.is_open())
                return false;
            if (!size || offset > m_size || size > m_size - offset ||
                offset > static_cast<size_t>((std::numeric_limits<std::streamoff>::max)()))
                return false;

            m_stream.clear();
            m_stream.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
            if (!m_stream.good())
                return false;

            m_stream.read(static_cast<char*>(data), static_cast<std::streamsize>(size));
            return m_stream.gcount() == static_cast<std::streamsize>(size);
        }

        void release() override
        {
            if (m_stream.is_open())
                m_stream.close();
            delete this;
        }

    private:
        fs::path m_path;
        std::ifstream m_stream;
        size_t m_size;
    };
} // namespace

ViewerResourceProvider::ScopedLoadDir::ScopedLoadDir(ViewerResourceProvider& provider, const fs::path& dir)
    : m_provider(provider), m_pushed(false)
{
    if (!dir.empty())
    {
        m_provider.pushLoadDir(dir);
        m_pushed = true;
    }
}

ViewerResourceProvider::ScopedLoadDir::~ScopedLoadDir()
{
    if (m_pushed)
        m_provider.popLoadDir();
}

ViewerResourceProvider::ViewerResourceProvider()
    : m_names_dirty(true)
{
}

void ViewerResourceProvider::setBaseFolder(const std::string& folder)
{
    RoxMemory::RoxLockGuardWrite lock(m_virtual_mutex);
    m_base_folder = folder;
    m_base_provider.setFolder(folder.c_str(), true, true);
    m_names_dirty = true;
}

bool ViewerResourceProvider::isVirtualPathClaimedByOtherUnlocked(const std::string& norm_virtual,
                                                                 const std::string& abs_key) const
{
    const std::string low = toLowerAscii(norm_virtual);
    const auto it = m_virtual_lower_to_abs.find(low);
    if (it == m_virtual_lower_to_abs.end())
        return false;
    return makeAbsKey(utf8ToPath(it->second)) != abs_key;
}

std::string ViewerResourceProvider::registerFile(const fs::path& abs_path,
                                                 const std::string& preferred_virtual_path,
                                                 bool auto_imported,
                                                 bool* out_already_existed)
{
    if (out_already_existed)
        *out_already_existed = false;

    const fs::path canon = canonicalizePath(abs_path);
    const std::string abs_utf8 = pathToUtf8(canon);
    const std::string abs_key = makeAbsKey(canon);

    std::error_code ec;
    const uint64_t byte_size = isRegularFileExists(canon) ? fs::file_size(canon, ec) : 0;

    RoxMemory::RoxLockGuardWrite lock(m_virtual_mutex);

    const auto existing_it = m_abs_to_virtual.find(abs_key);
    if (existing_it != m_abs_to_virtual.end())
    {
        if (out_already_existed)
            *out_already_existed = true;

        for (ImportedFileEntry& entry : m_imported_entries)
        {
            if (entry.virtual_path == existing_it->second)
            {
                entry.byte_size = byte_size;
                // Explicit import promotes an auto-imported entry
                entry.auto_imported = entry.auto_imported && auto_imported;
                break;
            }
        }
        return existing_it->second;
    }

    const std::string filename = pathToUtf8(canon.filename());
    std::string chosen_virtual;

    if (!preferred_virtual_path.empty())
    {
        std::string pref = normalizeVirtualPath(preferred_virtual_path);
        if (!pref.empty())
        {
            if (!isVirtualPathClaimedByOtherUnlocked(pref, abs_key))
                chosen_virtual = pref;
        }
    }

    if (chosen_virtual.empty())
    {
        const std::string cand = normalizeVirtualPath("imported/" + filename);
        if (!isVirtualPathClaimedByOtherUnlocked(cand, abs_key))
            chosen_virtual = cand;
    }

    if (chosen_virtual.empty())
    {
        const std::string parent_name = pathToUtf8(canon.parent_path().filename());
        if (!parent_name.empty())
        {
            const std::string cand = normalizeVirtualPath("imported/" + parent_name + "/" + filename);
            if (!isVirtualPathClaimedByOtherUnlocked(cand, abs_key))
                chosen_virtual = cand;
        }
    }

    if (chosen_virtual.empty())
    {
        const std::string base_stem = pathToUtf8(canon.stem());
        const std::string ext = pathToUtf8(canon.extension());
        const std::string parent_name = pathToUtf8(canon.parent_path().filename());
        const std::string dir_prefix = parent_name.empty() ? "imported/" : ("imported/" + parent_name + "/");
        for (int n = 2; n < 10000; ++n)
        {
            const std::string cand = normalizeVirtualPath(dir_prefix + base_stem + "_" + std::to_string(n) + ext);
            if (!isVirtualPathClaimedByOtherUnlocked(cand, abs_key))
            {
                chosen_virtual = cand;
                break;
            }
        }
    }

    if (chosen_virtual.empty())
        chosen_virtual = normalizeVirtualPath("imported/" + filename);

    m_virtual_to_abs[chosen_virtual] = abs_utf8;
    m_virtual_lower_to_abs[toLowerAscii(chosen_virtual)] = abs_utf8;
    m_abs_to_virtual[abs_key] = chosen_virtual;

    ImportedFileEntry entry;
    entry.virtual_path = chosen_virtual;
    entry.abs_path = abs_utf8;
    entry.name = filename;
    entry.extension_lower = toLowerAscii(pathToUtf8(canon.extension()));
    entry.byte_size = byte_size;
    entry.kind = ResourceTree::classifyExtension(entry.extension_lower);
    entry.auto_imported = auto_imported;
    m_imported_entries.push_back(std::move(entry));

    m_names_dirty = true;
    return chosen_virtual;
}

void ViewerResourceProvider::mountSearchDir(const fs::path& dir)
{
    if (dir.empty())
        return;

    const fs::path canon = canonicalizePath(dir);
    const std::string key = makeAbsKey(canon);

    RoxMemory::RoxLockGuardWrite lock(m_virtual_mutex);
    for (auto it = m_search_dirs.begin(); it != m_search_dirs.end(); ++it)
    {
        if (makeAbsKey(*it) == key)
        {
            m_search_dirs.erase(it);
            break;
        }
    }
    m_search_dirs.insert(m_search_dirs.begin(), canon);
}

void ViewerResourceProvider::pushLoadDir(const fs::path& dir)
{
    const fs::path canon = canonicalizePath(dir);
    RoxMemory::RoxLockGuardWrite lock(m_virtual_mutex);
    m_active_load_dirs.push_back(canon);
}

void ViewerResourceProvider::popLoadDir()
{
    RoxMemory::RoxLockGuardWrite lock(m_virtual_mutex);
    if (!m_active_load_dirs.empty())
        m_active_load_dirs.pop_back();
}

void ViewerResourceProvider::clearImported()
{
    RoxMemory::RoxLockGuardWrite lock(m_virtual_mutex);
    m_virtual_to_abs.clear();
    m_virtual_lower_to_abs.clear();
    m_abs_to_virtual.clear();
    m_imported_entries.clear();
    m_search_dirs.clear();
    m_active_load_dirs.clear();
    m_names_dirty = true;
}

std::vector<ImportedFileEntry> ViewerResourceProvider::getImportedEntries() const
{
    RoxMemory::RoxLockGuardRead lock(m_virtual_mutex);
    return m_imported_entries;
}

bool ViewerResourceProvider::isVirtualPath(const std::string& resource_name) const
{
    const std::string norm = normalizeVirtualPath(resource_name);
    if (norm.empty())
        return false;

    RoxMemory::RoxLockGuardRead lock(m_virtual_mutex);
    if (m_virtual_to_abs.find(norm) != m_virtual_to_abs.end())
        return true;
    return m_virtual_lower_to_abs.find(toLowerAscii(norm)) != m_virtual_lower_to_abs.end();
}

std::string ViewerResourceProvider::resolveAbsPath(const std::string& resource_name) const
{
    const std::string norm = normalizeVirtualPath(resource_name);
    if (norm.empty())
        return {};

    {
        RoxMemory::RoxLockGuardRead lock(m_virtual_mutex);
        fs::path resolved;
        if (resolveFilePathUnlocked(norm, resolved))
            return pathToUtf8(resolved);
    }

    if (!m_base_folder.empty() && m_base_provider.has(norm.c_str()))
    {
        const fs::path candidate = utf8ToPath(m_base_folder) / utf8ToPath(norm);
        if (isRegularFileExists(candidate))
            return pathToUtf8(canonicalizePath(candidate));
    }

    return {};
}

bool ViewerResourceProvider::hasInBaseFolder(const std::string& resource_name) const
{
    if (resource_name.empty())
        return false;
    const std::string norm = normalizeVirtualPath(resource_name);
    if (norm.empty())
        return false;

    RoxMemory::RoxLockGuardRead lock(m_virtual_mutex);
    return m_base_provider.has(norm.c_str());
}

bool ViewerResourceProvider::resolveFilePathUnlocked(const std::string& norm_name, fs::path& out_path) const
{
    if (norm_name.empty())
        return false;

    const auto exact_it = m_virtual_to_abs.find(norm_name);
    if (exact_it != m_virtual_to_abs.end())
    {
        const fs::path p = utf8ToPath(exact_it->second);
        if (isRegularFileExists(p))
        {
            out_path = p;
            return true;
        }
    }

    const auto low_it = m_virtual_lower_to_abs.find(toLowerAscii(norm_name));
    if (low_it != m_virtual_lower_to_abs.end())
    {
        const fs::path p = utf8ToPath(low_it->second);
        if (isRegularFileExists(p))
        {
            out_path = p;
            return true;
        }
    }

    const bool has_slash = norm_name.find('/') != std::string::npos;
    const std::string base = has_slash ? getBasename(norm_name) : norm_name;

    // 2. Active scoped load dirs (innermost first)
    for (auto it = m_active_load_dirs.rbegin(); it != m_active_load_dirs.rend(); ++it)
    {
        const fs::path direct = *it / utf8ToPath(norm_name);
        if (isRegularFileExists(direct))
        {
            out_path = direct;
            return true;
        }
        if (has_slash)
        {
            const fs::path flat = *it / utf8ToPath(base);
            if (isRegularFileExists(flat))
            {
                out_path = flat;
                return true;
            }
        }
    }

    // 3. Mounted search dirs (most recent first)
    for (const fs::path& dir : m_search_dirs)
    {
        const fs::path direct = dir / utf8ToPath(norm_name);
        if (isRegularFileExists(direct))
        {
            out_path = direct;
            return true;
        }
        if (has_slash)
        {
            const fs::path flat = dir / utf8ToPath(base);
            if (isRegularFileExists(flat))
            {
                out_path = flat;
                return true;
            }
        }
    }

    return false;
}

RoxResources::IRoxResourceData* ViewerResourceProvider::access(const char* resource_name)
{
    if (!resource_name || !resource_name[0])
        return nullptr;

    const std::string norm = normalizeVirtualPath(resource_name);
    fs::path resolved;
    bool found_virtual = false;

    {
        RoxMemory::RoxLockGuardRead lock(m_virtual_mutex);
        found_virtual = resolveFilePathUnlocked(norm, resolved);
    }

    if (found_virtual)
    {
        auto* data = new DiskResourceData(resolved);
        if (data->open())
            return data;
        RoxLogger::log() << "[ViewerVFS] ERROR: Failed to open '" << pathToUtf8(resolved) << "'\n";
        data->release();
        return nullptr;
    }

    return m_base_provider.access(norm.c_str());
}

bool ViewerResourceProvider::has(const char* resource_name)
{
    if (!resource_name || !resource_name[0])
        return false;

    const std::string norm = normalizeVirtualPath(resource_name);
    {
        RoxMemory::RoxLockGuardRead lock(m_virtual_mutex);
        fs::path resolved;
        if (resolveFilePathUnlocked(norm, resolved))
            return true;
    }

    return m_base_provider.has(norm.c_str());
}

void ViewerResourceProvider::updateNamesUnlocked()
{
    m_all_names.clear();
    std::set<std::string> seen;

    {
        RoxMemory::RoxLockGuardRead lock(m_virtual_mutex);
        for (const ImportedFileEntry& entry : m_imported_entries)
        {
            const std::string low = toLowerAscii(entry.virtual_path);
            if (seen.insert(low).second)
                m_all_names.push_back(entry.virtual_path);
        }
    }

    m_base_provider.lock();
    const int base_count = m_base_provider.getResourcesCount();
    for (int i = 0; i < base_count; ++i)
    {
        const char* name = m_base_provider.getResourceName(i);
        if (!name || !name[0])
            continue;
        const std::string norm = normalizeVirtualPath(name);
        const std::string low = toLowerAscii(norm);
        if (seen.insert(low).second)
            m_all_names.push_back(norm);
    }
    m_base_provider.unlock();

    m_names_dirty = false;
}

int ViewerResourceProvider::getResourcesCount()
{
    if (m_names_dirty)
        updateNamesUnlocked();
    return static_cast<int>(m_all_names.size());
}

const char* ViewerResourceProvider::getResourceName(int idx)
{
    if (idx < 0 || idx >= getResourcesCount())
        return nullptr;
    return m_all_names[idx].c_str();
}

void ViewerResourceProvider::lock()
{
    IRoxResourcesProvider::lock();
    if (m_names_dirty)
    {
        IRoxResourcesProvider::unlock();
        m_mutex.lockWrite();
        if (m_names_dirty)
            updateNamesUnlocked();
        m_mutex.unlockWrite();
        lock();
    }
}

} // namespace RoxViewer
