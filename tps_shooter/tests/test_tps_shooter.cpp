#include "ArenaWorld.h"
#include "CharacterAnimator.h"
#include "InputState.h"
#include "PlayerController.h"
#include "ThirdPersonCamera.h"
#include "TpsTypes.h"
#include "WeaponSystem.h"

#include <RoxRender/IRoxRenderAPI.h>
#include <RoxResources/RoxResources.h>
#include <RoxScene/RoxAnimation.h>
#include <RoxScene/RoxMesh.h>

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace
{

class NullRenderApi final : public RoxRender::IRoxRenderAPI
{
public:
    int createVertexBuffer(const void*, uint, uint, RoxRender::RoxVBO::USAGE_HINT) override { return 0; }
    void draw(const State&) override {}
};

class RenderApiGuard
{
public:
    explicit RenderApiGuard(RoxRender::IRoxRenderAPI* api)
        : m_prev(&RoxRender::getAPIInterface())
    {
        RoxRender::setRenderAPI(api);
    }
    ~RenderApiGuard()
    {
        RoxRender::setRenderAPI(m_prev);
    }

private:
    RoxRender::IRoxRenderAPI* m_prev;
};

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, const std::string& detail = "")
{
    if (!cond)
    {
        std::cerr << "  [FAIL] " << expr;
        if (!detail.empty())
            std::cerr << " (" << detail << ")";
        std::cerr << std::endl;
        ++g_failed;
    }
}

#define EXPECT(cond) check((cond), #cond)
#define EXPECT_MSG(cond, msg) check((cond), #cond, (msg))

bool checkSkeletonFinite(const RoxScene::RoxMesh& mesh)
{
    for (int i = 0; i < mesh.getBonesCount(); ++i)
    {
        if (!tps::isFiniteVec3(mesh.getBonePos(i, true))) return false;
        if (!tps::isFiniteQuat(mesh.getBoneRot(i, true))) return false;
    }
    return true;
}

void runTest(const char* name, void (*fn)())
{
    const int prevFailed = g_failed;
    fn();
    if (g_failed == prevFailed)
    {
        std::cout << "[PASS] " << name << std::endl;
        ++g_passed;
    }
    else
    {
        std::cout << "[FAIL] " << name << " (" << (g_failed - prevFailed) << " assertions failed)" << std::endl;
    }
}

// 1. Asset loading & rig invariants
void testAssetLoading()
{
    const char* rmsFiles[] = {
        "soldier.rms", "target_dummy.rms", "rifle.rms", "sniper_rifle.rms",
        "arena_floor.rms", "cover_box.rms", "pillar.rms"
    };
    for (const char* f : rmsFiles)
    {
        RoxScene::RoxMesh m;
        EXPECT_MSG(m.load(f), std::string("load ") + f);
        EXPECT_MSG(m.getGroupsCount() > 0, std::string("groups ") + f);
        if (std::string(f) == "soldier.rms" || std::string(f) == "target_dummy.rms")
        {
            EXPECT_MSG(m.getBonesCount() == 22, std::string("bones==22 ") + f);
            const auto& sk = m.getSkeleton();
            EXPECT_MSG(!sk.hasOriginalRot(), std::string("identity bind rots ") + f);
            for (int i = 0; i < sk.getBonesCount(); ++i)
                EXPECT(sk.getBoneParentIdx(i) < i);
        }
        m.unload();
    }

    const char* ranFiles[] = {
        "anims/idle.ran", "anims/walk_fwd.ran", "anims/run_fwd.ran",
        "anims/strafe_left.ran", "anims/strafe_right.ran",
        "anims/crouch_idle.ran", "anims/crouch_walk.ran", "anims/jump_air.ran",
        "anims/upper_hip_aim.ran", "anims/upper_ads_aim.ran",
        "anims/upper_reload.ran", "anims/upper_fire_recoil.ran",
        "anims/hit_react.ran", "anims/knockdown.ran"
    };
    for (const char* f : ranFiles)
    {
        RoxScene::RoxAnimation a;
        EXPECT_MSG(a.load(f), std::string("load ") + f);
        EXPECT_MSG(a.getDuration() > 0, std::string("duration>0 ") + f);
        a.unload();
    }
}

