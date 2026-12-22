#pragma once

#include "OrbitCamera.h"
#include <RoxMath/RoxQuaternion.h>
#include <RoxMath/RoxVector.h>
#include <RoxScene/RoxCamera.h>
#include <imgui.h>

namespace RoxViewer
{

enum class GizmoOp
{
    None,
    Translate,
    Rotate,
    Scale
};

enum class GizmoSpace
{
    Local,
    World
};

namespace GizmoHelper
{
    void composeMatrix(const RoxMath::Vector3& pos,
                       const RoxMath::Quaternion& rot,
                       const RoxMath::Vector3& scale,
                       float out16[16]);

    void decomposeMatrix(const float in16[16],
                         RoxMath::Vector3& out_pos,
                         RoxMath::Quaternion& out_rot,
                         RoxMath::Vector3& out_scale);

    bool manipulateTransform(const RoxScene::RoxCamera& cam,
                             const ImVec2& vp_pos,
                             const ImVec2& vp_size,
                             GizmoOp op,
                             GizmoSpace space,
                             bool snap_enabled,
                             float snap_val,
                             RoxMath::Vector3& pos,
                             RoxMath::Quaternion& rot,
                             RoxMath::Vector3& scale);

    bool drawViewCube(OrbitCamera& orbit_cam,
                      const RoxScene::RoxCamera& cam,
                      const ImVec2& vp_pos,
                      const ImVec2& vp_size);

    bool isGizmoBlockingCanvas();
}

} // namespace RoxViewer
