// Shared *actual GPU* global transform for feedback, mesh feedback, and
// presentation-only UV diagnostics. Keep the CPU mirror in warp_uv_math.h.
#ifndef MILKDROPVK_WARP_UV_COMMON
#define MILKDROPVK_WARP_UV_COMMON
layout(std140, set = 0, binding = 0) uniform GlobalUniforms {
    float time;
    vec2 resolution;
    vec4 audio;
    vec4 feedback;      // zoom, rotation, decay, preset-active flag (w)
    vec4 motion;        // dx, dy, cx, cy
    vec4 style;         // sx, sy, warp, reserved
    vec4 meshDebug;     // cols, rows, destination grid, address mode
    vec4 uvDiagnostic;  // stage diagnostic, invert, gamma, classic filter flags
    vec4 echoParams; // alpha, zoom, signed orientation, classic hue amount
    vec4 shaderTiming; // fps, frame index, reserved
    vec4 shaderAudio; // bass, mid, treb, vol relative beat readings
    vec4 shaderAudioAtt; // attenuated levels
    vec4 blurRanges12; // blur 1/2 min/max
    vec4 blurRanges3Edge; // blur 3 min/max and blur1 edge darken
    vec4 shaderQ[8]; // EEL q1..q32, four packed per vec4
    vec4 shaderPreset;
    vec4 shaderRandPreset;
    mat4x3 shaderRotations[24];
    vec4 shaderHueCorners[4];
    vec4 warpParams; // zoom exponent, warp scale, animation speed, reserved
} ubo;

vec2 mdWarpAspect() {
    vec2 r=max(ubo.resolution,vec2(1.0));
    return min(vec2(1.0),r/r.yx);
}
vec2 mdWarpPosition(vec2 uv) { return (uv-0.5)*mdWarpAspect()+0.5; }
float mdWarpRadius(vec2 uv) {
    vec2 a=mdWarpAspect();
    return length((2.0*uv-1.0)*a)/length(a);
}
float mdWarpAngle(vec2 uv) {
    vec2 p=mdWarpPosition(uv)-0.5;
    if (p.x==0.0) return p.y>0.0 ? 1.57079632679 : (p.y<0.0 ? 4.71238898038 : 0.0);
    float ang=atan(p.y,p.x);
    return ang<0.0 ? ang+6.28318530718 : ang;
}
// Programmable warp vertices use the original signed, y-up polar values.
// These are distinct from the normalized EEL/control transform coordinates.
vec2 mdShaderWarpPolar(vec2 uv) {
    vec2 p=(2.0*uv-1.0)*mdWarpAspect()*vec2(1.0,-1.0);
    float a=p.x==0.0 ? (p.y>0.0 ? 1.57079632679 : (p.y<0.0 ? -1.57079632679 : 0.0)) : atan(p.y,p.x);
    return vec2(length(p),a);
}
vec2 mdShaderWarpVertexPolar(vec2 uv,int vertexIndex) {
    vec2 polar=mdShaderWarpPolar(uv);
    // Unindexed triangle list: the same seam vertex can have opposite
    // signs on the upper and lower half, without changing its UV or EEL.
    int cols=max(2,int(ubo.meshDebug.x+0.5));
    int rows=max(2,int(ubo.meshDebug.y+0.5));
    int row=(vertexIndex/6)/cols;
    if (uv.x<0.5 && abs(uv.y-0.5)<0.000001)
        polar.y=row<rows/2 ? 3.14159265359 : -3.14159265359;
    return polar;
}
vec2 mdReferenceWarp(vec2 uv,float zoom,float zoomexp,float rot,vec2 shift,vec2 center,vec2 stretch,float warp) {
    vec2 aspect=mdWarpAspect();
    vec2 xy=vec2(2.0*uv.x-1.0,1.0-2.0*uv.y);
    float z=clamp(pow(zoom,pow(zoomexp,2.0*mdWarpRadius(uv)-1.0)),0.0001,10000.0);
    vec2 q=((mdWarpPosition(uv)-0.5)/z+0.5-center)/stretch+center;
    float t=ubo.time*ubo.warpParams.z, k=1.0/ubo.warpParams.y;
    vec4 f=vec4(11.68,8.77,10.54,11.49)+vec4(4,3,3,4)*cos(t*vec4(1.413,1.113,1.233,0.933)+vec4(10,7,3,5));
    q+=0.0035*warp*vec2(sin(0.333*t+k*(xy.x*f.x-xy.y*f.w))+cos(0.753*t-k*(xy.x*f.y-xy.y*f.z)),
                        cos(0.375*t-k*(xy.x*f.z+xy.y*f.y))+sin(0.825*t+k*(xy.x*f.x+xy.y*f.w)));
    float c=cos(rot),s=sin(rot);
    return (mat2(c,s,-s,c)*(q-center)+center-shift-0.5)/aspect+0.5;
}
vec2 globalWarpUV(vec2 uv) {
    if (ubo.feedback.w>0.5) return mdReferenceWarp(uv,ubo.feedback.x,ubo.warpParams.x,ubo.feedback.y,ubo.motion.xy,ubo.motion.zw,ubo.style.xy,ubo.style.z);
    vec2 center = ubo.motion.zw;
    vec2 p = (uv - center) / max(ubo.style.xy, vec2(0.1));
    float zoom = max(ubo.feedback.x + 0.012 * ubo.audio.x, 0.1);
    float angle = ubo.feedback.y + 0.006 * ubo.audio.y;
    float c = cos(angle), s = sin(angle);
    mat2 rotation = mat2(c, s, -s, c);
    float radius = length(p);
    float theta = atan(p.y, p.x);
    float distortion = 1.0 + 0.003 * ubo.style.z *
        sin(14.0 * radius - ubo.time * 0.7 + 5.0 * theta);
    return rotation * (p * distortion / zoom) + center + ubo.motion.xy;
}

// Destination for a row-major triangle list (two triangles per grid cell).
// Passed an explicit vertex index so this include is valid in fragment stages.
vec2 mdGridDestination(int vertexIndex) {
    int cols=max(2,int(ubo.meshDebug.x+0.5));
    int rows=max(2,int(ubo.meshDebug.y+0.5));
    int cell=vertexIndex/6;
    int corner=vertexIndex%6;
    int ix=cell%cols, iy=cell/cols;
    if(corner==1 || corner==4 || corner==5) ++ix;
    if(corner==2 || corner==3 || corner==5) ++iy;
    return vec2(float(ix)/float(cols),float(iy)/float(rows));
}

// The EEL mesh supplies an *offset*, relative to a preset-only global map;
// adding it to the live global warp preserves manual Q/E, A/D adjustments.
vec2 finalWarpUV(vec2 uv, vec2 meshOffset) {
    return globalWarpUV(uv) + meshOffset;
}
#endif