// 2. Locomotion crossfade & footstep float curves
void testLocomotionCrossfadeAndCurves()
{
    tps::CharacterAnimator anim;
    EXPECT(anim.init());

    tps::CharacterSimState sim;
    tps::ToggleFlags toggles;
    const RoxMath::Vector3 foregrip(0.0f, -0.01f, -0.30f);
    bool magFired = false;

    sim.loco = tps::LocomotionState::Idle;
    anim.update(0.05f, sim, toggles, foregrip, false, false, magFired);
    EXPECT(checkSkeletonFinite(anim.getActiveMesh()));

    sim.loco = tps::LocomotionState::WalkFwd;
    anim.update(0.09f, sim, toggles, foregrip, false, false, magFired);
    const auto& mid = anim.getTelemetry();
    EXPECT(mid.layerWeights[0] > 0.1f && mid.layerWeights[1] > 0.1f);
    EXPECT(std::fabs((mid.layerWeights[0] + mid.layerWeights[1]) - 1.0f) < 1e-3f);

    for (int i = 0; i < 65; ++i)
        anim.update(0.02f, sim, toggles, foregrip, false, false, magFired);

    EXPECT_MSG(anim.getTelemetry().footstepCount >= 2,
               "footsteps=" + std::to_string(anim.getTelemetry().footstepCount));
    EXPECT(checkSkeletonFinite(anim.getActiveMesh()));

    sim.loco = tps::LocomotionState::RunFwd;
    for (int i = 0; i < 20; ++i)
        anim.update(0.02f, sim, toggles, foregrip, false, false, magFired);
    EXPECT(std::fabs(anim.getTelemetry().layerWeights[1] - 1.0f) < 1e-3f);
    EXPECT(checkSkeletonFinite(anim.getActiveMesh()));

    anim.release();
}

// 3. Bone mask isolation (F3)
void testBoneMaskIsolation()
{
    tps::CharacterAnimator anim;
    EXPECT(anim.init());

    tps::CharacterSimState sim;
    sim.loco = tps::LocomotionState::WalkFwd;
    tps::ToggleFlags toggles;
    toggles.masking = true;
    toggles.aimPitch = false;
    toggles.ikEnabled = false;
    const RoxMath::Vector3 foregrip(0.0f, -0.01f, -0.30f);
    bool magFired = false;

    const int handRIdx = anim.getFkMesh().getBoneIdx("hand_r");
    const int footLIdx = anim.getFkMesh().getBoneIdx("foot_l");

    // Settle into WalkFwd + masked upper_hip_aim
    for (int i = 0; i < 20; ++i)
        anim.update(0.02f, sim, toggles, foregrip, false, false, magFired);

    const RoxMath::Vector3 handR0 = anim.getFkMesh().getBonePos(handRIdx, true);
    const RoxMath::Vector3 footL0 = anim.getFkMesh().getBonePos(footLIdx, true);

    // Advance half a stride cycle (~225ms)
    for (int i = 0; i < 12; ++i)
        anim.update(0.02f, sim, toggles, foregrip, false, false, magFired);

    const RoxMath::Vector3 handR1 = anim.getFkMesh().getBonePos(handRIdx, true);
    const RoxMath::Vector3 footL1 = anim.getFkMesh().getBonePos(footLIdx, true);

    const float legDelta = (footL1 - footL0).length();
    const float handDeltaMasked = (handR1 - handR0).length();
    EXPECT_MSG(legDelta > 0.15f, "legDelta=" + std::to_string(legDelta));
    EXPECT_MSG(handDeltaMasked < 0.08f, "handDeltaMasked=" + std::to_string(handDeltaMasked));

    // Toggle F3 OFF: full-body walk swings right arm much more
    toggles.masking = false;
    anim.update(0.02f, sim, toggles, foregrip, false, false, magFired);
    float maxHandDiffUnmasked = 0.0f;
    const RoxMath::Vector3 unmaskedRef = anim.getFkMesh().getBonePos(handRIdx, true);
    for (int i = 0; i < 25; ++i)
    {
        anim.update(0.02f, sim, toggles, foregrip, false, false, magFired);
        const float d = (anim.getFkMesh().getBonePos(handRIdx, true) - unmaskedRef).length();
        if (d > maxHandDiffUnmasked) maxHandDiffUnmasked = d;
    }
    EXPECT_MSG(maxHandDiffUnmasked > 0.12f, "maxHandDiffUnmasked=" + std::to_string(maxHandDiffUnmasked));

    anim.release();
}

