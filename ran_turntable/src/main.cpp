#include <rox_viewer/GizmoHelper.h>
#include <rox_viewer/ViewerAppBase.h>

#include <RoxFormats/RoxAnim.h>
#include <RoxFormats/RoxMesh.h>
#include <RoxFormats/RoxTextParser.h>
#include <RoxLogger/RoxLogger.h>
#include <RoxMath/RoxConstants.h>
#include <RoxRender/RoxRender.h>
#include <RoxResources/RoxResources.h>
#include <RoxScene/RoxAnimation.h>
#include <RoxScene/RoxCamera.h>
#include <RoxScene/RoxMaterial.h>
#include <RoxScene/RoxMesh.h>
#include <RoxScene/RoxShader.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <imgui.h>
#include <set>
#include <string>
#include <vector>

namespace
{
    struct RanCurveSummary
    {
        std::string bone_name;
        size_t keyframe_count = 0;
        bool matched_skeleton = false;
    };

    struct RanFileSummary
    {
        bool valid = false;
        unsigned int version = 0;
        unsigned int duration_ms = 0;
        size_t file_bytes = 0;
        size_t total_keyframes = 0;
        std::vector<RanCurveSummary> pos_curves;
        std::vector<RanCurveSummary> rot_curves;
        std::vector<RanCurveSummary> float_curves;
        std::set<std::string> animated_bones;
        size_t matched_bones = 0;
        size_t unmatched_bones = 0;
    };

    RanFileSummary parseRanSummary(const char* resource_name, const RoxScene::RoxMesh& mesh)
    {
        RanFileSummary info;
        RoxMemory::RoxTmpBufferRef buf = RoxResources::readData(resource_name);
        if (!buf.getData() || buf.getSize() < 8)
        {
            buf.free();
            return info;
        }

        info.file_bytes = buf.getSize();
        RoxFormats::RoxAnim ran;
        if (!ran.read(buf.getData(), buf.getSize()))
        {
            buf.free();
            return info;
        }
        buf.free();

        info.valid = true;
        info.version = ran.version;

        unsigned int max_t = 0;
        for (const auto& c : ran.posVec3LinearCurves)
        {
            RanCurveSummary cs;
            cs.bone_name = c.boneName;
            cs.keyframe_count = c.frames.size();
            cs.matched_skeleton = (mesh.getBoneIdx(c.boneName.c_str()) >= 0);
            info.total_keyframes += cs.keyframe_count;
            info.animated_bones.insert(c.boneName);
            for (const auto& f : c.frames)
                max_t = std::max(max_t, f.time);
            info.pos_curves.push_back(std::move(cs));
        }

        for (const auto& c : ran.rotQuatLinearCurves)
        {
            RanCurveSummary cs;
            cs.bone_name = c.boneName;
            cs.keyframe_count = c.frames.size();
            cs.matched_skeleton = (mesh.getBoneIdx(c.boneName.c_str()) >= 0);
            info.total_keyframes += cs.keyframe_count;
            info.animated_bones.insert(c.boneName);
            for (const auto& f : c.frames)
                max_t = std::max(max_t, f.time);
            info.rot_curves.push_back(std::move(cs));
        }

        for (const auto& c : ran.floatLinearCurves)
        {
            RanCurveSummary cs;
            cs.bone_name = c.boneName;
            cs.keyframe_count = c.frames.size();
            cs.matched_skeleton = (mesh.getBoneIdx(c.boneName.c_str()) >= 0);
            info.total_keyframes += cs.keyframe_count;
            for (const auto& f : c.frames)
                max_t = std::max(max_t, f.time);
            info.float_curves.push_back(std::move(cs));
        }

        info.duration_ms = max_t;
        for (const std::string& bname : info.animated_bones)
        {
            if (mesh.getBoneIdx(bname.c_str()) >= 0)
                ++info.matched_bones;
            else
                ++info.unmatched_bones;
        }

        return info;
    }

    struct MatRefInfo
    {
        std::string shader_file;
        bool is_material_txt = false;
        std::vector<std::pair<std::string, std::string>> textures;
    };

    struct ParsedMaterialRefs
    {
        std::vector<MatRefInfo> materials;
        std::vector<int> group_mat_indices;
    };

    ParsedMaterialRefs parseRmsMaterialRefs(const char* resource_name)
    {
        ParsedMaterialRefs out;
        RoxMemory::RoxTmpBufferRef buf = RoxResources::readData(resource_name);
        if (!buf.getData() || buf.getSize() < 8)
        {
            buf.free();
            return out;
        }

        RoxFormats::Rms rms;
        if (rms.readChunksInfo(buf.getData(), buf.getSize()))
        {
            for (const RoxFormats::Rms::ChunkInfo& ci : rms.chunks)
            {
                if (ci.type == RoxFormats::Rms::mesh_data)
                {
                    RoxFormats::RmsMeshChunk mc;
                    if (mc.readHeader(ci.data, ci.size, static_cast<int>(rms.version)) && !mc.lods.empty())
                    {
                        out.group_mat_indices.clear();
                        out.group_mat_indices.reserve(mc.lods[0].groups.size());
                        for (const RoxFormats::RmsMeshChunk::Group& g : mc.lods[0].groups)
                            out.group_mat_indices.push_back(static_cast<int>(g.material_idx));
                    }
                    continue;
                }
                if (ci.type != RoxFormats::Rms::materials)
                    continue;
                RoxFormats::RmsMaterialChunk matc;
                if (!matc.read(ci.data, ci.size, static_cast<int>(rms.version)))
                    continue;
                for (const RoxFormats::RmsMaterialChunk::MaterialInfo& m : matc.materials)
                {
                    MatRefInfo mr;
                    for (const RoxFormats::RmsMaterialChunk::StringParam& sp : m.strings)
                    {
                        if (sp.name == "rox_shader")
                        {
                            mr.shader_file = sp.value;
                            mr.is_material_txt = false;
                        }
                        else if (sp.name == "rox_material")
                        {
                            mr.shader_file = sp.value;
                            mr.is_material_txt = true;
                        }
                    }
                    for (const RoxFormats::RmsMaterialChunk::TextureInfo& ti : m.textures)
                        mr.textures.emplace_back(ti.semantics, ti.filename);
                    out.materials.push_back(std::move(mr));
                }
            }
        }
        buf.free();
        return out;
    }

    std::string parseMaterialTxtShaderFile(const std::string& mat_txt_rel)
    {
        std::string shader_ref;
        RoxMemory::RoxTmpBufferRef buf = RoxResources::readData(mat_txt_rel.c_str());
        if (!buf.getData() || !buf.getSize())
        {
            buf.free();
            return shader_ref;
        }
        RoxFormats::RTextParser parser;
        parser.loadFromData(static_cast<const char*>(buf.getData()), buf.getSize());
        buf.free();

        for (int s = 0; s < parser.getSectionsCount(); ++s)
        {
            if (std::strcmp(parser.getSectionType(s), "@pass") != 0)
                continue;
            const char* val = parser.getSubsectionValue(s, "shader");
            if (val && val[0])
            {
                shader_ref = val;
                break;
            }
        }
        return shader_ref;
    }

