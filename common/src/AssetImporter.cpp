#include "rox_viewer/AssetImporter.h"

#include <RoxFormats/RoxAnim.h>
#include <RoxFormats/RoxMesh.h>
#include <RoxFormats/RoxTextParser.h>
#include <RoxLogger/RoxLogger.h>
#include <RoxResources/RoxResources.h>
#include <RoxScene/RoxAnimation.h>
#include <RoxScene/RoxMaterial.h>
#include <RoxScene/RoxShader.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <sstream>

namespace RoxViewer
{

namespace
{
    namespace fs = std::filesystem;

    constexpr size_t kMaxAutoImportedAnims = 64;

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

    bool isRegularFileExists(const fs::path& p)
    {
        std::error_code ec;
        return !p.empty() && fs::exists(p, ec) && fs::is_regular_file(p, ec);
    }

    bool isDirectoryExists(const fs::path& p)
    {
        std::error_code ec;
        return !p.empty() && fs::exists(p, ec) && fs::is_directory(p, ec);
    }

    bool readFileBytes(const fs::path& p, std::vector<unsigned char>& out_bytes)
    {
        out_bytes.clear();
        std::ifstream ifs(p, std::ios::binary | std::ios::ate);
        if (!ifs.is_open())
            return false;

        const std::streampos end_pos = ifs.tellg();
        if (end_pos < 0)
            return false;

        const size_t size = static_cast<size_t>(end_pos);
        out_bytes.resize(size);
        if (size == 0)
            return true;

        ifs.seekg(0, std::ios::beg);
        if (!ifs.good())
            return false;

        ifs.read(reinterpret_cast<char*>(out_bytes.data()), static_cast<std::streamsize>(size));
        return ifs.gcount() == static_cast<std::streamsize>(size);
    }

    std::string getVirtualDir(const std::string& vpath)
    {
        const size_t pos = vpath.rfind('/');
        if (pos == std::string::npos)
            return {};
        return vpath.substr(0, pos + 1);
    }

    std::string getBasename(const std::string& s)
    {
        std::string norm = ResourceTree::normalizeRelPath(s);
        const size_t pos = norm.rfind('/');
        if (pos == std::string::npos)
            return norm;
        return norm.substr(pos + 1);
    }

    bool findFileInDirCaseInsensitive(const fs::path& dir, const std::string& target_name, fs::path& out_path)
    {
        if (!isDirectoryExists(dir) || target_name.empty())
            return false;

        const fs::path direct = dir / utf8ToPath(target_name);
        if (isRegularFileExists(direct))
        {
            out_path = canonicalizePath(direct);
            return true;
        }

        const std::string target_low = toLowerAscii(target_name);
        std::error_code ec;
        for (const fs::directory_entry& ent : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec))
        {
            std::error_code ent_ec;
            if (!ent.is_regular_file(ent_ec))
                continue;
            const std::string name = pathToUtf8(ent.path().filename());
            if (toLowerAscii(name) == target_low)
            {
                out_path = canonicalizePath(ent.path());
                return true;
            }
        }
        return false;
    }

    bool resolveRelativeAsset(const std::string& ref_name,
                              const std::vector<fs::path>& search_dirs,
                              fs::path& out_path)
    {
        if (ref_name.empty())
            return false;

        const std::string norm_ref = ResourceTree::normalizeRelPath(ref_name);
        const fs::path ref_p = utf8ToPath(norm_ref);
        if (ref_p.is_absolute() && isRegularFileExists(ref_p))
        {
            out_path = canonicalizePath(ref_p);
            return true;
        }

        const std::string base = getBasename(norm_ref);
        for (const fs::path& dir : search_dirs)
        {
            if (!isDirectoryExists(dir))
                continue;
            const fs::path direct = dir / ref_p;
            if (isRegularFileExists(direct))
            {
                out_path = canonicalizePath(direct);
                return true;
            }
            if (norm_ref != base && findFileInDirCaseInsensitive(dir, base, out_path))
                return true;
            if (norm_ref == base && findFileInDirCaseInsensitive(dir, norm_ref, out_path))
                return true;
        }

        return false;
    }

    bool isStemMatch(const std::string& ran_stem_low, const std::string& rms_stem_low)
    {
        if (ran_stem_low.empty() || rms_stem_low.empty())
            return false;
        if (ran_stem_low == rms_stem_low)
            return true;
        if (ran_stem_low.size() > rms_stem_low.size() &&
            ran_stem_low.compare(0, rms_stem_low.size(), rms_stem_low) == 0)
        {
            const char sep = ran_stem_low[rms_stem_low.size()];
            return sep == '_' || sep == '-';
        }
        return false;
    }

