// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.
$input v_texcoord0, v_waterPosition, v_waterScreen
#include "bgfx_shader.sh"
SAMPLER2D(s_waterNormal, 0);
SAMPLER2D(s_waterReflection, 1);
SAMPLER2D(s_waterRefraction, 2);
SAMPLER2D(s_waterDepth, 3);
SAMPLERCUBE(s_waterEnvironment, 4);
uniform vec4 u_waterEnvironment;
uniform vec4 u_waterScale;
uniform mat4 u_waterInverseVP;
uniform vec4 u_waterEye;
uniform vec4 u_waterFrame;
uniform vec4 u_waterAmounts;
uniform vec4 u_waterRefractTint;
uniform vec4 u_waterReflectTint;
uniform vec4 u_waterFog;
uniform vec4 u_waterScroll;

void main()
{
    vec2 uv = v_waterScreen.xy / v_waterScreen.w * 0.5 + 0.5;
    if (u_waterFrame.y < 0.5) uv.y = 1.0 - uv.y;
    vec3 n1 = texture2D(s_waterNormal, v_texcoord0 * u_waterScale.xy + u_waterScroll.xy * u_waterFrame.x).xyz * 2.0 - 1.0;
    vec3 n2 = texture2D(s_waterNormal, v_texcoord0 * u_waterScale.xy + u_waterScroll.zw * u_waterFrame.x).xyz * 2.0 - 1.0;
    vec3 normal = normalize(vec3((n1.xy + n2.xy) * 0.5, max(0.05, (n1.z + n2.z) * 0.5)));
    vec3 dx = dFdx(v_waterPosition), dy = dFdy(v_waterPosition);
    vec2 du = dFdx(v_texcoord0), dv = dFdy(v_texcoord0);
    float determinant = du.x * dv.y - du.y * dv.x;
    float inverseDet = abs(determinant) > 0.000001 ? 1.0 / determinant : 0.0;
    vec3 tangent = abs(determinant) > 0.000001 ? normalize((dx * dv.y - dy * du.y) * inverseDet) : vec3(1.0,0.0,0.0);
    vec3 bitangent = abs(determinant) > 0.000001 ? normalize((dy * du.x - dx * dv.x) * inverseDet) : vec3(0.0,1.0,0.0);
    normal = normalize(tangent * normal.x + bitangent * normal.y + vec3(0.0, 0.0, normal.z));
    if (u_waterEye.w < 0.0) normal = -normal;
    vec3 toEye = normalize(u_waterEye.xyz - v_waterPosition);
    if (u_waterEnvironment.x > 0.5)
    {
        vec3 direction = reflect(-toEye, normal);
        direction.y *= u_waterEnvironment.w;
        vec3 specular = textureCube(s_waterEnvironment, direction).rgb * u_waterReflectTint.rgb;
        float fresnel = u_waterEnvironment.y > 0.5 ? u_waterEnvironment.z :
            pow(1.0 - max(0.0, dot(toEye, normal)), 5.0);
        gl_FragColor = vec4(mix(u_waterFog.rgb, specular, clamp(fresnel,0.0,1.0)),1.0);
        return;
    }
    vec2 offset = normal.xy * u_waterAmounts.x * 0.05;
    vec2 refractUV = clamp(uv + offset, vec2(0.001, 0.001), vec2(0.999, 0.999));
    float depth = texture2D(s_waterDepth, refractUV).x;
    float surfaceDepth = v_waterScreen.z / v_waterScreen.w;
    if (u_waterFrame.z > 0.5) surfaceDepth = surfaceDepth * 0.5 + 0.5;
    // 不让前景物体被法线扰动拖到水面内部。
    // Reject a distorted lookup that samples geometry in front of the water surface.
    if (depth < surfaceDepth - 0.00001)
    {
        refractUV = uv;
        depth = texture2D(s_waterDepth, uv).x;
    }
    vec2 ndc = refractUV * 2.0 - 1.0;
    if (u_waterFrame.y < 0.5) ndc.y = -ndc.y;
    float clipDepth = u_waterFrame.z > 0.5 ? depth * 2.0 - 1.0 : depth;
    vec4 hit = mul(u_waterInverseVP, vec4(ndc, clipDepth, 1.0));
    float thickness = length(hit.xyz / max(0.000001, abs(hit.w)) - v_waterPosition);
    float fog = clamp((thickness - u_waterFog.w) / max(1.0, u_waterAmounts.z - u_waterFog.w), 0.0, 1.0);
    vec3 refraction = texture2D(s_waterRefraction, refractUV).rgb * u_waterRefractTint.rgb;
    refraction = mix(refraction, u_waterFog.rgb, fog);
    vec3 reflection = texture2D(s_waterReflection, clamp(uv + normal.xy * 0.02, vec2(0.001, 0.001), vec2(0.999, 0.999))).rgb * u_waterReflectTint.rgb;
    float fresnel = 0.02 + 0.98 * pow(1.0 - clamp(dot(normal, toEye), 0.0, 1.0), 5.0);
    gl_FragColor = vec4(mix(refraction, reflection, clamp(fresnel * u_waterAmounts.y, 0.0, 1.0)), 1.0);
}
