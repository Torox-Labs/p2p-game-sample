#include "DebugHudRenderer.h"

#include <RoxMath/RoxMatrix.h>
#include <RoxRender/RoxRender.h>
#include <RoxScene/RoxCamera.h>
#include <algorithm>
#include <cmath>

namespace tps
{

void DebugHudRenderer::release()
{
    m_debug3d.release();
    m_hud2d.release();
}

void DebugHudRenderer::drawWorldSkeleton(const RoxScene::RoxMesh& mesh,
                                         const RoxMath::Vector4& boneColor,
                                         const RoxMath::Vector4& jointColor,
                                         bool drawExtras,
                                         const RoxMath::Vector3& ikTargetWorld)
{
    const RoxRender::RoxSkeleton& sk = mesh.getSkeleton();
    const int count = sk.getBonesCount();
    for (int i = 0; i < count; ++i)
    {
        const RoxMath::Vector3 p = mesh.getBonePos(i, false);
        m_debug3d.addPoint(p, jointColor);
        const int parent = sk.getBoneParentIdx(i);
        if (parent >= 0)
            m_debug3d.addLine(p, mesh.getBonePos(parent, false), boneColor);
    }

    if (!drawExtras)
        return;

    // Magenta diamond at IK target
    const float r = 0.06f;
    const RoxMath::Vector4 mag(1.0f, 0.2f, 1.0f, 1.0f);
    m_debug3d.addLine(ikTargetWorld + RoxMath::Vector3(-r, 0, 0), ikTargetWorld + RoxMath::Vector3(r, 0, 0), mag);
    m_debug3d.addLine(ikTargetWorld + RoxMath::Vector3(0, -r, 0), ikTargetWorld + RoxMath::Vector3(0, r, 0), mag);
    m_debug3d.addLine(ikTargetWorld + RoxMath::Vector3(0, 0, -r), ikTargetWorld + RoxMath::Vector3(0, 0, r), mag);

    // RGB triad at weapon_socket
    const int sockIdx = mesh.getBoneIdx("weapon_socket");
    if (sockIdx >= 0)
    {
        const RoxMath::Vector3 sp = mesh.getBonePos(sockIdx, false);
        const RoxMath::Quaternion sr = mesh.getBoneRot(sockIdx, false);
        const float len = 0.22f;
        m_debug3d.addLine(sp, sp + sr.rotate(RoxMath::Vector3(len, 0, 0)), RoxMath::Vector4(1.0f, 0.2f, 0.2f, 1.0f));
        m_debug3d.addLine(sp, sp + sr.rotate(RoxMath::Vector3(0, len, 0)), RoxMath::Vector4(0.2f, 1.0f, 0.2f, 1.0f));
        m_debug3d.addLine(sp, sp + sr.rotate(RoxMath::Vector3(0, 0, -len)), RoxMath::Vector4(0.2f, 0.5f, 1.0f, 1.0f));
    }
}

void DebugHudRenderer::drawWireSphere(const RoxMath::Vector3& center,
                                      float radius,
                                      const RoxMath::Vector4& color)
{
    constexpr int kSegs = 12;
    constexpr float kTwoPi = 6.283185307f;
    for (int i = 0; i < kSegs; ++i)
    {
        const float a0 = kTwoPi * (static_cast<float>(i) / kSegs);
        const float a1 = kTwoPi * (static_cast<float>(i + 1) / kSegs);
        const float c0 = std::cos(a0) * radius;
        const float s0 = std::sin(a0) * radius;
        const float c1 = std::cos(a1) * radius;
        const float s1 = std::sin(a1) * radius;

        m_debug3d.addLine(center + RoxMath::Vector3(c0, s0, 0), center + RoxMath::Vector3(c1, s1, 0), color);
        m_debug3d.addLine(center + RoxMath::Vector3(c0, 0, s0), center + RoxMath::Vector3(c1, 0, s1), color);
        m_debug3d.addLine(center + RoxMath::Vector3(0, c0, s0), center + RoxMath::Vector3(0, c1, s1), color);
    }
}

void DebugHudRenderer::render3D(const CharacterAnimator& animator,
                                const ArenaWorld& arena,
                                const WeaponSystem& weapons,
                                const ToggleFlags& toggles)
{
    m_debug3d.clear();
    m_debug3d.setPointSize(5.0f);
    m_debug3d.setLineWidth(2.0f);

    // Bullet tracers (always shown)
    for (const BulletTracer& tr : weapons.getTracers())
    {
        const float a = std::clamp(tr.life / tr.maxLife, 0.0f, 1.0f);
        RoxMath::Vector4 c = tr.headshot
            ? RoxMath::Vector4(1.0f, 0.85f, 0.15f, a)
            : (tr.hitTarget ? RoxMath::Vector4(1.0f, 0.35f, 0.20f, a) : RoxMath::Vector4(1.0f, 0.96f, 0.65f, a));
        m_debug3d.addLine(tr.start, tr.end, c);
    }

    // Muzzle flash star
    if (weapons.getMuzzleFlashTimer() > 0.0f)
    {
        const RoxMath::Vector3 mp = weapons.getMuzzleWorldPos();
        const float s = 0.14f;
        const RoxMath::Vector4 fc(1.0f, 0.82f, 0.25f, 1.0f);
        m_debug3d.addLine(mp - RoxMath::Vector3(s, 0, 0), mp + RoxMath::Vector3(s, 0, 0), fc);
        m_debug3d.addLine(mp - RoxMath::Vector3(0, s, 0), mp + RoxMath::Vector3(0, s, 0), fc);
        m_debug3d.addLine(mp - RoxMath::Vector3(0, 0, s), mp + RoxMath::Vector3(0, 0, s), fc);
    }

    // F1: Skeleton overlay
    if (toggles.showSkeleton)
    {
        drawWorldSkeleton(animator.getActiveMesh(),
                          RoxMath::Vector4(0.15f, 0.95f, 1.0f, 1.0f),
                          RoxMath::Vector4(0.25f, 1.0f, 0.35f, 1.0f),
                          true,
                          animator.getIkTargetWorldPos());

        for (const TargetDummy& d : arena.getDummies())
        {
            drawWorldSkeleton(d.mesh,
                              RoxMath::Vector4(1.0f, 0.68f, 0.18f, 1.0f),
                              RoxMath::Vector4(1.0f, 0.90f, 0.25f, 1.0f),
                              false,
                              RoxMath::Vector3::zero());
        }
    }

    // F2: Bone hit spheres, dynamic AABBs, and last camera/muzzle rays
    if (toggles.showHitboxes)
    {
        const RoxScene::RoxMesh& playerMesh = animator.getActiveMesh();
        if (playerMesh.hasAabb())
            m_debug3d.addAabb(playerMesh.getAabb(), RoxMath::Vector4(0.2f, 1.0f, 0.85f, 1.0f));

        const auto& specs = ArenaWorld::getHitSphereSpec();
        for (const TargetDummy& d : arena.getDummies())
        {
            if (d.mesh.hasAabb())
                m_debug3d.addAabb(d.mesh.getAabb(), RoxMath::Vector4(1.0f, 0.78f, 0.2f, 1.0f));

            if (!d.alive)
                continue;

            for (const BoneHitSphere& sp : specs)
            {
                const int bIdx = d.mesh.getBoneIdx(sp.boneName);
                if (bIdx < 0)
                    continue;
                RoxMath::Vector4 col = sp.headshot
                    ? RoxMath::Vector4(1.0f, 0.20f, 0.20f, 1.0f)
                    : (sp.damageMult >= 1.0f
                           ? RoxMath::Vector4(1.0f, 0.90f, 0.20f, 1.0f)
                           : RoxMath::Vector4(0.35f, 0.75f, 1.0f, 1.0f));
                drawWireSphere(d.mesh.getBonePos(bIdx, false), sp.radius, col);
            }
        }

        if (weapons.getLastCamRay().valid)
            m_debug3d.addLine(weapons.getLastCamRay().origin, weapons.getLastCamRay().end,
                              RoxMath::Vector4(0.2f, 0.6f, 1.0f, 1.0f));
        if (weapons.getLastMuzzleRay().valid)
            m_debug3d.addLine(weapons.getLastMuzzleRay().origin, weapons.getLastMuzzleRay().end,
                              RoxMath::Vector4(1.0f, 0.25f, 0.85f, 1.0f));
    }

    RoxRender::State st;
    st.depth_test = !toggles.showSkeleton; // X-ray skeletons when F1 is active
    st.depth_comparison = RoxRender::DepthTest::NOT_GREATER;
    st.zwrite = false;
    st.blend = true;
    st.blend_src = RoxRender::Blend::SRC_ALPHA;
    st.blend_dst = RoxRender::Blend::INV_SRC_ALPHA;
    st.cull_face = false;
    RoxRender::setState(st);
    RoxRender::setProjectionMatrix(RoxScene::getCamera().getProjMatrix());
    RoxRender::setModelViewMatrix(RoxScene::getCamera().getViewMatrix());
    m_debug3d.draw();
}

void DebugHudRenderer::drawRect(float x, float y, float w, float h, const RoxMath::Vector4& color)
{
    m_hud2d.addQuad(
        RoxMath::Vector3(x, y, 0.0f),
        RoxMath::Vector3(x + w, y, 0.0f),
        RoxMath::Vector3(x + w, y + h, 0.0f),
        RoxMath::Vector3(x, y + h, 0.0f),
        color);
}

void DebugHudRenderer::drawRectOutline(float x, float y, float w, float h, const RoxMath::Vector4& color)
{
    m_hud2d.addLine(RoxMath::Vector3(x, y, 0.0f), RoxMath::Vector3(x + w, y, 0.0f), color);
    m_hud2d.addLine(RoxMath::Vector3(x + w, y, 0.0f), RoxMath::Vector3(x + w, y + h, 0.0f), color);
    m_hud2d.addLine(RoxMath::Vector3(x + w, y + h, 0.0f), RoxMath::Vector3(x, y + h, 0.0f), color);
    m_hud2d.addLine(RoxMath::Vector3(x, y + h, 0.0f), RoxMath::Vector3(x, y, 0.0f), color);
}

void DebugHudRenderer::render2D(unsigned int vpW,
                                unsigned int vpH,
                                const CharacterSimState& sim,
                                const AnimatorTelemetry& telemetry,
                                const WeaponSystem& weapons,
                                const ToggleFlags& toggles,
                                float adsBlend,
                                float recoilKick)
{
    if (vpW == 0 || vpH == 0)
        return;

    const float w = static_cast<float>(vpW);
    const float h = static_cast<float>(vpH);
    const float cx = w * 0.5f;
    const float cy = h * 0.5f;

    m_hud2d.clear();
    m_hud2d.setLineWidth(2.0f);

    // 1. Dynamic center crosshair
    const float gap = (10.0f - 5.0f * adsBlend) + recoilKick * 180.0f;
    const float arm = 8.0f;
    const RoxMath::Vector4 chCol = sim.ads
        ? RoxMath::Vector4(0.25f, 1.0f, 0.85f, 0.95f)
        : RoxMath::Vector4(0.95f, 0.98f, 1.0f, 0.90f);

    m_hud2d.addLine(RoxMath::Vector3(cx - gap - arm, cy, 0), RoxMath::Vector3(cx - gap, cy, 0), chCol);
    m_hud2d.addLine(RoxMath::Vector3(cx + gap, cy, 0), RoxMath::Vector3(cx + gap + arm, cy, 0), chCol);
    m_hud2d.addLine(RoxMath::Vector3(cx, cy - gap - arm, 0), RoxMath::Vector3(cx, cy - gap, 0), chCol);
    m_hud2d.addLine(RoxMath::Vector3(cx, cy + gap, 0), RoxMath::Vector3(cx, cy + gap + arm, 0), chCol);
    drawRect(cx - 1.5f, cy - 1.5f, 3.0f, 3.0f, chCol);

    // Hitmarker X on recent hit
    if (weapons.getHitmarkerTimer() > 0.0f)
    {
        const float ha = std::clamp(weapons.getHitmarkerTimer() / 0.16f, 0.0f, 1.0f);
        const RoxMath::Vector4 hmCol = weapons.wasLastHitHeadshot()
            ? RoxMath::Vector4(1.0f, 0.85f, 0.10f, ha)
            : RoxMath::Vector4(1.0f, 0.22f, 0.20f, ha);
        const float o = 5.0f;
        const float len = 8.0f;
        m_hud2d.addLine(RoxMath::Vector3(cx - o - len, cy - o - len, 0), RoxMath::Vector3(cx - o, cy - o, 0), hmCol);
        m_hud2d.addLine(RoxMath::Vector3(cx + o + len, cy - o - len, 0), RoxMath::Vector3(cx + o, cy - o, 0), hmCol);
        m_hud2d.addLine(RoxMath::Vector3(cx - o - len, cy + o + len, 0), RoxMath::Vector3(cx - o, cy + o, 0), hmCol);
        m_hud2d.addLine(RoxMath::Vector3(cx + o + len, cy + o + len, 0), RoxMath::Vector3(cx + o, cy + o, 0), hmCol);
    }

    // 2. Bottom-left: 7 Animation Layer Weight Bars (L0..L6) + F1..F6 Pips + Speed Bar
    const float panelX = 18.0f;
    const float panelY = h - 151.0f;
    drawRect(panelX, panelY, 178.0f, 133.0f, RoxMath::Vector4(0.06f, 0.08f, 0.12f, 0.68f));
    drawRectOutline(panelX, panelY, 178.0f, 133.0f, RoxMath::Vector4(0.35f, 0.45f, 0.58f, 0.75f));

    const RoxMath::Vector4 layerCols[7] = {
        RoxMath::Vector4(0.45f, 0.62f, 0.90f, 0.95f), // L0 Loco Out
        RoxMath::Vector4(0.20f, 0.85f, 0.95f, 0.95f), // L1 Loco Active
        RoxMath::Vector4(0.30f, 0.90f, 0.45f, 0.95f), // L2 Upper Hip Aim
        RoxMath::Vector4(0.20f, 0.75f, 0.55f, 0.95f), // L3 Upper ADS Aim
        RoxMath::Vector4(1.00f, 0.68f, 0.18f, 0.95f), // L4 Reload
        RoxMath::Vector4(1.00f, 0.25f, 0.25f, 0.95f), // L5 Additive Recoil
        RoxMath::Vector4(0.78f, 0.45f, 0.95f, 0.95f), // L6 Bezier Breath
    };
    for (int i = 0; i < 7; ++i)
    {
        const float by = panelY + 10.0f + i * 13.0f;
        drawRect(panelX + 10.0f, by, 158.0f, 8.0f, RoxMath::Vector4(0.14f, 0.17f, 0.22f, 0.85f));
        const float fw = 158.0f * std::clamp(telemetry.layerWeights[i], 0.0f, 1.0f);
        if (fw > 0.5f)
            drawRect(panelX + 10.0f, by, fw, 8.0f, layerCols[i]);
    }

    // Toggle status pips (F1..F6)
    const bool states[6] = {
        toggles.showSkeleton, toggles.showHitboxes, toggles.masking,
        toggles.aimPitch, toggles.ikEnabled, toggles.orbitMode
    };
    for (int i = 0; i < 6; ++i)
    {
        const float px = panelX + 10.0f + i * 27.0f;
        const float py = panelY + 106.0f;
        const RoxMath::Vector4 pc = states[i]
            ? RoxMath::Vector4(0.20f, 0.95f, 0.60f, 0.95f)
            : RoxMath::Vector4(0.28f, 0.30f, 0.35f, 0.70f);
        drawRect(px, py, 20.0f, 8.0f, pc);
        drawRectOutline(px, py, 20.0f, 8.0f, RoxMath::Vector4(0.7f, 0.8f, 0.9f, 0.5f));
    }

    // Speed bar (0.25x..2.0x)
    const float spFrac = std::clamp(telemetry.speedScale / 2.0f, 0.0f, 1.0f);
    drawRect(panelX + 10.0f, panelY + 119.0f, 158.0f, 6.0f, RoxMath::Vector4(0.14f, 0.17f, 0.22f, 0.85f));
    drawRect(panelX + 10.0f, panelY + 119.0f, 158.0f * spFrac, 6.0f, RoxMath::Vector4(0.95f, 0.85f, 0.30f, 0.95f));

    // 3. Bottom-right: Ammo bar
    const float ammoW = 180.0f;
    const float ammoX = w - ammoW - 18.0f;
    const float ammoY = h - 46.0f;
    drawRect(ammoX, ammoY, ammoW, 28.0f, RoxMath::Vector4(0.06f, 0.08f, 0.12f, 0.72f));
    drawRectOutline(ammoX, ammoY, ammoW, 28.0f, RoxMath::Vector4(0.35f, 0.45f, 0.58f, 0.80f));

    const float frac = (sim.maxAmmo > 0) ? (static_cast<float>(sim.ammo) / static_cast<float>(sim.maxAmmo)) : 0.0f;
    RoxMath::Vector4 aCol = RoxMath::Vector4(0.25f, 0.90f, 0.70f, 0.95f);
    if (sim.reloading)
        aCol = RoxMath::Vector4(0.25f, 0.85f, 1.0f, 0.95f);
    else if (frac < 0.25f)
        aCol = RoxMath::Vector4(1.0f, 0.28f, 0.25f, 0.95f);
    else if (frac < 0.50f)
        aCol = RoxMath::Vector4(1.0f, 0.72f, 0.20f, 0.95f);

    drawRect(ammoX + 6.0f, ammoY + 6.0f, (ammoW - 12.0f) * std::clamp(frac, 0.0f, 1.0f), 16.0f, aCol);

    // Draw in pixel orthographic coordinates, then restore camera projection
    RoxMath::Matrix4 ortho;
    ortho.ortho(0.0f, w, h, 0.0f, -1.0f, 1.0f);

    RoxRender::State st;
    st.depth_test = false;
    st.zwrite = false;
    st.blend = true;
    st.blend_src = RoxRender::Blend::SRC_ALPHA;
    st.blend_dst = RoxRender::Blend::INV_SRC_ALPHA;
    st.cull_face = false;
    RoxRender::setState(st);
    RoxRender::setProjectionMatrix(ortho);
    RoxRender::setModelViewMatrix(RoxMath::Matrix4());
    m_hud2d.draw();

    RoxRender::setProjectionMatrix(RoxScene::getCamera().getProjMatrix());
}

} // namespace tps