    void appendUniqueString(std::vector<std::string>& vec, const std::string& val)
    {
        if (val.empty())
            return;
        if (std::find(vec.begin(), vec.end(), val) == vec.end())
            vec.push_back(val);
    }

    void recordImportedRef(ImportResult& res,
                           const std::string& vpath,
                           const fs::path& abs_path,
                           FileKind kind,
                           bool auto_imported,
                           bool reloaded)
    {
        const std::string abs_utf8 = pathToUtf8(abs_path);
        for (ImportedAssetRef& existing : res.all_imported)
        {
            if (existing.virtual_path == vpath)
            {
                existing.auto_imported = existing.auto_imported && auto_imported;
                existing.reloaded = existing.reloaded || reloaded;
                return;
            }
        }

        ImportedAssetRef ref;
        ref.virtual_path = vpath;
        ref.abs_path = abs_utf8;
        ref.kind = kind;
        ref.auto_imported = auto_imported;
        ref.reloaded = reloaded;
        res.all_imported.push_back(std::move(ref));
    }

    std::string registerShaderRecursive(ViewerResourceProvider& provider,
                                        const fs::path& abs_rsh,
                                        const std::string& preferred_vpath,
                                        bool auto_imported,
                                        ImportResult& res,
                                        std::set<std::string>& visited_abs)
    {
        const fs::path canon = canonicalizePath(abs_rsh);
        const std::string abs_utf8 = pathToUtf8(canon);
        const std::string visit_key = toLowerAscii(abs_utf8);

        bool already_existed = false;
        const std::string vpath = provider.registerFile(canon, preferred_vpath, auto_imported, &already_existed);
        recordImportedRef(res, vpath, canon, FileKind::Rsh, auto_imported, already_existed);
        appendUniqueString(res.imported_shaders, vpath);

        if (!visited_abs.insert(visit_key).second)
            return vpath;

        std::vector<unsigned char> bytes;
        if (!readFileBytes(canon, bytes) || bytes.empty())
            return vpath;

        RoxFormats::RTextParser parser;
        parser.loadFromData(reinterpret_cast<const char*>(bytes.data()), bytes.size());

        const fs::path shader_dir = canon.parent_path();
        const std::string vdir = getVirtualDir(vpath);
        for (int s = 0; s < parser.getSectionsCount(); ++s)
        {
            if (!parser.isSectionType(s, "include"))
                continue;
            const char* inc_name = parser.getSectionName(s);
            if (!inc_name || !inc_name[0])
                continue;

            fs::path inc_abs;
            if (resolveRelativeAsset(inc_name, { shader_dir }, inc_abs))
            {
                const std::string inc_rel = ResourceTree::normalizeRelPath(inc_name);
                const std::string inc_pref = vdir + inc_rel;
                registerShaderRecursive(provider, inc_abs, inc_pref, true, res, visited_abs);
            }
        }

        return vpath;
    }

    void parseMaterialTxtDependencies(ViewerResourceProvider& provider,
                                      const fs::path& abs_txt,
                                      const fs::path& fallback_dir,
                                      ImportResult& res,
                                      std::set<std::string>& visited_shaders,
                                      std::string& out_shader_vpath,
                                      std::vector<std::pair<std::string, std::string>>& out_textures)
    {
        std::vector<unsigned char> bytes;
        if (!readFileBytes(abs_txt, bytes) || bytes.empty())
            return;

        RoxFormats::RTextParser parser;
        parser.loadFromData(reinterpret_cast<const char*>(bytes.data()), bytes.size());

        const fs::path txt_dir = abs_txt.parent_path();
        std::vector<fs::path> search_dirs;
        search_dirs.push_back(txt_dir);
        if (!fallback_dir.empty() && fallback_dir != txt_dir)
            search_dirs.push_back(fallback_dir);

        for (int s = 0; s < parser.getSectionsCount(); ++s)
        {
            const char* stype = parser.getSectionType(s);
            if (!stype)
                continue;

            if (std::strcmp(stype, "@pass") == 0)
            {
                for (int sub = 0; sub < parser.getSubsectionsCount(s); ++sub)
                {
                    const char* subtype = parser.getSubsectionType(s, sub);
                    const char* subval = parser.getSubsectionValue(s, sub);
                    if (!subtype || !subval || !subval[0])
                        continue;

                    if (std::strcmp(subtype, "shader") == 0)
                    {
                        fs::path rsh_abs;
                        if (resolveRelativeAsset(subval, search_dirs, rsh_abs))
                        {
                            const std::string sh_vpath = registerShaderRecursive(
                                provider, rsh_abs, "", true, res, visited_shaders);
                            if (out_shader_vpath.empty())
                                out_shader_vpath = sh_vpath;
                        }
                    }
                }
            }
            else if (std::strcmp(stype, "@texture") == 0)
            {
                const char* sem = parser.getSectionName(s);
                const char* tex_file = parser.getSectionValue(s);
                if (!sem || !sem[0] || !tex_file || !tex_file[0])
                    continue;

                fs::path tex_abs;
                if (resolveRelativeAsset(tex_file, search_dirs, tex_abs))
                {
                    bool existed = false;
                    const std::string tex_vpath = provider.registerFile(tex_abs, "", true, &existed);
                    recordImportedRef(res, tex_vpath, tex_abs, FileKind::Texture, true, existed);
                    appendUniqueString(res.imported_textures, tex_vpath);
                    out_textures.emplace_back(sem, tex_vpath);
                }
            }
        }
    }

