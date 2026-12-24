#include <rox_viewer/GizmoHelper.h>
#include <rox_viewer/ViewerAppBase.h>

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
#include <RoxScene/RoxTexture.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <imgui.h>
#include <set>
#include <string>
#include <vector>

namespace
{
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

    const RoxMath::Vector4 kNoHighlight(0.0f, 0.0f, 0.0f, 0.0f);
    const RoxMath::Vector4 kSelectedHighlight(1.0f, 0.78f, 0.16f, 0.45f);

    const char* chunkTypeName(unsigned int type)
    {
        switch (type)
        {
        case RoxFormats::Rms::mesh_data: return "mesh_data";
        case RoxFormats::Rms::skeleton:  return "skeleton";
        case RoxFormats::Rms::materials: return "materials";
        case RoxFormats::Rms::general:   return "general";
        default:                         return "unknown";
        }
    }

    const char* attribTypeName(unsigned int type)
    {
        if (type == RoxFormats::RmsMeshChunk::pos)    return "pos";
        if (type == RoxFormats::RmsMeshChunk::normal) return "normal";
        if (type == RoxFormats::RmsMeshChunk::color)  return "color";
        if (type >= RoxFormats::RmsMeshChunk::tc0)    return "tc";
        return "attr";
    }

    const char* dataTypeName(RoxFormats::RmsMeshChunk::VertexAttribType dt)
    {
        switch (dt)
        {
        case RoxFormats::RmsMeshChunk::float16: return "float16";
        case RoxFormats::RmsMeshChunk::float32: return "float32";
        case RoxFormats::RmsMeshChunk::uint8:   return "uint8";
        default:                                return "unknown";
        }
    }

    struct RmsChunkSummary
    {
        unsigned int type = 0;
        unsigned int size = 0;
    };

    struct RmsAttrSummary
    {
        unsigned int type = 0;
        unsigned int dimension = 0;
        unsigned int offset = 0;
        RoxFormats::RmsMeshChunk::VertexAttribType data_type = RoxFormats::RmsMeshChunk::float32;
        std::string semantics;
    };

    struct RmsFileSummary
    {
        bool valid = false;
        unsigned int version = 0;
        size_t total_bytes = 0;
        unsigned int verts_count = 0;
        unsigned int vertex_stride = 0;
        unsigned int indices_count = 0;
        unsigned int index_size = 0;
        unsigned int lod_count = 0;
        unsigned int material_count = 0;
        unsigned int bone_count = 0;
        std::vector<RmsChunkSummary> chunks;
        std::vector<RmsAttrSummary> attrs;
    };

    RmsFileSummary parseRmsSummary(const char* resource_name)
    {
        RmsFileSummary info;
        RoxMemory::RoxTmpBufferRef buf = RoxResources::readData(resource_name);
        if (!buf.getData() || buf.getSize() < 8 || std::memcmp(buf.getData(), "rox mesh", 8) != 0)
        {
            buf.free();
            return info;
        }

        info.total_bytes = buf.getSize();
        RoxFormats::Rms rms;
        if (!rms.readChunksInfo(buf.getData(), buf.getSize()))
        {
            buf.free();
            return info;
        }

        info.valid = true;
        info.version = rms.version;
        for (const RoxFormats::Rms::ChunkInfo& ci : rms.chunks)
        {
            info.chunks.push_back({ ci.type, ci.size });
            if (ci.type == RoxFormats::Rms::mesh_data)
            {
                RoxFormats::RmsMeshChunk mc;
                if (mc.readHeader(ci.data, ci.size, static_cast<int>(rms.version)))
                {
                    info.verts_count = mc.verts_count;
                    info.vertex_stride = mc.vertex_stride;
                    info.indices_count = mc.indices_count;
                    info.index_size = static_cast<unsigned int>(mc.index_size);
                    info.lod_count = static_cast<unsigned int>(mc.lods.size());
                    for (const RoxFormats::RmsMeshChunk::Element& e : mc.elements)
                    {
                        RmsAttrSummary a;
                        a.type = e.type;
                        a.dimension = e.dimension;
                        a.offset = e.offset;
                        a.data_type = e.data_type;
                        a.semantics = e.semantics;
                        info.attrs.push_back(std::move(a));
                    }
                }
            }
            else if (ci.type == RoxFormats::Rms::materials)
            {
                RoxFormats::RmsMaterialChunk matc;
                if (matc.read(ci.data, ci.size, static_cast<int>(rms.version)))
                    info.material_count += static_cast<unsigned int>(matc.materials.size());
            }
            else if (ci.type == RoxFormats::Rms::skeleton)
            {
                RoxFormats::RmsSkeletonChunk skc;
                if (skc.read(ci.data, ci.size, static_cast<int>(rms.version)))
                    info.bone_count += static_cast<unsigned int>(skc.bones.size());
            }
        }

        buf.free();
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
} // namespace

class RmsTurntableApp : public RoxViewer::ViewerAppBase
{
public:
    explicit RmsTurntableApp(const RoxViewer::ViewerLaunchConfig& cfg)
        : RoxViewer::ViewerAppBase(cfg, "Rox Engine - RMS Mesh Turntable (FHD)", "RMS Turntable"),
          m_selected_idx(-1),
          m_selected_group(-1),
          m_has_last_hit(false),
          m_last_hit_dist(0.0f),
          m_last_hit_group(-1),
          m_highlight_selected(false)
    {
        std::memset(m_filter, 0, sizeof(m_filter));
    }

private:
    struct StageMesh
    {
        std::string resource_name;
        RoxScene::RoxMesh mesh;
        bool visible = true;

        RoxMath::Vector3 user_pos;
        RoxMath::Quaternion user_rot;
        RoxMath::Vector3 user_scale = RoxMath::Vector3(1.0f, 1.0f, 1.0f);

        RoxMath::Vector3 local_center;
        float base_scale = 1.0f;
        float base_y_offset = 0.0f;

        RmsFileSummary summary;
        std::vector<MatRefInfo> mat_refs;
        std::vector<int> group_mat_indices;
        std::vector<std::string> applied_shaders;

        RoxScene::RoxAnimation anim;
        std::string anim_name;
        bool has_anim = false;
        bool anim_playing = true;
        bool anim_loop = true;
        float anim_speed = 1.0f;
        float anim_weight = 1.0f;
        unsigned int anim_time_ms = 0;
        unsigned int anim_duration_ms = 0;
        size_t anim_matched_bones = 0;
        size_t anim_total_bones = 0;

        RoxViewer::ImportResult last_import;
        bool has_last_import = false;
    };

    int getMatIdxForGroup(const StageMesh& item, int group_idx) const
    {
        if (group_idx >= 0 && group_idx < static_cast<int>(item.group_mat_indices.size()))
            return item.group_mat_indices[group_idx];
        return group_idx;
    }

