@uniform u_kd "Kd" =0.8,0.8,0.8,1.0
@uniform u_ks "Ks" =0.5,0.5,0.5,1.0
@uniform u_ns "Ns" =32.0,0.0,0.0,0.0
@uniform u_highlight "highlight" =0.0,0.0,0.0,0.0
@predefined bones_pos "rox bones pos transform"
@predefined bones_rot "rox bones rot transform"

@all
varying vec3 v_view_pos;
varying vec3 v_normal;

@vertex
uniform vec3 bones_pos[9];
uniform vec4 bones_rot[9];

vec3 roxQuatRotate(vec4 q, vec3 v)
{
    return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v);
}

void main()
{
    vec3 local_pos = rox_Vertex.xyz;
    vec3 local_nrm = rox_Normal;

    vec4 b_indices = rox_MultiTexCoord2;
    vec4 b_weights = rox_MultiTexCoord3;
    float w_sum = b_weights.x + b_weights.y + b_weights.z + b_weights.w;
    if (w_sum > 0.001)
    {
        vec3 sk_pos = vec3(0.0, 0.0, 0.0);
        vec3 sk_nrm = vec3(0.0, 0.0, 0.0);
        if (b_weights.x > 0.0001)
        {
            int bi_0 = int(clamp(floor(b_indices.x + 0.5), 0.0, 8.0));
            sk_pos += (bones_pos[bi_0] + roxQuatRotate(bones_rot[bi_0], local_pos)) * b_weights.x;
            sk_nrm += roxQuatRotate(bones_rot[bi_0], local_nrm) * b_weights.x;
        }
        if (b_weights.y > 0.0001)
        {
            int bi_1 = int(clamp(floor(b_indices.y + 0.5), 0.0, 8.0));
            sk_pos += (bones_pos[bi_1] + roxQuatRotate(bones_rot[bi_1], local_pos)) * b_weights.y;
            sk_nrm += roxQuatRotate(bones_rot[bi_1], local_nrm) * b_weights.y;
        }
        if (b_weights.z > 0.0001)
        {
            int bi_2 = int(clamp(floor(b_indices.z + 0.5), 0.0, 8.0));
            sk_pos += (bones_pos[bi_2] + roxQuatRotate(bones_rot[bi_2], local_pos)) * b_weights.z;
            sk_nrm += roxQuatRotate(bones_rot[bi_2], local_nrm) * b_weights.z;
        }
        if (b_weights.w > 0.0001)
        {
            int bi_3 = int(clamp(floor(b_indices.w + 0.5), 0.0, 8.0));
            sk_pos += (bones_pos[bi_3] + roxQuatRotate(bones_rot[bi_3], local_pos)) * b_weights.w;
            sk_nrm += roxQuatRotate(bones_rot[bi_3], local_nrm) * b_weights.w;
        }
        local_pos = sk_pos / w_sum;
        local_nrm = sk_nrm;
    }

    vec4 view_pos = rox_ModelViewMatrix * vec4(local_pos, 1.0);
    v_view_pos = view_pos.xyz;
    mat3 normal_mat = transpose(inverse(mat3(rox_ModelViewMatrix)));
    v_normal = normal_mat * local_nrm;
    gl_Position = rox_ProjectionMatrix * view_pos;
}

@fragment
uniform vec4 u_kd;
uniform vec4 u_ks;
uniform vec4 u_ns;
uniform vec4 u_highlight;

void main()
{
    vec3 N = v_normal;
    float n_len_sq = dot(N, N);
    if (n_len_sq > 1e-6)
    {
        N = N * inversesqrt(n_len_sq);
    }
    else
    {
        vec3 face_n = cross(dFdx(v_view_pos), dFdy(v_view_pos));
        float f_len_sq = dot(face_n, face_n);
        N = (f_len_sq > 1e-12) ? (face_n * inversesqrt(f_len_sq)) : vec3(0.0, 0.0, 1.0);
    }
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
    {
        float rim = pow(1.0 - max(dot(N, view_dir), 0.0), 2.0);
        float hl_blend = clamp(u_highlight.w * (0.45 + 0.55 * rim), 0.0, 0.85);
        out_color = mix(out_color, u_highlight.rgb, hl_blend);
    }

    rox_FragColor = vec4(out_color, 1.0);
}
