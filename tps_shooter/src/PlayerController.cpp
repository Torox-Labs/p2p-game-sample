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
constexpr float kBackSpeed   = 3.1f;
constexpr float kSprintSpeed = 6.8f;
constexpr float kCrouchSpeed = 2.2f;
constexpr float kAdsSpeed    = 2.6f;
constexpr float kJumpVel     = 6.8f;
constexpr float kGravity     = -18.0f;
constexpr float kCoyoteTime  = 0.12f;
constexpr float kJumpBuffer  = 0.12f;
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

void resolveCircleVsAabbXZ(RoxMath::Vector3& pos, RoxMath::Vector3& vel,
                           float radius, float height, const RoxMath::Aabb& box)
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

    float nx = 0.0f;
    float nz = 0.0f;
    float push = 0.0f;

    if (distSq > 1.0e-8f)
    {
        const float dist = std::sqrt(distSq);
        nx = dx / dist;
        nz = dz / dist;
        push = radius - dist;
    }
    else
    {
        // Center inside box: push out along nearest face
        const float penLeft   = std::fabs(pos.x - bMinX);
        const float penRight  = std::fabs(bMaxX - pos.x);
        const float penBack   = std::fabs(pos.z - bMinZ);
        const float penFront  = std::fabs(bMaxZ - pos.z);
        const float minPen = std::min(std::min(penLeft, penRight), std::min(penBack, penFront));
        if (minPen == penLeft)       { nx = -1.0f; push = penLeft + radius; }
        else if (minPen == penRight) { nx =  1.0f; push = penRight + radius; }
        else if (minPen == penBack)  { nz = -1.0f; push = penBack + radius; }
        else                         { nz =  1.0f; push = penFront + radius; }
    }

    pos.x += nx * push;
    pos.z += nz * push;

    // Cancel velocity into the wall so sliding along cover is smooth with zero jitter
    const float vn = vel.x * nx + vel.z * nz;
    if (vn < 0.0f)
    {
        vel.x -= nx * vn;
        vel.z -= nz * vn;
    }
}
} // namespace

