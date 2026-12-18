#include "WeaponSystem.h"

#include <algorithm>
#include <iostream>

namespace tps
{

bool WeaponSystem::init()
{
    m_configs[0] = {
        "Assault Rifle",
        "rifle.rms",
        30,
        0.10f,
        25.0f,
        0.018f,
        RoxMath::Vector3(0.0f, -0.01f, -0.30f),
        RoxMath::Vector3(0.0f,  0.05f, -0.68f)
    };
    m_configs[1] = {
        "Sniper Rifle",
        "sniper_rifle.rms",
        8,
        0.65f,
        75.0f,
        0.055f,
        RoxMath::Vector3(0.0f, -0.01f, -0.36f),
        RoxMath::Vector3(0.0f,  0.05f, -0.92f)
    };

    for (int i = 0; i < 2; ++i)
    {
        if (!m_meshes[i].load(m_configs[i].meshFile))
        {
            std::cerr << "[WeaponSystem] Failed to load weapon mesh: " << m_configs[i].meshFile << std::endl;
            return false;
        }
        m_ammo[i] = m_configs[i].maxAmmo;
    }

    m_slot = WeaponSlot::Rifle;
    m_cooldown = 0.0f;
    m_muzzleFlashTimer = 0.0f;
    m_hitmarkerTimer = 0.0f;
    m_tracers.clear();
    return true;
}

void WeaponSystem::release()
{
    m_meshes[0].unload();
    m_meshes[1].unload();
    m_tracers.clear();
}

void WeaponSystem::switchSlot(WeaponSlot slot)
{
    m_slot = slot;
    m_cooldown = 0.12f;
}

void WeaponSystem::update(float dtSec,
                          const RoxMath::Vector3& socketWorldPos,
                          const RoxMath::Quaternion& socketWorldRot)
{
    const float dt = std::max(dtSec, 0.0f);
    m_cooldown = std::max(0.0f, m_cooldown - dt);
    m_muzzleFlashTimer = std::max(0.0f, m_muzzleFlashTimer - dt);
    m_hitmarkerTimer = std::max(0.0f, m_hitmarkerTimer - dt);

    m_socketPos = socketWorldPos;
    m_socketRot = socketWorldRot;

    for (int i = 0; i < 2; ++i)
    {
        m_meshes[i].setPos(socketWorldPos);
        m_meshes[i].setRot(socketWorldRot);
    }

    for (size_t i = 0; i < m_tracers.size();)
    {
        m_tracers[i].life -= dt;
        if (m_tracers[i].life <= 0.0f)
            m_tracers.erase(m_tracers.begin() + static_cast<ptrdiff_t>(i));
        else
            ++i;
    }
}

void WeaponSystem::draw() const
{
    m_meshes[static_cast<int>(m_slot)].draw();
}

RoxMath::Vector3 WeaponSystem::getMuzzleWorldPos() const
{
    return m_socketPos + m_socketRot.rotate(getConfig().muzzleLocal);
}

bool WeaponSystem::canFire(bool isReloading) const
{
    return !isReloading && m_cooldown <= 0.0f && m_ammo[static_cast<int>(m_slot)] > 0;
}

void WeaponSystem::refillAmmo()
{
    m_ammo[static_cast<int>(m_slot)] = getConfig().maxAmmo;
}

bool WeaponSystem::tryFire(const RoxMath::Ray& camRay,
                           bool isReloading,
                           ArenaWorld& arena,
                           HitResult& outHit)
{
    outHit = HitResult();
    if (!canFire(isReloading))
        return false;

    const int slotIdx = static_cast<int>(m_slot);
    const WeaponConfig& cfg = m_configs[slotIdx];
    --m_ammo[slotIdx];
    m_cooldown = cfg.fireIntervalSec;
    m_muzzleFlashTimer = 0.055f;
    ++m_fireSeq;

    constexpr float kMaxRange = 85.0f;

    // 1. Cast camera center ray to find exact aim point
    HitResult camCover, camDummy;
    const bool hitCamCover = arena.raycastCover(camRay, kMaxRange, camCover);
    const bool hitCamDummy = arena.raycastDummies(camRay, hitCamCover ? camCover.distance : kMaxRange, camDummy);

    RoxMath::Vector3 aimPoint = camRay.pointAt(kMaxRange);
    if (hitCamDummy)
        aimPoint = camDummy.point;
    else if (hitCamCover)
        aimPoint = camCover.point;

    m_lastCamRay.valid = true;
    m_lastCamRay.origin = camRay.origin;
    m_lastCamRay.end = aimPoint;

    // 2. Cast muzzle ray from barrel tip toward aimPoint (respects cover in front of muzzle)
    const RoxMath::Vector3 muzzlePos = getMuzzleWorldPos();
    RoxMath::Vector3 toAim = aimPoint - muzzlePos;
    float aimDist = toAim.length();
    if (aimDist < 0.05f)
    {
        toAim = camRay.dir;
        aimDist = kMaxRange;
    }
    const RoxMath::Ray muzzleRay(muzzlePos, toAim);

    HitResult mzCover, mzDummy;
    const float mzMax = std::min(kMaxRange, aimDist + 1.5f);
    const bool hitMzCover = arena.raycastCover(muzzleRay, mzMax, mzCover);
    const bool hitMzDummy = arena.raycastDummies(muzzleRay, hitMzCover ? mzCover.distance : mzMax, mzDummy);

    RoxMath::Vector3 endPoint = aimPoint;
    if (hitMzDummy)
    {
        outHit = mzDummy;
        endPoint = mzDummy.point;
        arena.applyDummyHit(mzDummy.dummyIndex, cfg.baseDamage * mzDummy.damageMult, mzDummy.headshot);
        m_hitmarkerTimer = 0.16f;
        m_lastHitHeadshot = mzDummy.headshot;
    }
    else if (hitMzCover)
    {
        outHit = mzCover;
        endPoint = mzCover.point;
    }

    m_lastMuzzleRay.valid = true;
    m_lastMuzzleRay.origin = muzzlePos;
    m_lastMuzzleRay.end = endPoint;

    BulletTracer tracer;
    tracer.start = muzzlePos;
    tracer.end = endPoint;
    tracer.life = 0.14f;
    tracer.maxLife = 0.14f;
    tracer.hitTarget = hitMzDummy;
    tracer.headshot = hitMzDummy && mzDummy.headshot;
    m_tracers.push_back(tracer);

    return true;
}

} // namespace tps
