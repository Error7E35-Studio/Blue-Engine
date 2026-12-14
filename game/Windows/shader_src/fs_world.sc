// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.
$input v_texcoord0, v_texcoord1, v_worldPosition, v_worldNormal
#include "bgfx_shader.sh"
SAMPLER2D(s_worldBase,0);
SAMPLER2D(s_worldLight,1);
uniform vec4 u_worldMaterial;
uniform vec4 u_worldTint;
uniform vec4 u_worldClip;
#if SCENE_LIGHTS_ENABLED
uniform vec4 u_sceneLightPosition[32];
uniform vec4 u_sceneLightColor[32];
uniform vec4 u_sceneLightDirection[32];
uniform vec4 u_sceneLightCone[32];
uniform vec4 u_sceneLightMeta;
uniform vec4 u_sceneLightEye;
#endif
void main()
{
    if(dot(vec4(v_worldPosition,1.0),u_worldClip)<0.0)discard;
    vec4 base=texture2D(s_worldBase,v_texcoord0);
    base.a*=u_worldMaterial.x;
    if(u_worldMaterial.y>=0.0 && base.a<u_worldMaterial.y)discard;
    vec3 lighting=texture2D(s_worldLight,v_texcoord1).rgb;
#if SCENE_LIGHTS_ENABLED
    vec3 normal=v_worldNormal/max(length(v_worldNormal),0.000001);
    if(u_sceneLightMeta.y<0.5 && dot(normal,u_sceneLightEye.xyz-v_worldPosition)<0.0)normal=-normal;
    for(int i=0;i<32;++i)
    {
        if(float(i)>=u_sceneLightMeta.x)break;
        vec3 delta=u_sceneLightPosition[i].xyz-v_worldPosition;
        float distanceSquared=dot(delta,delta);
        float attenuation=max(0.0,1.0-distanceSquared*u_sceneLightPosition[i].w);
        vec3 toLight=delta*inversesqrt(max(distanceSquared,0.000001));
        float diffuse=max(0.0,dot(normal,toLight));
        if(mod(u_worldMaterial.w,2.0)>0.5)
        {
            diffuse=clamp(dot(normal,toLight)*0.5+0.5,0.0,1.0);
            diffuse*=diffuse;
        }
        if(u_sceneLightDirection[i].w>=-1.0)
        {
            float angle=dot(-toLight,u_sceneLightDirection[i].xyz);
            if(angle<u_sceneLightDirection[i].w)attenuation=0.0;
            else if(u_sceneLightCone[i].x>0.0)attenuation*=clamp((angle-u_sceneLightDirection[i].w)*u_sceneLightCone[i].x,0.0,1.0);
        }
        lighting+=u_sceneLightColor[i].rgb*(attenuation*diffuse);
    }
#endif
    if(u_worldMaterial.w>=2.0)lighting=mix(lighting,vec3_splat(1.0),base.a);
    gl_FragColor=vec4(base.rgb*lighting*u_worldTint.rgb,base.a);
}