void PlayerController::reset(const RoxMath::Vector3& pos)
{
    m_state = CharacterSimState();
    m_state.pos = pos;
    m_crouchToggled = false;
    m_coyoteTimer = 0.0f;
    m_jumpBufferTimer = 0.0f;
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

    // Smooth crouch blend for camera pivot & posture
    const float targetCrouch = crouching ? 1.0f : 0.0f;
    m_state.crouchBlend += (targetCrouch - m_state.crouchBlend) * (1.0f - std::exp(-12.0f * dt));
    if (std::fabs(m_state.crouchBlend - targetCrouch) < 0.002f)
        m_state.crouchBlend = targetCrouch;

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

    const bool movingBack = (input.forward < -0.1f && std::fabs(input.forward) >= std::fabs(input.right) - 0.1f);

    float targetSpeed = kWalkSpeed;
    if (crouching)
        targetSpeed = kCrouchSpeed;
    else if (input.ads)
        targetSpeed = kAdsSpeed;
    else if (input.sprint && input.forward > 0.1f && moving)
        targetSpeed = kSprintSpeed;
    else if (movingBack)
        targetSpeed = kBackSpeed;

    const float targetVx = moving ? (moveDir.x * targetSpeed) : 0.0f;
    const float targetVz = moving ? (moveDir.z * targetSpeed) : 0.0f;

    // Distinct ground accel / decel / air control for weighty, responsive feel
    float rate = 13.0f;
    if (!m_state.grounded)
        rate = moving ? 4.5f : 1.8f;
    else if (moving)
        rate = 11.0f;

    const float accel = 1.0f - std::exp(-rate * dt);
    m_state.vel.x += (targetVx - m_state.vel.x) * accel;
    m_state.vel.z += (targetVz - m_state.vel.z) * accel;

    // Coyote time + jump buffering
    if (m_state.grounded)
        m_coyoteTimer = kCoyoteTime;
    else
        m_coyoteTimer = std::max(0.0f, m_coyoteTimer - dt);

    if (input.jumpPressed)
        m_jumpBufferTimer = kJumpBuffer;
    else
        m_jumpBufferTimer = std::max(0.0f, m_jumpBufferTimer - dt);

    if (m_jumpBufferTimer > 0.0f && m_coyoteTimer > 0.0f)
    {
        m_state.vel.y = kJumpVel;
        m_state.grounded = false;
        m_crouchToggled = false;
        m_coyoteTimer = 0.0f;
        m_jumpBufferTimer = 0.0f;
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

    const float h = kPlayerHeightStand + (kPlayerHeightCrouch - kPlayerHeightStand) * m_state.crouchBlend;
    for (const BoxObstacle& obs : obstacles)
    {
        if (!obs.blocksPlayer)
            continue;
        resolveCircleVsAabbXZ(m_state.pos, m_state.vel, kPlayerRadius, h, obs.aabb);
    }

    if (m_state.pos.x < -kArenaLimit) { m_state.pos.x = -kArenaLimit; if (m_state.vel.x < 0.0f) m_state.vel.x = 0.0f; }
    if (m_state.pos.x >  kArenaLimit) { m_state.pos.x =  kArenaLimit; if (m_state.vel.x > 0.0f) m_state.vel.x = 0.0f; }
    if (m_state.pos.z < -kArenaLimit) { m_state.pos.z = -kArenaLimit; if (m_state.vel.z < 0.0f) m_state.vel.z = 0.0f; }
    if (m_state.pos.z >  kArenaLimit) { m_state.pos.z =  kArenaLimit; if (m_state.vel.z > 0.0f) m_state.vel.z = 0.0f; }

    // Freeze character body yaw during F6 orbit inspection so you can inspect the front
    if (!orbitMode)
    {
        const float diff = wrapAngle(aimYaw - m_state.bodyYaw);
        const float turnRate = input.ads ? 16.0f : 12.0f;
        const float turnAlpha = 1.0f - std::exp(-turnRate * dt);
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

    // Choose locomotion state with hysteresis to prevent flickering on diagonal/slow inputs
    const float horizSpeed = std::sqrt(m_state.vel.x * m_state.vel.x + m_state.vel.z * m_state.vel.z);
    const bool wasIdle = (m_state.loco == LocomotionState::Idle || m_state.loco == LocomotionState::CrouchIdle);
    const float moveThreshold = wasIdle ? 0.30f : 0.16f;
    const bool isStrafePrev = (m_state.loco == LocomotionState::StrafeLeft || m_state.loco == LocomotionState::StrafeRight);
    const float strafeBias = isStrafePrev ? -0.10f : 0.18f;

    float refSpeed = kWalkSpeed;
    if (!m_state.grounded)
    {
        m_state.loco = LocomotionState::JumpAir;
        m_state.movingBackward = false;
    }
    else if (crouching)
    {
        refSpeed = kCrouchSpeed;
        m_state.loco = (horizSpeed > moveThreshold) ? LocomotionState::CrouchWalk : LocomotionState::CrouchIdle;
        m_state.movingBackward = movingBack && (m_state.loco == LocomotionState::CrouchWalk);
    }
    else if (horizSpeed < moveThreshold)
    {
        m_state.loco = LocomotionState::Idle;
        m_state.movingBackward = false;
    }
    else if (std::fabs(input.right) > std::fabs(input.forward) + strafeBias)
    {
        refSpeed = kWalkSpeed * 0.90f;
        m_state.loco = (input.right > 0.0f) ? LocomotionState::StrafeRight : LocomotionState::StrafeLeft;
        m_state.movingBackward = false;
    }
    else if (input.sprint && input.forward > 0.1f && !input.ads)
    {
        refSpeed = kSprintSpeed;
        m_state.loco = LocomotionState::RunFwd;
        m_state.movingBackward = false;
    }
    else
    {
        refSpeed = movingBack ? kBackSpeed : kWalkSpeed;
        m_state.loco = LocomotionState::WalkFwd;
        m_state.movingBackward = movingBack;
    }

    m_state.moveSpeedNorm = (refSpeed > 0.1f) ? std::clamp(horizSpeed / refSpeed, 0.55f, 1.35f) : 1.0f;
}

} // namespace tps