    std::string getExpectedShaderFileForGroup(const StageMesh& item, int group_idx) const
    {
        const int mat_idx = getMatIdxForGroup(item, group_idx);
        if (mat_idx >= 0 && mat_idx < static_cast<int>(item.mat_refs.size()))
            return item.mat_refs[mat_idx].shader_file;
        return std::string();
    }

    void collectActiveFilesForMesh(const StageMesh& item, std::set<std::string>& out) const
    {
        out.insert(item.resource_name);
        for (const std::string& sh : item.applied_shaders)
        {
            if (!sh.empty())
                out.insert(sh);
        }
        for (const MatRefInfo& mr : item.mat_refs)
        {
            if (!mr.shader_file.empty())
            {
                const std::string resolved_ref = resourceTree().resolveRelativePath(item.resource_name, mr.shader_file);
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
                    out.insert(resourceTree().resolveRelativePath(item.resource_name, tex.second));
            }
        }
        if (item.has_anim && !item.anim_name.empty())
            out.insert(item.anim_name);
    }

    void refreshAppliedShaders(StageMesh& item) const
    {
        const int gcount = item.mesh.getGroupsCount();
        item.applied_shaders.assign(std::max(0, gcount), std::string());
        for (int g = 0; g < gcount; ++g)
        {
            const RoxScene::RoxMaterial& mat = item.mesh.getMaterial(g);
            const int pidx = mat.getPassIdx(RoxScene::RoxMaterial::default_pass);
            if (pidx >= 0)
            {
                const RoxScene::RoxShader& sh = mat.getPass(pidx).getShader();
                if (sh.internal().getSharedData().isValid())
                {
                    const char* sname = sh.getName();
                    if (sname && sname[0])
                        item.applied_shaders[g] = sname;
                }
            }
        }
    }

    void syncStageAnimParams(StageMesh& item)
    {
        if (!item.has_anim)
            return;
        item.anim.setLoop(item.anim_loop);
        item.anim.setSpeed(item.anim_speed);
        item.anim.setWeight(item.anim_weight);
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
                mat.setParam("highlight", kNoHighlight);
        }
    }

    void refreshHighlights()
    {
        for (size_t i = 0; i < m_stage.size(); ++i)
        {
            const bool is_sel = m_highlight_selected && (static_cast<int>(i) == m_selected_idx);
            const RoxMath::Vector4 col = is_sel ? kSelectedHighlight : kNoHighlight;
            RoxScene::RoxMesh& m = m_stage[i].mesh;
            for (int g = 0; g < m.getGroupsCount(); ++g)
            {
                if (m.getMaterial(g).getParamIdx("highlight") >= 0)
                    m.modifyMaterial(g).setParam("highlight", col);
            }
        }
    }

    void computeRestingNormalization(StageMesh& item) const
    {
        item.local_center = RoxMath::Vector3::zero();
        item.base_scale = 1.0f;
        item.base_y_offset = 0.0f;

        if (!item.mesh.hasAabb())
            return;

        const RoxMath::Aabb& local = item.mesh.getLocalAabb();
        item.local_center = local.origin;
        const float radius = local.delta.length();
        item.base_scale = (radius > 1.0e-4f) ? (1.35f / radius) : 1.0f;
        item.base_y_offset = local.delta.y * item.base_scale;
    }

    void applyStageTransforms()
    {
        const RoxMath::Quaternion spin_q(
            RoxMath::AngleDeg(0.0f),
            RoxMath::AngleDeg(getTurntableAngleDeg()),
            RoxMath::AngleDeg(0.0f));

        for (StageMesh& item : m_stage)
        {
            const RoxMath::Vector3 eff_scale = item.user_scale * item.base_scale;
            const RoxMath::Quaternion eff_rot = spin_q * item.user_rot;
            const RoxMath::Vector3 base_pos(item.user_pos.x, item.user_pos.y + item.base_y_offset, item.user_pos.z);
            const RoxMath::Vector3 world_pos = spin_q.rotate(base_pos) - eff_rot.rotate(item.local_center * eff_scale);

            item.mesh.setScale(eff_scale);
            item.mesh.setRot(eff_rot);
            item.mesh.setPos(world_pos);
        }
    }

    void getItemTurntableTransform(const StageMesh& item,
                                   RoxMath::Vector3& out_world_pos,
                                   RoxMath::Quaternion& out_world_rot,
                                   RoxMath::Vector3& out_world_scale) const
    {
        const RoxMath::Quaternion spin_q(
            RoxMath::AngleDeg(0.0f),
            RoxMath::AngleDeg(getTurntableAngleDeg()),
            RoxMath::AngleDeg(0.0f));
        const RoxMath::Vector3 base_pos(item.user_pos.x, item.user_pos.y + item.base_y_offset, item.user_pos.z);
        out_world_pos = spin_q.rotate(base_pos);
        out_world_rot = spin_q * item.user_rot;
        out_world_scale = item.user_scale;
    }

    void setItemFromTurntableTransform(StageMesh& item,
                                       const RoxMath::Vector3& world_pos,
                                       const RoxMath::Quaternion& world_rot,
                                       const RoxMath::Vector3& world_scale)
    {
        const RoxMath::Quaternion spin_q(
            RoxMath::AngleDeg(0.0f),
            RoxMath::AngleDeg(getTurntableAngleDeg()),
            RoxMath::AngleDeg(0.0f));
        const RoxMath::Vector3 unrotated = spin_q.rotateInv(world_pos);
        item.user_pos = RoxMath::Vector3(unrotated.x, unrotated.y - item.base_y_offset, unrotated.z);
        item.user_rot = RoxMath::Quaternion::invert(spin_q) * world_rot;
        item.user_rot.normalize();
        item.user_scale = RoxMath::Vector3(
            std::max(world_scale.x, 0.05f),
            std::max(world_scale.y, 0.05f),
            std::max(world_scale.z, 0.05f));
    }

