#pragma once

#include <RoxMath/RoxAabb.h>
#include <RoxMath/RoxQuaternion.h>
#include <RoxMath/RoxVector.h>
#include <cfloat>
#include <cmath>
#include <cstdint>

namespace tps
{

enum class LocomotionState
{
    Idle = 0,
    WalkFwd,
    RunFwd,
    StrafeLeft,
    StrafeRight,
    CrouchIdle,
    CrouchWalk,
    JumpAir
};

inline const char* locomotionStateName(LocomotionState s)
{
    switch (s)
    {
    case LocomotionState::Idle:        return "Idle";
    case LocomotionState::WalkFwd:     return "WalkFwd";
    case LocomotionState::RunFwd:      return "RunFwd";
    case LocomotionState::StrafeLeft:  return "StrafeLeft";
    case LocomotionState::StrafeRight: return "StrafeRight";
    case LocomotionState::CrouchIdle:  return "CrouchIdle";
    case LocomotionState::CrouchWalk:  return "CrouchWalk";
    case LocomotionState::JumpAir:     return "JumpAir";
    }
    return "Unknown";
}

enum class WeaponSlot
{
    Rifle = 0,
    Sniper = 1
};

inline const char* weaponSlotName(WeaponSlot s)
{
    return (s == WeaponSlot::Sniper) ? "Sniper" : "Rifle";
}

// P2P-ready simulation snapshot (replicates cleanly over future networking)
struct CharacterSimState
{
    RoxMath::Vector3 pos;
    RoxMath::Vector3 vel;
    float bodyYaw = 0.0f;
    float aimYaw = 0.0f;
    float aimPitch = 0.0f;
    LocomotionState loco = LocomotionState::Idle;
    bool ads = false;
    bool crouching = false;
    bool reloading = false;
    bool grounded = true;
    float crouchBlend = 0.0f;
    bool movingBackward = false;
    float moveSpeedNorm = 0.0f;
    WeaponSlot weaponSlot = WeaponSlot::Rifle;
    int ammo = 30;
    int maxAmmo = 30;
    uint32_t fireSeq = 0;
    uint32_t simTimeMs = 0;
};

struct BoxObstacle
{
    RoxMath::Aabb aabb;
    bool blocksPlayer = true;
    bool blocksBullets = true;
};

struct BulletTracer
{
    RoxMath::Vector3 start;
    RoxMath::Vector3 end;
    float life = 0.0f;
    float maxLife = 0.14f;
    bool hitTarget = false;
    bool headshot = false;
};

struct HitResult
{
    bool hit = false;
    float distance = FLT_MAX;
    RoxMath::Vector3 point;
    RoxMath::Vector3 normal;
    int dummyIndex = -1;
    bool headshot = false;
    int hitBoneIdx = -1;
    float damageMult = 1.0f;
};

struct BoneHitSphere
{
    const char* boneName;
    float radius;
    float damageMult;
    bool headshot;
};

struct ToggleFlags
{
    bool showSkeleton = false; // F1
    bool showHitboxes = false; // F2
    bool masking = true;       // F3
    bool aimPitch = true;      // F4
    bool ikEnabled = true;     // F5
    bool orbitMode = false;    // F6
};

struct DebugRayInfo
{
    bool valid = false;
    RoxMath::Vector3 origin;
    RoxMath::Vector3 end;
};

struct AnimatorTelemetry
{
    LocomotionState loco = LocomotionState::Idle;
    float layerWeights[7] = { 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.35f };
    bool masking = true;
    bool aimPitch = true;
    bool ikEnabled = true;
    float ikBlend = 0.0f;
    float ikError = 0.0f;
    float fkError = 0.0f;
    float speedScale = 1.0f;
    int footstepCount = 0;
    bool magEventTriggered = false;
};

inline bool isFiniteVec3(const RoxMath::Vector3& v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

inline bool isFiniteQuat(const RoxMath::Quaternion& q)
{
    return std::isfinite(q.v.x) && std::isfinite(q.v.y) &&
           std::isfinite(q.v.z) && std::isfinite(q.w);
}

} // namespace tps
