#!/usr/bin/env python3
"""Procedural asset generator for Rox Engine TPS Shooter Animation Sandbox.

Generates:
  resources/soldier.rms         (22-bone skinned humanoid, identity bind rots)
  resources/target_dummy.rms    (22-bone skinned range target dummy)
  resources/rifle.rms           (static assault rifle, grip at origin, barrel -Z)
  resources/sniper_rifle.rms    (static sniper rifle, grip at origin, barrel -Z)
  resources/arena_floor.rms     (44x44m subdivided floor at y=0, world-meter UVs)
  resources/cover_box.rms       (unit crate x,z in [-0.5,0.5], y in [0,1])
  resources/pillar.rms          (octagonal pillar radius 0.5, y in [0,1])
  resources/anims/*.ran         (14 animation clips in ms with float event curves)

Re-reads and validates every generated .rms and .ran file at the end.
"""

import math
import os
import struct
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_DIR = os.path.dirname(SCRIPT_DIR)
RESOURCES_DIR = os.path.join(PROJECT_DIR, "resources")
ANIMS_DIR = os.path.join(RESOURCES_DIR, "anims")
ROX_TOOLS_DIR = os.path.abspath(os.path.join(SCRIPT_DIR, "..", "..", "..", "rox-engine", "tools"))

if ROX_TOOLS_DIR not in sys.path:
    sys.path.insert(0, ROX_TOOLS_DIR)

from rox.rox_math import RoxQuat, RoxVec3
from rox.rox_ran import RAN_SIGNATURE, RAN_VERSION, RanAnimation
from rox.rox_rms import (
    ATTR_NORMAL,
    ATTR_POS,
    ATTR_TC0,
    CHUNK_MATERIALS,
    CHUNK_MESH_DATA,
    CHUNK_SKELETON,
    DATA_TYPE_FLOAT32,
    DRAW_TRIANGLES,
    RMS_SIGNATURE,
    RmsContainer,
    RmsMesh,
)


# ---------------------------------------------------------------------------
# Quaternion helpers (explicit single-axis rotations composed with *)
# ---------------------------------------------------------------------------

def q_id():
    return RoxQuat(0.0, 0.0, 0.0, 1.0)


def q_norm(q):
    n = math.sqrt(q.v.x * q.v.x + q.v.y * q.v.y + q.v.z * q.v.z + q.w * q.w)
    if n < 1e-8:
        return q_id()
    return RoxQuat(q.v.x / n, q.v.y / n, q.v.z / n, q.w / n)


def q_inv(q):
    return RoxQuat(-q.v.x, -q.v.y, -q.v.z, q.w)


def q_axis(ax, ay, az, deg):
    r = math.radians(deg) * 0.5
    s = math.sin(r)
    c = math.cos(r)
    ln = math.sqrt(ax * ax + ay * ay + az * az)
    if ln < 1e-8:
        return q_id()
    return q_norm(RoxQuat((ax / ln) * s, (ay / ln) * s, (az / ln) * s, c))


def qx(deg):
    """Positive pitches -Z toward +Y, and swings hanging (0,-1,0) limb forward (-Z)."""
    return q_axis(1.0, 0.0, 0.0, deg)


def qy(deg):
    """Positive yaws CCW from above (+X toward -Z)."""
    return q_axis(0.0, 1.0, 0.0, deg)


def qz(deg):
    """Positive rotates +X toward +Y, and swings hanging (0,-1,0) limb rightward (+X)."""
    return q_axis(0.0, 0.0, 1.0, deg)


def q_mul(*qs):
    out = q_id()
    for q in qs:
        out = out * q
    return q_norm(out)


def v_norm(x, y, z):
    ln = math.sqrt(x * x + y * y + z * z)
    if ln < 1e-8:
        return (0.0, 1.0, 0.0)
    return (x / ln, y / ln, z / ln)


# ---------------------------------------------------------------------------
# 22-bone Humanoid Rig (identity bind rotations, parent < child)
# ---------------------------------------------------------------------------

RIG_BONES = [
    # (name, (x, y, z), parent_idx)
    ("root",             (0.00, 0.00,  0.00), -1),  # 0
    ("pelvis",           (0.00, 0.92,  0.00),  0),  # 1
    ("spine",            (0.00, 1.10,  0.00),  1),  # 2
    ("chest",            (0.00, 1.32,  0.00),  2),  # 3
    ("neck",             (0.00, 1.50,  0.00),  3),  # 4
    ("head",             (0.00, 1.60,  0.00),  4),  # 5
    ("shoulder_l",       (-0.16, 1.44, 0.00),  3),  # 6
    ("upper_arm_l",      (-0.24, 1.40, 0.00),  6),  # 7
    ("forearm_l",        (-0.24, 1.12, 0.00),  7),  # 8
    ("hand_l",           (-0.24, 0.86, 0.00),  8),  # 9
    ("shoulder_r",       (0.16, 1.44,  0.00),  3),  # 10
    ("upper_arm_r",      (0.24, 1.40,  0.00), 10),  # 11
    ("forearm_r",        (0.24, 1.12,  0.00), 11),  # 12
    ("hand_r",           (0.24, 0.86,  0.00), 12),  # 13
    ("weapon_socket",    (0.24, 0.86, -0.05), 13),  # 14
    ("thigh_l",          (-0.11, 0.88, 0.00),  1),  # 15
    ("shin_l",           (-0.11, 0.48, 0.00), 15),  # 16
    ("foot_l",           (-0.11, 0.08, -0.02), 16), # 17
    ("thigh_r",          (0.11, 0.88,  0.00),  1),  # 18
    ("shin_r",           (0.11, 0.48,  0.00), 18),  # 19
    ("foot_r",           (0.11, 0.08, -0.02), 19),  # 20
    ("ik_hand_l_target", (0.00, 0.00,  0.00),  0),  # 21
]

BONE_INDEX = {name: i for i, (name, _, _) in enumerate(RIG_BONES)}
BONE_POS = {name: RoxVec3(*pos) for name, pos, _ in RIG_BONES}
NON_IK_BONES = [name for name, _, _ in RIG_BONES if name != "ik_hand_l_target"]
UPPER_BODY_BONES = [
    "spine", "chest", "neck", "head",
    "shoulder_l", "upper_arm_l", "forearm_l", "hand_l",
    "shoulder_r", "upper_arm_r", "forearm_r", "hand_r", "weapon_socket",
]


def fk_world_rot(pose_rots, bone_name):
    chain = []
    idx = BONE_INDEX[bone_name]
    while idx >= 0:
        bname = RIG_BONES[idx][0]
        chain.append(pose_rots.get(bname, q_id()))
        idx = RIG_BONES[idx][2]
    out = q_id()
    for q in reversed(chain):
        out = out * q
    return q_norm(out)


def attach_rig(mesh):
    for name, pos, parent in RIG_BONES:
        j = RmsMesh.RmsJoint()
        j.name = name
        j.pos = RoxVec3(pos[0], pos[1], pos[2])
        j.rot = q_id()
        j.parent = parent
        mesh.joints.append(j)


# ---------------------------------------------------------------------------
# Mesh builder supporting static and skinned multi-material meshes
# ---------------------------------------------------------------------------