    std::string describePassShader(const RoxScene::RoxMaterial& mat,
                                   const std::string& expected_file,
                                   bool& out_valid)
    {
        out_valid = false;
        const int pass_idx = mat.getPassIdx(RoxScene::RoxMaterial::default_pass);
        if (pass_idx >= 0)
        {
            const RoxScene::RoxShader& sh = mat.getPass(pass_idx).getShader();
            if (sh.internal().getSharedData().isValid())
            {
                out_valid = true;
                const char* sname = sh.getName();
                if (sname && sname[0])
                    return sname;
                return expected_file.empty() ? "<built-in>" : expected_file;
            }
        }
        return expected_file.empty() ? "<none>" : expected_file;
    }

    bool endsWithInsensitive(const std::string& str, const std::string& suffix)
    {
        if (str.size() < suffix.size())
            return false;
        const size_t off = str.size() - suffix.size();
        for (size_t i = 0; i < suffix.size(); ++i)
        {
            const char a = (str[off + i] >= 'A' && str[off + i] <= 'Z') ? char(str[off + i] + 32) : str[off + i];
            const char b = (suffix[i] >= 'A' && suffix[i] <= 'Z') ? char(suffix[i] + 32) : suffix[i];
            if (a != b)
                return false;
        }
        return true;
    }
} // namespace

class RanTurntableApp : public RoxViewer::ViewerAppBase
{
public:
    explicit RanTurntableApp(const RoxViewer::ViewerLaunchConfig& cfg)
        : RoxViewer::ViewerAppBase(cfg, "Rox Engine - RAN Animation Turntable (FHD)", "RAN Turntable"),
          m_user_scale(1.0f, 1.0f, 1.0f),
          m_has_mesh(false),
          m_has_anim(false),
          m_anim_playing(true),
          m_anim_loop(true),
          m_anim_speed(1.0f),
          m_anim_weight(1.0f),
          m_anim_time_ms(0),
          m_anim_duration_ms(0),
          m_show_skeleton(true),
          m_skeleton_xray(true),
          m_selected_bone(-1),
          m_selected_group(-1),
          m_gizmo_target(GizmoTarget::Model),
          m_bone_additive(true),
          m_bone_override_pos(0.0f, 0.0f, 0.0f),
          m_bone_override_euler_deg(0.0f, 0.0f, 0.0f),
          m_has_last_mesh_import(false)
    {
        std::memset(m_filter, 0, sizeof(m_filter));
    }

private:
    enum class GizmoTarget
    {
        Model,
        SelectedBone
    };

    int getMatIdxForGroup(int group_idx) const
    {
        if (group_idx >= 0 && group_idx < static_cast<int>(m_group_mat_indices.size()))
            return m_group_mat_indices[group_idx];
        return group_idx;
    }

    std::string getExpectedShaderFileForGroup(int group_idx) const
    {
        const int mat_idx = getMatIdxForGroup(group_idx);
        if (mat_idx >= 0 && mat_idx < static_cast<int>(m_mat_refs.size()))
            return m_mat_refs[mat_idx].shader_file;
        return std::string();
    }

    void collectActiveFiles(std::set<std::string>& out) const
    {
        if (!m_has_mesh)
            return;
        out.insert(m_mesh_name);
        for (const std::string& sh : m_applied_shaders)
        {
            if (!sh.empty())
                out.insert(sh);
        }
        for (const MatRefInfo& mr : m_mat_refs)
        {
            if (!mr.shader_file.empty())
            {
                const std::string resolved_ref = resourceTree().resolveRelativePath(m_mesh_name, mr.shader_file);
                out.insert(resolved_ref);
                RoxViewer::FileEntry entry;
                const bool is_txt = mr.is_material_txt ||
                    (resourceTree().findFile(resolved_ref, entry) && entry.kind == RoxViewer::FileKind::MaterialTxt);
                if (is_txt)
                {
                    const std::string nested_sh = parseMaterialTxtShaderFile(resolved_ref);
                    if (!nested_sh.empty())
                        out.insert(resourceTree().resolveRelativePath(resolved_ref, nested_sh));
                }
            }
            for (const auto& tex : mr.textures)
            {
                if (!tex.second.empty())
                    out.insert(resourceTree().resolveRelativePath(m_mesh_name, tex.second));
            }
        }
    }

    void refreshAvailableClips()
    {
        m_available_clips = resourceTree().findFilesByKind(RoxViewer::FileKind::Ran);
    }

    void refreshAppliedShaders()
    {
        const int gcount = m_has_mesh ? m_mesh.getGroupsCount() : 0;
        m_applied_shaders.assign(std::max(0, gcount), std::string());
        for (int g = 0; g < gcount; ++g)
        {
            const RoxScene::RoxMaterial& mat = m_mesh.getMaterial(g);
            const int pidx = mat.getPassIdx(RoxScene::RoxMaterial::default_pass);
            if (pidx >= 0)
            {
                const RoxScene::RoxShader& sh = mat.getPass(pidx).getShader();
                if (sh.internal().getSharedData().isValid())
                {
                    const char* sname = sh.getName();
                    if (sname && sname[0])
                        m_applied_shaders[g] = sname;
                }
            }
        }
    }

    std::filesystem::path resolveSourceDirForResource(const std::string& resource_name,
                                                      const RoxViewer::ImportResult* import_res) const
    {
        if (import_res)
        {
            if (import_res->primary_kind == RoxViewer::FileKind::Rms && !import_res->primary_abs_path.empty())
                return std::filesystem::u8path(import_res->primary_abs_path).parent_path();
            if (!import_res->paired_rms_abs_path.empty())
                return std::filesystem::u8path(import_res->paired_rms_abs_path).parent_path();
        }
        const std::string abs_str = resourceProvider().resolveAbsPath(resource_name);
        if (!abs_str.empty())
            return std::filesystem::u8path(abs_str).parent_path();
        return {};
    }
    void prepareMeshMaterials(RoxScene::RoxMesh& mesh)
    {
        for (int i = 0; i < mesh.getGroupsCount(); ++i)
        {
            const RoxScene::RoxMaterial& mat_ro = mesh.getMaterial(i);
            std::vector<std::pair<std::string, bool>> tex_status;
            const int tex_count = mat_ro.getTexturesCount();
            tex_status.reserve(tex_count);
            for (int t = 0; t < tex_count; ++t)
            {
                const char* sem_c = mat_ro.getTextureSemantics(t);
                if (!sem_c || !sem_c[0])
                    continue;
                const auto& tex = mat_ro.getTexture(t);
                const bool valid = tex.isValid() && tex->getWidth() > 0;
                tex_status.emplace_back(sem_c, valid);
            }

            RoxScene::RoxMaterial& mat = mesh.modifyMaterial(i);
            for (const auto& kv : tex_status)
            {
                const std::string& sem = kv.first;
                const bool valid_tex = kv.second;
                if (sem == "map_Kd" || sem == "diffuse")
                {
                    if (valid_tex)
                    {
                        if (mat.getParamIdx("use_tex") >= 0)
                            mat.setParam("use_tex", 1.0f, 0.0f, 0.0f, 0.0f);
                    }
                    else
                    {
                        mat.setTexture(sem.c_str(), whiteTexture());
                        if (mat.getParamIdx("use_tex") >= 0)
                            mat.setParam("use_tex", 0.0f, 0.0f, 0.0f, 0.0f);
                    }
                }
                else if (!valid_tex)
                {
                    if (sem == "bump" || sem == "map_Bump")
                        mat.setTexture(sem.c_str(), flatNormalTexture());
                    else if (sem == "emissive" || sem == "map_Ke" || sem == "metallic" || sem == "map_Pm")
                        mat.setTexture(sem.c_str(), blackTexture());
                    else if (sem == "alpha" || sem == "map_d" || sem == "roughness" ||
                             sem == "map_Ns" || sem == "specular" || sem == "map_Ks")
                        mat.setTexture(sem.c_str(), whiteTexture());
                }
            }
            if (mat.getParamIdx("highlight") >= 0)
                mat.setParam("highlight", 0.0f, 0.0f, 0.0f, 0.0f);
        }
    }

