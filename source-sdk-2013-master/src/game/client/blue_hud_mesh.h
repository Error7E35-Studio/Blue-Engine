#pragma once
#include "BlueSourceHUDMeshPacket.h"
// Preserve the stock HUD quad generation and per-vertex alpha. The adapter
// submits it to the same native surface as the surrounding VGUI panel.
class BlueHudMeshBuilder
{
    BlueSourceHUDVertex vertices[4]{};
    const char *material=nullptr;
    int count=0;
public:
    void Begin(const char *name){material=name;count=0;}
    void Color4ub(int r,int g,int b,int a){Assert(count<4);auto &c=vertices[count].color;c[0]=uint8_t(r);c[1]=uint8_t(g);c[2]=uint8_t(b);c[3]=uint8_t(a);}
    void TexCoord2f(int stage,float u,float v){Assert(stage==0&&count<4);vertices[count].uv[0]=u;vertices[count].uv[1]=v;}
    void Position3f(float x,float y,float z){Assert(count<4);vertices[count].position[0]=x;vertices[count].position[1]=y;vertices[count].position[2]=z;}
    void AdvanceVertex(){Assert(count<4);++count;}
    void End(){Assert(count==4);const BlueSourceHUDMeshPacket packet{sizeof(packet),uint32_t(count),vertices,material,1};
        if(!BlueBridge_SubmitHUDMeshPacket(&packet))Warning("Native damage HUD mesh was rejected\n");}
};