    bool loadRmsOntoStage(const std::string& resource_name,
                          bool add_mode,
                          const RoxViewer::ImportResult* import_res = nullptr)
    {
        if (resource_name.empty())
            return false;

        if (!add_mode)
        {
            if (!resourceProvider().has(resource_name.c_str()))
            {
                RoxLogger::log() << "[RMS] ERROR: Resource not found '" << resource_name << "'\n";
                showStatusToast("Resource not found: " + resource_name, true);
                return false;
            }

            // Unload existing stage first so re-selecting a re-exported .rms reloads fresh assets
            for (StageMesh& old : m_stage)
            {
                old.anim.unload();
                old.mesh.unload();
            }
            m_stage.clear();
            m_selected_idx = -1;
            m_has_last_hit = false;
            m_selected_group = -1;
        }

        StageMesh item;
        item.resource_name = resource_name;

        const std::filesystem::path load_dir = resolveSourceDirForResource(resource_name, import_res);
        bool loaded_ok = false;
        {
            RoxViewer::ViewerResourceProvider::ScopedLoadDir scoped_dir(resourceProvider(), load_dir);
            loaded_ok = item.mesh.load(resource_name.c_str());
        }
        if (!loaded_ok)
        {
            RoxLogger::log() << "[RMS] ERROR: Failed to load mesh '" << resource_name << "'\n";
            showStatusToast("Failed to load mesh: " + resource_name, true);
            return false;
        }

        if (import_res)
        {
            RoxViewer::ViewerResourceProvider::ScopedLoadDir scoped_dir(resourceProvider(), load_dir);
            RoxViewer::AssetImporter::applyImportedMaterialOverrides(
                item.mesh, *import_res, whiteTexture(), resourceProvider());
            item.last_import = *import_res;
            item.has_last_import = true;
        }

        computeRestingNormalization(item);
        prepareMeshMaterials(item.mesh);
        item.summary = parseRmsSummary(resource_name.c_str());
        ParsedMaterialRefs parsed_refs = parseRmsMaterialRefs(resource_name.c_str());
        item.mat_refs = std::move(parsed_refs.materials);
        item.group_mat_indices = std::move(parsed_refs.group_mat_indices);
        refreshAppliedShaders(item);

        if (add_mode && !m_stage.empty())
        {
            const int n = static_cast<int>(m_stage.size());
            const float offset_x = ((n % 2 == 1) ? 1.0f : -1.0f) * static_cast<float>((n + 1) / 2) * 1.8f;
            item.user_pos.x = offset_x;
        }

        m_stage.push_back(std::move(item));
        m_selected_idx = static_cast<int>(m_stage.size()) - 1;
        m_selected_group = -1;
        applyStageTransforms();
        refreshHighlights();

        const StageMesh& loaded = m_stage.back();
        RoxLogger::log() << "[RMS] Loaded '" << loaded.resource_name
                         << "' (groups=" << loaded.mesh.getGroupsCount()
                         << ", verts=" << loaded.summary.verts_count
                         << ", indices=" << loaded.summary.indices_count
                         << ", bones=" << loaded.mesh.getBonesCount()
                         << ", base_scale=" << loaded.base_scale << ")\n";
        return true;
    }

    bool applyShaderToSelected(const std::string& rsh_resource, bool all_groups, bool force_reload)
    {
        if (m_selected_idx < 0 || m_selected_idx >= static_cast<int>(m_stage.size()))
        {
            showStatusToast("Load a .rms mesh before applying a shader", true);
            return false;
        }

        StageMesh& sel = m_stage[m_selected_idx];
        const int target_group = all_groups ? -1 : m_selected_group;
        std::string err;
        const bool ok = RoxViewer::AssetImporter::applyShaderToMesh(
            sel.mesh, rsh_resource, target_group, whiteTexture(), force_reload, &err);
        if (!ok)
        {
            RoxLogger::log() << "[RMS] ERROR: Shader apply failed (" << rsh_resource << "): " << err << "\n";
            showStatusToast("Shader error (" + rsh_resource + "): " + err, true, 6.0f);
            return false;
        }

        prepareMeshMaterials(sel.mesh);
        refreshAppliedShaders(sel);
        refreshHighlights();

        const std::string scope = (target_group < 0)
            ? "all groups"
            : ("group #" + std::to_string(target_group));
        RoxLogger::log() << "[RMS] Applied shader '" << rsh_resource << "' to " << scope
                         << " of '" << sel.resource_name << "'\n";
        showStatusToast("Applied shader " + rsh_resource + " (" + scope + ")", false, 4.0f);
        return true;
    }

    bool applyMaterialTxtToSelected(const std::string& txt_resource, bool all_groups)
    {
        if (m_selected_idx < 0 || m_selected_idx >= static_cast<int>(m_stage.size()))
        {
            showStatusToast("Load a .rms mesh before applying a material", true);
            return false;
        }

        StageMesh& sel = m_stage[m_selected_idx];
        const int group_count = sel.mesh.getGroupsCount();
        if (group_count <= 0)
            return false;

        RoxScene::RoxMaterial loaded_mat;
        if (!loaded_mat.load(txt_resource.c_str()))
        {
            RoxLogger::log() << "[RMS] ERROR: Failed to load material '" << txt_resource << "'\n";
            showStatusToast("Material error (" + txt_resource + "): failed to load", true, 6.0f);
            return false;
        }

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
            const RoxScene::RoxMaterial& old_mat = sel.mesh.getMaterial(g);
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

            sel.mesh.setMaterial(g, new_mat);
            sel.mesh.modifyMaterial(g).internal().skeletonChanged(&sel.mesh.getSkeleton());

            const int mat_idx = getMatIdxForGroup(sel, g);
            if (mat_idx >= 0)
            {
                if (mat_idx >= static_cast<int>(sel.mat_refs.size()))
                    sel.mat_refs.resize(static_cast<size_t>(mat_idx) + 1);
                sel.mat_refs[mat_idx].shader_file = txt_resource;
                sel.mat_refs[mat_idx].is_material_txt = true;
            }
        }

        prepareMeshMaterials(sel.mesh);
        refreshAppliedShaders(sel);
        refreshHighlights();

