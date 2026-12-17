#version 450
#extension GL_GOOGLE_include_directive : require
#define SCENE_LIGHT_SET 3
#include "dynamic_light.glsl"
#include "voxel_address.glsl"
#include "chunk_appearance.glsl"
layout(set=1,binding=0) uniform sampler2D atlas;
layout(location=0) in vec2 texCoord;
layout(location=1) in vec3 normal;
layout(location=2) flat in uint kind;
layout(location=3) flat in uint isBlended;
layout(location=4) flat in uint packedLight;
layout(constant_id=0) const int ALPHA_PASS=0;
layout(location=0) out vec4 color;
layout(location=5) in vec3 worldPosition;
layout(push_constant) uniform Projection {mat4 vp; vec4 eyeAmbient; vec4 fogColorStart; vec4 fogEnd; vec4 heldLight;} projection;

layout(location=6) in vec3 localPosition;
layout(location=7) flat in uint chunkSlot;
layout(location=8) flat in float alphaScale;
layout(location=9) in vec2 liquidLocal;
layout(location=10) flat in vec4 liquidRect;
layout(location=11) flat in vec2 appearance;
struct MiscSlot {uvec4 source; ivec4 origin; ivec4 neighborA; ivec4 neighborB; ivec4 metaA; ivec4 metaB;};
struct Material {uint faceBase;uint metaStride;uint shape;uint flags;};
layout(std430,set=0,binding=0) readonly buffer BlockWords {uint blocks[];};
layout(std430,set=0,binding=2) readonly buffer Slots {MiscSlot slots[];};
layout(std430,set=0,binding=3) readonly buffer Materials {Material materials[];};
bool occludes(uint slot,ivec3 p){
    for(int axis=0;axis<3;++axis){
        if(p[axis]>=0 && p[axis]<32)continue;
        MiscSlot c=slots[slot];
        int side=axis*2+int(p[axis]>=32);
        int base=side<4?c.neighborA[side]:c.neighborB[side-4];
        if(base<0)return false;
        slot=voxelNeighborSlot(c.origin.w,base);
        if(slot>=uint(slots.length()))return false;
        p[axis]=(p[axis]+32)%32;
    }
    uint i=uint((p.y*32+p.z)*32+p.x);
    MiscSlot cell=slots[slot];
    uint word=VOXEL_WORD(blocks,cell.source.x,i>>1u,cell.origin.w,VOXEL_UNIFORM_BLOCK);
    uint id=(word>>((i&1u)*16u))&65535u;
    return (materials[id].flags&32u)!=0u;
}
// Approximate smooth corner AO using the nearest corner's three occupancy
// samples. Operates on original voxels even inside a huge greedy rectangle.
// Fade out from 20 to 32 blocks to bound the extra fragment memory traffic.
float ambientOcclusion(float range){
    if(range>=32.0)return 1.0;
    ivec3 n=ivec3(round(normal));
    int axis=n.x!=0?0:(n.y!=0?1:2);
    int u=(axis+1)%3,v=(axis+2)%3;
    vec3 p=localPosition+vec3(n)*0.001;
    ivec3 front=ivec3(floor(p));
    vec3 f=fract(p);
    ivec3 du=ivec3(0),dv=ivec3(0);
    du[u]=f[u]<0.5?-1:1;dv[v]=f[v]<0.5?-1:1;
    bool a=occludes(chunkSlot,front+du),b=occludes(chunkSlot,front+dv);
    bool c=occludes(chunkSlot,front+du+dv);
    float dark=a&&b?3.0:float(int(a)+int(b)+int(c));
    float weight=abs(2.0*f[u]-1.0)*abs(2.0*f[v]-1.0);
    // Side occlusion remains visible along an edge, not only at the corner.
    float edges=max(a?abs(2.0*f[u]-1.0):0.0,b?abs(2.0*f[v]-1.0):0.0);
    float amount=max(dark/3.0*weight,edges*0.45);
    return 1.0-0.35*amount*(1.0-smoothstep(20.0,32.0,range));
}
// CINEMATIC_MIST_BEGIN
float mistHash(vec2 p){
    vec3 q=fract(vec3(p.xyx)*.1031);
    q+=dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}
float mistNoise(vec2 p){
    vec2 i=floor(p),f=fract(p); f=f*f*(3.0-2.0*f);
    return mix(mix(mistHash(i),mistHash(i+vec2(1,0)),f.x),
               mix(mistHash(i+vec2(0,1)),mistHash(i+vec2(1,1)),f.x),f.y);
}
float waterMorningMist(vec3 p,vec3 eye,vec3 sun){
    if(sun.x<=0.0 || eye.y<p.y || sun.y<=-.12 || sun.y>=.40)return 0.0;
    float morning=smoothstep(-.12,.03,sun.y)*(1.0-smoothstep(.12,.40,sun.y));
    vec2 delta=p.xz-eye.xz;
    float range=length(delta);
    if(range<=8.0)return 0.0;
    float grazing=1.0-smoothstep(.06,.65,(eye.y-p.y)/max(range,1.0));
    float density=mix(.60,1.0,mistNoise(p.xz*.035));
    float distanceFade=smoothstep(8.0,100.0,range);
    return clamp(morning*distanceFade*mix(.25,.91,grazing)*density,0.0,1.0);
}
// CINEMATIC_MIST_END