class MeshBuilder:
    def __init__(self, skinned=False):
        self.skinned = skinned
        self.mesh = RmsMesh()
        self.mesh.vert_attr = [
            RmsMesh.RmsVertexAttribute(ATTR_POS, 3, "position", DATA_TYPE_FLOAT32),
            RmsMesh.RmsVertexAttribute(ATTR_NORMAL, 3, "normal", DATA_TYPE_FLOAT32),
            RmsMesh.RmsVertexAttribute(ATTR_TC0, 2, "tc0", DATA_TYPE_FLOAT32),
        ]
        if skinned:
            self.mesh.vert_attr.append(
                RmsMesh.RmsVertexAttribute(ATTR_TC0 + 2, 4, "bone_idx", DATA_TYPE_FLOAT32)
            )
            self.mesh.vert_attr.append(
                RmsMesh.RmsVertexAttribute(ATTR_TC0 + 3, 4, "bone_weight", DATA_TYPE_FLOAT32)
            )
        self._vert_map = {}
        self._group_indices = {}  # mat_idx -> list of indices
        self._group_names = {}

    def add_material(self, name, material_file, kd, ks=(0.35, 0.35, 0.35), ns=32.0, grid=0.0):
        idx = self.mesh.add_material(name)
        m = self.mesh.materials[idx]
        m.params.append(RmsMesh.RmsParam("rox_material", material_file))
        m.vec_params.append(RmsMesh.RmsVecParam("Kd", kd[0], kd[1], kd[2], 1.0))
        m.vec_params.append(RmsMesh.RmsVecParam("Ks", ks[0], ks[1], ks[2], 1.0))
        m.vec_params.append(RmsMesh.RmsVecParam("Ns", ns, 0.0, 0.0, 0.0))
        if grid > 0.0:
            m.vec_params.append(RmsMesh.RmsVecParam("grid", grid, 0.0, 0.0, 0.0))
        self._group_indices.setdefault(idx, [])
        self._group_names.setdefault(idx, name)
        return idx

    def _normalize_weights(self, influences):
        # influences: list of (bone_idx, weight)
        filtered = [(int(bi), float(w)) for bi, w in influences if w > 1e-5]
        if not filtered:
            filtered = [(0, 1.0)]
        filtered.sort(key=lambda x: -x[1])
        filtered = filtered[:4]
        s = sum(w for _, w in filtered)
        if s < 1e-6:
            filtered = [(0, 1.0)]
            s = 1.0
        idxs = [0.0, 0.0, 0.0, 0.0]
        wts = [0.0, 0.0, 0.0, 0.0]
        for i, (bi, w) in enumerate(filtered):
            idxs[i] = float(bi)
            wts[i] = w / s
        return tuple(idxs), tuple(wts)

    def _add_vertex(self, pos, normal, uv, influences=None):
        px, py, pz = round(pos[0], 5), round(pos[1], 5), round(pos[2], 5)
        nx, ny, nz = v_norm(*normal)
        nx, ny, nz = round(nx, 5), round(ny, 5), round(nz, 5)
        u, v = round(uv[0], 5), round(uv[1], 5)
        if self.skinned:
            idxs, wts = self._normalize_weights(influences or [(0, 1.0)])
            key = (px, py, pz, nx, ny, nz, u, v, idxs, wts)
        else:
            key = (px, py, pz, nx, ny, nz, u, v)

        found = self._vert_map.get(key)
        if found is not None:
            return found

        vi = self.mesh.vcount
        self._vert_map[key] = vi
        self.mesh.verts_data.extend([px, py, pz, nx, ny, nz, u, v])
        if self.skinned:
            self.mesh.verts_data.extend(idxs)
            self.mesh.verts_data.extend(wts)
        self.mesh.vcount += 1
        return vi

    def add_tri(self, mat_idx, p0, p1, p2, n0, n1, n2, uv0, uv1, uv2, w0=None, w1=None, w2=None):
        i0 = self._add_vertex(p0, n0, uv0, w0)
        i1 = self._add_vertex(p1, n1, uv1, w1)
        i2 = self._add_vertex(p2, n2, uv2, w2)
        self._group_indices[mat_idx].extend([i0, i1, i2])

    def add_quad(self, mat_idx, p0, p1, p2, p3, normal, uv0=(0, 0), uv1=(1, 0), uv2=(1, 1), uv3=(0, 1), weight_fn=None):
        w0 = weight_fn(p0) if weight_fn else None
        w1 = weight_fn(p1) if weight_fn else None
        w2 = weight_fn(p2) if weight_fn else None
        w3 = weight_fn(p3) if weight_fn else None
        self.add_tri(mat_idx, p0, p1, p2, normal, normal, normal, uv0, uv1, uv2, w0, w1, w2)
        self.add_tri(mat_idx, p0, p2, p3, normal, normal, normal, uv0, uv2, uv3, w0, w2, w3)

    def add_box(self, mat_idx, min_p, max_p, weight_fn=None, uv_scale=1.0):
        x0, y0, z0 = min_p
        x1, y1, z1 = max_p
        sx, sy, sz = (x1 - x0) * uv_scale, (y1 - y0) * uv_scale, (z1 - z0) * uv_scale
        # Outward CCW winding when looking from outside
        faces = [
            # +Z (back)
            ((x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1), (0, 0, 1), sx, sy),
            # -Z (front)
            ((x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0), (0, 0, -1), sx, sy),
            # +X (right)
            ((x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (1, 0, 0), sz, sy),
            # -X (left)
            ((x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0), (-1, 0, 0), sz, sy),
            # +Y (top)
            ((x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0), (0, 1, 0), sx, sz),
            # -Y (bottom)
            ((x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1), (0, -1, 0), sx, sz),
        ]
        for p0, p1, p2, p3, n, u_len, v_len in faces:
            self.add_quad(
                mat_idx, p0, p1, p2, p3, n,
                (0.0, 0.0), (u_len, 0.0), (u_len, v_len), (0.0, v_len),
                weight_fn=weight_fn,
            )

    def add_segmented_box(self, mat_idx, min_p, max_p, weight_fn, ny=3):
        """Subdivided box along Y so dual-bone skinning bends smoothly."""
        x0, y0, z0 = min_p
        x1, y1, z1 = max_p
        for iy in range(ny):
            ty0 = y0 + (y1 - y0) * (iy / ny)
            ty1 = y0 + (y1 - y0) * ((iy + 1) / ny)
            faces = [
                ((x0, ty0, z1), (x1, ty0, z1), (x1, ty1, z1), (x0, ty1, z1), (0, 0, 1)),
                ((x1, ty0, z0), (x0, ty0, z0), (x0, ty1, z0), (x1, ty1, z0), (0, 0, -1)),
                ((x1, ty0, z1), (x1, ty0, z0), (x1, ty1, z0), (x1, ty1, z1), (1, 0, 0)),
                ((x0, ty0, z0), (x0, ty0, z1), (x0, ty1, z1), (x0, ty1, z0), (-1, 0, 0)),
            ]
            for p0, p1, p2, p3, n in faces:
                self.add_quad(mat_idx, p0, p1, p2, p3, n, weight_fn=weight_fn)
        # Caps
        self.add_quad(mat_idx, (x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0), (0, 1, 0), weight_fn=weight_fn)
        self.add_quad(mat_idx, (x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1), (0, -1, 0), weight_fn=weight_fn)

    def add_prism_y(self, mat_idx, cx, cz, y0, y1, r0, r1, sides=8, weight_fn=None):
        """Frustum/cylinder along +Y with smooth side normals and flat caps."""
        top_center = (cx, y1, cz)
        bot_center = (cx, y0, cz)
        for i in range(sides):
            a0 = 2.0 * math.pi * i / sides
            a1 = 2.0 * math.pi * (i + 1) / sides
            c0, s0 = math.cos(a0), math.sin(a0)
            c1, s1 = math.cos(a1), math.sin(a1)
            # CCW around +Y from outside
            p00 = (cx + c0 * r0, y0, cz + s0 * r0)
            p10 = (cx + c1 * r0, y0, cz + s1 * r0)
            p11 = (cx + c1 * r1, y1, cz + s1 * r1)
            p01 = (cx + c0 * r1, y1, cz + s0 * r1)
            n0 = (c0, 0.0, s0)
            n1 = (c1, 0.0, s1)
            u0, u1 = i / sides, (i + 1) / sides
            w00 = weight_fn(p00) if weight_fn else None
            w10 = weight_fn(p10) if weight_fn else None
            w11 = weight_fn(p11) if weight_fn else None
            w01 = weight_fn(p01) if weight_fn else None
            self.add_tri(mat_idx, p00, p01, p11, n0, n0, n1, (u0, 0), (u0, 1), (u1, 1), w00, w01, w11)
            self.add_tri(mat_idx, p00, p11, p10, n0, n1, n1, (u0, 0), (u1, 1), (u1, 0), w00, w11, w10)
            # Top cap
            wt = weight_fn(top_center) if weight_fn else None
            self.add_tri(mat_idx, top_center, p01, p11, (0, 1, 0), (0, 1, 0), (0, 1, 0), (0.5, 0.5), (c0 * 0.5 + 0.5, s0 * 0.5 + 0.5), (c1 * 0.5 + 0.5, s1 * 0.5 + 0.5), wt, w01, w11)
            # Bottom cap
            wb = weight_fn(bot_center) if weight_fn else None
            self.add_tri(mat_idx, bot_center, p10, p00, (0, -1, 0), (0, -1, 0), (0, -1, 0), (0.5, 0.5), (c1 * 0.5 + 0.5, s1 * 0.5 + 0.5), (c0 * 0.5 + 0.5, s0 * 0.5 + 0.5), wb, w10, w00)

    def add_prism_z(self, mat_idx, cx, cy, z0, z1, r0, r1, sides=8):
        """Barrel/scope tube along Z (z0 < z1)."""
        for i in range(sides):
            a0 = 2.0 * math.pi * i / sides
            a1 = 2.0 * math.pi * (i + 1) / sides
            c0, s0 = math.cos(a0), math.sin(a0)
            c1, s1 = math.cos(a1), math.sin(a1)
            p00 = (cx + c0 * r0, cy + s0 * r0, z0)
            p10 = (cx + c1 * r0, cy + s1 * r0, z0)
            p11 = (cx + c1 * r1, cy + s1 * r1, z1)
            p01 = (cx + c0 * r1, cy + s0 * r1, z1)
            n0 = (c0, s0, 0.0)
            n1 = (c1, s1, 0.0)
            self.add_tri(mat_idx, p00, p10, p11, n0, n1, n1, (0, 0), (1, 0), (1, 1))
            self.add_tri(mat_idx, p00, p11, p01, n0, n1, n0, (0, 0), (1, 1), (0, 1))
            # z0 cap (-Z)
            self.add_tri(mat_idx, (cx, cy, z0), p00, p10, (0, 0, -1), (0, 0, -1), (0, 0, -1), (0.5, 0.5), (0, 0), (1, 0))
            # z1 cap (+Z)
            self.add_tri(mat_idx, (cx, cy, z1), p11, p01, (0, 0, 1), (0, 0, 1), (0, 0, 1), (0.5, 0.5), (1, 1), (0, 1))

    def finalize(self):
        self.mesh.indices = []
        self.mesh.groups = []
        offset = 0
        for mat_idx in sorted(self._group_indices.keys()):
            idxs = self._group_indices[mat_idx]
            if not idxs:
                continue
            g = RmsMesh.RmsGroup()
            g.name = self._group_names[mat_idx]
            g.mat_idx = mat_idx
            g.offset = offset
            g.count = len(idxs)
            g.element_type = DRAW_TRIANGLES
            self.mesh.groups.append(g)
            self.mesh.indices.extend(idxs)
            offset += len(idxs)
        return self.mesh


def blend_y(y, y_low, y_high, b_low, b_high):
    if y <= y_low:
        return [(BONE_INDEX[b_low], 1.0)]
    if y >= y_high:
        return [(BONE_INDEX[b_high], 1.0)]
    t = (y - y_low) / (y_high - y_low)
    return [(BONE_INDEX[b_low], 1.0 - t), (BONE_INDEX[b_high], t)]


def rigid(bone_name):
    bi = BONE_INDEX[bone_name]
    return lambda _p: [(bi, 1.0)]


# ---------------------------------------------------------------------------
# Build character & target dummy meshes
# ---------------------------------------------------------------------------

def build_humanoid(path, palette):
    mb = MeshBuilder(skinned=True)
    m_primary = mb.add_material("armor_primary", "skinned.txt", palette["primary"], (0.35, 0.38, 0.42), 36.0)
    m_secondary = mb.add_material("armor_secondary", "skinned.txt", palette["secondary"], (0.45, 0.45, 0.48), 48.0)
    m_dark = mb.add_material("undersuit", "skinned.txt", palette["dark"], (0.20, 0.20, 0.22), 20.0)
    m_accent = mb.add_material("accent", "skinned.txt", palette["accent"], (0.75, 0.85, 0.90), 80.0)

    # Pelvis & waist
    mb.add_segmented_box(
        m_dark, (-0.155, 0.84, -0.10), (0.155, 1.00, 0.10),
        lambda p: blend_y(p[1], 0.94, 1.01, "pelvis", "spine"), ny=3
    )
    # Tactical belt
    mb.add_box(m_secondary, (-0.17, 0.92, -0.115), (0.17, 0.99, 0.115), rigid("pelvis"))

    # Spine / abdomen
    mb.add_segmented_box(
        m_dark, (-0.14, 1.00, -0.095), (0.14, 1.24, 0.095),
        lambda p: blend_y(p[1], 1.04, 1.22, "spine", "chest"), ny=4
    )
    # Chest armor
    mb.add_segmented_box(
        m_primary, (-0.185, 1.20, -0.12), (0.185, 1.48, 0.12),
        lambda p: blend_y(p[1], 1.18, 1.28, "spine", "chest"), ny=3
    )
    # Chest plate / rig front (-Z) & backpack (+Z)
    mb.add_box(m_secondary, (-0.135, 1.25, -0.145), (0.135, 1.43, -0.11), rigid("chest"))
    mb.add_box(m_accent, (-0.06, 1.32, -0.152), (0.06, 1.37, -0.14), rigid("chest"))
    mb.add_box(m_dark, (-0.12, 1.22, 0.115), (0.12, 1.45, 0.195), rigid("chest"))

    # Neck
    mb.add_prism_y(m_dark, 0.0, 0.0, 1.46, 1.56, 0.055, 0.05, 8, rigid("neck"))

    # Head / helmet
    mb.add_prism_y(m_primary, 0.0, -0.005, 1.55, 1.78, 0.105, 0.095, 10, rigid("head"))
    # Helmet dome cap
    mb.add_prism_y(m_secondary, 0.0, -0.005, 1.76, 1.82, 0.095, 0.055, 10, rigid("head"))
    # Glowing visor faceplate facing -Z
    mb.add_box(m_accent, (-0.08, 1.625, -0.12), (0.08, 1.70, -0.082), rigid("head"))

    # Left & Right arms (shoulders, upper_arm, forearm, hand)
    for side, sgn in (("l", -1.0), ("r", 1.0)):
        cx = 0.24 * sgn
        # Shoulder pad
        sx0 = min(0.15 * sgn, 0.30 * sgn)
        sx1 = max(0.15 * sgn, 0.30 * sgn)
        mb.add_box(m_secondary, (sx0, 1.38, -0.08), (sx1, 1.49, 0.08), rigid(f"shoulder_{side}"))

        # Upper arm with smooth elbow blend
        mb.add_prism_y(
            m_primary, cx, 0.0, 1.12, 1.42, 0.052, 0.058, 8,
            lambda p, sd=side: blend_y(p[1], 1.11, 1.19, f"forearm_{sd}", f"upper_arm_{sd}")
        )
        # Forearm with elbow/wrist blend
        mb.add_prism_y(
            m_dark, cx, 0.0, 0.88, 1.13, 0.044, 0.050, 8,
            lambda p, sd=side: blend_y(p[1], 1.07, 1.14, f"forearm_{sd}", f"upper_arm_{sd}")
        )
        # Forearm bracer
        mb.add_box(m_secondary, (cx - 0.050, 0.94, -0.050), (cx + 0.050, 1.07, 0.050), rigid(f"forearm_{side}"))
        # Hand / glove
        mb.add_box(m_dark, (cx - 0.042, 0.81, -0.055), (cx + 0.042, 0.90, 0.045), rigid(f"hand_{side}"))

    # Left & Right legs (thigh, shin, boot)
    for side, sgn in (("l", -1.0), ("r", 1.0)):
        cx = 0.11 * sgn
        # Thigh
        mb.add_prism_y(
            m_primary, cx, 0.0, 0.48, 0.90, 0.068, 0.082, 8,
            lambda p, sd=side: blend_y(p[1], 0.46, 0.56, f"shin_{sd}", f"thigh_{sd}")
        )
        # Knee pad
        mb.add_box(m_secondary, (cx - 0.055, 0.44, -0.088), (cx + 0.055, 0.54, -0.055), rigid(f"shin_{side}"))
        # Shin
        mb.add_prism_y(
            m_dark, cx, 0.0, 0.10, 0.50, 0.052, 0.066, 8,
            lambda p, sd=side: blend_y(p[1], 0.44, 0.52, f"shin_{sd}", f"thigh_{sd}")
        )
        # Shin guard
        mb.add_box(m_primary, (cx - 0.058, 0.16, -0.072), (cx + 0.058, 0.42, 0.058), rigid(f"shin_{side}"))
        # Boot (sole grounded exactly at y=0.0, toe extends along -Z)
        mb.add_box(m_dark, (cx - 0.064, 0.00, -0.155), (cx + 0.064, 0.11, 0.080), rigid(f"foot_{side}"))
        mb.add_box(m_secondary, (cx - 0.060, 0.02, -0.160), (cx + 0.060, 0.065, -0.06), rigid(f"foot_{side}"))

    mesh = mb.finalize()
    attach_rig(mesh)
    mesh.write(path, version=2)
    print(f"Saved mesh: {path} (verts={mesh.vcount}, tris={len(mesh.indices)//3}, joints={len(mesh.joints)})")


def build_rifle(path):
    mb = MeshBuilder(skinned=False)
    m_body = mb.add_material("rifle_body", "static_lit.txt", (0.20, 0.22, 0.25), (0.55, 0.58, 0.62), 48.0)
    m_metal = mb.add_material("rifle_metal", "static_lit.txt", (0.34, 0.36, 0.40), (0.75, 0.78, 0.82), 64.0)
    m_optic = mb.add_material("rifle_optic", "static_lit.txt", (0.12, 0.90, 0.95), (0.90, 0.95, 1.00), 96.0)

    # Pistol grip centered at origin (0,0,0)
    mb.add_box(m_body, (-0.018, -0.095, -0.025), (0.018, 0.018, 0.032))
    # Receiver
    mb.add_box(m_body, (-0.026, 0.015, -0.26), (0.026, 0.085, 0.065))
    # Handguard / forend
    mb.add_box(m_metal, (-0.024, 0.018, -0.46), (0.024, 0.080, -0.25))
    # Foregrip at (0, -0.01, -0.30)
    mb.add_box(m_body, (-0.016, -0.065, -0.325), (0.016, 0.020, -0.275))
    # Barrel extending along -Z to muzzle (0, 0.05, -0.68)
    mb.add_prism_z(m_metal, 0.0, 0.05, -0.66, -0.45, 0.011, 0.012, 8)
    # Muzzle brake
    mb.add_prism_z(m_body, 0.0, 0.05, -0.68, -0.635, 0.015, 0.015, 8)
    # Buttstock (+Z)
    mb.add_box(m_body, (-0.020, 0.005, 0.065), (0.020, 0.075, 0.22))
    mb.add_box(m_metal, (-0.022, -0.025, 0.19), (0.022, 0.078, 0.225))
    # Magazine
    mb.add_box(m_metal, (-0.015, -0.14, -0.165), (0.015, 0.02, -0.105))
    # Red-dot optic
    mb.add_box(m_body, (-0.020, 0.085, -0.18), (0.020, 0.125, -0.08))
    mb.add_box(m_optic, (-0.012, 0.095, -0.182), (0.012, 0.116, -0.175))

    mesh = mb.finalize()
    mesh.write(path, version=2)
    print(f"Saved mesh: {path} (verts={mesh.vcount}, tris={len(mesh.indices)//3})")


def build_sniper_rifle(path):
    mb = MeshBuilder(skinned=False)
    m_olive = mb.add_material("sniper_stock", "static_lit.txt", (0.24, 0.30, 0.20), (0.28, 0.30, 0.26), 24.0)
    m_steel = mb.add_material("sniper_steel", "static_lit.txt", (0.28, 0.30, 0.34), (0.80, 0.84, 0.88), 72.0)
    m_lens = mb.add_material("sniper_lens", "static_lit.txt", (1.00, 0.65, 0.15), (0.95, 0.90, 0.80), 96.0)

    # Grip at origin
    mb.add_box(m_olive, (-0.019, -0.095, -0.025), (0.019, 0.02, 0.032))
    # Chassis & receiver
    mb.add_box(m_olive, (-0.028, 0.012, -0.44), (0.028, 0.072, 0.07))
    mb.add_box(m_steel, (-0.022, 0.068, -0.32), (0.022, 0.095, -0.04))
    # Long foregrip area around (0, -0.01, -0.36)
    mb.add_box(m_olive, (-0.020, -0.055, -0.39), (0.020, 0.018, -0.33))
    # Heavy long barrel to muzzle (0, 0.05, -0.92)
    mb.add_prism_z(m_steel, 0.0, 0.05, -0.89, -0.42, 0.012, 0.015, 8)
    mb.add_prism_z(m_steel, 0.0, 0.05, -0.92, -0.87, 0.019, 0.019, 8)
    # Adjustable stock (+Z)
    mb.add_box(m_olive, (-0.022, 0.005, 0.07), (0.022, 0.082, 0.27))
    mb.add_box(m_steel, (-0.024, -0.03, 0.245), (0.024, 0.085, 0.275))
    # Magazine
    mb.add_box(m_steel, (-0.016, -0.105, -0.19), (0.016, 0.015, -0.115))
    # Large telescopic scope
    mb.add_box(m_steel, (-0.015, 0.092, -0.25), (0.015, 0.115, -0.10))
    mb.add_prism_z(m_steel, 0.0, 0.132, -0.34, -0.03, 0.024, 0.020, 10)
    mb.add_prism_z(m_lens, 0.0, 0.132, -0.345, -0.335, 0.019, 0.019, 10)

    mesh = mb.finalize()
    mesh.write(path, version=2)
    print(f"Saved mesh: {path} (verts={mesh.vcount}, tris={len(mesh.indices)//3})")


def build_arena_floor(path):
    mb = MeshBuilder(skinned=False)
    m_floor = mb.add_material("floor_grid", "static_lit.txt", (0.20, 0.23, 0.27), (0.18, 0.20, 0.24), 16.0, grid=1.0)
    half = 22.0
    divs = 11
    step = (half * 2.0) / divs
    for iz in range(divs):
        for ix in range(divs):
            x0 = -half + ix * step
            x1 = x0 + step
            z0 = -half + iz * step
            z1 = z0 + step
            mb.add_quad(
                m_floor,
                (x0, 0.0, z1), (x1, 0.0, z1), (x1, 0.0, z0), (x0, 0.0, z0),
                (0.0, 1.0, 0.0),
                (x0, z1), (x1, z1), (x1, z0), (x0, z0),
            )
    mesh = mb.finalize()
    mesh.write(path, version=2)
    print(f"Saved mesh: {path} (verts={mesh.vcount}, tris={len(mesh.indices)//3})")


def build_cover_box(path):
    mb = MeshBuilder(skinned=False)
    m_crate = mb.add_material("crate_body", "static_lit.txt", (0.42, 0.38, 0.32), (0.20, 0.20, 0.18), 18.0)
    m_trim = mb.add_material("crate_trim", "static_lit.txt", (0.26, 0.29, 0.33), (0.45, 0.48, 0.52), 40.0)
    mb.add_box(m_crate, (-0.48, 0.02, -0.48), (0.48, 0.98, 0.48))
    # Corner / top / bottom metal framing stays inside [-0.5, 0.5] x [0, 1] x [-0.5, 0.5]
    mb.add_box(m_trim, (-0.50, 0.00, -0.50), (0.50, 0.08, 0.50))
    mb.add_box(m_trim, (-0.50, 0.92, -0.50), (0.50, 1.00, 0.50))
    for sx in (-0.46, 0.46):
        for sz in (-0.46, 0.46):
            mb.add_box(m_trim, (sx - 0.04, 0.08, sz - 0.04), (sx + 0.04, 0.92, sz + 0.04))
    mesh = mb.finalize()
    mesh.write(path, version=2)
    print(f"Saved mesh: {path} (verts={mesh.vcount}, tris={len(mesh.indices)//3})")


def build_pillar(path):
    mb = MeshBuilder(skinned=False)
    m_stone = mb.add_material("pillar_stone", "static_lit.txt", (0.36, 0.39, 0.44), (0.25, 0.26, 0.30), 22.0)
    m_band = mb.add_material("pillar_band", "static_lit.txt", (0.22, 0.56, 0.68), (0.60, 0.72, 0.78), 52.0)
    mb.add_prism_y(m_stone, 0.0, 0.0, 0.00, 0.08, 0.50, 0.46, 8)
    mb.add_prism_y(m_stone, 0.0, 0.0, 0.08, 0.84, 0.42, 0.42, 8)
    mb.add_prism_y(m_band,  0.0, 0.0, 0.84, 0.92, 0.45, 0.45, 8)
    mb.add_prism_y(m_stone, 0.0, 0.0, 0.92, 1.00, 0.46, 0.50, 8)
    mesh = mb.finalize()
    mesh.write(path, version=2)
    print(f"Saved mesh: {path} (verts={mesh.vcount}, tris={len(mesh.indices)//3})")


# ---------------------------------------------------------------------------
# Animation builder (.ran)
# ---------------------------------------------------------------------------

def make_anim(bone_names, duration_ms, keyframes_fn, float_curves=None):
    """Build a RanAnimation sampled from keyframes_fn(t_norm, t_ms) -> (pos_dict, rot_dict)."""
    anim = RanAnimation()
    pos_curves = {}
    rot_curves = {}
    for name in bone_names:
        pc = RanAnimation.BoneFrames(name)
        rc = RanAnimation.BoneFrames(name)
        pos_curves[name] = pc
        rot_curves[name] = rc

    # Sample at smooth evenly spaced frames (include exact 0 and duration_ms)
    times = sorted(set(keyframes_fn["times"]))
    for t in times:
        u = (t / duration_ms) if duration_ms > 0 else 0.0
        pos_d, rot_d = keyframes_fn["sample"](u, t)
        for name in bone_names:
            p = pos_d.get(name, RoxVec3(0.0, 0.0, 0.0))
            r = q_norm(rot_d.get(name, q_id()))
            pos_curves[name].frames.append(RanAnimation.PosVec3LinearFrame(t, p))
            rot_curves[name].frames.append(RanAnimation.RotQuatLinearFrame(t, r))

    for name in bone_names:
        anim.pos_vec3_linear_curves.append(pos_curves[name])
        anim.rot_quat_linear_curves.append(rot_curves[name])

    if float_curves:
        for cname, samples in float_curves.items():
            fc = RanAnimation.BoneFrames(cname)
            for t, val in samples:
                fc.frames.append(RanAnimation.FloatLinearFrame(int(t), float(val)))
            anim.float_linear_curves.append(fc)

    return anim


def sample_times(duration_ms, steps):
    return [int(round(duration_ms * i / steps)) for i in range(steps + 1)]


def aim_weapon_socket(rot_d, desired_world_rot=None):
    """Set weapon_socket local rot so the rifle points straight along desired_world_rot."""
    if desired_world_rot is None:
        desired_world_rot = q_id()
    parent_rot = fk_world_rot(rot_d, "hand_r")
    rot_d["weapon_socket"] = q_mul(q_inv(parent_rot), desired_world_rot)


def build_all_animations():
    os.makedirs(ANIMS_DIR, exist_ok=True)

    # ---- Locomotion clips (all 21 non-IK bones) ----

    def idle_sample(u, _t):
        s = math.sin(2.0 * math.pi * u)
        pos = {"pelvis": RoxVec3(0.0, 0.014 * s, 0.0)}
        rot = {
            "spine": qx(1.5 * s),
            "chest": qx(1.0 * s),
            "head": qx(-1.2 * s),
            "upper_arm_l": q_mul(qx(6.0 + 2.0 * s), qz(-6.0)),
            "forearm_l": qx(18.0 + 2.0 * s),
            "upper_arm_r": q_mul(qx(8.0 - 2.0 * s), qz(6.0)),
            "forearm_r": qx(22.0 + 2.0 * s),
            "thigh_l": q_mul(qx(2.0), qz(-2.0)),
            "shin_l": qx(-4.0),
            "thigh_r": q_mul(qx(-2.0), qz(2.0)),
            "shin_r": qx(-4.0),
            "foot_l": qx(2.0),
            "foot_r": qx(2.0),
        }
        return pos, rot

    make_anim(NON_IK_BONES, 2000, {"times": sample_times(2000, 16), "sample": idle_sample}).write(
        os.path.join(ANIMS_DIR, "idle.ran")
    )

    def make_stride(duration_ms, hip_amp, knee_amp, knee_bias, bob_amp, arm_amp, lean_deg, stride_curves=True):
        def sample(u, _t):
            a = 2.0 * math.pi * u
            s = math.sin(a)
            c = math.cos(a)
            # Negative knee bends shin backward toward +Z
            knee_l = -max(0.0, -c) * knee_amp - knee_bias
            knee_r = -max(0.0, c) * knee_amp - knee_bias
            pos = {"pelvis": RoxVec3(0.018 * s, bob_amp * abs(s) - bob_amp * 0.45, 0.0)}
            rot = {
                "pelvis": q_mul(qy(-5.5 * s), qz(2.0 * s)),
                "spine": q_mul(qx(-lean_deg), qy(4.0 * s)),
                "chest": q_mul(qx(-lean_deg * 0.5), qy(3.0 * s)),
                "head": qx(lean_deg * 0.9),
                "thigh_l": qx(hip_amp * s),
                "shin_l": qx(knee_l),
                "foot_l": qx(-0.35 * (hip_amp * s + knee_l)),
                "thigh_r": qx(-hip_amp * s),
                "shin_r": qx(knee_r),
                "foot_r": qx(-0.35 * (-hip_amp * s + knee_r)),
                "upper_arm_l": q_mul(qx(-arm_amp * s + 10.0), qz(-5.0)),
                "forearm_l": qx(26.0 + max(0.0, -s) * 18.0),
                "upper_arm_r": q_mul(qx(arm_amp * s + 10.0), qz(5.0)),
                "forearm_r": qx(26.0 + max(0.0, s) * 18.0),
            }
            return pos, rot

        curves = None
        if stride_curves:
            # Peak footstep contact at 0.25 (left) and 0.75 (right)
            fl = [(0, 0.0), (int(duration_ms * 0.18), 0.1), (int(duration_ms * 0.25), 1.0),
                  (int(duration_ms * 0.34), 0.0), (duration_ms, 0.0)]
            fr = [(0, 0.0), (int(duration_ms * 0.68), 0.1), (int(duration_ms * 0.75), 1.0),
                  (int(duration_ms * 0.84), 0.0), (duration_ms, 0.0)]
            curves = {"foot_l": fl, "foot_r": fr}
        return make_anim(NON_IK_BONES, duration_ms, {"times": sample_times(duration_ms, 16), "sample": sample}, curves)

    make_stride(900, hip_amp=28.0, knee_amp=34.0, knee_bias=8.0, bob_amp=0.045, arm_amp=24.0, lean_deg=5.0).write(
        os.path.join(ANIMS_DIR, "walk_fwd.ran")
    )
    make_stride(600, hip_amp=46.0, knee_amp=62.0, knee_bias=14.0, bob_amp=0.085, arm_amp=42.0, lean_deg=14.0).write(
        os.path.join(ANIMS_DIR, "run_fwd.ran")
    )

    def make_strafe(duration_ms, dir_sign):
        def sample(u, _t):
            a = 2.0 * math.pi * u
            s = math.sin(a)
            c = math.cos(a)
            pos = {"pelvis": RoxVec3(0.03 * s * dir_sign, 0.04 * abs(s) - 0.02, 0.0)}
            rot = {
                "pelvis": q_mul(qy(dir_sign * 12.0), qz(-dir_sign * 3.0 * s)),
                "spine": qy(-dir_sign * 8.0),
                "thigh_l": q_mul(qx(6.0), qz(dir_sign * 20.0 * s)),
                "shin_l": qx(-16.0 - 16.0 * max(0.0, -c)),
                "foot_l": q_mul(qx(12.0), qz(-dir_sign * 10.0 * s)),
                "thigh_r": q_mul(qx(6.0), qz(-dir_sign * 20.0 * s)),
                "shin_r": qx(-16.0 - 16.0 * max(0.0, c)),
                "foot_r": q_mul(qx(12.0), qz(dir_sign * 10.0 * s)),
                "upper_arm_l": q_mul(qx(12.0), qz(-10.0 - 8.0 * s)),
                "forearm_l": qx(24.0),
                "upper_arm_r": q_mul(qx(12.0), qz(10.0 - 8.0 * s)),
                "forearm_r": qx(24.0),
            }
            return pos, rot

        fl = [(0, 0.0), (int(duration_ms * 0.25), 1.0), (int(duration_ms * 0.36), 0.0), (duration_ms, 0.0)]
        fr = [(0, 0.0), (int(duration_ms * 0.75), 1.0), (int(duration_ms * 0.86), 0.0), (duration_ms, 0.0)]
        return make_anim(
            NON_IK_BONES, duration_ms, {"times": sample_times(duration_ms, 16), "sample": sample},
            {"foot_l": fl, "foot_r": fr},
        )

    make_strafe(750, -1.0).write(os.path.join(ANIMS_DIR, "strafe_left.ran"))
    make_strafe(750, 1.0).write(os.path.join(ANIMS_DIR, "strafe_right.ran"))

    def crouch_idle_sample(u, _t):
        s = math.sin(2.0 * math.pi * u)
        pos = {"pelvis": RoxVec3(0.0, -0.32 + 0.012 * s, 0.02)}
        rot = {
            "spine": qx(-14.0 + 1.5 * s),
            "chest": qx(-6.0 + 1.0 * s),
            "head": qx(16.0),
            "thigh_l": q_mul(qx(58.0), qz(-6.0)),
            "shin_l": qx(-82.0),
            "foot_l": qx(24.0),
            "thigh_r": q_mul(qx(52.0), qz(6.0)),
            "shin_r": qx(-88.0),
            "foot_r": qx(36.0),
            "upper_arm_l": q_mul(qx(22.0), qz(-6.0)),
            "forearm_l": qx(32.0),
            "upper_arm_r": q_mul(qx(24.0), qz(6.0)),
            "forearm_r": qx(34.0),
        }
        return pos, rot

    make_anim(NON_IK_BONES, 1800, {"times": sample_times(1800, 12), "sample": crouch_idle_sample}).write(
        os.path.join(ANIMS_DIR, "crouch_idle.ran")
    )

    def crouch_walk_sample(u, _t):
        a = 2.0 * math.pi * u
        s = math.sin(a)
        c = math.cos(a)
        pos = {"pelvis": RoxVec3(0.015 * s, -0.30 + 0.03 * abs(s), 0.02)}
        rot = {
            "pelvis": qy(-5.0 * s),
            "spine": q_mul(qx(-16.0), qy(4.0 * s)),
            "chest": qx(-6.0),
            "head": qx(18.0),
            "thigh_l": q_mul(qx(55.0 + 18.0 * s), qz(-5.0)),
            "shin_l": qx(-80.0 - 18.0 * max(0.0, -c)),
            "foot_l": qx(24.0 + 10.0 * s),
            "thigh_r": q_mul(qx(55.0 - 18.0 * s), qz(5.0)),
            "shin_r": qx(-80.0 - 18.0 * max(0.0, c)),
            "foot_r": qx(24.0 - 10.0 * s),
            "upper_arm_l": q_mul(qx(22.0 - 12.0 * s), qz(-6.0)),
            "forearm_l": qx(34.0),
            "upper_arm_r": q_mul(qx(22.0 + 12.0 * s), qz(6.0)),
            "forearm_r": qx(34.0),
        }
        return pos, rot

    make_anim(
        NON_IK_BONES, 1000, {"times": sample_times(1000, 16), "sample": crouch_walk_sample},
        {
            "foot_l": [(0, 0.0), (250, 1.0), (360, 0.0), (1000, 0.0)],
            "foot_r": [(0, 0.0), (750, 1.0), (860, 0.0), (1000, 0.0)],
        },
    ).write(os.path.join(ANIMS_DIR, "crouch_walk.ran"))

    def jump_air_sample(u, _t):
        s = math.sin(math.pi * u)
        pos = {"pelvis": RoxVec3(0.0, 0.06 * s, 0.0)}
        rot = {
            "spine": qx(-10.0 * s),
            "thigh_l": q_mul(qx(34.0 + 10.0 * s), qz(-5.0)),
            "shin_l": qx(-58.0 - 12.0 * s),
            "foot_l": qx(-14.0),
            "thigh_r": q_mul(qx(12.0 - 8.0 * s), qz(5.0)),
            "shin_r": qx(-36.0),
            "foot_r": qx(-18.0),
            "upper_arm_l": q_mul(qx(20.0), qz(-24.0 - 10.0 * s)),
            "forearm_l": qx(28.0),
            "upper_arm_r": q_mul(qx(20.0), qz(24.0 + 10.0 * s)),
            "forearm_r": qx(28.0),
        }
        return pos, rot

    make_anim(NON_IK_BONES, 600, {"times": sample_times(600, 12), "sample": jump_air_sample}).write(
        os.path.join(ANIMS_DIR, "jump_air.ran")
    )

    # ---- Upper-body clips (all 13 upper-body bones) ----

    def hip_aim_sample(u, _t):
        s = math.sin(2.0 * math.pi * u)
        rot = {
            "spine": q_mul(qy(-22.0), qx(-1.0 + 0.5 * s)),
            "chest": q_mul(qy(-15.0), qx(0.6 * s)),
            "neck": qy(18.0),
            "head": q_mul(qy(19.0), qx(-0.5 * s)),
            "shoulder_r": qy(22.0),
            # Right arm tucked naturally against chest/hip so rifle grip sits near (0.11, 1.14, -0.20)
            "upper_arm_r": q_mul(qx(4.0 + 0.6 * s), qz(-28.0)),
            "forearm_r": q_mul(qx(80.0), qy(18.0)),
            "hand_r": q_id(),
            # Left arm reaches forward near the handguard (IK snaps hand_l tightly to foregrip)
            "shoulder_l": qy(-24.0),
            "upper_arm_l": q_mul(qx(32.0), qz(12.0)),
            "forearm_l": q_mul(qx(30.0), qy(-10.0)),
            "hand_l": q_id(),
        }
        aim_weapon_socket(rot, q_id())
        return {}, rot

    make_anim(UPPER_BODY_BONES, 1600, {"times": sample_times(1600, 12), "sample": hip_aim_sample}).write(
        os.path.join(ANIMS_DIR, "upper_hip_aim.ran")
    )

    def ads_aim_sample(u, _t):
        s = math.sin(2.0 * math.pi * u)
        rot = {
            "spine": q_mul(qy(-24.0), qx(-2.0 + 0.25 * s)),
            "chest": q_mul(qy(-16.0), qx(0.25 * s)),
            "neck": q_mul(qy(20.0), qz(-3.0)),
            "head": q_mul(qy(20.0), qx(-2.0), qz(-3.0)),
            "shoulder_r": qy(24.0),
            # Shouldered cheek-weld pose bringing rifle tightly up along centerline
            "upper_arm_r": q_mul(qx(20.0 + 0.25 * s), qz(-34.0)),
            "forearm_r": q_mul(qx(74.0), qy(22.0)),
            "hand_r": q_id(),
            # Left arm reaching under the handguard (IK closes the remaining gap cleanly)
            "shoulder_l": qy(-26.0),
            "upper_arm_l": q_mul(qx(34.0), qz(14.0)),
            "forearm_l": q_mul(qx(28.0), qy(-12.0)),
            "hand_l": q_id(),
        }
        aim_weapon_socket(rot, q_id())
        return {}, rot

    make_anim(UPPER_BODY_BONES, 1600, {"times": sample_times(1600, 12), "sample": ads_aim_sample}).write(
        os.path.join(ANIMS_DIR, "upper_ads_aim.ran")
    )

    def reload_sample(u, _t):
        # 0..0.3: drop left hand to mag well; 0.3..0.55: pull down to pouch;
        # 0.55..0.75: bring new mag back up (mag_event peaks at 0.70 / 1050ms); 0.75..1.0: rack & return
        if u < 0.30:
            k = u / 0.30
            l_arm = q_mul(qx(52.0 - 20.0 * k), qz(18.0 + 8.0 * k))
            l_fore = qx(32.0 + 38.0 * k)
            tilt = -12.0 * k
        elif u < 0.55:
            k = (u - 0.30) / 0.25
            l_arm = q_mul(qx(32.0 - 22.0 * math.sin(math.pi * k)), qz(26.0 - 22.0 * k))
            l_fore = qx(70.0 - 30.0 * math.sin(math.pi * k))
            tilt = -12.0 - 8.0 * math.sin(math.pi * k)
        elif u < 0.78:
            k = (u - 0.55) / 0.23
            l_arm = q_mul(qx(32.0 + 28.0 * k), qz(4.0 + 22.0 * k))
            l_fore = qx(70.0 - 22.0 * k)
            tilt = -12.0 + 6.0 * k
        else:
            k = (u - 0.78) / 0.22
            l_arm = q_mul(qx(60.0 - 10.0 * k), qz(26.0 - 8.0 * k))
            l_fore = qx(48.0 - 18.0 * k)
            tilt = -6.0 + 6.0 * k

        rot = {
            "spine": q_mul(qy(-10.0), qx(-3.0)),
            "chest": q_mul(qy(-6.0), qz(tilt * 0.25)),
            "neck": qy(8.0),
            "head": q_mul(qy(8.0), qx(-6.0)),
            "shoulder_r": qy(-6.0),
            "upper_arm_r": q_mul(qx(50.0), qz(-6.0)),
            "forearm_r": q_mul(qx(38.0), qy(-10.0)),
            "hand_r": q_id(),
            "shoulder_l": qy(10.0),
            "upper_arm_l": l_arm,
            "forearm_l": q_mul(l_fore, qy(18.0)),
            "hand_l": q_id(),
        }
        aim_weapon_socket(rot, q_mul(qx(tilt * 0.8), qz(tilt * 1.4)))
        return {}, rot

    make_anim(
        UPPER_BODY_BONES, 1500, {"times": sample_times(1500, 18), "sample": reload_sample},
        {"mag_event": [(0, 0.0), (960, 0.0), (1050, 1.0), (1140, 0.0), (1500, 0.0)]},
    ).write(os.path.join(ANIMS_DIR, "upper_reload.ran"))

    def recoil_sample(_u, t):
        # Strictly identity at t=0 and t=220ms; sharp kick peaking at t=45ms
        if t <= 0 or t >= 220:
            k = 0.0
        elif t <= 45:
            k = math.sin((t / 45.0) * math.pi * 0.5)
        else:
            k = math.pow(1.0 - (t - 45.0) / 175.0, 1.8)
        pos = {
            "hand_r": RoxVec3(0.0, 0.020 * k, 0.055 * k),
            "weapon_socket": RoxVec3(0.0, 0.015 * k, 0.040 * k),
        }
        rot = {
            "spine": qx(3.0 * k),
            "chest": qx(5.0 * k),
            "head": qx(-2.5 * k),
            "upper_arm_r": qx(9.0 * k),
            "forearm_r": qx(12.0 * k),
            "weapon_socket": qx(14.0 * k),
            "upper_arm_l": qx(6.0 * k),
            "forearm_l": qx(8.0 * k),
        }
        return pos, rot

    recoil_times = [0, 20, 45, 75, 110, 150, 190, 220]
    make_anim(UPPER_BODY_BONES, 220, {"times": recoil_times, "sample": recoil_sample}).write(
        os.path.join(ANIMS_DIR, "upper_fire_recoil.ran")
    )

    # ---- Dummy clips (all 21 non-IK bones) ----

    def hit_react_sample(u, _t):
        # Quick snap backward, wobble, recover to neutral
        k = math.sin(math.pi * u) * math.pow(1.0 - 0.5 * u, 0.8)
        pos = {"pelvis": RoxVec3(0.0, -0.04 * k, 0.08 * k)}
        rot = {
            "spine": q_mul(qx(-18.0 * k), qy(14.0 * k)),
            "chest": q_mul(qx(-14.0 * k), qy(10.0 * k)),
            "head": qx(-26.0 * k),
            "upper_arm_l": q_mul(qx(-18.0 * k), qz(-22.0 * k)),
            "upper_arm_r": q_mul(qx(-18.0 * k), qz(22.0 * k)),
            "thigh_l": qx(12.0 * k),
            "shin_l": qx(-18.0 * k),
            "thigh_r": qx(-10.0 * k),
        }
        return pos, rot

    make_anim(NON_IK_BONES, 420, {"times": sample_times(420, 10), "sample": hit_react_sample}).write(
        os.path.join(ANIMS_DIR, "hit_react.ran")
    )

    def knockdown_sample(u, _t):
        # Smooth ease-out fall backward onto the ground (y ~= 0.14)
        k = 1.0 - math.pow(1.0 - u, 2.2)
        pos = {"pelvis": RoxVec3(0.0, -0.78 * k, 0.45 * k)}
        rot = {
            "pelvis": qx(-86.0 * k),
            "spine": qx(-8.0 * k),
            "head": qx(22.0 * k),
            "upper_arm_l": q_mul(qx(16.0 * k), qz(-48.0 * k)),
            "forearm_l": qx(22.0 * k),
            "upper_arm_r": q_mul(qx(12.0 * k), qz(44.0 * k)),
            "forearm_r": qx(18.0 * k),
            "thigh_l": q_mul(qx(18.0 * k), qz(-8.0 * k)),
            "shin_l": qx(-20.0 * k),
            "thigh_r": q_mul(qx(12.0 * k), qz(10.0 * k)),
            "shin_r": qx(-12.0 * k),
        }
        return pos, rot

    make_anim(NON_IK_BONES, 700, {"times": sample_times(700, 14), "sample": knockdown_sample}).write(
        os.path.join(ANIMS_DIR, "knockdown.ran")
    )


# ---------------------------------------------------------------------------
# Self-verification
# ---------------------------------------------------------------------------

def verify_assets():
    expected_rms = [
        ("soldier.rms", True),
        ("target_dummy.rms", True),
        ("rifle.rms", False),
        ("sniper_rifle.rms", False),
        ("arena_floor.rms", False),
        ("cover_box.rms", False),
        ("pillar.rms", False),
    ]
    for fname, expect_skel in expected_rms:
        fpath = os.path.join(RESOURCES_DIR, fname)
        with open(fpath, "rb") as f:
            assert f.read(8) == RMS_SIGNATURE, f"Bad signature in {fname}"
        c = RmsContainer()
        c.load(fpath)
        assert c.version == 2, f"Expected v2 in {fname}"
        chunk_types = {ch.type: ch.data for ch in c.chunks}
        assert CHUNK_MESH_DATA in chunk_types, f"Missing mesh chunk in {fname}"
        assert CHUNK_MATERIALS in chunk_types, f"Missing materials chunk in {fname}"
        if expect_skel:
            assert CHUNK_SKELETON in chunk_types, f"Missing skeleton chunk in {fname}"
            sk = chunk_types[CHUNK_SKELETON]
            jcount = struct.unpack_from("<I", sk, 0)[0]
            assert jcount == 22, f"{fname}: expected 22 bones, got {jcount}"
            off = 4
            for ji in range(jcount):
                slen = struct.unpack_from("<H", sk, off)[0]
                off += 2 + slen
                qx_v, qy_v, qz_v, qw_v = struct.unpack_from("<ffff", sk, off)
                off += 16
                assert abs(qx_v) < 1e-5 and abs(qy_v) < 1e-5 and abs(qz_v) < 1e-5 and abs(qw_v - 1.0) < 1e-5, (
                    f"{fname} bone {ji} bind rot is not identity"
                )
                off += 12  # pos
                parent = struct.unpack_from("<i", sk, off)[0]
                off += 4
                assert parent < ji, f"{fname} bone {ji} has invalid parent {parent}"
            # Verify skinning weights sum to ~1.0
            md = chunk_types[CHUNK_MESH_DATA]
            moff = 24  # aabb
            attr_cnt = md[moff]
            moff += 1
            stride = 0
            w_off = -1
            for _ in range(attr_cnt):
                atype, adim, _dtype = md[moff], md[moff + 1], md[moff + 2]
                moff += 3
                slen = struct.unpack_from("<H", md, moff)[0]
                moff += 2 + slen
                if atype == ATTR_TC0 + 3:
                    w_off = stride
                stride += adim
            assert w_off >= 0, f"{fname} missing weight attr"
            vcount = struct.unpack_from("<I", md, moff)[0]
            moff += 4
            for vi in range(vcount):
                base = moff + (vi * stride + w_off) * 4
                w0, w1, w2, w3 = struct.unpack_from("<ffff", md, base)
                assert abs((w0 + w1 + w2 + w3) - 1.0) < 1e-3, f"{fname} vert {vi} weights sum={w0+w1+w2+w3}"
        else:
            assert CHUNK_SKELETON not in chunk_types, f"Unexpected skeleton in {fname}"

    expected_ran = [
        ("idle.ran", 21, 0),
        ("walk_fwd.ran", 21, 2),
        ("run_fwd.ran", 21, 2),
        ("strafe_left.ran", 21, 2),
        ("strafe_right.ran", 21, 2),
        ("crouch_idle.ran", 21, 0),
        ("crouch_walk.ran", 21, 2),
        ("jump_air.ran", 21, 0),
        ("upper_hip_aim.ran", 13, 0),
        ("upper_ads_aim.ran", 13, 0),
        ("upper_reload.ran", 13, 1),
        ("upper_fire_recoil.ran", 13, 0),
        ("hit_react.ran", 21, 0),
        ("knockdown.ran", 21, 0),
    ]
    for fname, expect_bones, expect_curves in expected_ran:
        fpath = os.path.join(ANIMS_DIR, fname)
        with open(fpath, "rb") as f:
            assert f.read(8) == RAN_SIGNATURE, f"Bad sig in {fname}"
        a = RanAnimation()
        a.load(fpath)
        assert a.version == RAN_VERSION
        assert len(a.rot_quat_linear_curves) == expect_bones, f"{fname}: expected {expect_bones} rot curves"
        assert len(a.pos_vec3_linear_curves) == expect_bones, f"{fname}: expected {expect_bones} pos curves"
        assert len(a.float_linear_curves) == expect_curves, f"{fname}: expected {expect_curves} float curves"
        for rc in a.rot_quat_linear_curves:
            for fr in rc.frames:
                norm = math.sqrt(fr.rot.v.x**2 + fr.rot.v.y**2 + fr.rot.v.z**2 + fr.rot.w**2)
                assert abs(norm - 1.0) < 1e-3, f"{fname}/{rc.name} t={fr.time} non-unit quat norm={norm}"

    print("Asset verification PASSED: 7 .rms meshes and 14 .ran animations valid.")


def main():
    os.makedirs(RESOURCES_DIR, exist_ok=True)
    os.makedirs(ANIMS_DIR, exist_ok=True)

    soldier_palette = {
        "primary": (0.16, 0.28, 0.44),   # navy tactical armor
        "secondary": (0.34, 0.39, 0.45), # gunmetal plate
        "dark": (0.12, 0.13, 0.16),      # charcoal undersuit/boots
        "accent": (0.15, 0.90, 1.00),    # cyan visor & chest strip
    }
    dummy_palette = {
        "primary": (0.76, 0.20, 0.18),   # crimson target body
        "secondary": (0.88, 0.48, 0.16), # orange plates
        "dark": (0.20, 0.18, 0.18),      # dark limbs
        "accent": (1.00, 0.90, 0.18),    # bright yellow bullseye visor
    }

    build_humanoid(os.path.join(RESOURCES_DIR, "soldier.rms"), soldier_palette)
    build_humanoid(os.path.join(RESOURCES_DIR, "target_dummy.rms"), dummy_palette)
    build_rifle(os.path.join(RESOURCES_DIR, "rifle.rms"))
    build_sniper_rifle(os.path.join(RESOURCES_DIR, "sniper_rifle.rms"))
    build_arena_floor(os.path.join(RESOURCES_DIR, "arena_floor.rms"))
    build_cover_box(os.path.join(RESOURCES_DIR, "cover_box.rms"))
    build_pillar(os.path.join(RESOURCES_DIR, "pillar.rms"))

    build_all_animations()
    verify_assets()


if __name__ == "__main__":
    main()
