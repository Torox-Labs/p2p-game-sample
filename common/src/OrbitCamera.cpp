#include "rox_viewer/OrbitCamera.h"

#include <RoxMath/RoxConstants.h>
#include <RoxMath/RoxMatrix.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace RoxViewer
{

namespace
{
    constexpr float kMinPitch = -1.48f; // ~ -84.8 deg
    constexpr float kMaxPitch =  1.48f; // ~ +84.8 deg
    constexpr float kMinDist  =  0.25f;
    constexpr float kMaxDist  = 80.0f;
}

OrbitCamera::OrbitCamera()
    : m_target(0.0f, 0.7f, 0.0f),
      m_yaw(0.58f),
      m_pitch(0.32f),
      m_distance(4.2f),
      m_fov_deg(50.0f),
      m_near_plane(0.05f),
      m_far_plane(200.0f),
      m_default_target(0.0f, 0.7f, 0.0f),
      m_default_yaw(0.58f),
      m_default_pitch(0.32f),
      m_default_distance(4.2f)
{
}

void OrbitCamera::setDefaults(const RoxMath::Vector3& target, float yaw_rad, float pitch_rad, float distance)
{
    m_default_target = target;
    m_default_yaw = yaw_rad;
    m_default_pitch = std::clamp(pitch_rad, kMinPitch, kMaxPitch);
    m_default_distance = std::clamp(distance, kMinDist, kMaxDist);
    reset();
}

void OrbitCamera::reset()
{
    m_target = m_default_target;
    m_yaw = m_default_yaw;
    m_pitch = m_default_pitch;
    m_distance = m_default_distance;
}

RoxMath::Vector3 OrbitCamera::getPosition() const
{
    const float cp = std::cos(m_pitch);
    const float sp = std::sin(m_pitch);
    const float sy = std::sin(m_yaw);
    const float cy = std::cos(m_yaw);

    return m_target + RoxMath::Vector3(cp * sy, sp, cp * cy) * m_distance;
}

void OrbitCamera::orbit(float dx_pixels, float dy_pixels)
{
    const float sensitivity = 0.0075f;
    m_yaw -= dx_pixels * sensitivity;
    m_pitch = std::clamp(m_pitch + dy_pixels * sensitivity, kMinPitch, kMaxPitch);
}

void OrbitCamera::pan(float dx_pixels, float dy_pixels, float viewport_h)
{
    const RoxMath::Vector3 pos = getPosition();
    RoxMath::Vector3 forward = m_target - pos;
    if (forward.lengthSq() < 1.0e-8f)
        forward = RoxMath::Vector3(0.0f, 0.0f, -1.0f);
    else
        forward.normalize();

    RoxMath::Vector3 world_up(0.0f, 1.0f, 0.0f);
    RoxMath::Vector3 right = RoxMath::Vector3::cross(forward, world_up);
    if (right.lengthSq() < 1.0e-6f)
        right = RoxMath::Vector3(1.0f, 0.0f, 0.0f);
    else
        right.normalize();

    RoxMath::Vector3 up = RoxMath::Vector3::cross(right, forward);
    if (up.lengthSq() > 1.0e-8f)
        up.normalize();

    const float fov_rad = m_fov_deg * (RoxMath::Constants::pi / 180.0f);
    const float scale = (2.0f * m_distance * std::tan(fov_rad * 0.5f)) / std::max(viewport_h, 1.0f);
    m_target += (-right * dx_pixels + up * dy_pixels) * scale;
}

void OrbitCamera::zoom(float wheel_delta)
{
    m_distance = std::clamp(m_distance * std::pow(0.88f, wheel_delta), kMinDist, kMaxDist);
}

void OrbitCamera::frameAabb(const RoxMath::Aabb& box)
{
    m_target = box.origin;
    const float radius = std::max(box.delta.length(), 0.25f);
    const float fov_rad = m_fov_deg * (RoxMath::Constants::pi / 180.0f);
    const float sin_half = std::max(std::sin(fov_rad * 0.5f), 0.1f);
    m_distance = std::clamp((radius / sin_half) * 1.25f, 0.5f, 60.0f);
}

void OrbitCamera::setPreset(CameraPreset preset)
{
    const float kHalfPi = RoxMath::Constants::pi * 0.5f;
    switch (preset)
    {
    case CameraPreset::Front:  m_yaw = 0.0f;            m_pitch = 0.0f;     break;
    case CameraPreset::Back:   m_yaw = RoxMath::Constants::pi; m_pitch = 0.0f; break;
    case CameraPreset::Right:  m_yaw = kHalfPi;         m_pitch = 0.0f;     break;
    case CameraPreset::Left:   m_yaw = -kHalfPi;        m_pitch = 0.0f;     break;
    case CameraPreset::Top:    m_yaw = 0.0f;            m_pitch = kMaxPitch; break;
    case CameraPreset::Bottom: m_yaw = 0.0f;            m_pitch = kMinPitch; break;
    case CameraPreset::Iso:    m_yaw = 0.65f;           m_pitch = 0.42f;    break;
    }
}

void OrbitCamera::applyTo(RoxScene::RoxCamera& cam, float aspect) const
{
    const float safe_aspect = std::max(aspect, 0.05f);
    cam.setProj(RoxMath::AngleDeg(m_fov_deg), safe_aspect, m_near_plane, m_far_plane);

    const RoxMath::Vector3 pos = getPosition();
    RoxMath::Vector3 dir = m_target - pos;
    if (dir.lengthSq() < 1.0e-8f)
        dir = RoxMath::Vector3(0.0f, 0.0f, -1.0f);
    else
        dir.normalize();

    cam.setPos(pos);
    cam.setRot(dir);
}

void OrbitCamera::syncFromViewMatrix(const float view16[16])
{
    if (!view16)
        return;

    RoxMath::Matrix4 inv;
    std::memcpy(inv[0], view16, 16 * sizeof(float));
    inv.invert();

    const RoxMath::Vector3 cam_pos = inv.get_pos();
    RoxMath::Vector3 forward(-inv[2][0], -inv[2][1], -inv[2][2]);
    if (forward.lengthSq() < 1.0e-8f)
        return;
    forward.normalize();

    // Orbit around the current target distance along the new view direction
    const RoxMath::Vector3 offset = cam_pos - m_target;
    const float dist = offset.length();
    if (dist > 1.0e-4f)
        m_distance = std::clamp(dist, kMinDist, kMaxDist);

    const RoxMath::Vector3 new_pos = m_target - forward * m_distance;
    const RoxMath::Vector3 dir = new_pos - m_target;
    const float len = dir.length();
    if (len < 1.0e-5f)
        return;

    m_pitch = std::clamp(std::asin(std::clamp(dir.y / len, -1.0f, 1.0f)), kMinPitch, kMaxPitch);
    m_yaw = std::atan2(dir.x, dir.z);
}

void OrbitCamera::setPitch(float pitch_rad)
{
    m_pitch = std::clamp(pitch_rad, kMinPitch, kMaxPitch);
}

void OrbitCamera::setDistance(float distance)
{
    m_distance = std::clamp(distance, kMinDist, kMaxDist);
}

void OrbitCamera::setFovDeg(float fov_deg)
{
    m_fov_deg = std::clamp(fov_deg, 15.0f, 110.0f);
}

} // namespace RoxViewer
