#pragma once

#include "TpsTypes.h"

#include <RoxMath/RoxVector.h>
#include <vector>

namespace tps
{

struct MoveInput
{
    float forward = 0.0f; // +1 W, -1 S
    float right = 0.0f;   // +1 D, -1 A
    bool sprint = false;
    bool crouchToggle = false;
    bool crouchHold = false;
    bool jumpPressed = false;
    bool ads = false;
};

class PlayerController
{
public:
    void reset(const RoxMath::Vector3& pos = RoxMath::Vector3(0.0f, 0.0f, 6.0f));

    void update(float dtSec,
                const MoveInput& input,
                float aimYaw,
                float aimPitch,
                bool orbitMode,
                bool reloading,
                WeaponSlot slot,
                int ammo,
                int maxAmmo,
                uint32_t fireSeq,
                const std::vector<BoxObstacle>& obstacles);

    const CharacterSimState& getState() const { return m_state; }
    void setPosition(const RoxMath::Vector3& pos) { m_state.pos = pos; }

private:
    CharacterSimState m_state;
    bool m_crouchToggled = false;
    float m_coyoteTimer = 0.0f;
    float m_jumpBufferTimer = 0.0f;
};

} // namespace tps