    void applyModelTransform()
    {
        if (!m_has_mesh)
            return;

        const RoxMath::Quaternion spin_q(
            RoxMath::AngleDeg(0.0f),
            RoxMath::AngleDeg(getTurntableAngleDeg()),
            RoxMath::AngleDeg(0.0f));
        m_mesh.setPos(spin_q.rotate(m_user_pos));
        m_mesh.setRot(spin_q * m_user_rot);
        m_mesh.setScale(m_user_scale);
    }

    void syncAnimParams()
    {
        if (!m_has_anim)
            return;
        m_anim.setLoop(m_anim_loop);
        m_anim.setSpeed(m_anim_speed);
        m_anim.setWeight(m_anim_weight);
    }

    bool loadMeshFile(const std::string& resource_name, const RoxViewer::ImportResult* import_res = nullptr)
    {
        if (resource_name.empty())
            return false;

        m_mesh.unload();
        m_has_mesh = false;
        m_mat_refs.clear();
        m_group_mat_indices.clear();
        m_selected_bone = -1;
        m_selected_group = -1;
        m_bone_override_pos = RoxMath::Vector3::zero();
        m_bone_override_euler_deg = RoxMath::Vector3::zero();
        m_applied_shaders.clear();

        const std::filesystem::path load_dir = resolveSourceDirForResource(resource_name, import_res);
        bool loaded_ok = false;
        {
            RoxViewer::ViewerResourceProvider::ScopedLoadDir scoped_dir(resourceProvider(), load_dir);
            loaded_ok = m_mesh.load(resource_name.c_str());
        }
        if (!loaded_ok)
        {
            RoxLogger::log() << "[RAN] ERROR: Failed to load rig mesh '" << resource_name << "'\n";
            showStatusToast("Failed to load mesh: " + resource_name, true);
            return false;
        }

        m_mesh_name = resource_name;
        m_has_mesh = true;
        if (import_res)
        {
            RoxViewer::ViewerResourceProvider::ScopedLoadDir scoped_dir(resourceProvider(), load_dir);
            RoxViewer::AssetImporter::applyImportedMaterialOverrides(
                m_mesh, *import_res, whiteTexture(), resourceProvider());
            m_last_mesh_import = *import_res;
            m_has_last_mesh_import = true;
        }
        else if (!resourceProvider().isVirtualPath(resource_name))
        {
            m_has_last_mesh_import = false;
        }

        ParsedMaterialRefs parsed_refs = parseRmsMaterialRefs(resource_name.c_str());
        m_mat_refs = std::move(parsed_refs.materials);
        m_group_mat_indices = std::move(parsed_refs.group_mat_indices);
        prepareMeshMaterials(m_mesh);
        refreshAppliedShaders();
        applyModelTransform();

        if (m_mesh.getBonesCount() > 0)
            m_selected_bone = std::min(2, m_mesh.getBonesCount() - 1);

        // Re-bind current animation onto the newly loaded skeleton
        if (m_has_anim)
        {
            syncAnimParams();
            m_mesh.setAnim(m_anim, 0, false);
            m_mesh.setAnimTime(m_anim_time_ms, 0);
            m_mesh.update(0);
            m_ran_summary = parseRanSummary(m_anim_name.c_str(), m_mesh);
        }

        RoxLogger::log() << "[RAN] Loaded mesh '" << m_mesh_name
                         << "' (groups=" << m_mesh.getGroupsCount()
                         << ", bones=" << m_mesh.getBonesCount() << ")\n";
        return true;
    }

    bool applyShaderToActiveMesh(const std::string& rsh_resource, bool all_groups, bool force_reload)
    {
        if (!m_has_mesh)
        {
            showStatusToast("Load a .rms mesh before applying a shader", true);
            return false;
        }

        const int target_group = all_groups ? -1 : m_selected_group;
        std::string err;
        const bool ok = RoxViewer::AssetImporter::applyShaderToMesh(
            m_mesh, rsh_resource, target_group, whiteTexture(), force_reload, &err);
        if (!ok)
        {
            RoxLogger::log() << "[RAN] ERROR: Shader apply failed (" << rsh_resource << "): " << err << "\n";
            showStatusToast("Shader error (" + rsh_resource + "): " + err, true, 6.0f);
            return false;
        }

        prepareMeshMaterials(m_mesh);
        refreshAppliedShaders();
        m_mesh.update(0);

        const std::string scope = (target_group < 0)
            ? "all groups"
            : ("group #" + std::to_string(target_group));
        RoxLogger::log() << "[RAN] Applied shader '" << rsh_resource << "' to " << scope
                         << " of '" << m_mesh_name << "'\n";
        showStatusToast("Applied shader " + rsh_resource + " (" + scope + ")", false, 4.0f);
        return true;
    }

    bool applyMaterialTxtToActiveMesh(const std::string& txt_resource, bool all_groups)
    {
        if (!m_has_mesh || m_mesh.getGroupsCount() <= 0)
        {
            showStatusToast("Load a .rms mesh before applying a material", true);
            return false;
        }

        RoxScene::RoxMaterial loaded_mat;
        if (!loaded_mat.load(txt_resource.c_str()))
        {
            RoxLogger::log() << "[RAN] ERROR: Failed to load material '" << txt_resource << "'\n";
            showStatusToast("Material error (" + txt_resource + "): failed to load", true, 6.0f);
            return false;
        }

        const int group_count = m_mesh.getGroupsCount();
        const int target_group = all_groups ? -1 : m_selected_group;
        std::vector<int> targets;
        if (target_group >= 0 && target_group < group_count)
            targets.push_back(target_group);
        else
        {
            for (int g = 0; g < group_count; ++g)
                targets.push_back(g);
        }

        const char* preserve_params[] = { "Kd", "Ks", "Ns", "Ke", "Pbr" };
        for (int g : targets)
        {
            const RoxScene::RoxMaterial& old_mat = m_mesh.getMaterial(g);
            RoxScene::RoxMaterial new_mat = loaded_mat;
            if (old_mat.getName() && old_mat.getName()[0])
                new_mat.setName(old_mat.getName());
            for (int t = 0; t < old_mat.getTexturesCount(); ++t)
            {
                const char* sem = old_mat.getTextureSemantics(t);
                const auto& tex = old_mat.getTexture(t);
                if (sem && sem[0] && tex.isValid() && tex->getWidth() > 0)
                    new_mat.setTexture(sem, tex);
            }
            for (const char* pname : preserve_params)
            {
                const int pidx = old_mat.getParamIdx(pname);
                if (pidx >= 0 && old_mat.getParam(pidx).isValid() && new_mat.getParamIdx(pname) >= 0)
                    new_mat.setParam(pname, old_mat.getParam(pidx).get());
            }

            m_mesh.setMaterial(g, new_mat);
            m_mesh.modifyMaterial(g).internal().skeletonChanged(&m_mesh.getSkeleton());

            const int mat_idx = getMatIdxForGroup(g);
            if (mat_idx >= 0)
            {
                if (mat_idx >= static_cast<int>(m_mat_refs.size()))
                    m_mat_refs.resize(static_cast<size_t>(mat_idx) + 1);
                m_mat_refs[mat_idx].shader_file = txt_resource;
                m_mat_refs[mat_idx].is_material_txt = true;
            }
        }

        prepareMeshMaterials(m_mesh);
        refreshAppliedShaders();
        m_mesh.update(0);

        const std::string scope = (target_group < 0)
            ? "all groups"
            : ("group #" + std::to_string(target_group));
        RoxLogger::log() << "[RAN] Applied material '" << txt_resource << "' to " << scope
                         << " of '" << m_mesh_name << "'\n";
        showStatusToast("Applied material " + txt_resource + " (" + scope + ")", false, 4.0f);
        return true;
    }