// 4. Additive fire recoil (layer 4)
void testAdditiveFireRecoil()
{
    tps::CharacterAnimator anim;
    EXPECT(anim.init());

    tps::CharacterSimState sim;
    sim.loco = tps::LocomotionState::Idle;
    tps::ToggleFlags toggles;
    toggles.masking = true;
    toggles.aimPitch = false;
    toggles.ikEnabled = false;
    const RoxMath::Vector3 foregrip(0.0f, -0.01f, -0.30f);
    bool magFired = false;

    for (int i = 0; i < 5; ++i)
        anim.update(0.02f, sim, toggles, foregrip, false, false, magFired);

    const int sockIdx = anim.getFkMesh().getBoneIdx("weapon_socket");
    const int footLIdx = anim.getFkMesh().getBoneIdx("foot_l");
    const RoxMath::Vector3 sockBefore = anim.getFkMesh().getBonePos(sockIdx, true);
    const RoxMath::Vector3 footBefore = anim.getFkMesh().getBonePos(footLIdx, true);

    // Fire and advance to recoil peak (~45ms)
    anim.update(0.045f, sim, toggles, foregrip, true, false, magFired);
    const RoxMath::Vector3 sockPeak = anim.getFkMesh().getBonePos(sockIdx, true);
    const RoxMath::Vector3 footPeak = anim.getFkMesh().getBonePos(footLIdx, true);

    const float recoilKick = (sockPeak - sockBefore).length();
    const float footShift = (footPeak - footBefore).length();
    EXPECT_MSG(recoilKick > 0.04f, "recoilKick=" + std::to_string(recoilKick));
    EXPECT_MSG(footShift < 0.02f, "footShift=" + std::to_string(footShift));

    // Advance past 220ms so recoil settles back
    for (int i = 0; i < 12; ++i)
        anim.update(0.02f, sim, toggles, foregrip, false, false, magFired);
    EXPECT(anim.getTelemetry().layerWeights[5] == 0.0f);
    EXPECT(checkSkeletonFinite(anim.getFkMesh()));

    anim.release();
}

// 5. Procedural Bezier breathing (layer 5)
void testBezierBreathing()
{
    tps::CharacterAnimator anim;
    EXPECT(anim.init());

    tps::CharacterSimState sim;
    sim.loco = tps::LocomotionState::Idle;
    tps::ToggleFlags toggles;
    toggles.ikEnabled = false;
    const RoxMath::Vector3 foregrip(0.0f, -0.01f, -0.30f);
    bool magFired = false;

    const int chestIdx = anim.getFkMesh().getBoneIdx("chest");
    anim.update(0.01f, sim, toggles, foregrip, false, false, magFired);
    const RoxMath::Quaternion q0 = anim.getFkMesh().getBoneRot(chestIdx, true);

    for (int i = 0; i < 35; ++i)
        anim.update(0.04f, sim, toggles, foregrip, false, false, magFired);
    const RoxMath::Quaternion qMid = anim.getFkMesh().getBoneRot(chestIdx, true);

    const float dotVal = std::fabs(q0.v.dot(qMid.v) + q0.w * qMid.w);
    EXPECT_MSG(dotVal < 0.99999f, "breathQuatDot=" + std::to_string(dotVal));
    EXPECT(checkSkeletonFinite(anim.getFkMesh()));

    anim.release();
}

// 6. 2-bone left-hand CCD IK (F5)
void testLeftHandCcdIk()
{
    tps::CharacterAnimator anim;
    EXPECT(anim.init());

    tps::CharacterSimState sim;
    sim.loco = tps::LocomotionState::Idle;
    tps::ToggleFlags toggles;
    toggles.masking = true;
    toggles.aimPitch = true;
    toggles.ikEnabled = true;
    const RoxMath::Vector3 foregrip(0.0f, -0.01f, -0.30f);
    bool magFired = false;

    // Settle IK blend to 1.0
    for (int i = 0; i < 40; ++i)
        anim.update(0.03f, sim, toggles, foregrip, false, false, magFired);

    const auto& tel = anim.getTelemetry();
    EXPECT_MSG(tel.ikBlend > 0.95f, "ikBlend=" + std::to_string(tel.ikBlend));
    EXPECT_MSG(tel.ikError < tel.fkError,
               "ikErr=" + std::to_string(tel.ikError) + " fkErr=" + std::to_string(tel.fkError));
    EXPECT_MSG(tel.ikError < 0.12f, "ikErr=" + std::to_string(tel.ikError));
    EXPECT(checkSkeletonFinite(anim.getIkMesh()));

    // Toggle IK OFF and settle back to FK
    toggles.ikEnabled = false;
    for (int i = 0; i < 40; ++i)
        anim.update(0.03f, sim, toggles, foregrip, false, false, magFired);
    EXPECT_MSG(anim.getTelemetry().ikBlend < 0.05f, "ikBlendOff=" + std::to_string(anim.getTelemetry().ikBlend));

    anim.release();
}

