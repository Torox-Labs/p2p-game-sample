@uniform u_kd "Kd" =0.75,0.75,0.75,1.0
@uniform u_ks "Ks" =0.30,0.30,0.30,1.0
@uniform u_ns "Ns" =24.0,0.0,0.0,0.0
@uniform u_grid "grid" =0.0,0.0,0.0,0.0
@uniform u_highlight "highlight" =0.0,0.0,0.0,0.0

@all

@vertex

out vec2 outTexCoord;
out vec3 outViewPos;
out vec3 outNormal;

void main()
{
    vec4 viewVertex = rox_ModelViewMatrix * rox_Vertex;
    outViewPos = viewVertex.xyz;
    mat3 normalMat = transpose(inverse(mat3(rox_ModelViewMatrix)));
    outNormal = normalMat * rox_Normal;
    outTexCoord = rox_MultiTexCoord.xy;
    gl_Position = rox_ProjectionMatrix * viewVertex;
}

@fragment

in vec2 outTexCoord;
in vec3 outViewPos;
in vec3 outNormal;

uniform vec4 u_kd;
uniform vec4 u_ks;
uniform vec4 u_ns;
uniform vec4 u_grid;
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
    if (u_grid.x > 0.5)
    {
        vec2 uv1 = outTexCoord;
        vec2 fw1 = max(fwidth(uv1), vec2(0.001));
        vec2 g1 = abs(fract(uv1 - 0.5) - 0.5) / fw1;
        float minorLine = 1.0 - min(min(g1.x, g1.y), 1.0);

        vec2 uv5 = outTexCoord * 0.2;
        vec2 fw5 = max(fwidth(uv5), vec2(0.001));
        vec2 g5 = abs(fract(uv5 - 0.5) - 0.5) / fw5;
        float majorLine = 1.0 - min(min(g5.x, g5.y), 1.0);

        float checker = mod(floor(outTexCoord.x) + floor(outTexCoord.y), 2.0);
        baseColor = mix(baseColor * 0.90, baseColor * 1.08, checker);
        baseColor = mix(baseColor, vec3(0.32, 0.37, 0.44), minorLine * 0.35);
        baseColor = mix(baseColor, vec3(0.24, 0.72, 0.85), majorLine * 0.55);
    }

    vec3 viewDir = normalize(-outViewPos);
    vec3 keyDir = normalize(vec3(0.55, 0.85, 0.65));
    vec3 fillDir = normalize(vec3(-0.75, 0.25, -0.45));

    float keyDiff = max(dot(N, keyDir), 0.0);
    float fillDiff = max(dot(N, fillDir), 0.0);
    float hemi = 0.5 + 0.5 * N.y;

    vec3 halfVec = normalize(keyDir + viewDir);
    float shininess = clamp(u_ns.x, 8.0, 128.0);
    float spec = (keyDiff > 0.0) ? pow(max(dot(N, halfVec), 0.0), shininess) : 0.0;

    vec3 ambient = baseColor * mix(vec3(0.16, 0.18, 0.22), vec3(0.32, 0.36, 0.42), hemi);
    vec3 diffuse = baseColor * (keyDiff * 0.78 + fillDiff * 0.25);
    vec3 specular = max(u_ks.rgb, vec3(0.06)) * spec * 0.32;

    vec3 litColor = ambient + diffuse + specular;
    if (u_highlight.w > 0.001)
    {
        float rim = pow(1.0 - max(dot(N, viewDir), 0.0), 2.0);
        float blend = clamp(u_highlight.w * (0.45 + 0.55 * rim), 0.0, 0.85);
        litColor = mix(litColor, u_highlight.rgb, blend);
    }

    FragColor = vec4(litColor, 1.0);
}
