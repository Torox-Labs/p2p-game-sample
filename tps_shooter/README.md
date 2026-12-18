# TPS Shooter — Rox Engine Animation Sandbox

A mouse + keyboard third-person shooter sandbox built on **rox-engine** to test and inspect its skeletal animation, blending, masking, bone override, float curve, Bezier interpolation, bound, and CCD IK systems. All assets (`.rms` meshes and `.ran` animations) are generated procedurally via Python so nothing external is required.

## Build & Run

From the workspace root containing `rox-engine/` and `p2p-game-sample/`:

```bash
# 1. Regenerate assets (optional; pre-generated assets live in resources/)
python3 p2p-game-sample/tps_shooter/tools/generate_tps_assets.py

# 2. Configure & build
cmake -S p2p-game-sample/tps_shooter -B p2p-game-sample/tps_shooter/build -DCMAKE_BUILD_TYPE=Debug
cmake --build p2p-game-sample/tps_shooter/build --parallel

# 3. Run headless tests
ctest --test-dir p2p-game-sample/tps_shooter/build --output-on-failure

# 4. Run the game
./p2p-game-sample/tps_shooter/build/tps_shooter
```

For automated headless verification under Xvfb:

```bash
xvfb-run -a -s "-screen 0 1280x720x24" ./p2p-game-sample/tps_shooter/build/tps_shooter --smoke-frames 15
```

## Controls

| Category | Input | Action |
|---|---|---|
| Movement | `WASD` | Camera-relative move |
| Movement | `Shift` | Sprint |
| Movement | `C` / `Ctrl` | Crouch (toggle / hold) |
| Movement | `Space` | Jump |
| Combat | `Mouse` | Aim (RMB-drag fallback when unlocked) |
| Combat | `LMB` | Fire |
| Combat | `RMB` | Aim Down Sights (ADS) |
| Combat | `R` | Reload |
| Combat | `Scroll` | Adjust camera boom distance |
| Combat | `1` / `2` | Swap Rifle / Sniper Rifle |
| Sandbox | `F1` | Toggle skeleton overlay (world bones, IK target, weapon socket triad) |
| Sandbox | `F2` | Toggle bone hit spheres, dynamic AABBs, and camera/muzzle rays |
| Sandbox | `F3` | Toggle upper/lower bone masking |
| Sandbox | `F4` | Toggle procedural aim pitch bone overrides |
| Sandbox | `F5` | Toggle 2-bone left-hand CCD IK |
| Sandbox | `F6` | Toggle front orbit inspection camera |
| Sandbox | `[` / `]` | Animation speed scale (0.25× – 2.0×) |
| System | `Tab` | Toggle mouse lock |
| System | `Esc` | Unlock mouse / quit |

## Rox Engine Animation Features Showcased

- **22-bone skinned rig (`soldier.rms`, `target_dummy.rms`)**: GPU quaternion skinning in `resources/skinned.rsh` with dual-bone smooth joint weights.
- **7-layer blend stack (`CharacterAnimator`)**:
  - `L0` / `L1`: Phase-matched locomotion crossfade with smoothstep easing, mid-fade reversal, ground-speed scaling, and reverse walk on `S` (`lerp=true`, weights summing to `1.0`).
  - `L2`: Masked upper-body hip aim (`upper_hip_aim.ran`).
  - `L3`: Masked upper-body ADS aim (`upper_ads_aim.ran`, smoothly crossfades with `L2`).
  - `L4`: Masked upper-body reload (`upper_reload.ran`) driving ammo refill via `mag_event` float curve.
  - `L5`: Additive recoil (`upper_fire_recoil.ran`, `lerp=false`).
  - `L6`: Procedural `RoxBezier` breathing clip (`lerp=false`).
- **Bone masking (`F3`)**: Separates lower-body locomotion (8 bones) from upper-body combat (13 bones).
- **Procedural overrides (`F4`)**: Character-space conjugated aim pitch distributed across `spine` (30%), `chest` (45%), and `head` (25%) with zero sideways roll.
- **Smooth controls & feel**: High-resolution `steady_clock` frame delta, fractional-ms animation accumulator, relative mouse-delta tracking with warp-echo handling (and Win32 cursor clip/hide when locked), coyote time, jump buffering, wall-sliding collision, smooth crouch pivot, and fast-in/gentle-out spring-arm camera.
- **Shoulder bounds**: `RoxSkeleton::addBound` follows `upper_arm_l/r` on `shoulder_l/r`.
- **2-bone CCD IK (`F5`)**: `RoxSkeleton::addIk` + `addIkLink` (child-to-parent: `forearm_l`, `upper_arm_l`) snaps `hand_l` to the active weapon's foregrip.
- **Dynamic bone AABBs**: `SharedMesh::aabb_bone_extends` tracks animated bounds cleanly.
- **Float event curves**: `foot_l`/`foot_r` footstep triggers on walk/run/strafe/crouch-walk clips and `mag_event` on reload.
- **P2P-ready state struct**: `CharacterSimState` in `src/TpsTypes.h` cleanly decouples simulation from rendering.

## Swapping Custom Maya/Blender Assets

Any `.rms` or `.ran` exported with Rox Engine's tools can replace files in `resources/` and `resources/anims/` if they keep:
- Identity bind rotations on the 22 bone names listed in `tools/generate_tps_assets.py` (with `parent < child`).
- Skinning attributes at `ATTR_TC0 + 2` (4× float32 bone indices) and `ATTR_TC0 + 3` (4× float32 weights).
- Material reference `rox_material="skinned.txt"` (or `"static_lit.txt"` for static weapons/props).
- `.ran` durations in milliseconds, local bone rotations, and `foot_l`/`foot_r`/`mag_event` float curves where desired.