// 7. Procedural aim pitch (F4)
void testAimPitchOverride()
{
    tps::CharacterAnimator anim;
    EXPECT(anim.init());

    tps::CharacterSimState sim;
    sim.aimPitch = 0.60f;
    tps::ToggleFlags toggles;
    toggles.masking = true;
    toggles.aimPitch = true;
    toggles.ikEnabled = false;
    const RoxMath::Vector3 foregrip(0.0f, -0.01f, -0.30f);
    bool magFired = false;

    anim.update(0.016f, sim, toggles, foregrip, false, false, magFired);
    const int headIdx = anim.getFkMesh().getBoneIdx("head");
    const RoxMath::Vector3 fwdOn = anim.getFkMesh().getBoneRot(headIdx, true).rotate(RoxMath::Vector3::forward());

    toggles.aimPitch = false;
    anim.update(0.016f, sim, toggles, foregrip, false, false, magFired);
    const RoxMath::Vector3 fwdOff = anim.getFkMesh().getBoneRot(headIdx, true).rotate(RoxMath::Vector3::forward());

    EXPECT_MSG(fwdOn.y > fwdOff.y + 0.3f,
               "fwdOn.y=" + std::to_string(fwdOn.y) + " fwdOff.y=" + std::to_string(fwdOff.y));
    anim.release();
}

// 8. Dynamic aabb_bone_extends
void testDynamicAabbExtends()
{
    tps::CharacterAnimator anim;
    EXPECT(anim.init());

    tps::CharacterSimState sim;
    tps::ToggleFlags toggles;
    const RoxMath::Vector3 foregrip(0.0f, -0.01f, -0.30f);
    bool magFired = false;

    sim.loco = tps::LocomotionState::Idle;
    for (int i = 0; i < 10; ++i)
        anim.update(0.02f, sim, toggles, foregrip, false, false, magFired);
    const RoxMath::Aabb standBox = anim.getActiveMesh().getAabb();
    const float standMaxY = standBox.origin.y + standBox.delta.y;

    sim.loco = tps::LocomotionState::CrouchIdle;
    toggles.masking = false;
    for (int i = 0; i < 20; ++i)
        anim.update(0.02f, sim, toggles, foregrip, false, false, magFired);
    const RoxMath::Aabb crouchBox = anim.getActiveMesh().getAabb();
    const float crouchMaxY = crouchBox.origin.y + crouchBox.delta.y;

    EXPECT_MSG(anim.getActiveMesh().hasAabb(), "hasAabb");
    EXPECT_MSG(crouchMaxY < standMaxY - 0.15f,
               "crouchMaxY=" + std::to_string(crouchMaxY) + " standMaxY=" + std::to_string(standMaxY));

    anim.release();
}

// 9. Player movement, collision & jump
void testPlayerMovementAndCollision()
{
    tps::PlayerController pc;
    pc.reset(RoxMath::Vector3(0.0f, 0.0f, 5.0f));
    std::vector<tps::BoxObstacle> obs;
    // Block at z=2..3
    obs.push_back({ RoxMath::Aabb(RoxMath::Vector3(-2.0f, 0.0f, 2.0f), RoxMath::Vector3(2.0f, 2.0f, 3.0f)), true, true });

    tps::MoveInput move;
    move.forward = 1.0f;
    for (int i = 0; i < 60; ++i)
        pc.update(0.02f, move, 0.0f, 0.0f, false, false, tps::WeaponSlot::Rifle, 30, 30, 0, obs);

    // Should be blocked outside z=3.0 + radius(0.38)
    EXPECT_MSG(pc.getState().pos.z >= 3.37f, "pos.z=" + std::to_string(pc.getState().pos.z));
    EXPECT(pc.getState().pos.z < 5.0f);

    // Jump & land
    move.forward = 0.0f;
    move.jumpPressed = true;
    pc.update(0.02f, move, 0.0f, 0.0f, false, false, tps::WeaponSlot::Rifle, 30, 30, 0, obs);
    EXPECT(!pc.getState().grounded);
    EXPECT(pc.getState().loco == tps::LocomotionState::JumpAir);

    move.jumpPressed = false;
    float maxY = 0.0f;
    for (int i = 0; i < 60; ++i)
    {
        pc.update(0.02f, move, 0.0f, 0.0f, false, false, tps::WeaponSlot::Rifle, 30, 30, 0, obs);
        if (pc.getState().pos.y > maxY) maxY = pc.getState().pos.y;
    }
    EXPECT_MSG(maxY > 0.8f, "maxY=" + std::to_string(maxY));
    EXPECT(pc.getState().grounded);
    EXPECT(std::fabs(pc.getState().pos.y) < 1e-4f);
}

