#!/usr/bin/env python3
"""Generate an articulated demo rig (.rms + skinned .rsh + .ran clips) using rox-engine/tools/rox."""

import argparse
import math
import os
import sys


def load_rox_modules(rox_tools_dir):
    tools_abs = os.path.abspath(rox_tools_dir)
    if not os.path.isdir(os.path.join(tools_abs, "rox")):
        raise FileNotFoundError(f"Could not find rox/ Python package under {tools_abs}")
    if tools_abs not in sys.path:
        sys.path.insert(0, tools_abs)

    from rox.rox_math import RoxQuat, RoxVec3
    from rox.rox_ran import RanAnimation
    from rox.rox_rms import (
        ATTR_NORMAL,
        ATTR_POS,
        ATTR_TC0,
        DATA_TYPE_FLOAT32,
        DRAW_TRIANGLES,
        RmsContainer,
        RmsMesh,
    )

    return RoxVec3, RoxQuat, RmsContainer, RmsMesh, RanAnimation, ATTR_POS, ATTR_NORMAL, ATTR_TC0, DATA_TYPE_FLOAT32, DRAW_TRIANGLES


def quat_from_euler_xyz(pitch_deg, yaw_deg, roll_deg, RoxQuat):
    """Build quaternion from pitch (X), yaw (Y), roll (Z) matching RoxMath convention."""
    px = math.radians(pitch_deg) * 0.5
    py = math.radians(yaw_deg) * 0.5
    pz = math.radians(roll_deg) * 0.5

    sx, cx = math.sin(px), math.cos(px)
    sy, cy = math.sin(py), math.cos(py)
    sz, cz = math.sin(pz), math.cos(pz)

    # q = q_y * q_x * q_z (natural character yaw-pitch-roll)
    # q_y = (0, sy, 0, cy), q_x = (sx, 0, 0, cx), q_z = (0, 0, sz, cz)
    def qmul(a, b):
        ax, ay, az, aw = a
        bx, by, bz, bw = b
        return (
            aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz,
        )

    qx = (sx, 0.0, 0.0, cx)
    qy = (0.0, sy, 0.0, cy)
    qz = (0.0, 0.0, sz, cz)
    x, y, z, w = qmul(qmul(qy, qx), qz)
    length = math.sqrt(x * x + y * y + z * z + w * w) or 1.0
    return RoxQuat(x / length, y / length, z / length, w / length)


def ensure_hemisphere(prev_q, cur_q, RoxQuat):
    dot = (
        prev_q.v.x * cur_q.v.x
        + prev_q.v.y * cur_q.v.y
        + prev_q.v.z * cur_q.v.z
        + prev_q.w * cur_q.w
    )
    if dot < 0.0:
        return RoxQuat(-cur_q.v.x, -cur_q.v.y, -cur_q.v.z, -cur_q.w)
    return cur_q


def append_box(verts_out, center, half_size, bone_idx, secondary_bone=None, secondary_weight=0.0):
    """Append a 24-vertex (12-triangle) axis-aligned box with normals, UVs, and skin weights."""
    cx, cy, cz = center
    hx, hy, hz = half_size

    w0 = 1.0 - secondary_weight
    if secondary_bone is not None and secondary_weight > 0.0:
        b_idx = (float(bone_idx), float(secondary_bone), 0.0, 0.0)
        b_wgt = (w0, secondary_weight, 0.0, 0.0)
    else:
        b_idx = (float(bone_idx), 0.0, 0.0, 0.0)
        b_wgt = (1.0, 0.0, 0.0, 0.0)

    faces = [
        # +Z front
        ((0, 0, 1), [(-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)]),
        # -Z back
        ((0, 0, -1), [(hx, -hy, -hz), (-hx, -hy, -hz), (-hx, hy, -hz), (hx, hy, -hz)]),
        # +X right
        ((1, 0, 0), [(hx, -hy, hz), (hx, -hy, -hz), (hx, hy, -hz), (hx, hy, hz)]),
        # -X left
        ((-1, 0, 0), [(-hx, -hy, -hz), (-hx, -hy, hz), (-hx, hy, hz), (-hx, hy, -hz)]),
        # +Y top
        ((0, 1, 0), [(-hx, hy, hz), (hx, hy, hz), (hx, hy, -hz), (-hx, hy, -hz)]),
        # -Y bottom
        ((0, -1, 0), [(-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz), (-hx, -hy, hz)]),
    ]
    uvs = [(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)]
    tri_order = (0, 1, 2, 0, 2, 3)

    added_verts = 0
    for normal, corners in faces:
        nx, ny, nz = normal
        for idx in tri_order:
            vx, vy, vz = corners[idx]
            u, v = uvs[idx]
            verts_out.extend([
                cx + vx, cy + vy, cz + vz,
                nx, ny, nz,
                u, v,
                b_idx[0], b_idx[1], b_idx[2], b_idx[3],
                b_wgt[0], b_wgt[1], b_wgt[2], b_wgt[3],
            ])
            added_verts += 1
    return added_verts


