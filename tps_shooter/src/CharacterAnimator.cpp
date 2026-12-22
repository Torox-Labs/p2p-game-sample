#include "CharacterAnimator.h"

#include <RoxMath/RoxBezier.h>
#include <RoxResources/RoxResources.h>
#include <algorithm>
#include <cmath>
#include <iostream>

namespace tps
{

namespace
{
const char* kLowerBones[] = {
    "root", "pelvis", "thigh_l", "shin_l", "foot_l", "thigh_r", "shin_r", "foot_r"
};

const char* kUpperBones[] = {
    "spine", "chest", "neck", "head",
    "shoulder_l", "upper_arm_l", "forearm_l", "hand_l",
    "shoulder_r", "upper_arm_r", "forearm_r", "hand_r", "weapon_socket"
};

const char* kLocoClipPaths[8] = {
    "anims/idle.ran",
    "anims/walk_fwd.ran",
    "anims/run_fwd.ran",
    "anims/strafe_left.ran",
    "anims/strafe_right.ran",
    "anims/crouch_idle.ran",
    "anims/crouch_walk.ran",
    "anims/jump_air.ran"
};

constexpr float kSpeedScales[6] = { 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
constexpr float kCrossfadeSec = 0.20f;
constexpr float kReloadDurSec = 1.50f;
constexpr float kRecoilDurSec = 0.22f;

float smoothstep01(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

bool isPhaseMatchedLoco(LocomotionState s)
{
    return s == LocomotionState::WalkFwd ||
           s == LocomotionState::RunFwd ||
           s == LocomotionState::StrafeLeft ||
           s == LocomotionState::StrafeRight ||
           s == LocomotionState::CrouchWalk;
}

RoxMath::Quaternion conjugatePitchToBoneLocal(const RoxMath::Quaternion& unpitchedModelRot, float pitchRad)
{
    const RoxMath::Quaternion qPitch(RoxMath::AngleRad(pitchRad), RoxMath::AngleRad(0.0f), RoxMath::AngleRad(0.0f));
    const RoxMath::Quaternion invModel = RoxMath::Quaternion::invert(unpitchedModelRot);
    RoxMath::Quaternion qLocal = invModel * qPitch * unpitchedModelRot;
    return qLocal.normalize();
}
} // namespace

void populateSkinnedAabbExtends(RoxScene::SharedMesh& sm)
{
    sm.aabb_bone_extends.clear();
    if (sm.skeleton.getBonesCount() <= 0)
        return;

    struct ExtSpec { const char* name; float radius; };
    const ExtSpec specs[] = {
        { "pelvis", 0.24f },
        { "chest",  0.26f },
        { "head",   0.20f },
        { "hand_l", 0.12f },
        { "hand_r", 0.12f },
        { "foot_l", 0.14f },
        { "foot_r", 0.14f }
    };
    for (const ExtSpec& sp : specs)
    {
        const int idx = sm.skeleton.getBoneIdx(sp.name);
        if (idx >= 0)
            sm.aabb_bone_extends.push_back({ idx, sp.radius });
    }
}

bool loadSkinnedSoldierMesh(const char* filename, bool withIk, RoxScene::RoxMesh& outMesh)
{
    RoxMemory::RoxTmpBufferRef data = RoxResources::readData(filename);
    if (!data.getData() || data.getSize() == 0)
    {
        std::cerr << "[CharacterAnimator] Failed to read mesh resource: " << filename << std::endl;
        return false;
    }

    RoxScene::SharedMesh sm;
    const bool ok = RoxScene::RoxMesh::loadRms(sm, data, filename);
    data.free();
    if (!ok)
    {
        std::cerr << "[CharacterAnimator] Failed to parse RMS mesh: " << filename << std::endl;
        return false;
    }

    populateSkinnedAabbExtends(sm);

    // Subtle procedural shoulder follow bounds
    const int shL = sm.skeleton.getBoneIdx("shoulder_l");
    const int uaL = sm.skeleton.getBoneIdx("upper_arm_l");
    const int shR = sm.skeleton.getBoneIdx("shoulder_r");
    const int uaR = sm.skeleton.getBoneIdx("upper_arm_r");
    if (shL >= 0 && uaL >= 0)
        sm.skeleton.addBound(shL, uaL, 0.25f, false, true);
    if (shR >= 0 && uaR >= 0)
        sm.skeleton.addBound(shR, uaR, 0.25f, false, true);

    if (withIk)
    {
        const int targetIdx  = sm.skeleton.getBoneIdx("ik_hand_l_target");
        const int handLIdx   = sm.skeleton.getBoneIdx("hand_l");
        const int forearmL   = sm.skeleton.getBoneIdx("forearm_l");
        const int upperArmL  = sm.skeleton.getBoneIdx("upper_arm_l");
        if (targetIdx >= 0 && handLIdx >= 0 && forearmL >= 0 && upperArmL >= 0)
        {
            const int ikIdx = sm.skeleton.addIk(targetIdx, handLIdx, 16, 0.45f);
            // Child-to-parent order, without limit_xyz to avoid asinf NaN edge cases
            sm.skeleton.addIkLink(ikIdx, forearmL);
            sm.skeleton.addIkLink(ikIdx, upperArmL);
        }
    }

    outMesh.unload();
    outMesh.create(sm);
    return outMesh.getBonesCount() > 0;
}

bool CharacterAnimator::loadClip(const char* path, RoxScene::SharedAnimation& outShared)
{
    RoxMemory::RoxTmpBufferRef data = RoxResources::readData(path);
    if (!data.getData() || data.getSize() == 0)
    {
        std::cerr << "[CharacterAnimator] Failed to read animation: " << path << std::endl;
        return false;
    }
    const bool ok = RoxScene::RoxAnimation::loadRan(outShared, data, path);
    data.free();
    if (!ok)
        std::cerr << "[CharacterAnimator] Failed to parse RAN animation: " << path << std::endl;
    return ok;
}

void CharacterAnimator::buildBreathingClip()
{
    m_breathClip.release();
    const int spine = m_breathClip.anim.addBone("spine");
    const int chest = m_breathClip.anim.addBone("chest");

    const RoxMath::RoxBezier ease(0.42f, 0.0f, 0.58f, 1.0f);
    const RoxMath::Quaternion spineInhale(RoxMath::AngleRad(-0.025f), RoxMath::AngleRad(0.0f), RoxMath::AngleRad(0.0f));
    const RoxMath::Quaternion chestInhale(RoxMath::AngleRad(-0.045f), RoxMath::AngleRad(0.0f), RoxMath::AngleRad(0.0f));
    const RoxMath::Quaternion id;

    m_breathClip.anim.addBoneRotFrame(spine, 0, id, ease);
    m_breathClip.anim.addBoneRotFrame(spine, 1400, spineInhale, ease);
    m_breathClip.anim.addBoneRotFrame(spine, 2800, id, ease);

    m_breathClip.anim.addBoneRotFrame(chest, 0, id, ease);
    m_breathClip.anim.addBoneRotFrame(chest, 1400, chestInhale, ease);
    m_breathClip.anim.addBoneRotFrame(chest, 2800, id, ease);
}

void CharacterAnimator::applyLocoMask(RoxScene::RoxAnimationProxy& anim, bool maskLowerOnly)
{
    if (!anim.isValid())
        return;

    if (maskLowerOnly)
    {
        anim->maskAll(false);
        for (const char* b : kLowerBones)
            anim->addMask(b, true);
    }
    else
    {
        anim->maskAll(true);
    }
}

void CharacterAnimator::applyUpperMask(RoxScene::RoxAnimationProxy& anim)
{
    if (!anim.isValid())
        return;

    anim->maskAll(false);
    for (const char* b : kUpperBones)
        anim->addMask(b, true);
}

void CharacterAnimator::bindClipToLayer(RoxScene::RoxMesh& mesh,
                                        RoxScene::RoxAnimationProxy& proxy,
                                        const RoxScene::SharedAnimation& shared,
                                        int layer,
                                        bool lerp,
                                        bool looped,
                                        bool upperMask,
                                        bool lowerMaskOnly)
{
    RoxScene::RoxAnimation a;
    a.create(shared);
    a.setLoop(looped);
    a.setWeight(1.0f);
    a.setSpeed(1.0f);
    proxy = RoxScene::RoxAnimationProxy(a);
    if (upperMask)
        applyUpperMask(proxy);
    else
        applyLocoMask(proxy, lowerMaskOnly);
    mesh.setAnim(proxy, layer, lerp);
}

bool CharacterAnimator::init()
{
    m_footLCurveIdx.fill(-1);
    m_footRCurveIdx.fill(-1);

    if (!loadSkinnedSoldierMesh("soldier.rms", false, m_meshFk))
        return false;
    if (!loadSkinnedSoldierMesh("soldier.rms", true, m_meshIk))
        return false;

    m_spineIdx = m_meshFk.getBoneIdx("spine");
    m_chestIdx = m_meshFk.getBoneIdx("chest");
    m_headIdx = m_meshFk.getBoneIdx("head");
    m_handLIdx = m_meshFk.getBoneIdx("hand_l");
    m_weaponSocketIdx = m_meshFk.getBoneIdx("weapon_socket");
    m_ikTargetIdx = m_meshIk.getBoneIdx("ik_hand_l_target");

    for (int i = 0; i < 8; ++i)
    {
        if (!loadClip(kLocoClipPaths[i], m_locoClips[i]))
            return false;
        m_footLCurveIdx[i] = m_locoClips[i].anim.getCurveIdx("foot_l");
        m_footRCurveIdx[i] = m_locoClips[i].anim.getCurveIdx("foot_r");
    }

    if (!loadClip("anims/upper_hip_aim.ran", m_upperHipAim))
        return false;
    if (!loadClip("anims/upper_ads_aim.ran", m_upperAdsAim))
        return false;
    if (!loadClip("anims/upper_reload.ran", m_upperReload))
        return false;
    if (!loadClip("anims/upper_fire_recoil.ran", m_upperRecoil))
        return false;
    m_magCurveIdx = m_upperReload.anim.getCurveIdx("mag_event");

    buildBreathingClip();

    // Pre-register layers 0..6 in strictly ascending order on both FK and IK meshes
    m_currentLoco = LocomotionState::Idle;
    m_prevLoco = LocomotionState::Idle;
    m_crossfadeT = 1.0f;
    m_adsBlend = 0.0f;
    m_prevAppliedPitch = 0.0f;
    m_lastMasking = true;
    m_reloading = false;
    m_recoilActive = false;
    m_ikBlend = 0.0f;
    m_animMsRemainder = 0.0;

    auto setupMesh = [&](RoxScene::RoxMesh& m, std::array<RoxScene::RoxAnimationProxy, 7>& L)
    {
        bindClipToLayer(m, L[0], m_locoClips[0], 0, true,  true,  false, true);
        bindClipToLayer(m, L[1], m_locoClips[0], 1, true,  true,  false, true);
        bindClipToLayer(m, L[2], m_upperHipAim,  2, true,  true,  true,  false);
        bindClipToLayer(m, L[3], m_upperAdsAim,  3, true,  true,  true,  false);
        bindClipToLayer(m, L[4], m_upperReload,  4, true,  false, true,  false);
        bindClipToLayer(m, L[5], m_upperRecoil,  5, false, false, true,  false);
        bindClipToLayer(m, L[6], m_breathClip,   6, false, true,  true,  false);

        L[0]->setWeight(0.0f);
        L[1]->setWeight(1.0f);
        L[2]->setWeight(1.0f);
        L[3]->setWeight(0.0f);
        L[4]->setWeight(0.0f);
        L[5]->setWeight(0.0f);
        L[6]->setWeight(0.35f);
    };

    setupMesh(m_meshFk, m_fkLayers);
    setupMesh(m_meshIk, m_ikLayers);

    // Run one zero-dt update so skeleton world positions are immediately valid
    m_meshFk.update(0);
    m_meshIk.update(0);
    m_lastIkTargetModel = m_meshFk.getBonePos(m_handLIdx, true);
    return true;
}

void CharacterAnimator::release()
{
    m_meshFk.unload();
    m_meshIk.unload();
    for (auto& c : m_locoClips) c.release();
    m_upperHipAim.release();
    m_upperAdsAim.release();
    m_upperReload.release();
    m_upperRecoil.release();
    m_breathClip.release();
}

void CharacterAnimator::setTransform(const RoxMath::Vector3& pos, float bodyYawRad)
{
    const RoxMath::Quaternion rot(RoxMath::AngleRad(0.0f), RoxMath::AngleRad(bodyYawRad), RoxMath::AngleRad(0.0f));
    m_meshFk.setPos(pos);
    m_meshFk.setRot(rot);
    m_meshIk.setPos(pos);
    m_meshIk.setRot(rot);
}

void CharacterAnimator::triggerRecoil()
{
    m_recoilActive = true;
    m_recoilElapsed = 0.0f;
    m_meshFk.setAnimTime(0, 5);
    m_meshIk.setAnimTime(0, 5);
    m_fkLayers[5]->setWeight(1.0f);
    m_ikLayers[5]->setWeight(1.0f);
    m_telemetry.layerWeights[5] = 1.0f;
}

void CharacterAnimator::cycleTimeScale(int delta)
{
    m_speedIdx = std::clamp(m_speedIdx + delta, 0, 5);
    m_timeScale = kSpeedScales[m_speedIdx];
}

void CharacterAnimator::setTimeScale(float scale)
{
    m_timeScale = std::clamp(scale, 0.1f, 3.0f);
}

void CharacterAnimator::update(float dtSec,
                               const CharacterSimState& sim,
                               const ToggleFlags& toggles,
                               const RoxMath::Vector3& foregripLocalOffset,
                               bool fireTriggered,
                               bool reloadTriggered,
                               bool& outMagEventFired)
{
    outMagEventFired = false;
    const float clampedDt = std::max(dtSec, 0.0f);
    const float scaledDtSec = clampedDt * m_timeScale;

    // Accumulate fractional milliseconds so high FPS / slow-mo 0.25x never lose time or stutter
    m_animMsRemainder += static_cast<double>(scaledDtSec) * 1000.0;
    const unsigned int scaledDtMs = static_cast<unsigned int>(m_animMsRemainder);
    m_animMsRemainder -= static_cast<double>(scaledDtMs);

    // 1. Masking toggle (F3)
    if (toggles.masking != m_lastMasking)
    {
        m_lastMasking = toggles.masking;
        applyLocoMask(m_fkLayers[0], m_lastMasking);
        applyLocoMask(m_fkLayers[1], m_lastMasking);
        applyLocoMask(m_ikLayers[0], m_lastMasking);
        applyLocoMask(m_ikLayers[1], m_lastMasking);
    }

    // 2. Smooth locomotion state crossfade (layers 0 <-> 1) with mid-fade reversal & phase matching
    if (sim.loco != m_currentLoco)
    {
        if (m_crossfadeT < 0.99f && sim.loco == m_prevLoco)
        {
            // Returning to outgoing clip mid-fade: cleanly swap L0 & L1 instead of popping
            const unsigned int t0Fk = m_meshFk.getAnimTime(0);
            const unsigned int t1Fk = m_meshFk.getAnimTime(1);
            const unsigned int t0Ik = m_meshIk.getAnimTime(0);
            const unsigned int t1Ik = m_meshIk.getAnimTime(1);
            const float s0 = m_fkLayers[0]->getSpeed();
            const float s1 = m_fkLayers[1]->getSpeed();

            const int newIdx = static_cast<int>(sim.loco);
            const int oldIdx = static_cast<int>(m_currentLoco);
            bindClipToLayer(m_meshFk, m_fkLayers[0], m_locoClips[oldIdx], 0, true, (m_currentLoco != LocomotionState::JumpAir), false, toggles.masking);
            bindClipToLayer(m_meshFk, m_fkLayers[1], m_locoClips[newIdx], 1, true, (sim.loco != LocomotionState::JumpAir), false, toggles.masking);
            m_meshFk.setAnimTime(t1Fk, 0);
            m_meshFk.setAnimTime(t0Fk, 1);
            m_fkLayers[0]->setSpeed(s1);
            m_fkLayers[1]->setSpeed(s0);

            bindClipToLayer(m_meshIk, m_ikLayers[0], m_locoClips[oldIdx], 0, true, (m_currentLoco != LocomotionState::JumpAir), false, toggles.masking);
            bindClipToLayer(m_meshIk, m_ikLayers[1], m_locoClips[newIdx], 1, true, (sim.loco != LocomotionState::JumpAir), false, toggles.masking);
            m_meshIk.setAnimTime(t1Ik, 0);
            m_meshIk.setAnimTime(t0Ik, 1);
            m_ikLayers[0]->setSpeed(s1);
            m_ikLayers[1]->setSpeed(s0);

            m_prevLoco = m_currentLoco;
            m_currentLoco = sim.loco;
            m_crossfadeT = 1.0f - m_crossfadeT;
        }
        else
        {
            const bool keepCurrent = (m_crossfadeT >= 0.5f);
            const LocomotionState outgoingState = keepCurrent ? m_currentLoco : m_prevLoco;
            const int outLayer = keepCurrent ? 1 : 0;
            const int oldIdx = static_cast<int>(outgoingState);
            const int newIdx = static_cast<int>(sim.loco);

            const unsigned int oldTimeFk = m_meshFk.getAnimTime(outLayer);
            const unsigned int oldTimeIk = m_meshIk.getAnimTime(outLayer);
            const float oldSpeed = m_fkLayers[outLayer]->getSpeed();

            unsigned int startTime = 0;
            if (isPhaseMatchedLoco(outgoingState) && isPhaseMatchedLoco(sim.loco))
            {
                const unsigned int oldDur = m_locoClips[oldIdx].anim.getDuration();
                const unsigned int newDur = m_locoClips[newIdx].anim.getDuration();
                if (oldDur > 0 && newDur > 0)
                {
                    const float phase = static_cast<float>(oldTimeFk % oldDur) / static_cast<float>(oldDur);
                    startTime = static_cast<unsigned int>(phase * static_cast<float>(newDur));
                }
            }

            bindClipToLayer(m_meshFk, m_fkLayers[0], m_locoClips[oldIdx], 0, true, (outgoingState != LocomotionState::JumpAir), false, toggles.masking);
            bindClipToLayer(m_meshFk, m_fkLayers[1], m_locoClips[newIdx], 1, true, (sim.loco != LocomotionState::JumpAir), false, toggles.masking);
            m_meshFk.setAnimTime(oldTimeFk, 0);
            m_meshFk.setAnimTime(startTime, 1);
            m_fkLayers[0]->setSpeed(oldSpeed);

            bindClipToLayer(m_meshIk, m_ikLayers[0], m_locoClips[oldIdx], 0, true, (outgoingState != LocomotionState::JumpAir), false, toggles.masking);
            bindClipToLayer(m_meshIk, m_ikLayers[1], m_locoClips[newIdx], 1, true, (sim.loco != LocomotionState::JumpAir), false, toggles.masking);
            m_meshIk.setAnimTime(oldTimeIk, 0);
            m_meshIk.setAnimTime(startTime, 1);
            m_ikLayers[0]->setSpeed(oldSpeed);

            m_prevLoco = outgoingState;
            m_currentLoco = sim.loco;
            m_crossfadeT = 0.0f;
            m_prevFootL = 0.0f;
            m_prevFootR = 0.0f;
        }
    }

    // Match playback speed to actual ground speed & reverse walk_fwd when walking backward (S)
    float locoSpeed = 1.0f;
    if (isPhaseMatchedLoco(m_currentLoco))
    {
        locoSpeed = (sim.moveSpeedNorm > 0.01f) ? std::clamp(sim.moveSpeedNorm, 0.55f, 1.35f) : 1.0f;
        if (sim.movingBackward && (m_currentLoco == LocomotionState::WalkFwd || m_currentLoco == LocomotionState::CrouchWalk))
            locoSpeed = -locoSpeed;
    }
    m_fkLayers[1]->setSpeed(locoSpeed);
    m_ikLayers[1]->setSpeed(locoSpeed);

    m_crossfadeT = std::min(1.0f, m_crossfadeT + scaledDtSec / kCrossfadeSec);
    const float wLoco1 = smoothstep01(m_crossfadeT);
    const float wLoco0 = 1.0f - wLoco1;

    // 3. Smooth Hip <-> ADS upper-body blend (layers 2 & 3, never hard-swaps!)
    const float targetAds = sim.ads ? 1.0f : 0.0f;
    const float adsRate = 1.0f - std::exp(-12.0f * clampedDt);
    m_adsBlend += (targetAds - m_adsBlend) * adsRate;
    if (std::fabs(m_adsBlend - targetAds) < 0.002f)
        m_adsBlend = targetAds;

    // 4. Reload (layer 4)
    if (reloadTriggered && !m_reloading)
    {
        m_reloading = true;
        m_reloadElapsed = 0.0f;
        m_prevMagVal = 0.0f;
        m_meshFk.setAnimTime(0, 4);
        m_meshIk.setAnimTime(0, 4);
    }

    float wReload = 0.0f;
    if (m_reloading)
    {
        m_reloadElapsed += scaledDtSec;
        if (m_reloadElapsed < 0.14f)
            wReload = smoothstep01(m_reloadElapsed / 0.14f);
        else if (m_reloadElapsed > kReloadDurSec - 0.20f)
            wReload = smoothstep01(std::max(0.0f, (kReloadDurSec - m_reloadElapsed) / 0.20f));
        else
            wReload = 1.0f;

        if (m_magCurveIdx >= 0)
        {
            const unsigned int rTimeMs = static_cast<unsigned int>(std::min(m_reloadElapsed, kReloadDurSec) * 1000.0f);
            const float magVal = m_upperReload.anim.getCurve(m_magCurveIdx, rTimeMs, false);
            if (magVal > 0.65f && m_prevMagVal <= 0.65f)
            {
                outMagEventFired = true;
                m_telemetry.magEventTriggered = true;
            }
            m_prevMagVal = magVal;
        }

        if (m_reloadElapsed >= kReloadDurSec)
        {
            m_reloading = false;
            wReload = 0.0f;
            m_prevMagVal = 0.0f;
        }
    }
    else
    {
        m_telemetry.magEventTriggered = false;
    }

    // Keep upper lerp weights summing to 1.0 whenever masking is enabled (wHip + wAds + wRel == 1.0)
    const float wRel = toggles.masking ? wReload : 0.0f;
    const float upperAvail = toggles.masking ? (1.0f - wRel) : 0.0f;
    const float wAds = upperAvail * m_adsBlend;
    const float wHip = upperAvail * (1.0f - m_adsBlend);

    // 5. Additive fire recoil (layer 5)
    if (fireTriggered)
        triggerRecoil();

    float wRecoil = 0.0f;
    if (m_recoilActive)
    {
        m_recoilElapsed += scaledDtSec;
        if (m_recoilElapsed < kRecoilDurSec)
            wRecoil = 1.0f;
        else
            m_recoilActive = false;
    }

    // 6. Procedural Bezier breathing (layer 6, additive)
    const float wBreath = 0.35f + (0.15f - 0.35f) * m_adsBlend;

    auto setWeights = [&](std::array<RoxScene::RoxAnimationProxy, 7>& L)
    {
        L[0]->setWeight(wLoco0);
        L[1]->setWeight(wLoco1);
        L[2]->setWeight(wHip);
        L[3]->setWeight(wAds);
        L[4]->setWeight(wRel);
        L[5]->setWeight(wRecoil);
        L[6]->setWeight(wBreath);
    };
    setWeights(m_fkLayers);
    setWeights(m_ikLayers);

    // 7. Character-space aim pitch overrides (F4) — avoids sideways roll on yawed spine/chest bones
    const float p = (toggles.aimPitch && toggles.masking) ? sim.aimPitch : 0.0f;
    RoxMath::Quaternion dSpine, dChest, dHead;
    if (std::fabs(p) > 1.0e-4f && m_spineIdx >= 0 && m_chestIdx >= 0 && m_headIdx >= 0)
    {
        const RoxMath::Quaternion rSpine = RoxMath::Quaternion(RoxMath::AngleRad(-m_prevAppliedPitch * 0.30f), RoxMath::AngleRad(0.0f), RoxMath::AngleRad(0.0f)) * m_meshFk.getBoneRot(m_spineIdx, true);
        const RoxMath::Quaternion rChest = RoxMath::Quaternion(RoxMath::AngleRad(-m_prevAppliedPitch * 0.75f), RoxMath::AngleRad(0.0f), RoxMath::AngleRad(0.0f)) * m_meshFk.getBoneRot(m_chestIdx, true);
        const RoxMath::Quaternion rHead  = RoxMath::Quaternion(RoxMath::AngleRad(-m_prevAppliedPitch * 1.00f), RoxMath::AngleRad(0.0f), RoxMath::AngleRad(0.0f)) * m_meshFk.getBoneRot(m_headIdx, true);

        dSpine = conjugatePitchToBoneLocal(rSpine, p * 0.30f);
        dChest = conjugatePitchToBoneLocal(rChest, p * 0.45f);
        dHead  = conjugatePitchToBoneLocal(rHead,  p * 0.25f);
    }

    auto applyPitch = [&](RoxScene::RoxMesh& m)
    {
        if (m_spineIdx >= 0) m.setBoneRot(m_spineIdx, dSpine, true);
        if (m_chestIdx >= 0) m.setBoneRot(m_chestIdx, dChest, true);
        if (m_headIdx  >= 0) m.setBoneRot(m_headIdx,  dHead,  true);
    };
    applyPitch(m_meshFk);
    applyPitch(m_meshIk);
    m_prevAppliedPitch = p;

    // 8. Evaluate FK mesh first
    m_meshFk.update(scaledDtMs);
    const RoxMath::Vector3 sockModelPos = m_meshFk.getBonePos(m_weaponSocketIdx, true);
    const RoxMath::Quaternion sockModelRot = m_meshFk.getBoneRot(m_weaponSocketIdx, true);
    const RoxMath::Vector3 fkHandLModel = m_meshFk.getBonePos(m_handLIdx, true);
    const RoxMath::Vector3 foregripModel = sockModelPos + sockModelRot.rotate(foregripLocalOffset);

    // 9. Left-hand CCD IK blend (F5) — release left hand smoothly during middle of reload
    float targetIk = (toggles.ikEnabled && toggles.masking) ? 1.0f : 0.0f;
    if (m_reloading && m_reloadElapsed > 0.08f && m_reloadElapsed < kReloadDurSec - 0.16f)
        targetIk = 0.0f;

    const float blendRate = 1.0f - std::exp(-12.0f * clampedDt);
    m_ikBlend += (targetIk - m_ikBlend) * blendRate;
    if (std::fabs(m_ikBlend - targetIk) < 0.002f)
        m_ikBlend = targetIk;

    m_lastIkTargetModel = RoxMath::Vector3::lerp(fkHandLModel, foregripModel, m_ikBlend);
    if (m_ikTargetIdx >= 0)
        m_meshIk.setBonePos(m_ikTargetIdx, m_lastIkTargetModel, false);

    m_meshIk.update(scaledDtMs);

    // 10. Sample locomotion footstep float curves
    const int locoIdx = static_cast<int>(m_currentLoco);
    const unsigned int locoTimeMs = m_meshFk.getAnimTime(1);
    if (m_footLCurveIdx[locoIdx] >= 0)
    {
        const float v = m_locoClips[locoIdx].anim.getCurve(m_footLCurveIdx[locoIdx], locoTimeMs, true);
        if (v > 0.65f && m_prevFootL <= 0.65f)
            ++m_telemetry.footstepCount;
        m_prevFootL = v;
    }
    if (m_footRCurveIdx[locoIdx] >= 0)
    {
        const float v = m_locoClips[locoIdx].anim.getCurve(m_footRCurveIdx[locoIdx], locoTimeMs, true);
        if (v > 0.65f && m_prevFootR <= 0.65f)
            ++m_telemetry.footstepCount;
        m_prevFootR = v;
    }

    // 11. Update telemetry & FK vs IK error metric
    const RoxMath::Vector3 ikHandLModel = m_meshIk.getBonePos(m_handLIdx, true);
    m_telemetry.loco = m_currentLoco;
    m_telemetry.layerWeights[0] = wLoco0;
    m_telemetry.layerWeights[1] = wLoco1;
    m_telemetry.layerWeights[2] = wHip;
    m_telemetry.layerWeights[3] = wAds;
    m_telemetry.layerWeights[4] = wRel;
    m_telemetry.layerWeights[5] = wRecoil;
    m_telemetry.layerWeights[6] = wBreath;
    m_telemetry.masking = toggles.masking;
    m_telemetry.aimPitch = toggles.aimPitch;
    m_telemetry.ikEnabled = toggles.ikEnabled;
    m_telemetry.ikBlend = m_ikBlend;
    m_telemetry.fkError = (fkHandLModel - foregripModel).length();
    m_telemetry.ikError = (ikHandLModel - foregripModel).length();
    m_telemetry.speedScale = m_timeScale;
}

void CharacterAnimator::draw() const
{
    getActiveMesh().draw();
}

RoxMath::Vector3 CharacterAnimator::getWeaponSocketWorldPos() const
{
    return getActiveMesh().getBonePos(m_weaponSocketIdx, false);
}

RoxMath::Quaternion CharacterAnimator::getWeaponSocketWorldRot() const
{
    return getActiveMesh().getBoneRot(m_weaponSocketIdx, false);
}

RoxMath::Vector3 CharacterAnimator::getIkTargetWorldPos() const
{
    return getActiveMesh().internal().getTransform().transformVec(m_lastIkTargetModel);
}

} // namespace tps
