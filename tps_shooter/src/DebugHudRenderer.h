#pragma once

#include "ArenaWorld.h"
#include "CharacterAnimator.h"
#include "TpsTypes.h"
#include "WeaponSystem.h"

#include <RoxRender/RoxDebugDraw.h>

namespace tps
{

class DebugHudRenderer
{
public:
    void release();

    void render3D(const CharacterAnimator& animator,
                  const ArenaWorld& arena,
                  const WeaponSystem& weapons,
                  const ToggleFlags& toggles);

    void render2D(unsigned int vpW,
                  unsigned int vpH,
                  const CharacterSimState& sim,
                  const AnimatorTelemetry& telemetry,
                  const WeaponSystem& weapons,
                  const ToggleFlags& toggles,
                  float adsBlend,
                  float recoilKick);

private:
    void drawWorldSkeleton(const RoxScene::RoxMesh& mesh,
                           const RoxMath::Vector4& boneColor,
                           const RoxMath::Vector4& jointColor,
                           bool drawExtras,
                           const RoxMath::Vector3& ikTargetWorld);

    void drawWireSphere(const RoxMath::Vector3& center,
                        float radius,
                        const RoxMath::Vector4& color);

    void drawRect(float x, float y, float w, float h, const RoxMath::Vector4& color);
    void drawRectOutline(float x, float y, float w, float h, const RoxMath::Vector4& color);

    RoxRender::RoxDebugDraw m_debug3d;
    RoxRender::RoxDebugDraw m_hud2d;
};

} // namespace tps