def generate_shader(bone_count):
    return f"""@uniform u_kd "Kd" =0.8,0.8,0.8,1.0
@uniform u_ks "Ks" =0.5,0.5,0.5,1.0
@uniform u_ns "Ns" =32.0,0.0,0.0,0.0
@uniform u_highlight "highlight" =0.0,0.0,0.0,0.0
@predefined bones_pos "rox bones pos transform"
@predefined bones_rot "rox bones rot transform"

@all
varying vec3 v_view_pos;
varying vec3 v_normal;

@vertex
uniform vec3 bones_pos[{bone_count}];
uniform vec4 bones_rot[{bone_count}];

vec3 roxQuatRotate(vec4 q, vec3 v)
{{
    return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v);
}}

void main()
{{
    vec3 local_pos = rox_Vertex.xyz;
    vec3 local_nrm = rox_Normal;

    vec4 b_indices = rox_MultiTexCoord2;
    vec4 b_weights = rox_MultiTexCoord3;
    float w_sum = b_weights.x + b_weights.y + b_weights.z + b_weights.w;
    if (w_sum > 0.001)
    {{
        vec3 sk_pos = vec3(0.0, 0.0, 0.0);
        vec3 sk_nrm = vec3(0.0, 0.0, 0.0);
        if (b_weights.x > 0.0001)
        {{
            int bi_0 = int(clamp(floor(b_indices.x + 0.5), 0.0, {bone_count - 1}.0));
            sk_pos += (bones_pos[bi_0] + roxQuatRotate(bones_rot[bi_0], local_pos)) * b_weights.x;
            sk_nrm += roxQuatRotate(bones_rot[bi_0], local_nrm) * b_weights.x;
        }}
        if (b_weights.y > 0.0001)
        {{
            int bi_1 = int(clamp(floor(b_indices.y + 0.5), 0.0, {bone_count - 1}.0));
            sk_pos += (bones_pos[bi_1] + roxQuatRotate(bones_rot[bi_1], local_pos)) * b_weights.y;
            sk_nrm += roxQuatRotate(bones_rot[bi_1], local_nrm) * b_weights.y;
        }}
        if (b_weights.z > 0.0001)
        {{
            int bi_2 = int(clamp(floor(b_indices.z + 0.5), 0.0, {bone_count - 1}.0));
            sk_pos += (bones_pos[bi_2] + roxQuatRotate(bones_rot[bi_2], local_pos)) * b_weights.z;
            sk_nrm += roxQuatRotate(bones_rot[bi_2], local_nrm) * b_weights.z;
        }}
        if (b_weights.w > 0.0001)
        {{
            int bi_3 = int(clamp(floor(b_indices.w + 0.5), 0.0, {bone_count - 1}.0));
            sk_pos += (bones_pos[bi_3] + roxQuatRotate(bones_rot[bi_3], local_pos)) * b_weights.w;
            sk_nrm += roxQuatRotate(bones_rot[bi_3], local_nrm) * b_weights.w;
        }}
        local_pos = sk_pos / w_sum;
        local_nrm = sk_nrm;
    }}

    vec4 view_pos = rox_ModelViewMatrix * vec4(local_pos, 1.0);
    v_view_pos = view_pos.xyz;
    mat3 normal_mat = transpose(inverse(mat3(rox_ModelViewMatrix)));
    v_normal = normal_mat * local_nrm;
    gl_Position = rox_ProjectionMatrix * view_pos;
}}

@fragment
uniform vec4 u_kd;
uniform vec4 u_ks;
uniform vec4 u_ns;
uniform vec4 u_highlight;

void main()
{{
    vec3 N = v_normal;
    float n_len_sq = dot(N, N);
    if (n_len_sq > 1e-6)
    {{
        N = N * inversesqrt(n_len_sq);
    }}
    else
    {{
        vec3 face_n = cross(dFdx(v_view_pos), dFdy(v_view_pos));
        float f_len_sq = dot(face_n, face_n);
        N = (f_len_sq > 1e-12) ? (face_n * inversesqrt(f_len_sq)) : vec3(0.0, 0.0, 1.0);
    }}
    if (!gl_FrontFacing)
        N = -N;

    vec3 view_dir = normalize(-v_view_pos);
    vec3 key_dir = normalize(vec3(0.6, 0.85, 1.0));
    vec3 fill_dir = normalize(vec3(-0.7, -0.25, 0.45));
    float key_diff = max(dot(N, key_dir), 0.0);
    float fill_diff = max(dot(N, fill_dir), 0.0);
    vec3 half_vec = normalize(key_dir + view_dir);
    float shininess = clamp(u_ns.x, 4.0, 128.0);
    float spec = (key_diff > 0.0) ? pow(max(dot(N, half_vec), 0.0), shininess) : 0.0;

    vec3 ambient = u_kd.rgb * 0.28;
    vec3 diffuse = u_kd.rgb * (key_diff * 0.72 + fill_diff * 0.22);
    vec3 specular = max(u_ks.rgb, vec3(0.1)) * spec * 0.45;
    vec3 out_color = ambient + diffuse + specular;

    if (u_highlight.w > 0.001)
    {{
        float rim = pow(1.0 - max(dot(N, view_dir), 0.0), 2.0);
        float hl_blend = clamp(u_highlight.w * (0.45 + 0.55 * rim), 0.0, 0.85);
        out_color = mix(out_color, u_highlight.rgb, hl_blend);
    }}

    rox_FragColor = vec4(out_color, 1.0);
}}
"""


