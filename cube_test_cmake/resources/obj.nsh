@sampler base_map "map_Kd"
@uniform u_kd "Kd" =0.8,0.8,0.8,1.0
@uniform u_ks "Ks" =0.5,0.5,0.5,1.0
@uniform u_ns "Ns" =32.0,0.0,0.0,0.0
@uniform u_use_tex "use_tex" =0.0,0.0,0.0,0.0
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

uniform sampler2D base_map;
uniform vec4 u_kd;
uniform vec4 u_ks;
uniform vec4 u_ns;
uniform vec4 u_use_tex;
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

    if (!gl_FrontFacing)
        N = -N;

    vec3 texColor = texture(base_map, outTexCoord).rgb;
    vec3 baseColor = mix(u_kd.rgb, texColor, u_use_tex.x);

    vec3 viewDir = normalize(-outViewPos);
    vec3 keyDir = normalize(vec3(0.6, 0.8, 1.0));
    vec3 fillDir = normalize(vec3(-0.7, -0.3, 0.4));

    float keyDiff = max(dot(N, keyDir), 0.0);
    float fillDiff = max(dot(N, fillDir), 0.0);

    vec3 halfVec = normalize(keyDir + viewDir);
    float shininess = clamp(u_ns.x, 8.0, 128.0);
    float spec = (keyDiff > 0.0) ? pow(max(dot(N, halfVec), 0.0), shininess) : 0.0;
    vec3 specColor = max(u_ks.rgb, vec3(0.08));

    vec3 ambient = baseColor * 0.25;
    vec3 diffuse = baseColor * (keyDiff * 0.75 + fillDiff * 0.20);
    vec3 specular = specColor * spec * 0.35;

    vec3 litColor = ambient + diffuse + specular;
    if (u_highlight.w > 0.001)
    {
        float rim = pow(1.0 - max(dot(N, viewDir), 0.0), 2.0);
        float blend = clamp(u_highlight.w * (0.45 + 0.55 * rim), 0.0, 0.85);
        litColor = mix(litColor, u_highlight.rgb, blend);
    }

    FragColor = vec4(litColor, 1.0);
}