    bool extractRmsBonesAndMaterials(const fs::path& abs_path,
                                     std::set<std::string>& out_bones,
                                     std::vector<RoxFormats::RmsMaterialChunk::MaterialInfo>& out_materials)
    {
        out_bones.clear();
        out_materials.clear();

        std::vector<unsigned char> bytes;
        if (!readFileBytes(abs_path, bytes) || bytes.size() < 8)
            return false;
        if (std::memcmp(bytes.data(), "rox mesh", 8) != 0)
            return false;

        RoxFormats::Rms rms;
        if (!rms.readChunksInfo(bytes.data(), bytes.size()))
            return false;

        for (const RoxFormats::Rms::ChunkInfo& ci : rms.chunks)
        {
            if (ci.type == RoxFormats::Rms::skeleton)
            {
                RoxFormats::RmsSkeletonChunk skc;
                if (skc.read(ci.data, ci.size, static_cast<int>(rms.version)))
                {
                    for (const RoxFormats::RmsSkeletonChunk::Bone& b : skc.bones)
                    {
                        if (!b.name.empty())
                            out_bones.insert(b.name);
                    }
                }
            }
            else if (ci.type == RoxFormats::Rms::materials)
            {
                RoxFormats::RmsMaterialChunk matc;
                if (matc.read(ci.data, ci.size, static_cast<int>(rms.version)))
                {
                    for (auto& m : matc.materials)
                        out_materials.push_back(std::move(m));
                }
            }
        }

        return true;
    }

    bool extractRanBonesFromBytes(const void* data, size_t size, std::set<std::string>& out_bones)
    {
        out_bones.clear();
        if (!data || size < 8)
            return false;

        RoxFormats::RoxAnim ran;
        if (!ran.read(data, size))
            return false;

        for (const auto& c : ran.posVec3LinearCurves)
        {
            if (!c.boneName.empty())
                out_bones.insert(c.boneName);
        }
        for (const auto& c : ran.rotQuatLinearCurves)
        {
            if (!c.boneName.empty())
                out_bones.insert(c.boneName);
        }
        return true;
    }