def build_rig_mesh(RoxVec3, RoxQuat, RmsMesh, ATTR_POS, ATTR_NORMAL, ATTR_TC0, DATA_TYPE_FLOAT32, DRAW_TRIANGLES):
    # Sorted parent-before-child; identity rest rotations for clean rest-relative .ran curves
    bones = [
        ("root",      (0.00, 0.00, 0.00), -1),
        ("pelvis",    (0.00, 0.90, 0.00),  0),
        ("torso",     (0.00, 1.25, 0.00),  1),
        ("head",      (0.00, 1.72, 0.00),  2),
        ("arm_L",     (-0.42, 1.54, 0.00), 2),
        ("arm_R",     (0.42, 1.54, 0.00),  2),
        ("forearm_R", (0.42, 1.18, 0.00),  5),
        ("leg_L",     (-0.18, 0.86, 0.00), 1),
        ("leg_R",     (0.18, 0.86, 0.00),  1),
    ]

    mesh = RmsMesh()
    for name, pos, parent in bones:
        j = RmsMesh.RmsJoint()
        j.name = name
        j.pos = RoxVec3(pos[0], pos[1], pos[2])
        j.rot = RoxQuat(0.0, 0.0, 0.0, 1.0)
        j.parent = parent
        mesh.joints.append(j)

    mesh.vert_attr = [
        RmsMesh.RmsVertexAttribute(ATTR_POS, 3, "pos", DATA_TYPE_FLOAT32),
        RmsMesh.RmsVertexAttribute(ATTR_NORMAL, 3, "normal", DATA_TYPE_FLOAT32),
        RmsMesh.RmsVertexAttribute(ATTR_TC0, 2, "tc0", DATA_TYPE_FLOAT32),
        RmsMesh.RmsVertexAttribute(ATTR_TC0 + 2, 4, "bone_idx", DATA_TYPE_FLOAT32),
        RmsMesh.RmsVertexAttribute(ATTR_TC0 + 3, 4, "bone_weight", DATA_TYPE_FLOAT32),
    ]

    # Materials
    def add_mat(name, kd, ks, ns):
        mi = mesh.add_material(name)
        mat = mesh.materials[mi]
        mat.params.append(RmsMesh.RmsParam("rox_shader", "demo_bot.rsh"))
        mat.vec_params.append(RmsMesh.RmsVecParam("Kd", kd[0], kd[1], kd[2], 1.0))
        mat.vec_params.append(RmsMesh.RmsVecParam("Ks", ks[0], ks[1], ks[2], 1.0))
        mat.vec_params.append(RmsMesh.RmsVecParam("Ns", ns, 0.0, 0.0, 0.0))
        mat.vec_params.append(RmsMesh.RmsVecParam("highlight", 0.0, 0.0, 0.0, 0.0))
        return mi

    mat_chassis = add_mat("body_chassis", (0.28, 0.56, 0.85), (0.55, 0.58, 0.65), 42.0)
    mat_trim = add_mat("joints_trim", (0.90, 0.54, 0.16), (0.65, 0.60, 0.45), 48.0)
    mat_visor = add_mat("visor_head", (0.18, 0.90, 0.82), (0.85, 0.95, 0.95), 72.0)

    verts = []
    offset_verts = 0

    def add_group(name, mat_idx, builder_fn):
        nonlocal offset_verts
        count = builder_fn()
        g = RmsMesh.RmsGroup()
        g.name = name
        g.mat_idx = mat_idx
        g.offset = offset_verts
        g.count = count
        g.element_type = DRAW_TRIANGLES
        mesh.groups.append(g)
        offset_verts += count

    # Group 0: Main chassis plates (torso, pelvis, head shell, upper/lower limbs)
    def build_chassis():
        c = 0
        # Pelvis (bone 1)
        c += append_box(verts, (0.0, 0.92, 0.0), (0.24, 0.11, 0.15), 1)
        # Torso chest (bone 2, slight pelvis blend at base)
        c += append_box(verts, (0.0, 1.32, 0.0), (0.30, 0.28, 0.18), 2, 1, 0.12)
        # Backpack thruster block (bone 2)
        c += append_box(verts, (0.0, 1.34, -0.22), (0.19, 0.20, 0.08), 2)
        # Head helmet (bone 3)
        c += append_box(verts, (0.0, 1.84, 0.0), (0.17, 0.17, 0.17), 3)
        # Left arm (bone 4)
        c += append_box(verts, (-0.43, 1.24, 0.0), (0.085, 0.27, 0.085), 4)
        # Right upper arm (bone 5)
        c += append_box(verts, (0.43, 1.36, 0.0), (0.085, 0.16, 0.085), 5)
        # Right forearm + hand (bone 6)
        c += append_box(verts, (0.43, 1.01, 0.0), (0.075, 0.16, 0.075), 6)
        # Left leg (bone 7)
        c += append_box(verts, (-0.18, 0.48, 0.0), (0.10, 0.36, 0.11), 7)
        # Right leg (bone 8)
        c += append_box(verts, (0.18, 0.48, 0.0), (0.10, 0.36, 0.11), 8)
        return c

    # Group 1: Joint rings, boots, shoulder caps, and hands (orange trim)
    def build_trim():
        c = 0
        # Waist connector (bone 1/2)
        c += append_box(verts, (0.0, 1.05, 0.0), (0.18, 0.045, 0.12), 1, 2, 0.5)
        # Neck (bone 2/3)
        c += append_box(verts, (0.0, 1.64, 0.0), (0.08, 0.05, 0.08), 2, 3, 0.4)
        # Left & right shoulder caps
        c += append_box(verts, (-0.42, 1.54, 0.0), (0.115, 0.095, 0.115), 4, 2, 0.25)
        c += append_box(verts, (0.42, 1.54, 0.0), (0.115, 0.095, 0.115), 5, 2, 0.25)
        # Right elbow joint (bone 5/6)
        c += append_box(verts, (0.43, 1.18, 0.0), (0.09, 0.045, 0.09), 5, 6, 0.5)
        # Left & right feet resting on y = 0
        c += append_box(verts, (-0.18, 0.06, 0.05), (0.11, 0.06, 0.18), 7)
        c += append_box(verts, (0.18, 0.06, 0.05), (0.11, 0.06, 0.18), 8)
        # Head antenna
        c += append_box(verts, (0.0, 2.09, -0.02), (0.02, 0.10, 0.02), 3)
        return c

    # Group 2: Visor + chest core badge (bright teal accent)
    def build_visor():
        c = 0
        # Glowing face visor on +Z front of head
        c += append_box(verts, (0.0, 1.85, 0.165), (0.135, 0.055, 0.025), 3)
        # Chest core emblem
        c += append_box(verts, (0.0, 1.38, 0.185), (0.085, 0.085, 0.02), 2)
        # Left hand tip
        c += append_box(verts, (-0.43, 0.94, 0.0), (0.07, 0.05, 0.07), 4)
        # Right hand tip
        c += append_box(verts, (0.43, 0.82, 0.0), (0.07, 0.05, 0.07), 6)
        return c

    add_group("body_chassis", mat_chassis, build_chassis)
    add_group("joints_trim", mat_trim, build_trim)
    add_group("visor_head", mat_visor, build_visor)

    mesh.verts_data = verts
    mesh.vcount = offset_verts
    mesh.create_indices()
    return mesh, bones


