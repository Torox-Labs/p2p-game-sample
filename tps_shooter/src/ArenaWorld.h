#pragma once

#include "TpsTypes.h"

#include <RoxMath/RoxRay.h>
#include <RoxScene/RoxAnimation.h>
#include <RoxScene/RoxLocation.h>
#include <RoxScene/RoxMesh.h>
#include <vector>

namespace tps
{

// Registers custom RMS loader that automatically populates aabb_bone_extends on skinned meshes
void registerTpsMeshLoader();

struct TargetDummy
{
    RoxScene::RoxMesh mesh;
    RoxMath::Vector3 spawnPos;
    float yawRad = 0.0f;
    float hp = 100.0f;
    float maxHp = 100.0f;
    bool alive = true;
    bool knockedDown = false;
    float hitReactTimer = 0.0f;
    float respawnTimer = 0.0f;
    float flashTimer = 0.0f;
    bool flashHeadshot = false;
    RoxScene::RoxAnimationProxy animIdle;
    RoxScene::RoxAnimationProxy animHit;
    RoxScene::RoxAnimationProxy animDown;
};

class ArenaWorld
{
public:
    bool init();
    void release();

    void update(float dtSec);
    void draw() const;

    const std::vector<BoxObstacle>& getObstacles() const { return m_obstacles; }
    void addObstacleForTest(const RoxMath::Aabb& aabb, bool blocksPlayer = true, bool blocksBullets = true);
    void clearObstaclesForTest() { m_obstacles.clear(); }

    bool raycastCover(const RoxMath::Ray& ray, float maxDist, HitResult& outHit) const;
    bool raycastDummies(const RoxMath::Ray& ray, float maxDist, HitResult& outHit) const;
    bool applyDummyHit(int dummyIdx, float damage, bool headshot);

    const std::vector<TargetDummy>& getDummies() const { return m_dummies; }
    std::vector<TargetDummy>& getDummiesMutable() { return m_dummies; }

    static const std::vector<BoneHitSphere>& getHitSphereSpec();

    int getTotalHits() const { return m_totalHits; }
    int getTotalHeadshots() const { return m_totalHeadshots; }
    int getTotalKills() const { return m_totalKills; }

private:
    void addStaticBox(const char* meshName,
                      const RoxMath::Vector3& centerBase,
                      const RoxMath::Vector3& scale,
                      const RoxMath::Vector4& kd);
    void setDummyHighlight(TargetDummy& d, const RoxMath::Vector4& color);

    RoxScene::RoxLocation m_location;
    std::vector<BoxObstacle> m_obstacles;
    std::vector<TargetDummy> m_dummies;

    RoxScene::SharedAnimation m_dummyIdleShared;
    RoxScene::SharedAnimation m_dummyHitShared;
    RoxScene::SharedAnimation m_dummyDownShared;

    double m_animMsRemainder = 0.0;
    int m_totalHits = 0;
    int m_totalHeadshots = 0;
    int m_totalKills = 0;
};

} // namespace tps