    void importRmsImpl(ViewerResourceProvider& provider,
                       const fs::path& abs_rms,
                       bool auto_imported,
                       bool scan_sibling_anims,
                       ImportResult& res,
                       std::string& out_rms_vpath)
    {
        const fs::path canon = canonicalizePath(abs_rms);
        const fs::path rms_dir = canon.parent_path();
        const std::string rms_stem_low = toLowerAscii(pathToUtf8(canon.stem()));

        provider.mountSearchDir(rms_dir);

        bool rms_existed = false;
        out_rms_vpath = provider.registerFile(canon, "", auto_imported, &rms_existed);
        recordImportedRef(res, out_rms_vpath, canon, FileKind::Rms, auto_imported, rms_existed);
        if (!auto_imported)
            res.primary_reloaded = rms_existed;

        std::set<std::string> rms_bones;
        std::vector<RoxFormats::RmsMaterialChunk::MaterialInfo> materials;
        extractRmsBonesAndMaterials(canon, rms_bones, materials);

        std::set<std::string> visited_shaders;
        std::set<std::string> registered_txts_low;

        for (size_t i = 0; i < materials.size(); ++i)
        {
            const auto& mat = materials[i];
            ResolvedMaterialOverride ov;
            ov.material_index = static_cast<int>(i);

            for (const auto& sp : mat.strings)
            {
                if (sp.name == "rox_material" && !sp.value.empty())
                {
                    fs::path txt_abs;
                    if (resolveRelativeAsset(sp.value, { rms_dir }, txt_abs))
                    {
                        bool txt_existed = false;
                        const std::string txt_vpath = provider.registerFile(txt_abs, "", true, &txt_existed);
                        recordImportedRef(res, txt_vpath, txt_abs, FileKind::MaterialTxt, true, txt_existed);
                        appendUniqueString(res.imported_materials, txt_vpath);
                        registered_txts_low.insert(toLowerAscii(pathToUtf8(txt_abs)));

                        parseMaterialTxtDependencies(
                            provider, txt_abs, rms_dir, res, visited_shaders, ov.shader_vpath, ov.texture_vpaths);
                    }
                }
                else if (sp.name == "rox_shader" && !sp.value.empty())
                {
                    fs::path rsh_abs;
                    if (resolveRelativeAsset(sp.value, { rms_dir }, rsh_abs))
                    {
                        const std::string sh_vpath = registerShaderRecursive(
                            provider, rsh_abs, "", true, res, visited_shaders);
                        if (!sh_vpath.empty())
                            ov.shader_vpath = sh_vpath;
                    }
                }
            }

            for (const auto& ti : mat.textures)
            {
                if (ti.filename.empty())
                    continue;
                fs::path tex_abs;
                if (resolveRelativeAsset(ti.filename, { rms_dir }, tex_abs))
                {
                    bool tex_existed = false;
                    const std::string tex_vpath = provider.registerFile(tex_abs, "", true, &tex_existed);
                    recordImportedRef(res, tex_vpath, tex_abs, FileKind::Texture, true, tex_existed);
                    appendUniqueString(res.imported_textures, tex_vpath);
                    ov.texture_vpaths.emplace_back(ti.semantics, tex_vpath);
                }
            }

            if (!ov.shader_vpath.empty() || !ov.texture_vpaths.empty())
                res.material_overrides.push_back(std::move(ov));
        }

        // Sibling <stem>.rsh and <stem>.txt fallback
        const std::string rms_stem = pathToUtf8(canon.stem());
        fs::path sibling_rsh;
        if (findFileInDirCaseInsensitive(rms_dir, rms_stem + ".rsh", sibling_rsh))
        {
            const std::string fb_sh = registerShaderRecursive(
                provider, sibling_rsh, "", true, res, visited_shaders);
            if (!fb_sh.empty())
                res.fallback_shader_vpath = fb_sh;
        }

        fs::path sibling_txt;
        if (findFileInDirCaseInsensitive(rms_dir, rms_stem + ".txt", sibling_txt))
        {
            const std::string txt_key = toLowerAscii(pathToUtf8(sibling_txt));
            if (registered_txts_low.find(txt_key) == registered_txts_low.end())
            {
                bool txt_existed = false;
                const std::string txt_vpath = provider.registerFile(sibling_txt, "", true, &txt_existed);
                recordImportedRef(res, txt_vpath, sibling_txt, FileKind::MaterialTxt, true, txt_existed);
                appendUniqueString(res.imported_materials, txt_vpath);

                std::string txt_shader;
                std::vector<std::pair<std::string, std::string>> txt_textures;
                parseMaterialTxtDependencies(
                    provider, sibling_txt, rms_dir, res, visited_shaders, txt_shader, txt_textures);
                if (res.fallback_shader_vpath.empty() && !txt_shader.empty())
                    res.fallback_shader_vpath = txt_shader;
            }
        }

        if (!scan_sibling_anims)
            return;

        // Discover matching .ran clips in rms_dir and immediate anims/ or animations/ subdirectories
        std::vector<fs::path> anim_dirs;
        anim_dirs.push_back(rms_dir);
        std::error_code ec;
        for (const fs::directory_entry& ent : fs::directory_iterator(rms_dir, fs::directory_options::skip_permission_denied, ec))
        {
            std::error_code ent_ec;
            if (!ent.is_directory(ent_ec))
                continue;
            const std::string dname = toLowerAscii(pathToUtf8(ent.path().filename()));
            if (dname == "anims" || dname == "animations")
                anim_dirs.push_back(canonicalizePath(ent.path()));
        }

        size_t scanned_count = 0;
        for (const fs::path& dir : anim_dirs)
        {
            std::error_code dir_ec;
            for (const fs::directory_entry& ent : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, dir_ec))
            {
                if (scanned_count >= kMaxAutoImportedAnims)
                    break;
                std::error_code ent_ec;
                if (!ent.is_regular_file(ent_ec))
                    continue;
                if (toLowerAscii(pathToUtf8(ent.path().extension())) != ".ran")
                    continue;

                ++scanned_count;
                const fs::path ran_abs = canonicalizePath(ent.path());
                const std::string ran_stem_low = toLowerAscii(pathToUtf8(ran_abs.stem()));
                const bool stem_match = isStemMatch(ran_stem_low, rms_stem_low);

                std::set<std::string> anim_bones;
                AssetImporter::extractRanBones(ran_abs, anim_bones);
                const size_t matched = AssetImporter::countMatchedBones(anim_bones, rms_bones);

                const bool matches_rig =
                    (!rms_bones.empty() && matched > 0 &&
                     (stem_match || anim_bones.empty() || matched * 2 >= anim_bones.size())) ||
                    (rms_bones.empty() && stem_match);

                if (matches_rig)
                {
                    bool existed = false;
                    const std::string ran_vpath = provider.registerFile(ran_abs, "", true, &existed);
                    recordImportedRef(res, ran_vpath, ran_abs, FileKind::Ran, true, existed);
                    appendUniqueString(res.imported_anims, ran_vpath);
                }
            }
            if (scanned_count >= kMaxAutoImportedAnims)
                break;
        }

