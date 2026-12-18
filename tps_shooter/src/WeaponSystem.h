#pragma once

#include "ArenaWorld.h"
#include "TpsTypes.h"

#include <RoxScene/RoxMesh.h>
#include <vector>

namespace tps
{

struct WeaponConfig
{
    const char* name;
    const char* meshFile;
    int maxAmmo;
    float fireIntervalSec;
    float baseDamage;
    float recoilKickRad;
    RoxMath::Vector3 foregripLocal;
    RoxMath::Vector3 muzzleLocal;
};

class WeaponSystem
{
public:
    bool init();
    void release();

    void switchSlot(WeaponSlot slot);
    WeaponSlot getSlot() const { return m_slot; }
    const WeaponConfig& getConfig() const { return m_configs[static_cast<int>(m_slot)]; }

    void update(float dtSec,
                const RoxMath::Vector3& socketWorldPos,
                const RoxMath::Quaternion& socketWorldRot);

    void draw() const;

    bool canFire(bool isReloading) const;
    bool tryFire(const RoxMath::Ray& camRay,
                 bool isReloading,
                 ArenaWorld& arena,
                 HitResult& outHit);

    void refillAmmo();
    int getAmmo() const { return m_ammo[static_cast<int>(m_slot)]; }
    int getMaxAmmo() const { return getConfig().maxAmmo; }
    uint32_t getFireSeq() const { return m_fireSeq; }

    RoxMath::Vector3 getMuzzleWorldPos() const;
    RoxMath::Vector3 getForegripLocalOffset() const { return getConfig().foregripLocal; }

    const std::vector<BulletTracer>& getTracers() const { return m_tracers; }
    float getMuzzleFlashTimer() const { return m_muzzleFlashTimer; }
    float getHitmarkerTimer() const { return m_hitmarkerTimer; }
    bool wasLastHitHeadshot() const { return m_lastHitHeadshot; }
    const DebugRayInfo& getLastCamRay() const { return m_lastCamRay; }
    const DebugRayInfo& getLastMuzzleRay() const { return m_lastMuzzleRay; }

private:
    WeaponConfig m_configs[2];
    RoxScene::RoxMesh m_meshes[2];
    int m_ammo[2] = { 30, 8 };
    WeaponSlot m_slot = WeaponSlot::Rifle;

    float m_cooldown = 0.0f;
    float m_muzzleFlashTimer = 0.0f;
    float m_hitmarkerTimer = 0.0f;
    bool m_lastHitHeadshot = false;
    uint32_t m_fireSeq = 0;

    RoxMath::Vector3 m_socketPos;
    RoxMath::Quaternion m_socketRot;

    std::vector<BulletTracer> m_tracers;
    DebugRayInfo m_lastCamRay;
    DebugRayInfo m_lastMuzzleRay;
};

} // namespace tps