def build_animation(bone_names, duration_ms, fps, pose_fn, RoxVec3, RoxQuat, RanAnimation):
    anim = RanAnimation()
    pos_curves = {}
    rot_curves = {}
    prev_rots = {}

    for name in bone_names:
        pc = RanAnimation.BoneFrames(name)
        rc = RanAnimation.BoneFrames(name)
        anim.pos_vec3_linear_curves.append(pc)
        anim.rot_quat_linear_curves.append(rc)
        pos_curves[name] = pc
        rot_curves[name] = rc

    step_ms = 1000.0 / float(fps)
    frame_count = max(2, int(round(duration_ms / step_ms)) + 1)

    for fi in range(frame_count):
        t_ms = int(round(duration_ms * (fi / float(frame_count - 1))))
        phase = (fi / float(frame_count - 1)) * (2.0 * math.pi)
        poses = pose_fn(phase)

        for name in bone_names:
            dpos, deuler = poses.get(name, ((0.0, 0.0, 0.0), (0.0, 0.0, 0.0)))
            q = quat_from_euler_xyz(deuler[0], deuler[1], deuler[2], RoxQuat)
            if name in prev_rots:
                q = ensure_hemisphere(prev_rots[name], q, RoxQuat)
            prev_rots[name] = q

            pos_curves[name].frames.append(
                RanAnimation.PosVec3LinearFrame(t_ms, RoxVec3(dpos[0], dpos[1], dpos[2]))
            )
            rot_curves[name].frames.append(
                RanAnimation.RotQuatLinearFrame(t_ms, q)
            )

    return anim