    bool loadAnimFile(const std::string& resource_name)
    {
        if (resource_name.empty())
            return false;

        RoxScene::RoxAnimation next_anim;
        if (!next_anim.load(resource_name.c_str()))
        {
            RoxLogger::log() << "[RAN] ERROR: Failed to load animation '" << resource_name << "'\n";
            showStatusToast("Failed to load animation: " + resource_name, true);
            return false;
        }

        m_anim.unload();
        m_anim = next_anim;
        m_anim_name = resource_name;
        m_has_anim = true;
        m_anim_duration_ms = m_anim.getDuration();
        m_anim_time_ms = 0;
        syncAnimParams();

        if (m_has_mesh)
        {
            m_mesh.setAnim(m_anim, 0, false);
            m_mesh.setAnimTime(0, 0);
            m_mesh.update(0);
            m_ran_summary = parseRanSummary(m_anim_name.c_str(), m_mesh);
        }

        RoxLogger::log() << "[RAN] Loaded animation '" << m_anim_name
                         << "' (duration=" << m_anim_duration_ms << " ms, matched="
                         << m_ran_summary.matched_bones << "/" << m_ran_summary.animated_bones.size()
                         << " bones, keyframes=" << m_ran_summary.total_keyframes << ")\n";
        return true;
    }

    void resetBoneOverrides()
    {
        if (!m_has_mesh)
            return;

        // Reload mesh cleanly to clear internal m_bone_controls map while preserving playback time
        const unsigned int saved_time = m_anim_time_ms;
        const int saved_bone = m_selected_bone;
        const std::string saved_name = m_mesh_name;
        const RoxViewer::ImportResult saved_import = m_last_mesh_import;
        const bool saved_has_import = m_has_last_mesh_import;
        if (loadMeshFile(saved_name, saved_has_import ? &saved_import : nullptr))
        {
            m_anim_time_ms = saved_time;
            m_selected_bone = (saved_bone >= 0 && saved_bone < m_mesh.getBonesCount()) ? saved_bone : -1;
            if (m_has_anim)
            {
                m_mesh.setAnimTime(saved_time, 0);
                m_mesh.update(0);
            }
        }
        m_bone_override_pos = RoxMath::Vector3::zero();
        m_bone_override_euler_deg = RoxMath::Vector3::zero();
    }

    void applyManualBoneOverride()
    {
        if (!m_has_mesh || m_selected_bone < 0 || m_selected_bone >= m_mesh.getBonesCount())
            return;

        const RoxMath::Quaternion q(
            RoxMath::AngleDeg(m_bone_override_euler_deg.x),
            RoxMath::AngleDeg(m_bone_override_euler_deg.y),
            RoxMath::AngleDeg(m_bone_override_euler_deg.z));
        m_mesh.setBonePos(m_selected_bone, m_bone_override_pos, m_bone_additive);
        m_mesh.setBoneRot(m_selected_bone, q, m_bone_additive);
        m_mesh.update(0);
    }

    void onViewerResourcesRescanned() override
    {
        refreshAvailableClips();
    }

    void onViewerAssetsImported(const RoxViewer::ImportResult& res, bool /*add_mode*/) override
    {
        refreshAvailableClips();
        if (res.primary_kind == RoxViewer::FileKind::Rms)
        {
            if (loadMeshFile(res.primary_virtual_path, &res))
            {
                if (!res.imported_anims.empty())
                    loadAnimFile(res.imported_anims.front());
                onViewerFrameSelection();
            }
        }
        else if (res.primary_kind == RoxViewer::FileKind::Rsh)
        {
            applyShaderToActiveMesh(res.primary_virtual_path, m_selected_group < 0, res.primary_reloaded);
        }
        else if (res.primary_kind == RoxViewer::FileKind::Ran)
        {
            std::set<std::string> anim_bones;
            RoxViewer::AssetImporter::extractRanBones(std::filesystem::u8path(res.primary_abs_path), anim_bones);
            const size_t current_matches = m_has_mesh
                ? RoxViewer::AssetImporter::countMatchedBones(anim_bones, m_mesh)
                : 0;

            if (!res.paired_rms_virtual_path.empty() &&
                (!m_has_mesh || res.paired_rms_matched_bones > current_matches))
            {
                if (loadMeshFile(res.paired_rms_virtual_path, &res))
                    onViewerFrameSelection();
            }
            loadAnimFile(res.primary_virtual_path);
        }
    }

    void onViewerInit() override
    {
        camera().setDefaults(RoxMath::Vector3(0.0f, 1.05f, 0.0f), 0.55f, 0.24f, 4.4f);
        setTurntableSpinning(true);
        setTurntableSpeedDeg(18.0f);

        refreshAvailableClips();

        std::vector<std::string> req_rms;
        std::vector<std::string> req_rsh;
        std::vector<std::string> req_ran;
        for (const std::string& arg : getLaunchConfig().positional_args)
        {
            if (endsWithInsensitive(arg, ".rms"))
                req_rms.push_back(arg);
            else if (endsWithInsensitive(arg, ".rsh"))
                req_rsh.push_back(arg);
            else if (endsWithInsensitive(arg, ".ran"))
                req_ran.push_back(arg);
        }

        if (!req_rms.empty())
        {
            const std::string& rms_arg = req_rms.back();
            if (isExternalDiskFile(rms_arg))
                importExternalPath(rms_arg, false);
            else
                loadMeshFile(rms_arg);
        }

        // If no explicit .rms was given, import/load .ran first so paired external .rms auto-loads
        for (const std::string& ran_arg : req_ran)
        {
            if (isExternalDiskFile(ran_arg))
                importExternalPath(ran_arg, false);
            else
                loadAnimFile(ran_arg);
        }

        if (!m_has_mesh)
        {
            if (!loadMeshFile("demo_bot.rms"))
            {
                const auto rms_files = resourceTree().findFilesByKind(RoxViewer::FileKind::Rms);
                if (!rms_files.empty())
                    loadMeshFile(rms_files.front().relative_path);
            }
        }

        for (const std::string& rsh_arg : req_rsh)
        {
            if (isExternalDiskFile(rsh_arg))
                importExternalPath(rsh_arg, false);
            else
                applyShaderToActiveMesh(rsh_arg, true, false);
        }

        const bool static_cli_mesh = !req_rms.empty() && m_has_mesh && m_mesh.getBonesCount() == 0;
        if (!m_has_anim && !static_cli_mesh)
        {
            if (!loadAnimFile("demo_bot_idle.ran"))
            {
                refreshAvailableClips();
                if (!m_available_clips.empty())
                    loadAnimFile(m_available_clips.front().relative_path);
            }
        }

        onViewerFrameSelection();
    }