// 10. Camera spring-arm occlusion & ADS FOV
void testCameraSpringArmAndAds()
{
    tps::ThirdPersonCamera cam;
    cam.setYawPitch(0.0f, 0.0f);
    std::vector<tps::BoxObstacle> obs;

    cam.update(0.1f, RoxMath::Vector3(0.0f, 0.0f, 0.0f), false, false, obs, 0.0f, 0.0f, 0);
    const float freeDist = cam.getEffectiveDist();
    EXPECT(freeDist > 3.0f);

    // Wall directly behind player at z=1.2..1.6 (allow smooth pull-in over 0.25s)
    obs.push_back({ RoxMath::Aabb(RoxMath::Vector3(-3.0f, 0.0f, 1.2f), RoxMath::Vector3(3.0f, 3.0f, 1.6f)), true, true });
    for (int i = 0; i < 12; ++i)
        cam.update(0.02f, RoxMath::Vector3(0.0f, 0.0f, 0.0f), false, false, obs, 0.0f, 0.0f, 0);
    EXPECT_MSG(cam.getEffectiveDist() < 1.2f, "clampedDist=" + std::to_string(cam.getEffectiveDist()));

    // ADS narrows FOV toward 42 deg
    for (int i = 0; i < 40; ++i)
        cam.update(0.05f, RoxMath::Vector3(0.0f, 0.0f, 0.0f), false, true, {}, 0.0f, 0.0f, 0);
    EXPECT_MSG(cam.getFov() < 43.0f, "adsFov=" + std::to_string(cam.getFov()));
}

// 11. Weapon hitscan, headshot, knockdown/respawn, cover occlusion, reload mag_event, weapon swap
void testWeaponCombatAndReload()
{
    tps::ArenaWorld arena;
    tps::WeaponSystem weapons;
    tps::CharacterAnimator anim;
    EXPECT(arena.init());
    EXPECT(weapons.init());
    EXPECT(anim.init());

    // Place weapon socket near player position aiming straight at dummy #0's head
    const auto& d0 = arena.getDummies()[0];
    const int headIdx = d0.mesh.getBoneIdx("head");
    const RoxMath::Vector3 headPos = d0.mesh.getBonePos(headIdx, false);
    const RoxMath::Vector3 socketPos(headPos.x, headPos.y - 0.05f, headPos.z + 5.0f);
    weapons.update(0.016f, socketPos, RoxMath::Quaternion());

    // Direct headshot with rifle (25 * 2 = 50 dmg)
    const RoxMath::Ray headRay(socketPos + RoxMath::Vector3(0, 0.05f, 1.5f), RoxMath::Vector3(0, 0, -1));
    tps::HitResult hit;
    EXPECT(weapons.tryFire(headRay, false, arena, hit));
    EXPECT_MSG(hit.dummyIndex == 0 && hit.headshot, "headshot dummy 0");
    EXPECT_MSG(std::fabs(arena.getDummies()[0].hp - 50.0f) < 0.1f, "hp=" + std::to_string(arena.getDummies()[0].hp));

    // Swap to sniper (slot 2) & verify foregrip changes
    const RoxMath::Vector3 rifleGrip = weapons.getForegripLocalOffset();
    weapons.switchSlot(tps::WeaponSlot::Sniper);
    EXPECT(weapons.getSlot() == tps::WeaponSlot::Sniper);
    EXPECT((weapons.getForegripLocalOffset() - rifleGrip).length() > 0.02f);

    // Wait cooldown & knock down dummy #0 with sniper headshot (75 * 2 = 150 dmg)
    weapons.update(0.70f, socketPos, RoxMath::Quaternion());
    EXPECT(weapons.tryFire(headRay, false, arena, hit));
    EXPECT(!arena.getDummies()[0].alive && arena.getDummies()[0].knockedDown);

    // Respawn after 3.1s
    for (int i = 0; i < 65; ++i)
        arena.update(0.05f);
    EXPECT(arena.getDummies()[0].alive && arena.getDummies()[0].hp == 100.0f);

    // Cover occlusion test: place a tall cover wall between muzzle and dummy #0
    arena.addObstacleForTest(RoxMath::Aabb(
        RoxMath::Vector3(headPos.x - 1.5f, 0.0f, headPos.z + 2.0f),
        RoxMath::Vector3(headPos.x + 1.5f, 3.0f, headPos.z + 2.5f)), true, true);
    weapons.update(0.70f, socketPos, RoxMath::Quaternion());
    EXPECT(weapons.tryFire(headRay, false, arena, hit));
    EXPECT_MSG(hit.dummyIndex == -1, "cover should block shot");

    // Reload mag_event test
    tps::CharacterSimState sim;
    tps::ToggleFlags toggles;
    bool magFired = false;
    bool sawMagEvent = false;
    anim.update(0.02f, sim, toggles, weapons.getForegripLocalOffset(), false, true, magFired);
    for (int i = 0; i < 80; ++i)
    {
        anim.update(0.02f, sim, toggles, weapons.getForegripLocalOffset(), false, false, magFired);
        if (magFired)
        {
            sawMagEvent = true;
            weapons.refillAmmo();
        }
    }
    EXPECT_MSG(sawMagEvent, "mag_event curve should fire during reload");
    EXPECT(weapons.getAmmo() == weapons.getMaxAmmo());

    anim.release();
    weapons.release();
    arena.release();
}