        std::sort(res.imported_anims.begin(), res.imported_anims.end(),
            [](const std::string& a, const std::string& b) {
                const std::string a_low = toLowerAscii(getBasename(a));
                const std::string b_low = toLowerAscii(getBasename(b));
                auto idleRank = [](const std::string& name) -> int {
                    if (name == "idle.ran")
                        return 0;
                    if (name.find("idle") != std::string::npos)
                        return 1;
                    return 2;
                };
                const int ra = idleRank(a_low);
                const int rb = idleRank(b_low);
                if (ra != rb)
                    return ra < rb;
                return a_low < b_low;
            });
    }

    void importRshImpl(ViewerResourceProvider& provider, const fs::path& abs_rsh, ImportResult& res)
    {
        const fs::path canon = canonicalizePath(abs_rsh);
        const fs::path rsh_dir = canon.parent_path();
        provider.mountSearchDir(rsh_dir);

        std::set<std::string> visited_shaders;
        bool existed_before = provider.isVirtualPath("imported/" + pathToUtf8(canon.filename()));
        (void)existed_before;

        // Register primary shader (auto_imported = false)
        const std::string vpath = registerShaderRecursive(provider, canon, "", false, res, visited_shaders);
        res.primary_virtual_path = vpath;
        for (const ImportedAssetRef& ref : res.all_imported)
        {
            if (ref.virtual_path == vpath)
            {
                res.primary_reloaded = ref.reloaded;
                break;
            }
        }

        // Check companion <stem>.txt referencing this shader
        const std::string stem = pathToUtf8(canon.stem());
        const std::string rsh_name_low = toLowerAscii(pathToUtf8(canon.filename()));
        fs::path sibling_txt;
        if (findFileInDirCaseInsensitive(rsh_dir, stem + ".txt", sibling_txt))
        {
            std::vector<unsigned char> bytes;
            if (readFileBytes(sibling_txt, bytes) && !bytes.empty())
            {
                RoxFormats::RTextParser parser;
                parser.loadFromData(reinterpret_cast<const char*>(bytes.data()), bytes.size());

                bool references_this_rsh = false;
                for (int s = 0; s < parser.getSectionsCount(); ++s)
                {
                    if (!parser.isSectionType(s, "@pass"))
                        continue;
                    for (int sub = 0; sub < parser.getSubsectionsCount(s); ++sub)
                    {
                        const char* subtype = parser.getSubsectionType(s, sub);
                        const char* subval = parser.getSubsectionValue(s, sub);
                        if (subtype && subval && std::strcmp(subtype, "shader") == 0)
                        {
                            if (toLowerAscii(getBasename(subval)) == rsh_name_low)
                                references_this_rsh = true;
                        }
                    }
                }

                if (references_this_rsh)
                {
                    bool txt_existed = false;
                    const std::string txt_vpath = provider.registerFile(sibling_txt, "", true, &txt_existed);
                    recordImportedRef(res, txt_vpath, sibling_txt, FileKind::MaterialTxt, true, txt_existed);
                    appendUniqueString(res.imported_materials, txt_vpath);

                    std::string dummy_sh;
                    std::vector<std::pair<std::string, std::string>> dummy_tex;
                    parseMaterialTxtDependencies(
                        provider, sibling_txt, rsh_dir, res, visited_shaders, dummy_sh, dummy_tex);
                }
            }
        }
    }

    void importRanImpl(ViewerResourceProvider& provider, const fs::path& abs_ran, ImportResult& res)
    {
        const fs::path canon = canonicalizePath(abs_ran);
        const fs::path ran_dir = canon.parent_path();
        const std::string ran_stem_low = toLowerAscii(pathToUtf8(canon.stem()));

        provider.mountSearchDir(ran_dir);

        bool ran_existed = false;
        const std::string ran_vpath = provider.registerFile(canon, "", false, &ran_existed);
        res.primary_virtual_path = ran_vpath;
        res.primary_reloaded = ran_existed;
        recordImportedRef(res, ran_vpath, canon, FileKind::Ran, false, ran_existed);
        appendUniqueString(res.imported_anims, ran_vpath);

        std::set<std::string> anim_bones;
        AssetImporter::extractRanBones(canon, anim_bones);

        std::vector<fs::path> candidate_dirs;
        candidate_dirs.push_back(ran_dir);
        const std::string parent_folder_name = toLowerAscii(pathToUtf8(ran_dir.filename()));
        if (parent_folder_name == "anims" || parent_folder_name == "animations")
        {
            const fs::path parent_dir = ran_dir.parent_path();
            if (isDirectoryExists(parent_dir))
                candidate_dirs.push_back(canonicalizePath(parent_dir));
        }

        fs::path best_rms;
        int best_score = -1;
        size_t best_matched_bones = 0;
        std::string best_name_low;

        for (size_t dir_idx = 0; dir_idx < candidate_dirs.size(); ++dir_idx)
        {
            const bool same_dir = (dir_idx == 0);
            std::error_code ec;
            for (const fs::directory_entry& ent : fs::directory_iterator(
                     candidate_dirs[dir_idx], fs::directory_options::skip_permission_denied, ec))
            {
                std::error_code ent_ec;
                if (!ent.is_regular_file(ent_ec))
                    continue;
                if (toLowerAscii(pathToUtf8(ent.path().extension())) != ".rms")
                    continue;

                const fs::path rms_abs = canonicalizePath(ent.path());
                const std::string rms_stem_low = toLowerAscii(pathToUtf8(rms_abs.stem()));
                const std::string rms_name_low = toLowerAscii(pathToUtf8(rms_abs.filename()));

                std::set<std::string> rms_bones;
                AssetImporter::extractRmsBones(rms_abs, rms_bones);

                const size_t matched = AssetImporter::countMatchedBones(anim_bones, rms_bones);
                const bool stem_match = isStemMatch(ran_stem_low, rms_stem_low);
                if (matched == 0 && !(anim_bones.empty() && stem_match))
                    continue;

                int score = static_cast<int>(matched) * 1000;
                if (stem_match)
                    score += 500;
                if (same_dir)
                    score += 100;
                if (!rms_bones.empty())
                    score += static_cast<int>((matched * 100) / rms_bones.size());

                if (score > best_score || (score == best_score && rms_name_low < best_name_low))
                {
                    best_score = score;
                    best_rms = rms_abs;
                    best_matched_bones = matched;
                    best_name_low = rms_name_low;
                }
            }
        }

        if (!best_rms.empty())
        {
            std::string rms_vpath;
            importRmsImpl(provider, best_rms, true, false, res, rms_vpath);
            res.paired_rms_virtual_path = rms_vpath;
            res.paired_rms_abs_path = pathToUtf8(best_rms);
            res.paired_rms_matched_bones = best_matched_bones;
        }
    }

    void ensureMaterialTextureBindings(RoxScene::RoxMaterial& mat, const RoxScene::RoxTexture& fallback_white)
    {
        const bool has_map_kd = mat.getTextureIdx("map_Kd") >= 0;
        const bool has_diffuse = mat.getTextureIdx("diffuse") >= 0;
        const char* sem = has_map_kd ? "map_Kd" : (has_diffuse ? "diffuse" : nullptr);
        if (sem)
        {
            const auto& tex = mat.getTexture(sem);
            const bool valid_tex = tex.isValid() && tex->getWidth() > 0;
            if (valid_tex)
            {
                if (mat.getParamIdx("use_tex") >= 0)
                    mat.setParam("use_tex", 1.0f, 0.0f, 0.0f, 0.0f);
            }
            else if (fallback_white.getWidth() > 0)
            {
                mat.setTexture(sem, fallback_white);
                if (mat.getParamIdx("use_tex") >= 0)
                    mat.setParam("use_tex", 0.0f, 0.0f, 0.0f, 0.0f);
            }
        }
        if (mat.getParamIdx("highlight") >= 0)
            mat.setParam("highlight", 0.0f, 0.0f, 0.0f, 0.0f);
    }
} // namespace