    void onViewerFree() override
    {
        m_mesh.unload();
        m_anim.unload();
        m_has_mesh = false;
        m_has_anim = false;
    }

    void onViewerUpdate(unsigned int dt_ms) override
    {
        applyModelTransform();
        if (!m_has_mesh)
            return;

        if (m_has_anim && m_anim_playing)
        {
            m_mesh.update(dt_ms);
            m_anim_time_ms = m_mesh.getAnimTime(0);
        }
        else if (m_has_anim)
        {
            m_mesh.setAnimTime(m_anim_time_ms, 0);
            m_mesh.update(0);
        }
    }

    void drawSkeletonOverlay()
    {
        if (!m_has_mesh || !m_show_skeleton || m_mesh.getBonesCount() <= 0)
            return;

        const RoxRender::RoxSkeleton& sk = m_mesh.getSkeleton();
        const RoxScene::RoxTransform& tr = m_mesh.internal().getTransform();

        debugDraw().clear();
        const RoxMath::Vector4 bone_col(0.28f, 0.90f, 1.00f, 1.0f);
        const RoxMath::Vector4 sel_col(1.00f, 0.72f, 0.14f, 1.0f);
        const RoxMath::Vector4 joint_col(0.95f, 0.98f, 1.00f, 1.0f);

        for (int i = 0; i < sk.getBonesCount(); ++i)
        {
            const RoxMath::Vector3 wp = tr.transformVec(sk.getBonePos(i));
            const bool is_sel = (i == m_selected_bone);
            const float hs = is_sel ? 0.055f : 0.030f;
            const RoxMath::Vector4& jc = is_sel ? sel_col : joint_col;

            debugDraw().addLine(wp - RoxMath::Vector3(hs, 0, 0), wp + RoxMath::Vector3(hs, 0, 0), jc);
            debugDraw().addLine(wp - RoxMath::Vector3(0, hs, 0), wp + RoxMath::Vector3(0, hs, 0), jc);
            debugDraw().addLine(wp - RoxMath::Vector3(0, 0, hs), wp + RoxMath::Vector3(0, 0, hs), jc);

            const int parent = sk.getBoneParentIdx(i);
            if (parent >= 0 && parent < sk.getBonesCount())
            {
                const RoxMath::Vector3 pp = tr.transformVec(sk.getBonePos(parent));
                debugDraw().addLine(pp, wp, is_sel ? sel_col : bone_col);
            }
        }

        RoxRender::State st;
        st.depth_test = !m_skeleton_xray;
        st.depth_comparison = RoxRender::DepthTest::NOT_GREATER;
        st.zwrite = !m_skeleton_xray;
        st.blend = false;
        st.cull_face = false;
        RoxRender::setState(st);
        RoxRender::setModelViewMatrix(RoxScene::getCamera().getViewMatrix());
        debugDraw().draw();
    }

    void onViewerRender3D() override
    {
        if (!m_has_mesh)
            return;

        m_mesh.draw();

        if (isAabbVisible() && m_mesh.hasAabb())
        {
            debugDraw().clear();
            debugDraw().addAabb(m_mesh.getAabb(), RoxMath::Vector4(1.0f, 0.85f, 0.16f, 1.0f));
            RoxRender::State st;
            st.depth_test = true;
            st.depth_comparison = RoxRender::DepthTest::NOT_GREATER;
            st.zwrite = true;
            st.blend = false;
            st.cull_face = false;
            RoxRender::setState(st);
            RoxRender::setModelViewMatrix(RoxScene::getCamera().getViewMatrix());
            debugDraw().draw();
        }

        drawSkeletonOverlay();
    }

    void onViewerViewportGizmo(const ImVec2& vp_pos, const ImVec2& vp_size) override
    {
        if (!m_has_mesh)
            return;

        if (m_gizmo_target == GizmoTarget::Model)
        {
            const RoxMath::Quaternion spin_q(
                RoxMath::AngleDeg(0.0f),
                RoxMath::AngleDeg(getTurntableAngleDeg()),
                RoxMath::AngleDeg(0.0f));
            RoxMath::Vector3 wpos = spin_q.rotate(m_user_pos);
            RoxMath::Quaternion wrot = spin_q * m_user_rot;
            RoxMath::Vector3 wscale = m_user_scale;

            if (RoxViewer::GizmoHelper::manipulateTransform(
                    RoxScene::getCamera(),
                    vp_pos,
                    vp_size,
                    getGizmoOp(),
                    getGizmoSpace(),
                    isGizmoSnapEnabled(),
                    getGizmoSnapValue(),
                    wpos,
                    wrot,
                    wscale))
            {
                m_user_pos = spin_q.rotateInv(wpos);
                m_user_rot = RoxMath::Quaternion::invert(spin_q) * wrot;
                m_user_rot.normalize();
                m_user_scale = RoxMath::Vector3(
                    std::max(wscale.x, 0.05f),
                    std::max(wscale.y, 0.05f),
                    std::max(wscale.z, 0.05f));
                applyModelTransform();
            }
            return;
        }

        if (m_selected_bone < 0 || m_selected_bone >= m_mesh.getBonesCount())
            return;

        const RoxScene::RoxTransform& tr = m_mesh.internal().getTransform();
        const RoxRender::RoxSkeleton& sk = m_mesh.getSkeleton();
        RoxMath::Vector3 bone_world_pos = tr.transformVec(sk.getBonePos(m_selected_bone));
        RoxMath::Quaternion bone_world_rot = tr.transformQuat(sk.getBoneRot(m_selected_bone));
        RoxMath::Vector3 bone_scale(1.0f, 1.0f, 1.0f);

        const RoxViewer::GizmoOp op = (getGizmoOp() == RoxViewer::GizmoOp::Scale)
            ? RoxViewer::GizmoOp::Rotate
            : getGizmoOp();

        if (RoxViewer::GizmoHelper::manipulateTransform(
                RoxScene::getCamera(),
                vp_pos,
                vp_size,
                op,
                getGizmoSpace(),
                isGizmoSnapEnabled(),
                getGizmoSnapValue(),
                bone_world_pos,
                bone_world_rot,
                bone_scale))
        {
            const int parent_idx = sk.getBoneParentIdx(m_selected_bone);
            const RoxMath::Vector3 new_local_model_pos = tr.inverseTransform(bone_world_pos);
            const RoxMath::Quaternion new_local_model_rot = tr.inverseTransform(bone_world_rot);

            if (parent_idx >= 0 && parent_idx < sk.getBonesCount())
            {
                const RoxMath::Vector3 parent_pos = sk.getBonePos(parent_idx);
                const RoxMath::Quaternion parent_rot = sk.getBoneRot(parent_idx);
                const RoxMath::Quaternion inv_parent = RoxMath::Quaternion::invert(parent_rot);

                const RoxMath::Vector3 rest_offset = sk.getBoneOriginalPos(m_selected_bone) - sk.getBoneOriginalPos(parent_idx);
                const RoxMath::Vector3 rel_pos = inv_parent.rotate(new_local_model_pos - parent_pos) - rest_offset;
                const RoxMath::Quaternion rel_rot = inv_parent * new_local_model_rot;

                m_mesh.setBonePos(m_selected_bone, rel_pos, false);
                m_mesh.setBoneRot(m_selected_bone, rel_rot, false);
            }
            else
            {
                const RoxMath::Vector3 rel_pos = new_local_model_pos - sk.getBoneOriginalPos(m_selected_bone);
                m_mesh.setBonePos(m_selected_bone, rel_pos, false);
                m_mesh.setBoneRot(m_selected_bone, new_local_model_rot, false);
            }
            m_mesh.update(0);
        }
    }

