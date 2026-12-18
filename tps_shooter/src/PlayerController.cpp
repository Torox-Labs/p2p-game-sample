#include "PlayerController.h"

#include <RoxMath/RoxConstants.h>
#include <RoxMath/RoxQuaternion.h>
#include <algorithm>
#include <cmath>

namespace tps
{

namespace
{
constexpr float kWalkSpeed   = 4.2f;
constexpr float kSprintSpeed = 6.8f;
constexpr float kCrouchSpeed = 2.2f;
constexpr float kAdsSpeed    = 2.6f;
constexpr float kJumpVel     = 6.8f;
constexpr float kGravity     = -18.0f;
constexpr float kPlayerRadius = 0.38f;
constexpr float kPlayerHeightStand  = 1.80f;
constexpr float kPlayerHeightCrouch = 1.25f;
constexpr float kArenaLimit = 20.5f;

float wrapAngle(float a)
{
    while (a > RoxMath::Constants::pi)  a -= 2.0f * RoxMath::Constants::pi;
    while (a < -RoxMath::Constants::pi) a += 2.0f * RoxMath::Constants::pi;
    return a;
}

void resolveCircleVsAabbXZ(RoxMath::Vector3& pos, float radius, float height, const RoxMath::Aabb& box)
{
    const float bMinY = box.origin.y - box.delta.y;
    const float bMaxY = box.origin.y + box.delta.y;
    if (pos.y + height <= bMinY + 0.05f || pos.y >= bMaxY - 0.05f)
        return;

    const float bMinX = box.origin.x - box.delta.x;
    const float bMaxX = box.origin.x + box.delta.x;
    const float bMinZ = box.origin.z - box.delta.z;
    const float bMaxZ = box.origin.z + box.delta.z;

    const float closestX = std::clamp(pos.x, bMinX, bMaxX);
    const float closestZ = std::clamp(pos.z, bMinZ, bMaxZ);
    const float dx = pos.x - closestX;
    const float dz = pos.z - closestZ;
    const float distSq = dx * dx + dz * dz;

    if (distSq >= radius * radius)
        return;

    if (distSq > 1.0e-8f)
    {
        const float dist = std::sqrt(distSq);
        const float push = radius - dist;
        pos.x += (dx / dist) * push;
        pos.z += (dz / dist) * push;
    }
    else
    {
        // Center inside box: push out along nearest face
        const float penLeft   = std::fabs(pos.x - bMinX);
        const float penRight  = std::fabs(bMaxX - pos.x);
        const float penBack   = std::fabs(pos.z - bMinZ);
        const float penFront  = std::fabs(bMaxZ - pos.z);
        const float minPen = std::min(std::min(penLeft, penRight), std::min(penBack, penFront));
        if (minPen == penLeft)       pos.x = bMinX - radius;
        else if (minPen == penRight) pos.x = bMaxX + radius;
        else if (minPen == penBack)  pos.z = bMinZ - radius;
        else                         pos.z = bMaxZ + radius;
    }
}
} // namespace

void PlayerController::reset(const RoxMath::Vector3& pos)
{
    m_state = CharacterSimState();
    m_state.pos = pos;
    m_crouchToggled = false;
}

void PlayerController::update(float dtSec,
                              const MoveInput& input,
                              float aimYaw,
                              float aimPitch,
                              bool orbitMode,
                              bool reloading,
                              WeaponSlot slot,
                              int ammo,
                              int maxAmmo,
                              uint32_t fireSeq,
                              const std::vector<BoxObstacle>& obstacles)
{
    const float dt = std::max(dtSec, 0.0f);
    if (input.crouchToggle)
        m_crouchToggled = !m_crouchToggled;

    const bool crouching = (m_crouchToggled || input.crouchHold) && m_state.grounded;

    const RoxMath::Quaternion yawQ(RoxMath::AngleRad(0.0f), RoxMath::AngleRad(aimYaw), RoxMath::AngleRad(0.0f));
    RoxMath::Vector3 fwd = yawQ.rotate(RoxMath::Vector3::forward());
    RoxMath::Vector3 rgt = yawQ.rotate(RoxMath::Vector3::right());
    fwd.y = 0.0f;
    rgt.y = 0.0f;
    if (fwd.lengthSq() > 1e-6f) fwd.normalize();
    if (rgt.lengthSq() > 1e-6f) rgt.normalize();

    RoxMath::Vector3 moveDir = fwd * input.forward + rgt * input.right;
    const float moveLenSq = moveDir.lengthSq();
    const bool moving = moveLenSq > 1.0e-4f;
    if (moving)
        moveDir *= 1.0f / std::sqrt(moveLenSq);

    float targetSpeed = kWalkSpeed;
    if (crouching)
        targetSpeed = kCrouchSpeed;
    else if (input.ads)
        targetSpeed = kAdsSpeed;
    else if (input.sprint && input.forward > 0.1f && moving)
        targetSpeed = kSprintSpeed;

    const float targetVx = moving ? (moveDir.x * targetSpeed) : 0.0f;
    const float targetVz = moving ? (moveDir.z * targetSpeed) : 0.0f;
    const float accel = 1.0f - std::exp(-(moving ? 14.0f : 16.0f) * dt);
    m_state.vel.x += (targetVx - m_state.vel.x) * accel;
    m_state.vel.z += (targetVz - m_state.vel.z) * accel;

    if (input.jumpPressed && m_state.grounded)
    {
        m_state.vel.y = kJumpVel;
        m_state.grounded = false;
        m_crouchToggled = false;
    }

    if (!m_state.grounded)
        m_state.vel.y += kGravity * dt;

    m_state.pos += m_state.vel * dt;

    if (m_state.pos.y <= 0.0f)
    {
        m_state.pos.y = 0.0f;
        m_state.vel.y = 0.0f;
        m_state.grounded = true;
    }

    const float h = crouching ? kPlayerHeightCrouch : kPlayerHeightStand;
    for (const BoxObstacle& obs : obstacles)
    {
        if (!obs.blocksPlayer)
            continue;
        resolveCircleVsAabbXZ(m_state.pos, kPlayerRadius, h, obs.aabb);
    }

    m_state.pos.x = std::clamp(m_state.pos.x, -kArenaLimit, kArenaLimit);
    m_state.pos.z = std::clamp(m_state.pos.z, -kArenaLimit, kArenaLimit);

    // Freeze character body yaw during F6 orbit inspection so you can inspect the front
    if (!orbitMode)
    {
        const float diff = wrapAngle(aimYaw - m_state.bodyYaw);
        const float turnAlpha = 1.0f - std::exp(-12.0f * dt);
        m_state.bodyYaw = wrapAngle(m_state.bodyYaw + diff * turnAlpha);
    }

    m_state.aimYaw = aimYaw;
    m_state.aimPitch = aimPitch;
    m_state.ads = input.ads;
    m_state.crouching = crouching;
    m_state.reloading = reloading;
    m_state.weaponSlot = slot;
    m_state.ammo = ammo;
    m_state.maxAmmo = maxAmmo;
    m_state.fireSeq = fireSeq;
    m_state.simTimeMs += static_cast<uint32_t>(dt * 1000.0f + 0.5f);

    // Choose locomotion state from ground/speed/strafe inputs
    const float horizSpeed = std::sqrt(m_state.vel.x * m_state.vel.x + m_state.vel.z * m_state.vel.z);
    if (!m_state.grounded)
    {
        m_state.loco = LocomotionState::JumpAir;
    }
    else if (crouching)
    {
        m_state.loco = (horizSpeed > 0.25f) ? LocomotionState::CrouchWalk : LocomotionState::CrouchIdle;
    }
    else if (horizSpeed < 0.25f)
    {
        m_state.loco = LocomotionState::Idle;
    }
    else if (std::fabs(input.right) > std::fabs(input.forward) + 0.1f)
    {
        m_state.loco = (input.right > 0.0f) ? LocomotionState::StrafeRight : LocomotionState::StrafeLeft;
    }
    else if (input.sprint && input.forward > 0.1f && !input.ads)
    {
        m_state.loco = LocomotionState::RunFwd;
    }
    else
    {
        m_state.loco = LocomotionState::WalkFwd;
    }
}

} // namespace tps