def idle_pose(phase):
    breath = math.sin(phase)
    return {
        "pelvis":    ((0.0, 0.025 * breath, 0.0), (0.0, 0.0, 0.0)),
        "torso":     ((0.0, 0.0, 0.0), (2.5 * breath, 4.0 * math.sin(phase), 0.0)),
        "head":      ((0.0, 0.0, 0.0), (-2.0 * math.sin(phase), 12.0 * math.sin(phase * 1.0), 0.0)),
        "arm_L":     ((0.0, 0.0, 0.0), (4.0 * breath, 0.0, -5.0 - 3.0 * breath)),
        "arm_R":     ((0.0, 0.0, 0.0), (-4.0 * breath, 0.0, 5.0 + 3.0 * breath)),
        "forearm_R": ((0.0, 0.0, 0.0), (-12.0 - 4.0 * breath, 0.0, 0.0)),
        "leg_L":     ((0.0, -0.02 * breath, 0.0), (0.0, 0.0, 0.0)),
        "leg_R":     ((0.0, -0.02 * breath, 0.0), (0.0, 0.0, 0.0)),
    }


def wave_pose(phase):
    # Lift arm smoothly across the cycle and wave forearm back and forth twice
    envelope = 0.5 - 0.5 * math.cos(phase)
    wave_osc = math.sin(phase * 4.0) * envelope
    return {
        "pelvis":    ((0.0, 0.02 * math.sin(phase * 2.0), 0.0), (0.0, -6.0 * envelope, 0.0)),
        "torso":     ((0.0, 0.0, 0.0), (0.0, -10.0 * envelope, -6.0 * envelope)),
        "head":      ((0.0, 0.0, 0.0), (-5.0 * envelope, 10.0 * envelope, 7.0 * envelope)),
        "arm_L":     ((0.0, 0.0, 0.0), (5.0 * math.sin(phase * 2.0), 0.0, -10.0)),
        "arm_R":     ((0.0, 0.0, 0.0), (-18.0 * envelope, 0.0, 128.0 * envelope)),
        "forearm_R": ((0.0, 0.0, 0.0), (-18.0 * envelope, 0.0, 32.0 * wave_osc)),
    }


