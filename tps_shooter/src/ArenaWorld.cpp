#include "ArenaWorld.h"

#include "CharacterAnimator.h"

#include <RoxMath/RoxQuaternion.h>
#include <RoxResources/RoxResources.h>
#include <algorithm>
#include <cmath>
#include <iostream>

namespace tps
{

namespace
{
bool tpsRmsLoader(RoxScene::SharedMesh& res, RoxScene::ResourceData& data, const char* name)
{
    if (!RoxScene::RoxMesh::loadRms(res, data, name))
        return false;
    populateSkinnedAabbExtends(res);
    return true;
}

bool loadSharedAnim(const char* path, RoxScene::SharedAnimation& out)
{
    RoxMemory::RoxTmpBufferRef data = RoxResources::readData(path);
    if (!data.getData() || data.getSize() == 0)
    {
        std::cerr << "[ArenaWorld] Failed to read anim: " << path << std::endl;
        return false;
    }
    const bool ok = RoxScene::RoxAnimation::loadRan(out, data, path);
    data.free();
    return ok;
}
} // namespace

void registerTpsMeshLoader()
{
    RoxScene::RoxMesh::registerLoadFunction(tpsRmsLoader, true);
}

const std::vector<BoneHitSphere>& ArenaWorld::getHitSphereSpec()
{
    static const std::vector<BoneHitSphere> kSpecs = {
        { "head",        0.17f, 2.00f, true  },
        { "chest",       0.24f, 1.00f, false },
        { "spine",       0.22f, 1.00f, false },
        { "pelvis",      0.22f, 1.00f, false },
        { "upper_arm_l", 0.13f, 0.75f, false },
        { "forearm_l",   0.13f, 0.75f, false },
        { "upper_arm_r", 0.13f, 0.75f, false },
        { "forearm_r",   0.13f, 0.75f, false },
        { "thigh_l",     0.14f, 0.75f, false },
        { "shin_l",      0.13f, 0.75f, false },
        { "thigh_r",     0.14f, 0.75f, false },
        { "shin_r",      0.13f, 0.75f, false },
    };
    return kSpecs;
}

void ArenaWorld::addStaticBox(const char* meshName,
                              const RoxMath::Vector3& centerBase,
                              const RoxMath::Vector3& scale,
                              const RoxMath::Vector4& kd)
{
    const int idx = m_location.addMesh(meshName, RoxScene::RoxTags(), RoxScene::RoxTransform());
    if (idx >= 0)
    {
        RoxScene::RoxMesh& m = m_location.modifyMesh(idx, false);
        m.setPos(centerBase);
        m.setScale(scale);
        for (int g = 0; g < m.getGroupsCount(); ++g)
            m.modifyMaterial(g).setParam("Kd", kd);
    }

    const RoxMath::Vector3 minPt(centerBase.x - scale.x * 0.5f, centerBase.y, centerBase.z - scale.z * 0.5f);
    const RoxMath::Vector3 maxPt(centerBase.x + scale.x * 0.5f, centerBase.y + scale.y, centerBase.z + scale.z * 0.5f);
    BoxObstacle obs;
    obs.aabb = RoxMath::Aabb(minPt, maxPt);
    obs.blocksPlayer = true;
    obs.blocksBullets = true;
    m_obstacles.push_back(obs);
}

void ArenaWorld::addObstacleForTest(const RoxMath::Aabb& aabb, bool blocksPlayer, bool blocksBullets)
{
    BoxObstacle obs;
    obs.aabb = aabb;
    obs.blocksPlayer = blocksPlayer;
    obs.blocksBullets = blocksBullets;
    m_obstacles.push_back(obs);
}

bool ArenaWorld::init()
{
    release();

    // Floor mesh (non-obstacle; raycastCover tests y=0 plane directly)
    m_location.addMesh("arena_floor.rms", RoxScene::RoxTags(), RoxScene::RoxTransform());

    // 4 Perimeter walls
    const RoxMath::Vector4 wallCol(0.30f, 0.34f, 0.40f, 1.0f);
    addStaticBox("cover_box.rms", RoxMath::Vector3(0.0f, 0.0f, -21.5f), RoxMath::Vector3(44.0f, 2.8f, 1.0f), wallCol);
    addStaticBox("cover_box.rms", RoxMath::Vector3(0.0f, 0.0f,  21.5f), RoxMath::Vector3(44.0f, 2.8f, 1.0f), wallCol);
    addStaticBox("cover_box.rms", RoxMath::Vector3(-21.5f, 0.0f, 0.0f), RoxMath::Vector3(1.0f, 2.8f, 44.0f), wallCol);
    addStaticBox("cover_box.rms", RoxMath::Vector3( 21.5f, 0.0f, 0.0f), RoxMath::Vector3(1.0f, 2.8f, 44.0f), wallCol);

    // 6 Symmetric cover crates (tactical range layout)
    const RoxMath::Vector4 crateLow(0.50f, 0.44f, 0.34f, 1.0f);
    const RoxMath::Vector4 crateHigh(0.42f, 0.37f, 0.30f, 1.0f);
    addStaticBox("cover_box.rms", RoxMath::Vector3(-4.2f, 0.0f,  1.5f), RoxMath::Vector3(2.4f, 1.2f, 1.0f), crateLow);
    addStaticBox("cover_box.rms", RoxMath::Vector3( 4.2f, 0.0f,  1.5f), RoxMath::Vector3(2.4f, 1.2f, 1.0f), crateLow);
    addStaticBox("cover_box.rms", RoxMath::Vector3(-8.5f, 0.0f, -6.5f), RoxMath::Vector3(2.2f, 2.2f, 1.4f), crateHigh);
    addStaticBox("cover_box.rms", RoxMath::Vector3( 8.5f, 0.0f, -6.5f), RoxMath::Vector3(2.2f, 2.2f, 1.4f), crateHigh);
    // Low peeking crate right in front of the right-side target dummy
    addStaticBox("cover_box.rms", RoxMath::Vector3( 4.5f, 0.0f, -9.2f), RoxMath::Vector3(2.0f, 1.05f, 0.8f), crateLow);
    addStaticBox("cover_box.rms", RoxMath::Vector3(-3.2f, 0.0f, -14.0f), RoxMath::Vector3(1.8f, 1.15f, 1.0f), crateLow);

    // 4 Corner pillars
    const RoxMath::Vector4 pillarCol(0.36f, 0.40f, 0.46f, 1.0f);
    addStaticBox("pillar.rms", RoxMath::Vector3(-12.0f, 0.0f, -12.0f), RoxMath::Vector3(1.4f, 4.5f, 1.4f), pillarCol);
    addStaticBox("pillar.rms", RoxMath::Vector3( 12.0f, 0.0f, -12.0f), RoxMath::Vector3(1.4f, 4.5f, 1.4f), pillarCol);
    addStaticBox("pillar.rms", RoxMath::Vector3(-12.0f, 0.0f,  12.0f), RoxMath::Vector3(1.4f, 4.5f, 1.4f), pillarCol);
    addStaticBox("pillar.rms", RoxMath::Vector3( 12.0f, 0.0f,  12.0f), RoxMath::Vector3(1.4f, 4.5f, 1.4f), pillarCol);

    // Load dummy animations
    if (!loadSharedAnim("anims/idle.ran", m_dummyIdleShared))
        return false;
    if (!loadSharedAnim("anims/hit_react.ran", m_dummyHitShared))
        return false;
    if (!loadSharedAnim("anims/knockdown.ran", m_dummyDownShared))
        return false;

    // 5 Firing-range target dummies (facing +Z toward player spawn)
    struct DummySpawn { float x, z, yawDeg; };
    const DummySpawn spawns[5] = {
        {  0.0f, -10.5f, 180.0f }, // Center close target
        { -6.0f, -12.5f, 165.0f }, // Left mid target
        {  4.5f, -11.0f, 188.0f }, // Peeking behind low crate
        { -2.5f, -17.5f, 176.0f }, // Far left target
        {  7.8f, -16.8f, 198.0f }, // Far right target
    };

    m_dummies.resize(5);
    for (int i = 0; i < 5; ++i)
    {
        TargetDummy& d = m_dummies[i];
        d.spawnPos = RoxMath::Vector3(spawns[i].x, 0.0f, spawns[i].z);
        d.yawRad = spawns[i].yawDeg * (3.14159265f / 180.0f);
        d.hp = d.maxHp = 100.0f;
        d.alive = true;
        d.knockedDown = false;
        d.hitReactTimer = 0.0f;
        d.respawnTimer = 0.0f;
        d.flashTimer = 0.0f;

        if (!d.mesh.load("target_dummy.rms"))
        {
            std::cerr << "[ArenaWorld] Failed to load target_dummy.rms" << std::endl;
            return false;
        }
        d.mesh.setPos(d.spawnPos);
        d.mesh.setRot(RoxMath::Quaternion(RoxMath::AngleRad(0.0f), RoxMath::AngleRad(d.yawRad), RoxMath::AngleRad(0.0f)));

        RoxScene::RoxAnimation aIdle, aHit, aDown;
        aIdle.create(m_dummyIdleShared);
        aIdle.setLoop(true);
        aHit.create(m_dummyHitShared);
        aHit.setLoop(false);
        aDown.create(m_dummyDownShared);
        aDown.setLoop(false);

        d.animIdle  = RoxScene::RoxAnimationProxy(aIdle);
        d.animHit   = RoxScene::RoxAnimationProxy(aHit);
        d.animDown  = RoxScene::RoxAnimationProxy(aDown);
        d.animIdle->setWeight(1.0f);
        d.animHit->setWeight(0.0f);
        d.animDown->setWeight(0.0f);

        d.mesh.setAnim(d.animIdle, 0, true);
        d.mesh.setAnim(d.animHit,  1, true);
        d.mesh.setAnim(d.animDown, 2, true);
        d.mesh.setAnimTime(static_cast<unsigned int>(i * 350), 0);
        d.mesh.update(0);
    }

    return true;
}

void ArenaWorld::release()
{
    for (TargetDummy& d : m_dummies)
        d.mesh.unload();
    m_dummies.clear();
    m_obstacles.clear();
    m_location.unload();
    m_dummyIdleShared.release();
    m_dummyHitShared.release();
    m_dummyDownShared.release();
    m_totalHits = 0;
    m_totalHeadshots = 0;
    m_totalKills = 0;
}

void ArenaWorld::setDummyHighlight(TargetDummy& d, const RoxMath::Vector4& color)
{
    for (int g = 0; g < d.mesh.getGroupsCount(); ++g)
        d.mesh.modifyMaterial(g).setParam("highlight", color);
}

void ArenaWorld::update(float dtSec)
{
    const float dt = std::max(dtSec, 0.0f);
    m_animMsRemainder += static_cast<double>(dt) * 1000.0;
    const unsigned int dtMs = static_cast<unsigned int>(m_animMsRemainder);
    m_animMsRemainder -= static_cast<double>(dtMs);

    m_location.update(static_cast<int>(dtMs));

    for (TargetDummy& d : m_dummies)
    {
        if (d.flashTimer > 0.0f)
        {
            d.flashTimer = std::max(0.0f, d.flashTimer - dt);
            const float a = d.flashTimer / 0.18f;
            if (d.flashHeadshot)
                setDummyHighlight(d, RoxMath::Vector4(1.0f, 0.85f, 0.15f, a));
            else
                setDummyHighlight(d, RoxMath::Vector4(1.0f, 0.22f, 0.18f, a));
        }

        if (!d.alive)
        {
            d.respawnTimer -= dt;
            d.animIdle->setWeight(0.0f);
            d.animHit->setWeight(0.0f);
            d.animDown->setWeight(1.0f);
            if (d.respawnTimer <= 0.0f)
            {
                d.alive = true;
                d.knockedDown = false;
                d.hp = d.maxHp;
                d.hitReactTimer = 0.0f;
                d.flashTimer = 0.0f;
                d.animIdle->setWeight(1.0f);
                d.animHit->setWeight(0.0f);
                d.animDown->setWeight(0.0f);
                setDummyHighlight(d, RoxMath::Vector4(0.0f, 0.0f, 0.0f, 0.0f));
            }
        }
        else if (d.hitReactTimer > 0.0f)
        {
            d.hitReactTimer -= dt;
            const float k = std::clamp(d.hitReactTimer / 0.42f, 0.0f, 1.0f);
            d.animIdle->setWeight(1.0f - k);
            d.animHit->setWeight(k);
            d.animDown->setWeight(0.0f);
            if (d.hitReactTimer <= 0.0f)
            {
                d.animIdle->setWeight(1.0f);
                d.animHit->setWeight(0.0f);
            }
        }
        else
        {
            d.animIdle->setWeight(1.0f);
            d.animHit->setWeight(0.0f);
            d.animDown->setWeight(0.0f);
        }

        d.mesh.update(dtMs);
    }
}

void ArenaWorld::draw() const
{
    m_location.draw();
    for (const TargetDummy& d : m_dummies)
        d.mesh.draw();
}

bool ArenaWorld::raycastCover(const RoxMath::Ray& ray, float maxDist, HitResult& outHit) const
{
    outHit = HitResult();
    float bestT = maxDist;

    for (const BoxObstacle& obs : m_obstacles)
    {
        if (!obs.blocksBullets)
            continue;
        float t = 0.0f;
        if (ray.testIntersect(obs.aabb, t, bestT) && t >= 0.0f && t < bestT)
        {
            bestT = t;
            outHit.hit = true;
            outHit.distance = t;
            outHit.point = ray.pointAt(t);
            outHit.normal = -ray.dir;
            outHit.dummyIndex = -1;
        }
    }

    // Floor plane y = 0 within arena bounds
    float floorT = 0.0f;
    if (ray.testIntersectPlane(RoxMath::Vector3(0.0f, 0.0f, 0.0f), RoxMath::Vector3(0.0f, 1.0f, 0.0f), floorT, bestT))
    {
        if (floorT >= 0.0f && floorT < bestT)
        {
            const RoxMath::Vector3 p = ray.pointAt(floorT);
            if (std::fabs(p.x) <= 22.0f && std::fabs(p.z) <= 22.0f)
            {
                bestT = floorT;
                outHit.hit = true;
                outHit.distance = floorT;
                outHit.point = p;
                outHit.normal = RoxMath::Vector3(0.0f, 1.0f, 0.0f);
                outHit.dummyIndex = -1;
            }
        }
    }

    return outHit.hit;
}

bool ArenaWorld::raycastDummies(const RoxMath::Ray& ray, float maxDist, HitResult& outHit) const
{
    outHit = HitResult();
    float bestT = maxDist;
    const auto& specs = getHitSphereSpec();

    for (int i = 0; i < static_cast<int>(m_dummies.size()); ++i)
    {
        const TargetDummy& d = m_dummies[i];
        if (!d.alive)
            continue;

        for (const BoneHitSphere& sp : specs)
        {
            const int bIdx = d.mesh.getBoneIdx(sp.boneName);
            if (bIdx < 0)
                continue;

            const RoxMath::Vector3 center = d.mesh.getBonePos(bIdx, false);
            float t = 0.0f;
            if (ray.testIntersectSphere(center, sp.radius, t, bestT) && t >= 0.0f && t < bestT)
            {
                bestT = t;
                outHit.hit = true;
                outHit.distance = t;
                outHit.point = ray.pointAt(t);
                RoxMath::Vector3 n = outHit.point - center;
                if (n.lengthSq() > 1e-6f) n.normalize();
                else n = -ray.dir;
                outHit.normal = n;
                outHit.dummyIndex = i;
                outHit.headshot = sp.headshot;
                outHit.hitBoneIdx = bIdx;
                outHit.damageMult = sp.damageMult;
            }
        }
    }

    return outHit.hit;
}

bool ArenaWorld::applyDummyHit(int dummyIdx, float damage, bool headshot)
{
    if (dummyIdx < 0 || dummyIdx >= static_cast<int>(m_dummies.size()))
        return false;

    TargetDummy& d = m_dummies[dummyIdx];
    if (!d.alive)
        return false;

    ++m_totalHits;
    if (headshot)
        ++m_totalHeadshots;

    d.hp -= damage;
    d.flashTimer = 0.18f;
    d.flashHeadshot = headshot;

    if (d.hp <= 0.0f)
    {
        d.hp = 0.0f;
        d.alive = false;
        d.knockedDown = true;
        d.respawnTimer = 3.0f;
        d.mesh.setAnimTime(0, 2);
        d.animIdle->setWeight(0.0f);
        d.animHit->setWeight(0.0f);
        d.animDown->setWeight(1.0f);
        ++m_totalKills;
    }
    else
    {
        d.hitReactTimer = 0.42f;
        d.mesh.setAnimTime(0, 1);
    }

    return true;
}

} // namespace tps
