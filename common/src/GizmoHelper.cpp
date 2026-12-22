#include "rox_viewer/GizmoHelper.h"

#include <imgui.h>
#include <ImGuizmo.h>
#include <RoxMath/RoxMatrix.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace RoxViewer
{
namespace GizmoHelper
{

void composeMatrix(const RoxMath::Vector3& pos,
                   const RoxMath::Quaternion& rot,
                   const RoxMath::Vector3& scale,
                   float out16[16])
{
    RoxMath::Matrix4 m;
    m.identity();
    m.translate(pos).rotate(rot).scale(scale.x, scale.y, scale.z);
    std::memcpy(out16, m[0], 16 * sizeof(float));
}

void decomposeMatrix(const float in16[16],
                     RoxMath::Vector3& out_pos,
                     RoxMath::Quaternion& out_rot,
                     RoxMath::Vector3& out_scale)
{
    out_pos = RoxMath::Vector3(in16[12], in16[13], in16[14]);

    RoxMath::Vector3 bx(in16[0], in16[1], in16[2]);
    RoxMath::Vector3 by(in16[4], in16[5], in16[6]);
    RoxMath::Vector3 bz(in16[8], in16[9], in16[10]);

    const float sx = std::max(bx.length(), 1.0e-4f);
    const float sy = std::max(by.length(), 1.0e-4f);
    const float sz = std::max(bz.length(), 1.0e-4f);
    out_scale = RoxMath::Vector3(sx, sy, sz);

    bx /= sx;
    by /= sy;
    bz /= sz;

    RoxMath::Matrix4 rot_mat;
    rot_mat.identity();
    rot_mat[0][0] = bx.x; rot_mat[0][1] = bx.y; rot_mat[0][2] = bx.z;
    rot_mat[1][0] = by.x; rot_mat[1][1] = by.y; rot_mat[1][2] = by.z;
    rot_mat[2][0] = bz.x; rot_mat[2][1] = bz.y; rot_mat[2][2] = bz.z;

    out_rot = rot_mat.get_rot();
    out_rot.normalize();
}

bool manipulateTransform(const RoxScene::RoxCamera& cam,
                         const ImVec2& vp_pos,
                         const ImVec2& vp_size,
                         GizmoOp op,
                         GizmoSpace space,
                         bool snap_enabled,
                         float snap_val,
                         RoxMath::Vector3& pos,
                         RoxMath::Quaternion& rot,
                         RoxMath::Vector3& scale)
{
    if (op == GizmoOp::None || vp_size.x < 16.0f || vp_size.y < 16.0f)
        return false;

    ImGuizmo::OPERATION im_op = ImGuizmo::TRANSLATE;
    switch (op)
    {
    case GizmoOp::Translate: im_op = ImGuizmo::TRANSLATE; break;
    case GizmoOp::Rotate:    im_op = ImGuizmo::ROTATE;    break;
    case GizmoOp::Scale:     im_op = ImGuizmo::SCALE;     break;
    case GizmoOp::None:      return false;
    }

    const ImGuizmo::MODE im_mode = (space == GizmoSpace::Local || op == GizmoOp::Scale)
        ? ImGuizmo::LOCAL
        : ImGuizmo::WORLD;

    float view[16];
    float proj[16];
    float model[16];
    std::memcpy(view, cam.getViewMatrix()[0], sizeof(view));
    std::memcpy(proj, cam.getProjMatrix()[0], sizeof(proj));
    composeMatrix(pos, rot, scale, model);

    // Keep the fullscreen "gizmo" drawlist from ImGuizmo::BeginFrame() so IsHoveringWindow()
    // yields cleanly to the menu bar, toolbar pill, and bottom timeline bar.
    ImGuizmo::SetOrthographic(false);
    ImGuizmo::SetRect(vp_pos.x, vp_pos.y, vp_size.x, vp_size.y);

    float snap_arr[3] = { snap_val, snap_val, snap_val };
    if (op == GizmoOp::Rotate)
    {
        const float deg_snap = std::max(1.0f, snap_val * 60.0f);
        snap_arr[0] = snap_arr[1] = snap_arr[2] = deg_snap;
    }

    const bool changed = ImGuizmo::Manipulate(
        view,
        proj,
        im_op,
        im_mode,
        model,
        nullptr,
        snap_enabled ? snap_arr : nullptr);

    if (changed && ImGuizmo::IsUsing())
    {
        decomposeMatrix(model, pos, rot, scale);
        return true;
    }

    return false;
}

bool drawViewCube(OrbitCamera& orbit_cam,
                  const RoxScene::RoxCamera& cam,
                  const ImVec2& vp_pos,
                  const ImVec2& vp_size)
{
    if (vp_size.x < 160.0f || vp_size.y < 160.0f)
        return false;

    float view[16];
    float orig_view[16];
    float proj[16];
    std::memcpy(view, cam.getViewMatrix()[0], sizeof(view));
    std::memcpy(orig_view, view, sizeof(orig_view));
    std::memcpy(proj, cam.getProjMatrix()[0], sizeof(proj));

    RoxMath::Matrix4 id;
    id.identity();
    float identity_mat[16];
    std::memcpy(identity_mat, id[0], sizeof(identity_mat));

    ImGuizmo::SetRect(vp_pos.x, vp_pos.y, vp_size.x, vp_size.y);

    const float cube_size = 110.0f;
    const ImVec2 cube_pos(vp_pos.x + vp_size.x - cube_size - 14.0f, vp_pos.y + 34.0f);

    // 9-arg overload guarantees right-handed OpenGL projection matrix is initialized even when GizmoOp::None
    ImGuizmo::ViewManipulate(
        view,
        proj,
        ImGuizmo::TRANSLATE,
        ImGuizmo::LOCAL,
        identity_mat,
        orbit_cam.getDistance(),
        cube_pos,
        ImVec2(cube_size, cube_size),
        0x28101218);

    float max_diff = 0.0f;
    for (int i = 0; i < 16; ++i)
        max_diff = std::max(max_diff, std::fabs(view[i] - orig_view[i]));

    if (max_diff > 1.0e-4f)
    {
        orbit_cam.syncFromViewMatrix(view);
        return true;
    }

    return false;
}

bool isGizmoBlockingCanvas()
{
    return ImGuizmo::IsOver() ||
           ImGuizmo::IsUsing() ||
           ImGuizmo::IsViewManipulateHovered() ||
           ImGuizmo::IsUsingViewManipulate();
}

} // namespace GizmoHelper
} // namespace RoxViewer
