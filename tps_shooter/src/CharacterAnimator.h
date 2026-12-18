#pragma once

#include "TpsTypes.h"

#include <RoxScene/RoxAnimation.h>
#include <RoxScene/RoxMesh.h>
#include <array>
#include <vector>

namespace tps
{

// Populates a SharedMesh with dynamic bone AABB bounds for skinned meshes
void populateSkinnedAabbExtends(RoxScene::SharedMesh& sm);

// Loads a skinned soldier mesh from resources with shoulder bounds and optional 2-bone left-hand CCD IK
bool loadSkinnedSoldierMesh(const char* filename, bool withIk, RoxScene::RoxMesh& outMesh);

class CharacterAnimator
{
public:
    bool init();
    void release();

    void setTransform(const RoxMath::Vector3& pos, float bodyYawRad);
    void triggerRecoil();

    void update(float dtSec,
                const CharacterSimState& sim,
                const ToggleFlags& toggles,
                const RoxMath::Vector3& foregripLocalOffset,
                bool fireTriggered,
                bool reloadTriggered,
                bool& outMagEventFired);

    void draw() const;

    void cycleTimeScale(int delta);
    void setTimeScale(float scale);
    float getTimeScale() const { return m_timeScale; }

    bool isReloading() const { return m_reloading; }
    float getIkBlend() const { return m_ikBlend; }

    const RoxScene::RoxMesh& getActiveMesh() const { return (m_ikBlend > 0.01f) ? m_meshIk : m_meshFk; }
    const RoxScene::RoxMesh& getFkMesh() const { return m_meshFk; }
    const RoxScene::RoxMesh& getIkMesh() const { return m_meshIk; }

    RoxMath::Vector3 getWeaponSocketWorldPos() const;
    RoxMath::Quaternion getWeaponSocketWorldRot() const;
    RoxMath::Vector3 getIkTargetWorldPos() const;

    const AnimatorTelemetry& getTelemetry() const { return m_telemetry; }

private:
    bool loadClip(const char* path, RoxScene::SharedAnimation& outShared);
    void buildBreathingClip();
    void applyLocoMask(RoxScene::RoxAnimationProxy& anim, bool maskLowerOnly);
    void applyUpperMask(RoxScene::RoxAnimationProxy& anim);
    void bindClipToLayer(RoxScene::RoxMesh& mesh,
                         RoxScene::RoxAnimationProxy& proxy,
                         const RoxScene::SharedAnimation& shared,
                         int layer,
                         bool lerp,
                         bool looped,
                         bool upperMask,
                         bool lowerMaskOnly);

    RoxScene::RoxMesh m_meshFk;
    RoxScene::RoxMesh m_meshIk;

    // Immutable shared animation assets (8 loco + 4 upper + 1 procedural breathing)
    std::array<RoxScene::SharedAnimation, 8> m_locoClips;
    RoxScene::SharedAnimation m_upperHipAim;
    RoxScene::SharedAnimation m_upperAdsAim;
    RoxScene::SharedAnimation m_upperReload;
    RoxScene::SharedAnimation m_upperRecoil;
    RoxScene::SharedAnimation m_breathClip;

    // Persistent proxies for layers 0..6 on FK and IK meshes:
    // 0=LocoOut, 1=LocoActive, 2=HipAim, 3=AdsAim, 4=Reload, 5=AdditiveRecoil, 6=BezierBreath
    std::array<RoxScene::RoxAnimationProxy, 7> m_fkLayers;
    std::array<RoxScene::RoxAnimationProxy, 7> m_ikLayers;

    // Cached bone indices
    int m_spineIdx = -1;
    int m_chestIdx = -1;
    int m_headIdx = -1;
    int m_handLIdx = -1;
    int m_weaponSocketIdx = -1;
    int m_ikTargetIdx = -1;

    // Cached float curve indices
    std::array<int, 8> m_footLCurveIdx;
    std::array<int, 8> m_footRCurveIdx;
    int m_magCurveIdx = -1;

    // State tracking
    LocomotionState m_currentLoco = LocomotionState::Idle;
    LocomotionState m_prevLoco = LocomotionState::Idle;
    float m_crossfadeT = 1.0f;
    float m_adsBlend = 0.0f;
    float m_prevAppliedPitch = 0.0f;
    bool m_lastMasking = true;
    bool m_reloading = false;
    float m_reloadElapsed = 0.0f;
    bool m_recoilActive = false;
    float m_recoilElapsed = 0.0f;
    float m_ikBlend = 0.0f;
    float m_timeScale = 1.0f;
    int m_speedIdx = 3; // 1.0x
    double m_animMsRemainder = 0.0;

    float m_prevFootL = 0.0f;
    float m_prevFootR = 0.0f;
    float m_prevMagVal = 0.0f;
    RoxMath::Vector3 m_lastIkTargetModel;
    AnimatorTelemetry m_telemetry;
};

} // namespace tps