    float onViewerViewportBottomHeight() const override
    {
        return 70.0f;
    }

    void onViewerViewportBottomBar() override
    {
        ImGui::BeginChild("AnimTimelineBar", ImVec2(0.0f, 58.0f), false);

        if (ImGui::Button(m_anim_playing ? "Pause##anim" : "Play##anim", ImVec2(64.0f, 0.0f)))
            m_anim_playing = !m_anim_playing;

        ImGui::SameLine();
        if (ImGui::Button("Stop"))
        {
            m_anim_playing = false;
            m_anim_time_ms = 0;
            if (m_has_mesh && m_has_anim)
            {
                m_mesh.setAnimTime(0, 0);
                m_mesh.update(0);
            }
        }

        ImGui::SameLine();
        if (ImGui::Button("< -16ms"))
        {
            m_anim_playing = false;
            m_anim_time_ms = (m_anim_time_ms > 16u) ? (m_anim_time_ms - 16u) : 0u;
            if (m_has_mesh && m_has_anim)
            {
                m_mesh.setAnimTime(m_anim_time_ms, 0);
                m_mesh.update(0);
            }
        }

        ImGui::SameLine();
        if (ImGui::Button("+16ms >"))
        {
            m_anim_playing = false;
            if (m_anim_duration_ms > 0)
                m_anim_time_ms = std::min(m_anim_duration_ms, m_anim_time_ms + 16u);
            if (m_has_mesh && m_has_anim)
            {
                m_mesh.setAnimTime(m_anim_time_ms, 0);
                m_mesh.update(0);
            }
        }

        ImGui::SameLine();
        if (ImGui::Checkbox("Loop", &m_anim_loop))
            syncAnimParams();

        ImGui::SameLine();
        ImGui::SetNextItemWidth(90.0f);
        if (ImGui::DragFloat("Speed", &m_anim_speed, 0.02f, -2.0f, 3.0f, "%.2fx"))
            syncAnimParams();

        ImGui::SameLine();
        ImGui::SetNextItemWidth(85.0f);
        if (ImGui::SliderFloat("Weight", &m_anim_weight, 0.0f, 1.0f, "%.2f"))
            syncAnimParams();

        ImGui::SameLine();
        ImGui::SetNextItemWidth(190.0f);
        if (ImGui::BeginCombo("##clip_combo", m_anim_name.empty() ? "No .ran" : m_anim_name.c_str()))
        {
            for (const auto& f : m_available_clips)
            {
                const bool sel = (f.relative_path == m_anim_name);
                if (ImGui::Selectable(f.relative_path.c_str(), sel))
                    loadAnimFile(f.relative_path);
            }
            ImGui::EndCombo();
        }

        // Scrubber slider row
        int t_int = static_cast<int>(m_anim_time_ms);
        const int dur_int = static_cast<int>(std::max(1u, m_anim_duration_ms));
        ImGui::SetNextItemWidth(-120.0f);
        if (ImGui::SliderInt("##timeline_scrub", &t_int, 0, dur_int, "%d ms"))
        {
            m_anim_playing = false;
            m_anim_time_ms = static_cast<unsigned int>(std::max(0, t_int));
            if (m_has_mesh && m_has_anim)
            {
                m_mesh.setAnimTime(m_anim_time_ms, 0);
                m_mesh.update(0);
            }
        }
        ImGui::SameLine();
        ImGui::Text("%u / %u ms", m_anim_time_ms, m_anim_duration_ms);

        ImGui::EndChild();
    }

    void onViewerDrawViewportToolbarExtras() override
    {
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::Checkbox("Skel", &m_show_skeleton);
        ImGui::SameLine();
        ImGui::Checkbox("X-Ray", &m_skeleton_xray);
        ImGui::SameLine();
        if (ImGui::SmallButton(m_gizmo_target == GizmoTarget::Model ? "Gizmo:Model" : "Gizmo:Bone"))
        {
            m_gizmo_target = (m_gizmo_target == GizmoTarget::Model)
                ? GizmoTarget::SelectedBone
                : GizmoTarget::Model;
        }
    }

    void onViewerTogglePlayback() override
    {
        m_anim_playing = !m_anim_playing;
    }

    void onViewerFrameSelection() override
    {
        if (m_has_mesh && m_mesh.hasAabb())
        {
            camera().frameAabb(m_mesh.getAabb());
            return;
        }
        camera().reset();
    }

    void onViewerPick(const RoxMath::Ray& ray) override
    {
        if (!m_has_mesh)
            return;

        RoxScene::RaycastHit hit;
        if (m_mesh.raycast(ray, hit, true))
        {
            // Find closest bone to hit point for quick interactive picking
            const RoxScene::RoxTransform& tr = m_mesh.internal().getTransform();
            const RoxRender::RoxSkeleton& sk = m_mesh.getSkeleton();
            float best_d2 = 1.0e9f;
            int best_b = -1;
            for (int i = 0; i < sk.getBonesCount(); ++i)
            {
                const RoxMath::Vector3 bp = tr.transformVec(sk.getBonePos(i));
                const float d2 = (bp - hit.point).lengthSq();
                if (d2 < best_d2)
                {
                    best_d2 = d2;
                    best_b = i;
                }
            }
            if (best_b >= 0)
                m_selected_bone = best_b;
        }
    }