ImportResult AssetImporter::importFile(ViewerResourceProvider& provider, const std::string& file_path)
{
    ImportResult res;
    if (file_path.empty())
    {
        res.error = "Empty file path";
        return res;
    }

    const fs::path abs_path = canonicalizePath(utf8ToPath(file_path));
    if (!isRegularFileExists(abs_path))
    {
        res.error = "File not found: " + file_path;
        return res;
    }

    const std::string ext_low = toLowerAscii(pathToUtf8(abs_path.extension()));
    res.primary_abs_path = pathToUtf8(abs_path);
    res.primary_kind = ResourceTree::classifyExtension(ext_low);

    if (res.primary_kind == FileKind::Rms)
    {
        importRmsImpl(provider, abs_path, false, true, res, res.primary_virtual_path);
        res.ok = true;
    }
    else if (res.primary_kind == FileKind::Rsh)
    {
        importRshImpl(provider, abs_path, res);
        res.ok = true;
    }
    else if (res.primary_kind == FileKind::Ran)
    {
        importRanImpl(provider, abs_path, res);
        res.ok = true;
    }
    else
    {
        res.error = "Unsupported file type '" + ext_low + "' (expected .rms, .rsh, or .ran)";
        return res;
    }

    return res;
}

bool AssetImporter::extractRmsBones(const fs::path& abs_path, std::set<std::string>& out_bones)
{
    std::vector<RoxFormats::RmsMaterialChunk::MaterialInfo> unused_mats;
    return extractRmsBonesAndMaterials(abs_path, out_bones, unused_mats);
}