def walk_pose(phase):
    stride = math.sin(phase)
    bounce = abs(math.sin(phase))
    return {
        "pelvis":    ((0.0, 0.055 * bounce - 0.02, 0.0), (3.0, 8.0 * stride, 3.0 * stride)),
        "torso":     ((0.0, 0.0, 0.0), (6.0, -12.0 * stride, -3.5 * stride)),
        "head":      ((0.0, 0.0, 0.0), (-4.0, 4.0 * stride, 0.0)),
        "arm_L":     ((0.0, 0.0, 0.0), (26.0 * stride, 0.0, -7.0)),
        "arm_R":     ((0.0, 0.0, 0.0), (-26.0 * stride, 0.0, 7.0)),
        "forearm_R": ((0.0, 0.0, 0.0), (-28.0 - 12.0 * max(0.0, stride), 0.0, 0.0)),
        "leg_L":     ((0.0, 0.0, 0.0), (-34.0 * stride, 0.0, 0.0)),
        "leg_R":     ((0.0, 0.0, 0.0), (34.0 * stride, 0.0, 0.0)),
    }


def main():
    script_dir = os.path.dirname(os.path.abspath(__file__))
    default_tools = os.path.normpath(os.path.join(script_dir, "..", "..", "..", "rox-engine", "tools"))
    default_out = os.path.normpath(os.path.join(script_dir, "..", "resources"))

    parser = argparse.ArgumentParser(description="Generate demo_bot .rms/.rsh/.ran assets for ran_turntable.")
    parser.add_argument("--rox-tools", default=default_tools, help="Path to rox-engine/tools directory")
    parser.add_argument("--out-dir", default=default_out, help="Output resources directory")
    args = parser.parse_args()

    (
        RoxVec3,
        RoxQuat,
        RmsContainer,
        RmsMesh,
        RanAnimation,
        ATTR_POS,
        ATTR_NORMAL,
        ATTR_TC0,
        DATA_TYPE_FLOAT32,
        DRAW_TRIANGLES,
    ) = load_rox_modules(args.rox_tools)

    os.makedirs(args.out_dir, exist_ok=True)

    mesh, bones = build_rig_mesh(
        RoxVec3, RoxQuat, RmsMesh, ATTR_POS, ATTR_NORMAL, ATTR_TC0, DATA_TYPE_FLOAT32, DRAW_TRIANGLES
    )
    bone_names = [b[0] for b in bones]

    rms_path = os.path.join(args.out_dir, "demo_bot.rms")
    mesh.write(rms_path, version=2)
    print(f"Saved mesh: {rms_path} ({mesh.vcount} verts, {len(mesh.indices)} indices, {len(mesh.joints)} bones)")

    rsh_path = os.path.join(args.out_dir, "demo_bot.rsh")
    with open(rsh_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(generate_shader(len(bones)))
    print(f"Saved shader: {rsh_path}")

    clips = [
        ("demo_bot_idle.ran", 2400, 30, idle_pose),
        ("demo_bot_wave.ran", 2000, 30, wave_pose),
        ("demo_bot_walk.ran", 1600, 30, walk_pose),
    ]
    ran_paths = []
    for filename, dur_ms, fps, fn in clips:
        anim = build_animation(bone_names, dur_ms, fps, fn, RoxVec3, RoxQuat, RanAnimation)
        out_path = os.path.join(args.out_dir, filename)
        anim.write(out_path)
        ran_paths.append(out_path)

    # Round-trip validation
    check_rms = RmsContainer()
    check_rms.load(rms_path)
    assert check_rms.version == 2, f"Unexpected RMS version: {check_rms.version}"
    assert len(check_rms.chunks) == 3, f"Expected 3 chunks (mesh, mats, skeleton), got {len(check_rms.chunks)}"

    for rp in ran_paths:
        check_ran = RanAnimation()
        check_ran.load(rp)
        assert check_ran.version == 1, f"Unexpected RAN version in {rp}: {check_ran.version}"
        assert len(check_ran.pos_vec3_linear_curves) == len(bone_names)
        assert len(check_ran.rot_quat_linear_curves) == len(bone_names)
        assert all(len(c.frames) >= 2 for c in check_ran.pos_vec3_linear_curves)
        assert all(len(c.frames) >= 2 for c in check_ran.rot_quat_linear_curves)

    print("Validation OK: round-trip loaded demo_bot.rms (v2, 3 chunks) and 3 .ran clips (v1, 9 bones).")


if __name__ == "__main__":
    main()