// 12. InputState relative mouse-lock delta, 1px sensitivity, warp echo & ignored-warp safety
void testInputStateMouseLockNoSpin()
{
    tps::InputState input;
    int warpCalls = 0;
    auto warpFn = [&](int, int) { ++warpCalls; };

    input.setMouseLocked(true);
    input.primeCenterWarp(640, 360, warpFn);
    EXPECT(warpCalls == 1);

    // Warp echo at center is swallowed with zero delta
    input.onMouseMove(640, 360, 1280, 720, warpFn);
    float dx = 0.0f, dy = 0.0f;
    input.consumeLookDelta(dx, dy);
    EXPECT(dx == 0.0f && dy == 0.0f);

    // Fine 1px aim motion is preserved (no deadzone eating slow aiming)
    input.onMouseMove(641, 359, 1280, 720, warpFn);
    input.consumeLookDelta(dx, dy);
    EXPECT_MSG(std::fabs(dx - 1.0f) < 1e-4f && std::fabs(dy + 1.0f) < 1e-4f,
               "dx=" + std::to_string(dx) + " dy=" + std::to_string(dy));

    // Queued fast motion before warp arrives is NOT double-counted
    input.onMouseMove(661, 359, 1280, 720, warpFn); // +20, triggers warp
    input.onMouseMove(671, 359, 1280, 720, warpFn); // +10 queued pre-warp
    input.onMouseMove(640, 360, 1280, 720, warpFn); // warp echo swallowed
    input.consumeLookDelta(dx, dy);
    EXPECT_MSG(std::fabs(dx - 30.0f) < 1e-4f, "totalDx=" + std::to_string(dx));

    // Ignored warp (e.g. Wayland/RDP/Windows fallback) must NEVER runaway-spin
    tps::InputState noWarp;
    noWarp.setMouseLocked(true);
    noWarp.onMouseMove(740, 360, 1280, 720, nullptr); // anchors at 740
    noWarp.onMouseMove(750, 360, 1280, 720, nullptr); // +10 relative
    noWarp.onMouseMove(755, 360, 1280, 720, nullptr); // +5 relative
    noWarp.consumeLookDelta(dx, dy);
    EXPECT_MSG(std::fabs(dx - 15.0f) < 1e-4f, "noWarpDx=" + std::to_string(dx));
}

