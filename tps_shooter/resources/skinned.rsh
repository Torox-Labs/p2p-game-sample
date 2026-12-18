@predefined bones_pos "rox bones pos transform"
@predefined bones_rot "rox bones rot transform"
@uniform u_kd "Kd" =0.75,0.75,0.75,1.0
@uniform u_ks "Ks" =0.35,0.35,0.35,1.0
@uniform u_ns "Ns" =32.0,0.0,0.0,0.0
@uniform u_highlight "highlight" =0.0,0.0,0.0,0.0

@all

@vertex

uniform vec3 bones_pos[32];
uniform vec4 bones_rot[32];

out vec3 outViewPos;
out vec3 outNormal;

vec3 qrot(vec4 q, vec3 v)
{
    return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v);
}

void main()
{
    vec4 idx = rox_MultiTexCoord2;
    vec4 wt = rox_MultiTexCoord3;
    float wsum = wt.x + wt.y + wt.z + wt.w;

    vec3 skinnedPos = vec3(0.0);
    vec3 skinnedNrm = vec3(0.0);

    if (wsum > 0.0001)
    {
        float invW = 1.0 / wsum;
        vec4 w = wt * invW;

        int i0 = clamp(int(idx.x + 0.5), 0, 31);
        int i1 = clamp(int(idx.y + 0.5), 0, 31);
        int i2 = clamp(int(idx.z + 0.5), 0, 31);
        int i3 = clamp(int(idx.w + 0.5), 0, 31);

        if (w.x > 0.0001)
        {
            skinnedPos += (bones_pos[i0] + qrot(bones_rot[i0], rox_Vertex.xyz)) * w.x;
            skinnedNrm += qrot(bones_rot[i0], rox_Normal) * w.x;
        }
        if (w.y > 0.0001)
        {
            skinnedPos += (bones_pos[i1] + qrot(bones_rot[i1], rox_Vertex.xyz)) * w.y;
            skinnedNrm += qrot(bones_rot[i1], rox_Normal) * w.y;
        }
        if (w.z > 0.0001)
        {
            skinnedPos += (bones_pos[i2] + qrot(bones_rot[i2], rox_Vertex.xyz)) * w.z;
            skinnedNrm += qrot(bones_rot[i2], rox_Normal) * w.z;
        }
        if (w.w > 0.0001)
        {
            skinnedPos += (bones_pos[i3] + qrot(bones_rot[i3], rox_Vertex.xyz)) * w.w;
            skinnedNrm += qrot(bones_rot[i3], rox_Normal) * w.w;
        }
    }
    else
    {
        skinnedPos = rox_Vertex.xyz;
        skinnedNrm = rox_Normal;
    }

    vec4 viewVertex = rox_ModelViewMatrix * vec4(skinnedPos, 1.0);
    outViewPos = viewVertex.xyz;
    mat3 normalMat = transpose(inverse(mat3(rox_ModelViewMatrix)));
    outNormal = normalMat * skinnedNrm;
    gl_Position = rox_ProjectionMatrix * viewVertex;
}

@fragment

in vec3 outViewPos;
in vec3 outNormal;

uniform vec4 u_kd;
uniform vec4 u_ks;
uniform vec4 u_ns;
uniform vec4 u_highlight;

out vec4 FragColor;

void main()
{
    vec3 N = outNormal;
    float nLenSq = dot(N, N);
    if (nLenSq > 1e-6)
    {
        N = N * inversesqrt(nLenSq);
    }
    else
    {
        vec3 faceN = cross(dFdx(outViewPos), dFdy(outViewPos));
        float fLenSq = dot(faceN, faceN);
        N = (fLenSq > 1e-12) ? (faceN * inversesqrt(fLenSq)) : vec3(0.0, 0.0, 1.0);
    }

    vec3 baseColor = u_kd.rgb;
    vec3 viewDir = normalize(-outViewPos);
    vec3 keyDir = normalize(vec3(0.55, 0.85, 0.65));
    vec3 fillDir = normalize(vec3(-0.75, 0.25, -0.45));

    float keyDiff = max(dot(N, keyDir), 0.0);
    float fillDiff = max(dot(N, fillDir), 0.0);
    float hemi = 0.5 + 0.5 * N.y;

    vec3 halfVec = normalize(keyDir + viewDir);
    float shininess = clamp(u_ns.x, 8.0, 128.0);
    float spec = (keyDiff > 0.0) ? pow(max(dot(N, halfVec), 0.0), shininess) : 0.0;

    vec3 ambient = baseColor * mix(vec3(0.16, 0.17, 0.20), vec3(0.32, 0.36, 0.42), hemi);
    vec3 diffuse = baseColor * (keyDiff * 0.80 + fillDiff * 0.28);
    vec3 specular = max(u_ks.rgb, vec3(0.08)) * spec * 0.40;

    vec3 litColor = ambient + diffuse + specular;
    if (u_highlight.w > 0.001)
    {
        float rim = pow(1.0 - max(dot(N, viewDir), 0.0), 2.0);
        float blend = clamp(u_highlight.w * (0.45 + 0.55 * rim), 0.0, 0.90);
        litColor = mix(litColor, u_highlight.rgb, blend);
    }

    FragColor = vec4(litColor, 1.0);
}