    void onViewerDrawDebugPanel() override
    {
        if (ImGui::CollapsingHeader("Animation & Skeleton Internals", ImGuiTreeNodeFlags_DefaultOpen))
        {
            ImGui::Text("Mesh: %s (%d bones)", m_mesh_name.c_str(), m_mesh.getBonesCount());
            ImGui::Text("Animation: %s", m_anim_name.c_str());

            if (m_ran_summary.valid)
            {
                ImGui::Text("RAN v%u | %s | Duration: %u ms",
                            m_ran_summary.version,
                            RoxViewer::ResourceTree::formatBytes(m_ran_summary.file_bytes).c_str(),
                            m_ran_summary.duration_ms);
                ImGui::Text("Curves: %zu pos | %zu rot | %zu float (%zu keys)",
                            m_ran_summary.pos_curves.size(),
                            m_ran_summary.rot_curves.size(),
                            m_ran_summary.float_curves.size(),
                            m_ran_summary.total_keyframes);
                ImGui::Text("Bone Mapping: %zu matched / %zu unmatched",
                            m_ran_summary.matched_bones,
                            m_ran_summary.unmatched_bones);
            }

            const float norm_phase = (m_anim_duration_ms > 0)
                ? (static_cast<float>(m_anim_time_ms) / static_cast<float>(m_anim_duration_ms))
                : 0.0f;
            ImGui::Text("Playback: %s | t=%u ms (%.1f%%) | finished=%s",
                        m_anim_playing ? "PLAYING" : "PAUSED",
                        m_anim_time_ms,
                        norm_phase * 100.0f,
                        (m_has_mesh && m_mesh.isAnimFinished(0)) ? "true" : "false");

            ImGui::Separator();
            if (ImGui::Button("Reset Model Transform"))
            {
                m_user_pos = RoxMath::Vector3::zero();
                m_user_rot = RoxMath::Quaternion();
                m_user_scale = RoxMath::Vector3(1.0f, 1.0f, 1.0f);
                applyModelTransform();
            }
            ImGui::SameLine();
            if (ImGui::Button("Reset Bone Overrides"))
                deferMainContextAction([this]() { resetBoneOverrides(); });
            ImGui::SameLine();
            if (ImGui::Button("Reset Shaders"))
                deferMainContextAction([this]() { resetBoneOverrides(); });

            if (!m_applied_shaders.empty() && ImGui::TreeNode("Active Shaders"))
            {
                for (size_t g = 0; g < m_applied_shaders.size(); ++g)
                {
                    ImGui::BulletText("Group #%zu: %s", g,
                                      m_applied_shaders[g].empty() ? "(none)" : m_applied_shaders[g].c_str());
                }
                ImGui::TreePop();
            }

            if (m_has_mesh && m_selected_bone >= 0 && m_selected_bone < m_mesh.getBonesCount())
            {
                const RoxRender::RoxSkeleton& sk = m_mesh.getSkeleton();
                const int p_idx = sk.getBoneParentIdx(m_selected_bone);
                const char* bname = sk.getBoneName(m_selected_bone);
                const char* pname = (p_idx >= 0) ? sk.getBoneName(p_idx) : "<root>";

                ImGui::Separator();
                ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.22f, 1.0f),
                                   "Selected Bone #%d: %s (parent: %s)",
                                   m_selected_bone,
                                   bname ? bname : "",
                                   pname ? pname : "");

                const RoxMath::Vector3 orig_p = sk.getBoneOriginalPos(m_selected_bone);
                const RoxMath::Vector3 anim_lp = sk.getBoneLocalPos(m_selected_bone);
                const RoxMath::Vector3 world_p = m_mesh.getBonePos(m_selected_bone, false, false);
                const RoxMath::Quaternion local_r = sk.getBoneLocalRot(m_selected_bone);

                ImGui::Text("Rest Pos:   (%.3f, %.3f, %.3f)", orig_p.x, orig_p.y, orig_p.z);
                ImGui::Text("Anim Local: (%.3f, %.3f, %.3f)", anim_lp.x, anim_lp.y, anim_lp.z);
                ImGui::Text("World Pos:  (%.3f, %.3f, %.3f)", world_p.x, world_p.y, world_p.z);
                ImGui::Text("Local Rot:  (%.3f, %.3f, %.3f, %.3f)",
                            local_r.v.x, local_r.v.y, local_r.v.z, local_r.w);

                ImGui::Checkbox("Additive Override", &m_bone_additive);
                bool changed = false;
                changed |= ImGui::DragFloat3("Bone Pos Delta", &m_bone_override_pos.x, 0.01f);
                changed |= ImGui::DragFloat3("Bone Rot Deg", &m_bone_override_euler_deg.x, 0.5f, -180.0f, 180.0f);
                if (changed)
                    applyManualBoneOverride();
            }
        }
    }

    void drawBoneNodeRecursive(const RoxRender::RoxSkeleton& sk, int bone_idx)
    {
        const char* bname = sk.getBoneName(bone_idx);
        const bool is_animated = bname && (m_ran_summary.animated_bones.count(bname) > 0);
        const bool is_selected = (bone_idx == m_selected_bone);

        bool has_children = false;
        for (int c = 0; c < sk.getBonesCount(); ++c)
        {
            if (sk.getBoneParentIdx(c) == bone_idx)
            {
                has_children = true;
                break;
            }
        }

        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
        if (!has_children)
            flags |= ImGuiTreeNodeFlags_Leaf;
        if (is_selected)
            flags |= ImGuiTreeNodeFlags_Selected;

        ImGui::PushID(bone_idx);
        const bool open = ImGui::TreeNodeEx(
            "bone", flags, "[%d] %s%s", bone_idx, bname ? bname : "bone", is_animated ? "  [ANIM]" : "");
        if (ImGui::IsItemClicked())
        {
            m_selected_bone = bone_idx;
            m_bone_override_pos = RoxMath::Vector3::zero();
            m_bone_override_euler_deg = RoxMath::Vector3::zero();
            m_gizmo_target = GizmoTarget::SelectedBone;
        }
        if (open)
        {
            for (int c = 0; c < sk.getBonesCount(); ++c)
            {
                if (sk.getBoneParentIdx(c) == bone_idx)
                    drawBoneNodeRecursive(sk, c);
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }

    void onViewerDrawTreePanel() override
    {
        std::set<std::string> active_files;
        if (m_has_mesh)
            collectActiveFiles(active_files);
        if (m_has_anim)
            active_files.insert(m_anim_name);

        if (ImGui::CollapsingHeader("Canvas Scene Tree", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (m_has_mesh)
            {
                const ImGuiTreeNodeFlags mesh_flags =
                    ImGuiTreeNodeFlags_DefaultOpen |
                    ImGuiTreeNodeFlags_OpenOnArrow |
                    ImGuiTreeNodeFlags_SpanAvailWidth |
                    ((m_selected_group < 0) ? ImGuiTreeNodeFlags_Selected : 0);
                const bool mesh_open = ImGui::TreeNodeEx(
                    "ActiveMeshNode", mesh_flags, "[RMS] %s", m_mesh_name.c_str());
                if (ImGui::IsItemClicked())
                    m_selected_group = -1;

                if (mesh_open)
                {
                    for (int g = 0; g < m_mesh.getGroupsCount(); ++g)
                    {
                        const char* gname = m_mesh.getGroupName(g);
                        const RoxScene::RoxMaterial& mat = m_mesh.getMaterial(g);
                        const bool gsel = (g == m_selected_group);
                        ImGui::PushID(g);
                        const bool gopen = ImGui::TreeNodeEx(
                            "grp",
                            gsel ? (ImGuiTreeNodeFlags_Selected | ImGuiTreeNodeFlags_OpenOnArrow)
                                 : ImGuiTreeNodeFlags_OpenOnArrow,
                            "Group: %s", (gname && gname[0]) ? gname : "unnamed");
                        if (ImGui::IsItemClicked())
                            m_selected_group = g;

                        if (gopen)
                        {
                            ImGui::TextColored(ImVec4(0.86f, 0.60f, 0.96f, 1.0f),
                                               "[MAT] %s", mat.getName() ? mat.getName() : "default");
                            bool sh_valid = false;
                            const std::string expected_sh =
                                (g < static_cast<int>(m_applied_shaders.size()) && !m_applied_shaders[g].empty())
                                    ? m_applied_shaders[g]
                                    : getExpectedShaderFileForGroup(g);
                            const std::string sh_name = describePassShader(mat, expected_sh, sh_valid);
                            if (sh_valid)
                            {
                                ImGui::TextColored(ImVec4(0.95f, 0.68f, 0.30f, 1.0f),
                                                   "[RSH] %s", sh_name.c_str());
                            }
                            else
                            {
                                ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f),
                                                   "[RSH] %s (MISSING / FAILED)", sh_name.c_str());
                            }
                            ImGui::TreePop();
                        }
                        ImGui::PopID();
                    }

                    if (m_mesh.getBonesCount() > 0 && ImGui::TreeNodeEx("Skeleton", ImGuiTreeNodeFlags_DefaultOpen,
                                                                        "Skeleton (%d bones)", m_mesh.getBonesCount()))
                    {
                        const RoxRender::RoxSkeleton& sk = m_mesh.getSkeleton();
                        for (int i = 0; i < sk.getBonesCount(); ++i)
                        {
                            if (sk.getBoneParentIdx(i) < 0)
                                drawBoneNodeRecursive(sk, i);
                        }
                        ImGui::TreePop();
                    }
                    ImGui::TreePop();
                }
            }

            if (m_has_anim && ImGui::TreeNodeEx("ActiveAnimNode", ImGuiTreeNodeFlags_DefaultOpen, "[RAN] %s", m_anim_name.c_str()))
            {
                if (ImGui::TreeNode("Pos Curves", "Position Curves (%zu)", m_ran_summary.pos_curves.size()))
                {
                    for (const auto& c : m_ran_summary.pos_curves)
                        ImGui::BulletText("%s (%zu keys)%s", c.bone_name.c_str(), c.keyframe_count,
                                          c.matched_skeleton ? "" : " [unmatched]");
                    ImGui::TreePop();
                }
                if (ImGui::TreeNode("Rot Curves", "Rotation Curves (%zu)", m_ran_summary.rot_curves.size()))
                {
                    for (const auto& c : m_ran_summary.rot_curves)
                        ImGui::BulletText("%s (%zu keys)%s", c.bone_name.c_str(), c.keyframe_count,
                                          c.matched_skeleton ? "" : " [unmatched]");
                    ImGui::TreePop();
                }
                if (!m_ran_summary.float_curves.empty() &&
                    ImGui::TreeNode("Float Curves", "Float Curves (%zu)", m_ran_summary.float_curves.size()))
                {
                    for (const auto& c : m_ran_summary.float_curves)
                        ImGui::BulletText("%s (%zu keys)", c.bone_name.c_str(), c.keyframe_count);
                    ImGui::TreePop();
                }
                ImGui::TreePop();
            }
        }

        ImGui::Separator();

        if (ImGui::CollapsingHeader("Included Resource Files", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (ImGui::SmallButton("Import..."))
                deferMainContextAction([this]() { triggerImportDialog(RoxViewer::ImportFilterMode::AllRox); });
            ImGui::SameLine();
            if (ImGui::SmallButton(".rms"))
                deferMainContextAction([this]() { triggerImportDialog(RoxViewer::ImportFilterMode::RmsOnly); });
            ImGui::SameLine();
            if (ImGui::SmallButton(".rsh"))
                deferMainContextAction([this]() { triggerImportDialog(RoxViewer::ImportFilterMode::RshOnly); });
            ImGui::SameLine();
            if (ImGui::SmallButton(".ran"))
                deferMainContextAction([this]() { triggerImportDialog(RoxViewer::ImportFilterMode::RanOnly); });

            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputTextWithHint("##ran_filter", "Filter files...", m_filter, sizeof(m_filter));

            if (ImGui::BeginChild("RanResourceBrowser", ImVec2(0.0f, 0.0f), true))
            {
                resourceTree().drawResourceBrowser(
                    active_files,
                    m_filter,
                    false,
                    false,
                    [this](const RoxViewer::FileEntry& entry, bool /*add_action*/) {
                        const std::string path = entry.relative_path;
                        if (entry.kind == RoxViewer::FileKind::Ran)
                        {
                            deferMainContextAction([this, path]() {
                                loadAnimFile(path);
                            });
                        }
                        else if (entry.kind == RoxViewer::FileKind::Rms)
                        {
                            deferMainContextAction([this, path]() {
                                loadMeshFile(path);
                                onViewerFrameSelection();
                            });
                        }
                        else if (entry.kind == RoxViewer::FileKind::Rsh)
                        {
                            deferMainContextAction([this, path]() {
                                applyShaderToActiveMesh(path, m_selected_group < 0, false);
                            });
                        }
                        else if (entry.kind == RoxViewer::FileKind::MaterialTxt)
                        {
                            deferMainContextAction([this, path]() {
                                applyMaterialTxtToActiveMesh(path, m_selected_group < 0);
                            });
                        }
                    },
                    true);
            }
            ImGui::EndChild();
        }
    }

    const char* getViewerHelpText() const override
    {
        return "RAN Animation Turntable: Click .ran to play clip, .rms to swap rig, .rsh to apply shader, or Ctrl+O to import external assets with auto-imported companions.";
    }

    RoxScene::RoxMesh m_mesh;
    RoxScene::RoxAnimation m_anim;
    std::string m_mesh_name;
    std::string m_anim_name;
    std::vector<MatRefInfo> m_mat_refs;
    std::vector<int> m_group_mat_indices;
    std::vector<std::string> m_applied_shaders;
    std::vector<RoxViewer::FileEntry> m_available_clips;
    RanFileSummary m_ran_summary;

    RoxMath::Vector3 m_user_pos;
    RoxMath::Quaternion m_user_rot;
    RoxMath::Vector3 m_user_scale;

    bool m_has_mesh;
    bool m_has_anim;
    bool m_anim_playing;
    bool m_anim_loop;
    float m_anim_speed;
    float m_anim_weight;
    unsigned int m_anim_time_ms;
    unsigned int m_anim_duration_ms;

    bool m_show_skeleton;
    bool m_skeleton_xray;
    int m_selected_bone;
    int m_selected_group;
    GizmoTarget m_gizmo_target;
    bool m_bone_additive;
    RoxMath::Vector3 m_bone_override_pos;
    RoxMath::Vector3 m_bone_override_euler_deg;
    RoxViewer::ImportResult m_last_mesh_import;
    bool m_has_last_mesh_import;
    char m_filter[128];
};

int main(int argc, char** argv)
{
    const RoxViewer::ViewerLaunchConfig cfg = RoxViewer::ViewerLaunchConfig::parseArgs(argc, argv);
    RanTurntableApp app(cfg);
    app.startWindowed(0, 0, cfg.width, cfg.height, 0);
    return 0;
}
