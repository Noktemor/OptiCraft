// Shared response for moving models and item geometry, using the stored
// independent 4-bit sky and block channels. Day/night only scales sky.
vec2 objectLightChannels(float packedValue){
    float n=clamp(floor(packedValue+.5),0.0,255.0);
    return vec2(floor(n/16.0),mod(n,16.0))/15.0;
}
float objectLightResponse(float x){return x/(4.0-3.0*x);}
#include "local_light_chroma.glsl"
vec3 objectLightmap(vec2 level,float ambient,vec3 normal){
    float nightVision=ambient>=4.0?.72:(ambient>=2.0?.48:0.0);
    float skyIntensity=clamp(dimensionSkyAmbient(ambient)-(ambient>=4.0?4.0:(ambient>=2.0?2.0:0.0)),0.0,1.0);
    float sky=objectLightResponse(level.x)*skyIntensity;
    float block=objectLightResponse(level.y);
    vec3 rgb=vec3(.03)+sky*vec3(.94,.97,1.0)+block*localLightChroma(level.x,level.y)+dimensionBounce(ambient,sky,block);
    // Smooth normal-dependent shading for skeletal geometry; the light
    // sampled at the entity still comes from the physical voxel field.
    float face=.58+.42*max(normal.y,0.0)-.18*max(-normal.y,0.0);
    return max(clamp(rgb,0.0,1.0)*face,vec3(nightVision*(.78+.22*max(normal.y,0.0))));
}
vec3 objectHeldLight(vec3 p,vec3 normal,vec3 viewer,vec4 lamp){
    if(lamp.w<=0.0)return vec3(0.0);
    vec3 delta=viewer-p;float d=length(delta);
    if(d>=lamp.w)return vec3(0.0);
    float falloff=pow(max(0.0,1.0-d/lamp.w),1.15);
    float diffuse=.40+.60*max(dot(normal,delta/max(d,.001)),0.0);
    return lamp.rgb*falloff*diffuse*min(lamp.w/13.0,1.0);
}
