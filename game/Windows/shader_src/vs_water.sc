// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.
$input a_position, a_texcoord0
$output v_texcoord0, v_waterPosition, v_waterScreen
#include "bgfx_shader.sh"
void main()
{
    vec4 world = mul(u_model[0], vec4(a_position, 1.0));
    gl_Position = mul(u_viewProj, world);
    v_waterPosition = world.xyz;
    v_waterScreen = gl_Position;
    v_texcoord0 = a_texcoord0;
}