void main(){
    // Draw-list partition selects the class before graphics. Keep a safety
    // guard and support diagnostic legacy mode. Alpha does not write depth.
    if ((isBlended != 0u) != (ALPHA_PASS != 0)) discard;
    if(appearance.x<1.0 && (appearance.x<=0.0 || appearance.y>appearance.x))discard;
    if(projection.heldLight.w<0.0){
        float mist=waterMorningMist(worldPosition,projection.eyeAmbient.xyz,projection.fogEnd.yzw);
        if(mist<=.001 || (packedLight>>4u)<12u)discard;
        vec3 mistColor=atmosphericFogColor(mix(projection.fogColorStart.rgb,vec3(.76,.80,.81),.55),worldPosition-projection.eyeAmbient.xyz,projection.fogEnd.yzw,mist);
        color=vec4(mistColor,mist*.56);
        return;
    }
    vec4 c;
    float shimmer=1.0;
    const bool liquid=(kind&8u)!=0u;
    const bool water=liquid&&alphaScale<.99;
    float time=0.0;
    if(liquid){
        time=uintBitsToFloat(sceneCount.y);
        vec2 flow=water?vec2(sin(time*.15)*.15,time*.35):vec2(time*.045,time*.025);
        vec2 uv=clamp(fract(liquidLocal+flow),vec2(.001),vec2(.999));
        vec2 tile=liquidRect.zw-liquidRect.xy;
        // Use the unwrapped local UV derivatives so crossing a tile edge
        // cannot force a coarse mip or leak a neighboring atlas sprite.
        c=textureGrad(atlas,liquidRect.xy+uv*tile,dFdx(liquidLocal)*tile,dFdy(liquidLocal)*tile);
        shimmer=water?(.985+.015*sin(worldPosition.x*1.3+worldPosition.z*1.1+time*.7)):
                       (.97+.03*sin(worldPosition.x+worldPosition.z+time*.8));
    }else c=texture(atlas,texCoord);
    if(c.a<0.1)discard;
    float sky=float((packedLight>>4u)&15u)/15.0;
    float block=float(packedLight&15u)/15.0;
    vec3 sun=projection.fogEnd.yzw;
    vec3 eyeDelta=worldPosition-projection.eyeAmbient.xyz;
    float range2=dot(eyeDelta,eyeDelta),range=sqrt(range2);
    vec3 lighting=atmosphericLight(sky,block,projection.eyeAmbient.w,normal,sun,atmosphericDistance(range));
    vec3 local=scenePointLightingAtRange(worldPosition,normal,block,range2);
    vec3 held=dynamicLightAtRange(worldPosition,normal,projection.eyeAmbient.xyz,projection.heldLight,range);
    vec3 shade=max(min(lighting+.40*local,vec3(1.55)),held)+sceneSolarLighting(worldPosition,normal);
    if(isBlended==0u && (kind&4u)==0u)shade*=ambientOcclusion(range);
    float fogAmount=smoothstep(projection.fogColorStart.w,projection.fogEnd.x,range);
    vec3 fogTint=atmosphericFogColor(projection.fogColorStart.rgb,eyeDelta,sun,fogAmount);
    vec3 surface=c.rgb*shade*shimmer;
    // New effect after GL animation parity: local sun glints on the upper
    // surface only. The perturbation affects light, not the physical mesh.
    if(water&&normal.y>.9&&sky>.35&&sun.y>.02&&range2<4096.0&&eyeDelta.y<0.0){
        vec3 view=-eyeDelta/max(range,.001);
        vec2 phase=vec2(dot(worldPosition.xz,vec2(.93,.58)),dot(worldPosition.xz,vec2(-.48,1.15)))+
                   vec2(time*.94,-time*.68);
        vec2 waves=sin(phase)*.105;
        vec3 surfaceNormal=normalize(vec3(waves.x,1.0,waves.y));
        vec3 halfway=normalize(view+sun);
        float h=max(dot(surfaceNormal,halfway),0.0);
        // Four squarings approximate the broad lobe without per-pixel pow.
        h*=h;h*=h;h*=h;h*=h;
        float edge=1.0-clamp(view.y,0.0,1.0);
        float fade=(1.0-smoothstep(1156.0,4096.0,range2))*smoothstep(.02,.23,sun.y);
        float gleam=h*fade*sky*(.13+.08*edge);
        surface+=mix(vec3(1.0,.62,.32),vec3(.79,.91,1.0),smoothstep(.05,.48,sun.y))*gleam;
    }
    vec3 shaded=mix(surface,fogTint,fogAmount);
    float opacity=isBlended!=0u?c.a*alphaScale:1.0;
    if((kind&8u)!=0u && isBlended!=0u && alphaScale<.99 && normal.y>.9 && sky>=.8){
        float mist=waterMorningMist(worldPosition,projection.eyeAmbient.xyz,sun);
        shaded=mix(shaded,atmosphericFogColor(mix(projection.fogColorStart.rgb,vec3(.76,.80,.81),.55),eyeDelta,sun,mist),mist);
        opacity=mix(opacity,1.0,mist*.70);
    }
    color=vec4(shaded,opacity);
}