bool AssetImporter::extractRanBones(const fs::path& abs_path, std::set<std::string>& out_bones)
{
    out_bones.clear();
    std::vector<unsigned char> bytes;
    if (!readFileBytes(abs_path, bytes))
        return false;
    return extractRanBonesFromBytes(bytes.data(), bytes.size(), out_bones);
}

bool AssetImporter::extractRanBonesFromResource(const char* resource_name, std::set<std::string>& out_bones)
{
    out_bones.clear();
    if (!resource_name || !resource_name[0])
        return false;

    RoxMemory::RoxTmpBufferRef buf = RoxResources::readData(resource_name);
    if (!buf.getData() || buf.getSize() < 8)
    {
        buf.free();
        return false;
    }
    const bool ok = extractRanBonesFromBytes(buf.getData(), buf.getSize(), out_bones);
    buf.free();
    return ok;
}

size_t AssetImporter::countMatchedBones(const std::set<std::string>& anim_bones,
                                        const std::set<std::string>& skel_bones)
{
    size_t matched = 0;
    for (const std::string& b : anim_bones)
    {
        if (skel_bones.count(b) > 0)
            ++matched;
    }
    return matched;
}

size_t AssetImporter::countMatchedBones(const std::set<std::string>& anim_bones,
                                        const RoxScene::RoxMesh& mesh)
{
    size_t matched = 0;
    for (const std::string& b : anim_bones)
    {
        if (mesh.getBoneIdx(b.c_str()) >= 0)
            ++matched;
    }
    return matched;
}

void AssetImporter::reloadCachedResources(const ImportResult& res)
{
    // Reload textures/shaders/materials before meshes so dependents pick up refreshed resources
    for (const ImportedAssetRef& ref : res.all_imported)
    {
        if (!ref.reloaded)
            continue;
        if (ref.kind == FileKind::Texture)
            RoxScene::RoxTextureInternal::reloadResource(ref.virtual_path.c_str());
    }
    for (const ImportedAssetRef& ref : res.all_imported)
    {
        if (!ref.reloaded)
            continue;
        if (ref.kind == FileKind::Rsh)
            RoxScene::RoxShaderInternal::reloadResource(ref.virtual_path.c_str());
    }
    for (const ImportedAssetRef& ref : res.all_imported)
    {
        if (!ref.reloaded)
            continue;
        if (ref.kind == FileKind::MaterialTxt)
            RoxScene::RoxMaterialInternal::reloadResource(ref.virtual_path.c_str());
    }
    for (const ImportedAssetRef& ref : res.all_imported)
    {
        if (!ref.reloaded)
            continue;
        if (ref.kind == FileKind::Rms)
            RoxScene::RoxMeshInternal::reloadResource(ref.virtual_path.c_str());
        else if (ref.kind == FileKind::Ran)
            RoxScene::RoxAnimation::reloadResource(ref.virtual_path.c_str());
    }
}

bool AssetImporter::applyShaderToMesh(RoxScene::RoxMesh& mesh,
                                      const std::string& rsh_resource,
                                      int target_group,
                                      const RoxScene::RoxTexture& fallback_white,
                                      bool force_reload,
                                      std::string* out_error)
{
    if (rsh_resource.empty())
    {
        if (out_error)
            *out_error = "Empty shader resource path";
        return false;
    }

    const int group_count = mesh.getGroupsCount();
    if (group_count <= 0)
    {
        if (out_error)
            *out_error = "Mesh has no geometry groups";
        return false;
    }

    if (force_reload)
        RoxScene::RoxShaderInternal::reloadResource(rsh_resource.c_str());

    RoxScene::RoxShader sh;
    if (!sh.load(rsh_resource.c_str()))
    {
        if (out_error)
            *out_error = "Failed to load/compile shader '" + rsh_resource + "'";
        return false;
    }

    const int start_g = (target_group < 0) ? 0 : target_group;
    const int end_g = (target_group < 0) ? group_count : std::min(target_group + 1, group_count);
    if (start_g >= end_g)
    {
        if (out_error)
            *out_error = "Target material group index out of range";
        return false;
    }

    for (int g = start_g; g < end_g; ++g)
    {
        RoxScene::RoxMaterial& mat = mesh.modifyMaterial(g);
        mat.getDefaultPass().setShader(sh);
        mat.internal().skeletonChanged(&mesh.getSkeleton());
        ensureMaterialTextureBindings(mat, fallback_white);
    }

    return true;
}

