#version 450
#extension GL_GOOGLE_include_directive : require
#include "warp_uv_common.glsl"
layout(location=0) out vec2 vUV;
layout(location=3) out vec2 vPolar;
// Original final composite has 32x24 vertices, with duplicate center axes.
// Emit only the 30x22 nondegenerate cells as an unindexed triangle list.
float squash(float x) {
    float p=2.0*x-1.0;
    return 0.5+0.5*p*p*p;
}
void main() {
    int cell=gl_VertexIndex/6, corner=gl_VertexIndex%6;
    int x=cell%30, y=cell/30;
    // Map logical cell indices to the duplicated vertex grid.
    x += int(x>=15); y += int(y>=11);
    bool left=x<16, top=y<12;
    bool nearCenter=(x==16 || x==15) && (y==12 || y==11);
    bool diagonal=(int(left)+int(top)+int(nearCenter))%2!=0;
    const ivec2 a[6]=ivec2[6](ivec2(0,0),ivec2(1,0),ivec2(1,1),ivec2(1,1),ivec2(0,1),ivec2(0,0));
    const ivec2 b[6]=ivec2[6](ivec2(0,1),ivec2(0,0),ivec2(1,0),ivec2(1,0),ivec2(1,1),ivec2(0,1));
    ivec2 ij=ivec2(x,y)+(diagonal?a[corner]:b[corner]);
    vUV=vec2(squash(float(ij.x-ij.x/16)/30.0),squash(float(ij.y-ij.y/12)/22.0));
    float angle=mdWarpAngle(vUV);
    // The four center copies each carry their own quadrant angle; axis
    // copies on the right have either 2*pi or zero. Never interpolate across them.
    const float pi=3.14159265359;
    if (ij.x==15 || ij.x==16) {
        if (ij.y<11) angle=1.5*pi;
        else if (ij.y==11) angle=(ij.x==15?1.25:1.75)*pi;
        else if (ij.y==12) angle=(ij.x==15?0.75:0.25)*pi;
        else angle=0.5*pi;
    } else if (ij.y==11 || ij.y==12) {
        angle=ij.x<15 ? pi : (ij.y==11 ? 2.0*pi : 0.0);
    }
    vPolar=vec2(mdWarpRadius(vUV),angle);
    // Vulkan pixel centers already account for the D3D9 half-pixel offset.
    gl_Position=vec4(vUV*2.0-1.0,0.0,1.0);
}