// 13. Smooth Hip/ADS blend, reverse walk, smooth crouch, and roll-free character-space aim pitch
void testSmoothTransitionsAndBackwardWalk()
{
    tps::CharacterAnimator anim;
    EXPECT(anim.init());

    tps::PlayerController pc;
    pc.reset(RoxMath::Vector3(0.0f, 0.0f, 0.0f));
    tps::MoveInput mv;
    mv.forward = -1.0f; // Walk backward (S)
    mv.crouchToggle = true;
    pc.update(0.05f, mv, 0.0f, 0.0f, false, false, tps::WeaponSlot::Rifle, 30, 30, 0, {});
    EXPECT_MSG(pc.getState().crouchBlend > 0.1f && pc.getState().crouchBlend < 0.9f,
               "crouchBlend=" + std::to_string(pc.getState().crouchBlend));

    mv.crouchToggle = false;
    mv.crouchToggle = true; // untoggle back to stand
    pc.update(0.05f, mv, 0.0f, 0.0f, false, false, tps::WeaponSlot::Rifle, 30, 30, 0, {});
    mv.crouchToggle = false;
    for (int i = 0; i < 15; ++i)
        pc.update(0.03f, mv, 0.0f, 0.0f, false, false, tps::WeaponSlot::Rifle, 30, 30, 0, {});
    EXPECT_MSG(pc.getState().movingBackward, "S key should set movingBackward");

    // Smooth Hip -> ADS blend keeps L2 + L3 == 1.0 mid-transition
    tps::CharacterSimState sim = pc.getState();
    sim.ads = true;
    tps::ToggleFlags toggles;
    toggles.ikEnabled = false;
    const RoxMath::Vector3 foregrip(0.0f, -0.01f, -0.30f);
    bool magFired = false;
    anim.update(0.06f, sim, toggles, foregrip, false, false, magFired);
    const auto& tel = anim.getTelemetry();
    EXPECT_MSG(tel.layerWeights[2] > 0.1f && tel.layerWeights[3] > 0.1f,
               "hip=" + std::to_string(tel.layerWeights[2]) + " ads=" + std::to_string(tel.layerWeights[3]));
    EXPECT(std::fabs((tel.layerWeights[2] + tel.layerWeights[3]) - 1.0f) < 1e-3f);

    // Character-space aim pitch (F4): pitching UP +0.60 rad stays purely in sagittal plane (minimal roll)
    sim.loco = tps::LocomotionState::Idle;
    sim.ads = false;
    sim.aimPitch = 0.60f;
    toggles.aimPitch = true;
    for (int i = 0; i < 10; ++i)
        anim.update(0.02f, sim, toggles, foregrip, false, false, magFired);
    const int headIdx = anim.getFkMesh().getBoneIdx("head");
    const RoxMath::Vector3 headFwd = anim.getFkMesh().getBoneRot(headIdx, true).rotate(RoxMath::Vector3::forward());
    EXPECT_MSG(headFwd.y > 0.45f && std::fabs(headFwd.x) < 0.08f,
               "headFwd=(" + std::to_string(headFwd.x) + "," + std::to_string(headFwd.y) + "," + std::to_string(headFwd.z) + ")");

    anim.release();
}

} // namespace

int main()
{
    NullRenderApi nullApi;
    RenderApiGuard guard(&nullApi);

    RoxResources::setResourcesPath(TPS_RESOURCES_DIR);
    tps::registerTpsMeshLoader();

    runTest("1. AssetLoadingAndRigInvariants",        testAssetLoading);
    runTest("2. LocomotionCrossfadeAndCurves",        testLocomotionCrossfadeAndCurves);
    runTest("3. BoneMaskIsolation",                   testBoneMaskIsolation);
    runTest("4. AdditiveFireRecoil",                  testAdditiveFireRecoil);
    runTest("5. BezierBreathing",                     testBezierBreathing);
    runTest("6. LeftHandCcdIk",                       testLeftHandCcdIk);
    runTest("7. AimPitchOverride",                    testAimPitchOverride);
    runTest("8. DynamicAabbExtends",                  testDynamicAabbExtends);
    runTest("9. PlayerMovementAndCollision",          testPlayerMovementAndCollision);
    runTest("10. CameraSpringArmAndAds",              testCameraSpringArmAndAds);
    runTest("11. WeaponCombatAndReload",              testWeaponCombatAndReload);
    runTest("12. InputStateMouseLockNoSpin",          testInputStateMouseLockNoSpin);
    runTest("13. SmoothTransitionsAndBackwardWalk",   testSmoothTransitionsAndBackwardWalk);

    std::cout << "\nSummary: " << g_passed << " passed, " << g_failed << " assertions failed." << std::endl;
    return (g_failed == 0) ? 0 : 1;
}