void AssetImporter::applyImportedMaterialOverrides(RoxScene::RoxMesh& mesh,
                                                   const ImportResult& res,
                                                   const RoxScene::RoxTexture& fallback_white,
                                                   const ViewerResourceProvider& provider)
{
    const auto& shared = mesh.internal().getSharedData();
    if (!shared.isValid())
        return;

    const int group_count = mesh.getGroupsCount();
    for (int g = 0; g < group_count; ++g)
    {
        const unsigned int mat_idx = (g < static_cast<int>(shared->groups.size()))
            ? shared->groups[g].material_idx
            : static_cast<unsigned int>(g);

        const ResolvedMaterialOverride* matched_ov = nullptr;
        for (const ResolvedMaterialOverride& ov : res.material_overrides)
        {
            if (ov.material_index == static_cast<int>(mat_idx))
            {
                matched_ov = &ov;
                break;
            }
        }

        if (matched_ov)
        {
            RoxScene::RoxMaterial& mat = mesh.modifyMaterial(g);
            if (!matched_ov->shader_vpath.empty())
            {
                RoxScene::RoxShader sh;
                if (sh.load(matched_ov->shader_vpath.c_str()))
                {
                    mat.getDefaultPass().setShader(sh);
                    mat.internal().skeletonChanged(&mesh.getSkeleton());
                }
            }

            for (const auto& tex_pair : matched_ov->texture_vpaths)
            {
                if (tex_pair.first.empty() || tex_pair.second.empty())
                    continue;
                if (!provider.isVirtualPath(tex_pair.second))
                    continue;
                RoxScene::RoxTexture tex;
                if (tex.load(tex_pair.second.c_str()))
                    mat.setTexture(tex_pair.first.c_str(), tex);
            }

            ensureMaterialTextureBindings(mat, fallback_white);
        }

        // Apply sibling fallback shader if the group still has no valid shader
        if (!res.fallback_shader_vpath.empty())
        {
            const RoxScene::RoxMaterial& mat_ro = mesh.getMaterial(g);
            const int pass_idx = mat_ro.getPassIdx(RoxScene::RoxMaterial::default_pass);
            const bool has_shader = (pass_idx >= 0) &&
                mat_ro.getPass(pass_idx).getShader().internal().getSharedData().isValid();
            if (!has_shader)
            {
                RoxScene::RoxShader sh;
                if (sh.load(res.fallback_shader_vpath.c_str()))
                {
                    RoxScene::RoxMaterial& mat = mesh.modifyMaterial(g);
                    mat.getDefaultPass().setShader(sh);
                    mat.internal().skeletonChanged(&mesh.getSkeleton());
                    ensureMaterialTextureBindings(mat, fallback_white);
                }
            }
        }
    }
}

std::string AssetImporter::formatImportSummary(const ImportResult& res)
{
    if (!res.ok)
        return res.error.empty() ? "Import failed" : res.error;

    std::ostringstream os;
    os << "Imported " << getBasename(res.primary_virtual_path);
    if (res.primary_reloaded)
        os << " (reloaded)";

    std::vector<std::string> extras;
    if (!res.paired_rms_virtual_path.empty())
        extras.push_back("rig: " + getBasename(res.paired_rms_virtual_path));
    if (res.primary_kind == FileKind::Rsh)
    {
        if (res.imported_shaders.size() > 1)
            extras.push_back(std::to_string(res.imported_shaders.size() - 1) + " .rsh");
    }
    else if (!res.imported_shaders.empty())
    {
        extras.push_back(std::to_string(res.imported_shaders.size()) + " .rsh");
    }
    if (!res.imported_materials.empty())
        extras.push_back(std::to_string(res.imported_materials.size()) + " .txt");
    if (!res.imported_textures.empty())
        extras.push_back(std::to_string(res.imported_textures.size()) + " tex");
    if (res.primary_kind == FileKind::Rms && !res.imported_anims.empty())
        extras.push_back(std::to_string(res.imported_anims.size()) + " .ran");

    if (!extras.empty())
    {
        os << " [+ ";
        for (size_t i = 0; i < extras.size(); ++i)
        {
            if (i > 0)
                os << ", ";
            os << extras[i];
        }
        os << "]";
    }

    return os.str();
}

} // namespace RoxViewer