        const std::string scope = (target_group < 0)
            ? "all groups"
            : ("group #" + std::to_string(target_group));
        RoxLogger::log() << "[RMS] Applied material '" << txt_resource << "' to " << scope
                         << " of '" << sel.resource_name << "'\n";
        showStatusToast("Applied material " + txt_resource + " (" + scope + ")", false, 4.0f);
        return true;
    }

    void resetShadersOnSelected()
    {
        if (m_selected_idx < 0 || m_selected_idx >= static_cast<int>(m_stage.size()))
            return;

        StageMesh& sel = m_stage[m_selected_idx];
        const bool saved_vis = sel.visible;
        const RoxMath::Vector3 saved_pos = sel.user_pos;
        const RoxMath::Quaternion saved_rot = sel.user_rot;
        const RoxMath::Vector3 saved_scale = sel.user_scale;
        const bool saved_has_anim = sel.has_anim;
        const std::string saved_anim_name = sel.anim_name;
        const bool saved_playing = sel.anim_playing;
        const bool saved_loop = sel.anim_loop;
        const float saved_speed = sel.anim_speed;
        const float saved_weight = sel.anim_weight;
        const unsigned int saved_time = sel.anim_time_ms;
        const RoxViewer::ImportResult saved_import = sel.last_import;
        const bool saved_has_import = sel.has_last_import;

        const std::filesystem::path load_dir = resolveSourceDirForResource(
            sel.resource_name, saved_has_import ? &saved_import : nullptr);
        sel.mesh.unload();
        {
            RoxViewer::ViewerResourceProvider::ScopedLoadDir scoped_dir(resourceProvider(), load_dir);
            if (!sel.mesh.load(sel.resource_name.c_str()))
            {
                showStatusToast("Failed to reload mesh shaders for " + sel.resource_name, true);
                return;
            }
            if (saved_has_import)
            {
                RoxViewer::AssetImporter::applyImportedMaterialOverrides(
                    sel.mesh, saved_import, whiteTexture(), resourceProvider());
            }
        }
        prepareMeshMaterials(sel.mesh);
        refreshAppliedShaders(sel);
        sel.visible = saved_vis;
        sel.user_pos = saved_pos;
        sel.user_rot = saved_rot;
        sel.user_scale = saved_scale;
        if (saved_has_anim && !saved_anim_name.empty())
        {
            sel.anim_playing = saved_playing;
            sel.anim_loop = saved_loop;
            sel.anim_speed = saved_speed;
            sel.anim_weight = saved_weight;
            syncStageAnimParams(sel);
            sel.mesh.setAnim(sel.anim, 0, false);
            sel.mesh.setAnimTime(saved_time, 0);
            sel.mesh.update(0);
        }
        applyStageTransforms();
        refreshHighlights();
        showStatusToast("Reset shaders for " + sel.resource_name, false, 3.5f);
    }

    bool loadAnimOnSelected(const std::string& ran_resource)
    {
        if (ran_resource.empty() || m_selected_idx < 0 || m_selected_idx >= static_cast<int>(m_stage.size()))
        {
            showStatusToast("Load a .rms mesh before loading an animation", true);
            return false;
        }

        RoxScene::RoxAnimation next_anim;
        if (!next_anim.load(ran_resource.c_str()))
        {
            RoxLogger::log() << "[RMS] ERROR: Failed to load animation '" << ran_resource << "'\n";
            showStatusToast("Failed to load animation: " + ran_resource, true);
            return false;
        }

        StageMesh& sel = m_stage[m_selected_idx];
        sel.anim.unload();
        sel.anim = next_anim;
        sel.anim_name = ran_resource;
        sel.has_anim = true;
        sel.anim_duration_ms = sel.anim.getDuration();
        sel.anim_time_ms = 0;
        syncStageAnimParams(sel);

        std::set<std::string> anim_bones;
        RoxViewer::AssetImporter::extractRanBonesFromResource(ran_resource.c_str(), anim_bones);
        sel.anim_total_bones = anim_bones.size();
        sel.anim_matched_bones = RoxViewer::AssetImporter::countMatchedBones(anim_bones, sel.mesh);

        sel.mesh.setAnim(sel.anim, 0, false);
        sel.mesh.setAnimTime(0, 0);
        sel.mesh.update(0);

        if (sel.mesh.getBonesCount() == 0)
        {
            RoxLogger::log() << "[RMS] WARNING: '" << sel.resource_name
                             << "' has no skeleton; attached '" << ran_resource << "' with 0 matching bones.\n";
            showStatusToast("Warning: mesh has no skeleton (0 bones matched " + ran_resource + ")", true, 5.5f);
        }
        else if (sel.anim_matched_bones == 0)
        {
            RoxLogger::log() << "[RMS] WARNING: Animation '" << ran_resource
                             << "' matched 0/" << sel.anim_total_bones << " bones on '" << sel.resource_name << "'.\n";
            showStatusToast("Warning: 0/" + std::to_string(sel.anim_total_bones) + " bones matched " + ran_resource, true, 5.5f);
        }
        else
        {
            RoxLogger::log() << "[RMS] Attached anim '" << ran_resource << "' to '" << sel.resource_name
                             << "' (duration=" << sel.anim_duration_ms << " ms, matched="
                             << sel.anim_matched_bones << "/" << sel.anim_total_bones << " bones)\n";
        }
        return true;
    }

    void clearAnimOnSelected()
    {
        if (m_selected_idx < 0 || m_selected_idx >= static_cast<int>(m_stage.size()))
            return;
        StageMesh& sel = m_stage[m_selected_idx];
        sel.mesh.removeAnim(0);
        sel.anim.unload();
        sel.anim_name.clear();
        sel.has_anim = false;
        sel.anim_time_ms = 0;
        sel.anim_duration_ms = 0;
        sel.anim_matched_bones = 0;
        sel.anim_total_bones = 0;
        sel.mesh.update(0);
    }

    bool supportsAddToStageImport() const override
    {
        return true;
    }

    void onViewerAssetsImported(const RoxViewer::ImportResult& res, bool add_mode) override
    {
        if (res.primary_kind == RoxViewer::FileKind::Rms)
        {
            if (loadRmsOntoStage(res.primary_virtual_path, add_mode, &res))
            {
                if (!res.imported_anims.empty() && m_selected_idx >= 0 &&
                    m_stage[m_selected_idx].mesh.getBonesCount() > 0)
                {
                    loadAnimOnSelected(res.imported_anims.front());
                }
                if (!add_mode)
                    onViewerFrameSelection();
            }
        }
        else if (res.primary_kind == RoxViewer::FileKind::Rsh)
        {
            applyShaderToSelected(res.primary_virtual_path, m_selected_group < 0, res.primary_reloaded);
        }
        else if (res.primary_kind == RoxViewer::FileKind::Ran)
        {
            std::set<std::string> anim_bones;
            RoxViewer::AssetImporter::extractRanBones(std::filesystem::u8path(res.primary_abs_path), anim_bones);
            const size_t current_matches = (m_selected_idx >= 0 && m_selected_idx < static_cast<int>(m_stage.size()))
                ? RoxViewer::AssetImporter::countMatchedBones(anim_bones, m_stage[m_selected_idx].mesh)
                : 0;

            if (!res.paired_rms_virtual_path.empty() &&
                (m_stage.empty() || m_selected_idx < 0 || res.paired_rms_matched_bones > current_matches))
            {
                if (loadRmsOntoStage(res.paired_rms_virtual_path, add_mode, &res) && !add_mode)
                    onViewerFrameSelection();
            }
            loadAnimOnSelected(res.primary_virtual_path);
        }
    }

    void onViewerInit() override
    {
        camera().setDefaults(RoxMath::Vector3(0.0f, 0.75f, 0.0f), 0.58f, 0.34f, 4.2f);
        setTurntableSpeedDeg(20.0f);

        const auto& args = getLaunchConfig().positional_args;
        if (!args.empty())
        {
            std::vector<std::string> rms_args;
            std::vector<std::string> rsh_args;
            std::vector<std::string> ran_args;
            for (const std::string& arg : args)
            {
                if (endsWithInsensitive(arg, ".rms"))
                    rms_args.push_back(arg);
                else if (endsWithInsensitive(arg, ".rsh"))
                    rsh_args.push_back(arg);
                else if (endsWithInsensitive(arg, ".ran"))
                    ran_args.push_back(arg);
            }

            for (size_t i = 0; i < rms_args.size(); ++i)
            {
                const bool add_mode = (i > 0);
                if (isExternalDiskFile(rms_args[i]))
                    importExternalPath(rms_args[i], add_mode);
                else
                    loadRmsOntoStage(rms_args[i], add_mode);
            }

            for (const std::string& ran_arg : ran_args)
            {
                if (isExternalDiskFile(ran_arg))
                    importExternalPath(ran_arg, false);
                else
                    loadAnimOnSelected(ran_arg);
            }

            if (m_stage.empty())
            {
                if (!loadRmsOntoStage("spaceship.rms", false))
                {
                    const auto rms_files = resourceTree().findFilesByKind(RoxViewer::FileKind::Rms);
                    if (!rms_files.empty())
                        loadRmsOntoStage(rms_files.front().relative_path, false);
                }
            }

            for (const std::string& rsh_arg : rsh_args)
            {
                if (isExternalDiskFile(rsh_arg))
                    importExternalPath(rsh_arg, false);
                else
                    applyShaderToSelected(rsh_arg, true, false);
            }
            onViewerFrameSelection();
            return;
        }

        if (!loadRmsOntoStage("spaceship.rms", false))
        {
            const auto rms_files = resourceTree().findFilesByKind(RoxViewer::FileKind::Rms);
            if (!rms_files.empty())
                loadRmsOntoStage(rms_files.front().relative_path, false);
        }
        onViewerFrameSelection();
    }

    void onViewerFree() override
    {
        for (StageMesh& item : m_stage)
        {
            item.anim.unload();
            item.mesh.unload();
        }
        m_stage.clear();
    }

    void onViewerUpdate(unsigned int dt_ms) override
    {
        applyStageTransforms();
        for (StageMesh& item : m_stage)
        {
            if (!item.visible)
                continue;
            if (item.has_anim && item.anim_playing)
            {
                item.mesh.update(dt_ms);
                item.anim_time_ms = item.mesh.getAnimTime(0);
            }
            else if (item.has_anim)
            {
                item.mesh.setAnimTime(item.anim_time_ms, 0);
                item.mesh.update(0);
            }
            else
            {
                item.mesh.update(dt_ms);
            }
        }
    }

    void onViewerRender3D() override
    {
        for (const StageMesh& item : m_stage)
        {
            if (item.visible)
                item.mesh.draw();
        }

        // Draw selection AABB and last raycast hit normal/crosshair
        debugDraw().clear();
        bool has_debug = false;

        if (isAabbVisible() && m_selected_idx >= 0 && m_selected_idx < static_cast<int>(m_stage.size()))
        {
            const StageMesh& sel = m_stage[m_selected_idx];
            if (sel.visible && sel.mesh.hasAabb())
            {
                debugDraw().addAabb(sel.mesh.getAabb(), RoxMath::Vector4(1.0f, 0.85f, 0.16f, 1.0f));
                has_debug = true;
            }
        }

        if (m_has_last_hit && m_selected_idx >= 0 && m_selected_idx < static_cast<int>(m_stage.size()))
        {
            const StageMesh& sel = m_stage[m_selected_idx];
            if (sel.visible)
            {
                const RoxScene::RoxTransform& tr = sel.mesh.internal().getTransform();
                const RoxMath::Vector3 wp = tr.transformVec(m_last_hit_local_pos);
                const RoxMath::Vector3& sc = tr.getScale();
                RoxMath::Vector3 wn = m_last_hit_local_normal;
                if (std::fabs(sc.x) > 1.0e-6f && std::fabs(sc.y) > 1.0e-6f && std::fabs(sc.z) > 1.0e-6f)
                {
                    wn = tr.getRot().rotate(m_last_hit_local_normal * RoxMath::Vector3(1.0f / sc.x, 1.0f / sc.y, 1.0f / sc.z));
                    if (wn.lengthSq() > 1.0e-12f)
                        wn.normalize();
                }

                const float s = 0.08f;
                const RoxMath::Vector4 cyan(0.20f, 1.0f, 1.0f, 1.0f);
                const RoxMath::Vector4 green(0.25f, 1.0f, 0.35f, 1.0f);
                debugDraw().addLine(wp - RoxMath::Vector3(s, 0, 0), wp + RoxMath::Vector3(s, 0, 0), cyan);
                debugDraw().addLine(wp - RoxMath::Vector3(0, s, 0), wp + RoxMath::Vector3(0, s, 0), cyan);
                debugDraw().addLine(wp - RoxMath::Vector3(0, 0, s), wp + RoxMath::Vector3(0, 0, s), cyan);
                debugDraw().addLine(wp, wp + wn * 0.32f, green);
                has_debug = true;
            }
        }

        if (has_debug)
        {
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
    }

    void onViewerViewportGizmo(const ImVec2& vp_pos, const ImVec2& vp_size) override
    {
        if (m_selected_idx < 0 || m_selected_idx >= static_cast<int>(m_stage.size()))
            return;

        StageMesh& sel = m_stage[m_selected_idx];
        if (!sel.visible)
            return;

        RoxMath::Vector3 wpos;
        RoxMath::Quaternion wrot;
        RoxMath::Vector3 wscale;
        getItemTurntableTransform(sel, wpos, wrot, wscale);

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
            setItemFromTurntableTransform(sel, wpos, wrot, wscale);
            applyStageTransforms();
        }
    }

    void onViewerPick(const RoxMath::Ray& ray) override
    {
        int best_idx = -1;
        RoxScene::RaycastHit best_hit;
        best_hit.distance = FLT_MAX;

        for (size_t i = 0; i < m_stage.size(); ++i)
        {
            if (!m_stage[i].visible)
                continue;

            RoxScene::RaycastHit hit;
            if (m_stage[i].mesh.raycast(ray, hit, true, best_hit.distance))
            {
                if (hit.distance < best_hit.distance)
                {
                    best_hit = hit;
                    best_idx = static_cast<int>(i);
                }
            }
        }

        if (best_idx >= 0)
        {
            m_selected_idx = best_idx;
            m_selected_group = best_hit.group_idx;
            m_has_last_hit = true;
            m_last_hit_dist = best_hit.distance;
            m_last_hit_group = best_hit.group_idx;
            m_last_hit_world_pos = best_hit.point;
            m_last_hit_world_normal = best_hit.normal;

            const RoxScene::RoxTransform& tr = m_stage[best_idx].mesh.internal().getTransform();
            m_last_hit_local_pos = tr.inverseTransform(best_hit.point);
            RoxMath::Vector3 ln = tr.getRot().rotateInv(best_hit.normal) * tr.getScale();
            if (ln.lengthSq() > 1.0e-12f)
                ln.normalize();
            else
                ln = RoxMath::Vector3::up();
            m_last_hit_local_normal = ln;

            refreshHighlights();
        }
        else
        {
            m_has_last_hit = false;
        }
    }

    void onViewerFrameSelection() override
    {
        if (m_selected_idx >= 0 && m_selected_idx < static_cast<int>(m_stage.size()) &&
            m_stage[m_selected_idx].mesh.hasAabb())
        {
            camera().frameAabb(m_stage[m_selected_idx].mesh.getAabb());
            return;
        }
        camera().reset();
    }

    float onViewerViewportBottomHeight() const override
    {
        if (m_selected_idx < 0 || m_selected_idx >= static_cast<int>(m_stage.size()))
            return 0.0f;
        const StageMesh& sel = m_stage[m_selected_idx];
        if (sel.has_anim)
            return 58.0f;
        if (sel.mesh.getBonesCount() > 0 && !resourceTree().findFilesByKind(RoxViewer::FileKind::Ran).empty())
            return 58.0f;
        return 0.0f;
    }

    void onViewerViewportBottomBar() override
    {
        if (m_selected_idx < 0 || m_selected_idx >= static_cast<int>(m_stage.size()))
            return;

        StageMesh& sel = m_stage[m_selected_idx];
        if (ImGui::Button(sel.anim_playing ? "Pause##rms_anim" : "Play##rms_anim", ImVec2(58.0f, 0.0f)))
            sel.anim_playing = !sel.anim_playing;

        ImGui::SameLine();
        if (ImGui::Button("Stop##rms_anim"))
        {
            sel.anim_playing = false;
            sel.anim_time_ms = 0;
            if (sel.has_anim)
            {
                sel.mesh.setAnimTime(0, 0);
                sel.mesh.update(0);
            }
        }

        ImGui::SameLine();
        if (ImGui::Checkbox("Loop##rms_anim", &sel.anim_loop))
            syncStageAnimParams(sel);

        ImGui::SameLine();
        ImGui::SetNextItemWidth(82.0f);
        if (ImGui::DragFloat("Speed##rms_anim", &sel.anim_speed, 0.02f, -2.0f, 3.0f, "%.2fx"))
            syncStageAnimParams(sel);

        ImGui::SameLine();
        ImGui::SetNextItemWidth(220.0f);
        const std::vector<RoxViewer::FileEntry> ran_files = resourceTree().findFilesByKind(RoxViewer::FileKind::Ran);
        if (ImGui::BeginCombo("##rms_clip_combo", sel.has_anim ? sel.anim_name.c_str() : "Select .ran clip..."))
        {
            for (const auto& f : ran_files)
            {
                const bool active = (f.relative_path == sel.anim_name);
                if (ImGui::Selectable(f.relative_path.c_str(), active))
                    loadAnimOnSelected(f.relative_path);
            }
            ImGui::EndCombo();
        }

        if (sel.has_anim)
        {
            ImGui::SameLine();
            if (ImGui::Button("Clear##rms_anim"))
                clearAnimOnSelected();

            int t_int = static_cast<int>(sel.anim_time_ms);
            const int dur_int = static_cast<int>(std::max(1u, sel.anim_duration_ms));
            ImGui::SetNextItemWidth(-120.0f);
            if (ImGui::SliderInt("##rms_timeline_scrub", &t_int, 0, dur_int, "%d ms"))
            {
                sel.anim_playing = false;
                sel.anim_time_ms = static_cast<unsigned int>(std::max(0, t_int));
                sel.mesh.setAnimTime(sel.anim_time_ms, 0);
                sel.mesh.update(0);
            }
            ImGui::SameLine();
            ImGui::Text("%u / %u ms", sel.anim_time_ms, sel.anim_duration_ms);
        }
    }

    void onViewerTogglePlayback() override
    {
        if (m_selected_idx >= 0 && m_selected_idx < static_cast<int>(m_stage.size()) &&
            m_stage[m_selected_idx].has_anim)
        {
            m_stage[m_selected_idx].anim_playing = !m_stage[m_selected_idx].anim_playing;
            return;
        }
        ViewerAppBase::onViewerTogglePlayback();
    }

    void onViewerDrawViewportToolbarExtras() override
    {
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        if (ImGui::Checkbox("Tint Sel", &m_highlight_selected))
            refreshHighlights();
    }

    void onViewerDrawDebugPanel() override
    {
        if (ImGui::CollapsingHeader("RMS Mesh Internals", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (m_selected_idx < 0 || m_selected_idx >= static_cast<int>(m_stage.size()))
            {
                ImGui::TextDisabled("No mesh selected.");
                return;
            }

            StageMesh& sel = m_stage[m_selected_idx];
            ImGui::Text("Active File: %s", sel.resource_name.c_str());
            if (sel.summary.valid)
            {
                ImGui::Text("Container: v%u | %s | %zu chunks",
                            sel.summary.version,
                            RoxViewer::ResourceTree::formatBytes(sel.summary.total_bytes).c_str(),
                            sel.summary.chunks.size());
                ImGui::Text("Geometry: %u verts (stride %u B) | %u idx (%u B)",
                            sel.summary.verts_count, sel.summary.vertex_stride,
                            sel.summary.indices_count, sel.summary.index_size);
                ImGui::Text("Groups: %d | Materials: %u | Bones: %u | LODs: %u",
                            sel.mesh.getGroupsCount(), sel.summary.material_count,
                            sel.summary.bone_count, sel.summary.lod_count);

                if (ImGui::TreeNode("Chunks"))
                {
                    for (size_t i = 0; i < sel.summary.chunks.size(); ++i)
                    {
                        const auto& c = sel.summary.chunks[i];
                        ImGui::BulletText("#%zu %s (%u B)", i, chunkTypeName(c.type), c.size);
                    }
                    ImGui::TreePop();
                }

                if (ImGui::TreeNode("Vertex Attributes"))
                {
                    for (const auto& a : sel.summary.attrs)
                    {
                        ImGui::BulletText("%s%s dim=%u off=%u (%s) sem=\"%s\"",
                                          attribTypeName(a.type),
                                          (a.type >= RoxFormats::RmsMeshChunk::tc0)
                                              ? std::to_string(a.type - RoxFormats::RmsMeshChunk::tc0).c_str()
                                              : "",
                                          a.dimension, a.offset, dataTypeName(a.data_type),
                                          a.semantics.c_str());
                    }
                    ImGui::TreePop();
                }
            }

            if (sel.has_anim)
            {
                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.45f, 0.94f, 0.56f, 1.0f), "Active Animation: %s", sel.anim_name.c_str());
                ImGui::Text("Duration: %u ms | Matched Bones: %zu / %zu",
                            sel.anim_duration_ms, sel.anim_matched_bones, sel.anim_total_bones);
            }

            ImGui::Separator();
            ImGui::TextUnformatted("Transform (relative to turntable)");
            bool tr_changed = false;
            tr_changed |= ImGui::DragFloat3("Position", &sel.user_pos.x, 0.02f);
            tr_changed |= ImGui::DragFloat3("Scale", &sel.user_scale.x, 0.02f, 0.05f, 10.0f);
            if (ImGui::Button("Reset Transform"))
            {
                sel.user_pos = RoxMath::Vector3::zero();
                sel.user_rot = RoxMath::Quaternion();
                sel.user_scale = RoxMath::Vector3(1.0f, 1.0f, 1.0f);
                tr_changed = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Reload / Reset Shaders"))
                deferMainContextAction([this]() { resetShadersOnSelected(); });
            if (tr_changed)
                applyStageTransforms();

            if (sel.mesh.hasAabb())
            {
                const RoxMath::Aabb& la = sel.mesh.getLocalAabb();
                const RoxMath::Aabb& wa = sel.mesh.getAabb();
                ImGui::Text("Local AABB origin=(%.2f,%.2f,%.2f) half=(%.2f,%.2f,%.2f)",
                            la.origin.x, la.origin.y, la.origin.z,
                            la.delta.x, la.delta.y, la.delta.z);
                ImGui::Text("World AABB origin=(%.2f,%.2f,%.2f) half=(%.2f,%.2f,%.2f)",
                            wa.origin.x, wa.origin.y, wa.origin.z,
                            wa.delta.x, wa.delta.y, wa.delta.z);
            }

            if (m_has_last_hit)
            {
                ImGui::Separator();
                ImGui::Text("Last Pick: group=%d dist=%.3f", m_last_hit_group, m_last_hit_dist);
                ImGui::Text("Hit Pos: (%.3f, %.3f, %.3f)",
                            m_last_hit_world_pos.x, m_last_hit_world_pos.y, m_last_hit_world_pos.z);
                ImGui::Text("Hit Normal: (%.3f, %.3f, %.3f)",
                            m_last_hit_world_normal.x, m_last_hit_world_normal.y, m_last_hit_world_normal.z);
            }

            if (sel.mesh.getGroupsCount() > 0 && ImGui::TreeNodeEx("Materials & Uniforms", ImGuiTreeNodeFlags_DefaultOpen))
            {
                for (int g = 0; g < sel.mesh.getGroupsCount(); ++g)
                {
                    const char* gname = sel.mesh.getGroupName(g);
                    const RoxScene::RoxMaterial& mat_ro = sel.mesh.getMaterial(g);
                    const std::string header = "Group #" + std::to_string(g) + " (" +
                        (gname && gname[0] ? gname : "unnamed") + ") - " +
                        (mat_ro.getName() ? mat_ro.getName() : "");

                    const ImGuiTreeNodeFlags gflags = (g == m_selected_group)
                        ? ImGuiTreeNodeFlags_Selected
                        : ImGuiTreeNodeFlags_None;

                    if (ImGui::TreeNodeEx(header.c_str(), gflags))
                    {
                        bool sh_valid = false;
                        const std::string expected_sh =
                            (g < static_cast<int>(sel.applied_shaders.size()) && !sel.applied_shaders[g].empty())
                                ? sel.applied_shaders[g]
                                : getExpectedShaderFileForGroup(sel, g);
                        const std::string sh_name = describePassShader(mat_ro, expected_sh, sh_valid);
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

                        RoxScene::RoxMaterial& mat = sel.mesh.modifyMaterial(g);
                        for (int p = 0; p < mat.getParamsCount(); ++p)
                        {
                            const char* pname = mat.getParamName(p);
                            if (!pname || !pname[0])
                                continue;
                            const auto& prx = mat.getParam(p);
                            if (!prx.isValid())
                                continue;

                            RoxMath::Vector4 val = prx.get();
                            if (std::strcmp(pname, "Kd") == 0 || std::strcmp(pname, "Ks") == 0 ||
                                std::strcmp(pname, "highlight") == 0)
                            {
                                if (ImGui::ColorEdit4(pname, &val.x))
                                    mat.setParam(p, val);
                            }
                            else
                            {
                                if (ImGui::DragFloat4(pname, &val.x, 0.02f))
                                    mat.setParam(p, val);
                            }
                        }

                        for (int t = 0; t < mat.getTexturesCount(); ++t)
                        {
                            const char* tsem = mat.getTextureSemantics(t);
                            const auto& tex = mat.getTexture(t);
                            if (tex.isValid() && tex->getWidth() > 0)
                            {
                                ImGui::BulletText("%s: %s (%ux%u)",
                                                  tsem ? tsem : "tex",
                                                  tex->getName() ? tex->getName() : "procedural",
                                                  tex->getWidth(), tex->getHeight());
                            }
                            else
                            {
                                ImGui::BulletText("%s: (unbound)", tsem ? tsem : "tex");
                            }
                        }
                        ImGui::TreePop();
                    }
                }
                ImGui::TreePop();
            }
        }
    }

    void onViewerDrawTreePanel() override
    {
        std::set<std::string> active_files;
        for (const StageMesh& item : m_stage)
            collectActiveFilesForMesh(item, active_files);

        if (ImGui::CollapsingHeader("Canvas Scene Tree", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (m_stage.empty())
            {
                ImGui::TextDisabled("Turntable is empty. Click a .rms file or Import below.");
            }
            else
            {
                int remove_idx = -1;
                for (size_t i = 0; i < m_stage.size(); ++i)
                {
                    StageMesh& item = m_stage[i];
                    ImGui::PushID(static_cast<int>(i));

                    ImGui::Checkbox("##vis", &item.visible);
                    ImGui::SameLine(0.0f, 4.0f);

                    const ImGuiTreeNodeFlags flags =
                        ImGuiTreeNodeFlags_DefaultOpen |
                        ImGuiTreeNodeFlags_OpenOnArrow |
                        ImGuiTreeNodeFlags_SpanAvailWidth |
                        ((static_cast<int>(i) == m_selected_idx) ? ImGuiTreeNodeFlags_Selected : 0);

                    const bool open = ImGui::TreeNodeEx(
                        item.resource_name.c_str(), flags, "[RMS] %s", item.resource_name.c_str());
                    if (ImGui::IsItemClicked())
                    {
                        m_selected_idx = static_cast<int>(i);
                        m_selected_group = -1;
                        refreshHighlights();
                    }

                    if (m_stage.size() > 1)
                    {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("x"))
                            remove_idx = static_cast<int>(i);
                    }

                    if (open)
                    {
                        for (int g = 0; g < item.mesh.getGroupsCount(); ++g)
                        {
                            const char* gname = item.mesh.getGroupName(g);
                            const RoxScene::RoxMaterial& mat = item.mesh.getMaterial(g);
                            const bool gsel = (static_cast<int>(i) == m_selected_idx && g == m_selected_group);

                            ImGui::PushID(g);
                            const bool gopen = ImGui::TreeNodeEx(
                                "grp",
                                gsel ? (ImGuiTreeNodeFlags_Selected | ImGuiTreeNodeFlags_OpenOnArrow)
                                     : ImGuiTreeNodeFlags_OpenOnArrow,
                                "Group: %s", (gname && gname[0]) ? gname : "unnamed");
                            if (ImGui::IsItemClicked())
                            {
                                m_selected_idx = static_cast<int>(i);
                                m_selected_group = g;
                                refreshHighlights();
                            }

                            if (gopen)
                            {
                                ImGui::TextColored(ImVec4(0.86f, 0.60f, 0.96f, 1.0f),
                                                   "[MAT] %s", mat.getName() ? mat.getName() : "default");

                                bool sh_valid = false;
                                const std::string expected_sh =
                                    (g < static_cast<int>(item.applied_shaders.size()) && !item.applied_shaders[g].empty())
                                        ? item.applied_shaders[g]
                                        : getExpectedShaderFileForGroup(item, g);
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

                                for (int t = 0; t < mat.getTexturesCount(); ++t)
                                {
                                    const auto& tex = mat.getTexture(t);
                                    const char* sem = mat.getTextureSemantics(t);
                                    if (tex.isValid() && tex->getWidth() > 0)
                                    {
                                        ImGui::TextColored(ImVec4(0.95f, 0.52f, 0.62f, 1.0f),
                                                           "[TEX] %s: %s (%ux%u)",
                                                           sem ? sem : "tex",
                                                           tex->getName() ? tex->getName() : "white",
                                                           tex->getWidth(), tex->getHeight());
                                    }
                                    else
                                    {
                                        ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f),
                                                           "[TEX] %s: (unbound)",
                                                           sem ? sem : "tex");
                                    }
                                }
                                ImGui::TreePop();
                            }
                            ImGui::PopID();
                        }

                        if (item.has_anim)
                        {
                            ImGui::TextColored(ImVec4(0.45f, 0.94f, 0.56f, 1.0f),
                                               "[RAN] %s (%zu/%zu bones)",
                                               item.anim_name.c_str(),
                                               item.anim_matched_bones,
                                               item.anim_total_bones);
                            ImGui::SameLine();
                            if (ImGui::SmallButton("x##detach_anim"))
                            {
                                const int idx = static_cast<int>(i);
                                deferMainContextAction([this, idx]() {
                                    if (idx >= 0 && idx < static_cast<int>(m_stage.size()))
                                    {
                                        m_selected_idx = idx;
                                        clearAnimOnSelected();
                                    }
                                });
                            }
                        }

                        ImGui::TreePop();
                    }
                    ImGui::PopID();
                }

                if (remove_idx >= 0 && remove_idx < static_cast<int>(m_stage.size()))
                {
                    deferMainContextAction([this, remove_idx]() {
                        if (remove_idx < 0 || remove_idx >= static_cast<int>(m_stage.size()))
                            return;
                        m_stage[remove_idx].anim.unload();
                        m_stage[remove_idx].mesh.unload();
                        m_stage.erase(m_stage.begin() + remove_idx);
                        if (m_stage.empty())
                            m_selected_idx = -1;
                        else
                            m_selected_idx = std::min(m_selected_idx, static_cast<int>(m_stage.size()) - 1);
                        m_selected_group = -1;
                        m_has_last_hit = false;
                        refreshHighlights();
                    });
                }
            }
        }

        ImGui::Separator();

        if (ImGui::CollapsingHeader("Included Resource Files", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (ImGui::SmallButton("Import..."))
                deferMainContextAction([this]() { triggerImportDialog(RoxViewer::ImportFilterMode::AllRox); });
            ImGui::SameLine();
            if (ImGui::SmallButton("+ .rms"))
                deferMainContextAction([this]() { triggerImportDialog(RoxViewer::ImportFilterMode::RmsOnly, true); });
            ImGui::SameLine();
            if (ImGui::SmallButton(".rsh"))
                deferMainContextAction([this]() { triggerImportDialog(RoxViewer::ImportFilterMode::RshOnly); });
            ImGui::SameLine();
            if (ImGui::SmallButton(".ran"))
                deferMainContextAction([this]() { triggerImportDialog(RoxViewer::ImportFilterMode::RanOnly); });

            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputTextWithHint("##rms_filter", "Filter files...", m_filter, sizeof(m_filter));

            if (ImGui::BeginChild("RmsResourceBrowser", ImVec2(0.0f, 0.0f), true))
            {
                resourceTree().drawResourceBrowser(
                    active_files,
                    m_filter,
                    true,
                    true,
                    [this](const RoxViewer::FileEntry& entry, bool add_action) {
                        const std::string path = entry.relative_path;
                        if (entry.kind == RoxViewer::FileKind::Rms)
                        {
                            deferMainContextAction([this, path, add_action]() {
                                loadRmsOntoStage(path, add_action);
                                if (!add_action)
                                    onViewerFrameSelection();
                            });
                        }
                        else if (entry.kind == RoxViewer::FileKind::Rsh)
                        {
                            deferMainContextAction([this, path]() {
                                applyShaderToSelected(path, m_selected_group < 0, false);
                            });
                        }
                        else if (entry.kind == RoxViewer::FileKind::MaterialTxt)
                        {
                            deferMainContextAction([this, path]() {
                                applyMaterialTxtToSelected(path, m_selected_group < 0);
                            });
                        }
                        else if (entry.kind == RoxViewer::FileKind::Ran)
                        {
                            deferMainContextAction([this, path]() {
                                loadAnimOnSelected(path);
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
        return "RMS Mesh Turntable: Click .rms to load ('+' to add), .rsh to apply shader, .ran to preview animation, or Ctrl+O to import external files with auto-imported companions.";
    }

    std::vector<StageMesh> m_stage;
    int m_selected_idx;
    int m_selected_group;
    bool m_has_last_hit;
    float m_last_hit_dist;
    int m_last_hit_group;
    RoxMath::Vector3 m_last_hit_world_pos;
    RoxMath::Vector3 m_last_hit_world_normal;
    RoxMath::Vector3 m_last_hit_local_pos;
    RoxMath::Vector3 m_last_hit_local_normal;
    bool m_highlight_selected;
    char m_filter[128];
};

int main(int argc, char** argv)
{
    const RoxViewer::ViewerLaunchConfig cfg = RoxViewer::ViewerLaunchConfig::parseArgs(argc, argv);
    RmsTurntableApp app(cfg);
    app.startWindowed(0, 0, cfg.width, cfg.height, 0);
    return 0;
}
