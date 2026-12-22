#pragma once

#include <RoxMath/RoxAabb.h>
#include <RoxMath/RoxVector.h>
#include <RoxScene/RoxCamera.h>

namespace RoxViewer
{

enum class CameraPreset
{
    Front,
    Back,
    Left,
    Right,
    Top,
    Bottom,
    Iso
};

class OrbitCamera
{
public:
    OrbitCamera();

    void setDefaults(const RoxMath::Vector3& target, float yaw_rad, float pitch_rad, float distance);
    void reset();

    void orbit(float dx_pixels, float dy_pixels);
    void pan(float dx_pixels, float dy_pixels, float viewport_h);
    void zoom(float wheel_delta);

    void frameAabb(const RoxMath::Aabb& box);
    void setPreset(CameraPreset preset);

    void applyTo(RoxScene::RoxCamera& cam, float aspect) const;
    void syncFromViewMatrix(const float view16[16]);

    RoxMath::Vector3 getPosition() const;
    const RoxMath::Vector3& getTarget() const { return m_target; }
    void setTarget(const RoxMath::Vector3& target) { m_target = target; }

    float getYaw() const { return m_yaw; }
    float getPitch() const { return m_pitch; }
    float getDistance() const { return m_distance; }
    float getFovDeg() const { return m_fov_deg; }
    float getNearPlane() const { return m_near_plane; }
    float getFarPlane() const { return m_far_plane; }

    void setYaw(float yaw_rad) { m_yaw = yaw_rad; }
    void setPitch(float pitch_rad);
    void setDistance(float distance);
    void setFovDeg(float fov_deg);

private:
    RoxMath::Vector3 m_target;
    float m_yaw;
    float m_pitch;
    float m_distance;
    float m_fov_deg;
    float m_near_plane;
    float m_far_plane;

    RoxMath::Vector3 m_default_target;
    float m_default_yaw;
    float m_default_pitch;
    float m_default_distance;
};

} // namespace RoxViewer
