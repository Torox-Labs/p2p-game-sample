#include <rox_viewer/GizmoHelper.h>
#include <rox_viewer/ViewerAppBase.h>

#include <RoxFormats/RoxMesh.h>
#include <RoxLogger/RoxLogger.h>
#include <RoxMath/RoxConstants.h>
#include <RoxRender/RoxRender.h>
#include <RoxResources/RoxResources.h>
#include <RoxScene/RoxCamera.h>
#include <RoxScene/RoxMaterial.h>
#include <RoxScene/RoxMesh.h>
#include <RoxScene/RoxTexture.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <imgui.h>
#include <set>
#include <string>
#include <vector>

namespace
{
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
        std::vector<std::pair<std::string, std::string>> textures;
    };

    std::vector<MatRefInfo> parseRmsMaterialRefs(const char* resource_name)
    {
        std::vector<MatRefInfo> out;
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
                        if (sp.name == "rox_shader" || sp.name == "rox_material")
                            mr.shader_file = sp.value;
                    }
                    for (const RoxFormats::RmsMaterialChunk::TextureInfo& ti : m.textures)
                        mr.textures.emplace_back(ti.semantics, ti.filename);
                    out.push_back(std::move(mr));
                }
            }
        }
        buf.free();
        return out;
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
    };

    void prepareMeshMaterials(RoxScene::RoxMesh& mesh)
    {
        for (int i = 0; i < mesh.getGroupsCount(); ++i)
        {
            const RoxScene::RoxMaterial& mat_ro = mesh.getMaterial(i);
            const bool has_map_kd = mat_ro.getTextureIdx("map_Kd") >= 0;
            const bool has_diffuse = mat_ro.getTextureIdx("diffuse") >= 0;

            const char* sem = has_map_kd ? "map_Kd" : (has_diffuse ? "diffuse" : nullptr);
            RoxScene::RoxMaterial& mat = mesh.modifyMaterial(i);

            if (sem)
            {
                const auto& tex = mat_ro.getTexture(sem);
                const bool valid_tex = tex.isValid() && tex->getWidth() > 0;
                if (valid_tex)
                {
                    if (mat.getParamIdx("use_tex") >= 0)
                        mat.setParam("use_tex", 1.0f, 0.0f, 0.0f, 0.0f);
                }
                else
                {
                    mat.setTexture(sem, whiteTexture());
                    if (mat.getParamIdx("use_tex") >= 0)
                        mat.setParam("use_tex", 0.0f, 0.0f, 0.0f, 0.0f);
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

    bool loadRmsOntoStage(const std::string& resource_name, bool add_mode)
    {
        if (resource_name.empty())
            return false;

        StageMesh item;
        item.resource_name = resource_name;
        if (!item.mesh.load(resource_name.c_str()))
        {
            RoxLogger::log() << "[RMS] ERROR: Failed to load mesh '" << resource_name << "'\n";
            return false;
        }

        computeRestingNormalization(item);
        prepareMeshMaterials(item.mesh);
        item.summary = parseRmsSummary(resource_name.c_str());
        item.mat_refs = parseRmsMaterialRefs(resource_name.c_str());

        if (!add_mode)
        {
            for (StageMesh& old : m_stage)
                old.mesh.unload();
            m_stage.clear();
            m_has_last_hit = false;
            m_selected_group = -1;
        }
        else if (!m_stage.empty())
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
                         << ", base_scale=" << loaded.base_scale << ")\n";
        return true;
    }

    void onViewerInit() override
    {
        camera().setDefaults(RoxMath::Vector3(0.0f, 0.75f, 0.0f), 0.58f, 0.34f, 4.2f);
        setTurntableSpeedDeg(20.0f);

        const auto& args = getLaunchConfig().positional_args;
        if (!args.empty())
        {
            for (size_t i = 0; i < args.size(); ++i)
                loadRmsOntoStage(args[i], i > 0);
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
            item.mesh.unload();
        m_stage.clear();
    }

    void onViewerUpdate(unsigned int dt_ms) override
    {
        applyStageTransforms();
        for (StageMesh& item : m_stage)
        {
            if (item.visible)
                item.mesh.update(dt_ms);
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
        {
            active_files.insert(item.resource_name);
            for (const MatRefInfo& mr : item.mat_refs)
            {
                if (!mr.shader_file.empty())
                    active_files.insert(mr.shader_file);
                for (const auto& tex : mr.textures)
                {
                    if (!tex.second.empty())
                        active_files.insert(tex.second);
                }
            }
        }

        if (ImGui::CollapsingHeader("Canvas Scene Tree", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (m_stage.empty())
            {
                ImGui::TextDisabled("Turntable is empty. Click a .rms file below.");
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

                                if (g < static_cast<int>(item.mat_refs.size()) && !item.mat_refs[g].shader_file.empty())
                                {
                                    ImGui::TextColored(ImVec4(0.95f, 0.68f, 0.30f, 1.0f),
                                                       "[RSH] %s", item.mat_refs[g].shader_file.c_str());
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
                                }
                                ImGui::TreePop();
                            }
                            ImGui::PopID();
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
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputTextWithHint("##rms_filter", "Filter files...", m_filter, sizeof(m_filter));

            if (ImGui::BeginChild("RmsResourceBrowser", ImVec2(0.0f, 0.0f), true))
            {
                resourceTree().drawResourceBrowser(
                    active_files,
                    m_filter,
                    true,
                    false,
                    [this](const RoxViewer::FileEntry& entry, bool add_action) {
                        if (entry.kind == RoxViewer::FileKind::Rms)
                        {
                            const std::string path = entry.relative_path;
                            deferMainContextAction([this, path, add_action]() {
                                loadRmsOntoStage(path, add_action);
                                if (!add_action)
                                    onViewerFrameSelection();
                            });
                        }
                    });
            }
            ImGui::EndChild();
        }
    }

    const char* getViewerHelpText() const override
    {
        return "RMS Mesh Turntable: Click any .rms in Included Files to inspect, or click '+' to add multiple meshes to the stage.";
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
