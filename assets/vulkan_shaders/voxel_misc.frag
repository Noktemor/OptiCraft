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
layout(location=12) flat in uint liquidFalls;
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
// FALLING_WATER_BEGIN
// World-anchored lanes and stepped V keep the pixel pattern connected
// across faces. Advancing time moves each bright strand DOWN the shaft.
float fallingWaterStrand(vec3 p,vec3 n,float time,float range){
    float u=abs(n.x)>.5?p.z:p.x;
    float lane=floor(u*8.0);
    float shift=fract(sin(lane*47.17+floor(dot(p.xz,abs(n.xz))+.02)*13.7)*4731.8);
    float height=floor(p.y*16.0)/16.0;
    float wave=fract(height*.46+time*1.34+shift);
    float fine=fract(height*.87+time*2.54+shift*.51);
    float body=smoothstep(.51,.73,wave)*(1.0-smoothstep(.85,.99,wave));
    float lace=smoothstep(.77,.93,fine)*.30;
    return clamp(body*(.42+.58*shift)+lace,0.0,1.0)*(1.0-smoothstep(21.0,45.0,range));
}
// FALLING_WATER_END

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
    vec3 surfaceNoise=vec3(0.0);
    const bool liquid=(kind&8u)!=0u;
    const bool water=liquid&&alphaScale<.99;
    float time=0.0;
    const float range=distance(worldPosition,projection.eyeAmbient.xyz);
    if(liquid){
        time=uintBitsToFloat(sceneCount.y);
        const bool falling=water&&liquidFalls!=0u;
        const bool topWater=water&&normal.y>.9;
        if(topWater)surfaceNoise=waterSurfaceRipple(worldPosition.xz,time,range);
        vec2 flow=topWater?surfaceNoise.xy*.90:falling?vec2(0.0,time*1.20):water?vec2(sin(time*.15)*.15,time*.35):vec2(time*.045,time*.025);
        vec2 uv=clamp(fract(liquidLocal+flow),vec2(.001),vec2(.999));
        vec2 tile=liquidRect.zw-liquidRect.xy;
        // Use the unwrapped local UV derivatives so crossing a tile edge
        // cannot force a coarse mip or leak a neighboring atlas sprite.
        c=textureGrad(atlas,liquidRect.xy+uv*tile,dFdx(liquidLocal)*tile,dFdy(liquidLocal)*tile);
        if(falling){
            float strand=fallingWaterStrand(worldPosition,normal,time,range);
            c.rgb=mix(c.rgb,profileDisplayToLinear(vec3(.56,.79,.91)),strand*.66);
        }
        shimmer=topWater?(1.0+.155*surfaceNoise.z):water?(.985+.015*sin(worldPosition.x*1.3+worldPosition.z*1.1+time*.7)):
                       (.97+.03*sin(worldPosition.x+worldPosition.z+time*.8));
    }else c=texture(atlas,texCoord);
    if(c.a<0.1)discard;
    float sky=float((packedLight>>4u)&15u)/15.0;
    float block=float(packedLight&15u)/15.0;
    vec3 sun=projection.fogEnd.yzw;
    vec3 eyeDelta=worldPosition-projection.eyeAmbient.xyz;
    float range2=dot(eyeDelta,eyeDelta);
    vec3 lighting=atmosphericLight(sky,block,projection.eyeAmbient.w,normal,sun,atmosphericDistance(range));
    vec3 local=scenePointLightingAtRange(worldPosition,normal,block,range2);
    vec3 held=dynamicLightAtRange(worldPosition,normal,projection.eyeAmbient.xyz,projection.heldLight,range);
    vec3 shade=max(min(lighting+.40*local,vec3(1.55)),held)+sceneSolarLighting(worldPosition,normal);
    if(isBlended==0u && (kind&4u)==0u)shade*=ambientOcclusion(range);
    float fogAmount=smoothstep(projection.fogColorStart.w,projection.fogEnd.x,range);
    vec3 fogTint=atmosphericFogColor(projection.fogColorStart.rgb,eyeDelta,sun,fogAmount);
    vec3 surface=c.rgb*shade*shimmer;
    if(water && normal.y>.9 && projection.fogColorStart.w>=0.0){
        surface+=waterSunGlint(eyeDelta,sun,sky,projection.eyeAmbient.w,surfaceNoise.xy);
    }
    if(projection.fogColorStart.w<0.0){color=vec4(waterOptics(surface,projection.fogColorStart.rgb,range,projection.fogEnd.x),isBlended!=0u?c.a*alphaScale:1.0);return;}
    if((kind&8u)==0u){
        surface=caveDepth(surface,eyeDelta,range,sky,block,projection.eyeAmbient.w,sun);
        float mist=lowlandDawnMist(worldPosition.y,range,sky,sun);
        if(mist>0.0){
            vec3 mistTint=atmosphericFogColor(mix(projection.fogColorStart.rgb,vec3(.76,.80,.81),.55),
                                              eyeDelta,sun,mist);
            surface=mix(surface,mistTint,mist);
        }
    }
    vec3 shaded=mix(surface,fogTint,fogAmount);
    float opacity=isBlended!=0u?c.a*alphaScale:1.0;
    // With an active opaque far water surface, distant exact top water
    // loses some bottom transmission before that visual handoff. Close
    // water, sides, lava and underwater optics keep their normal alpha.
    if(water&&isBlended!=0u&&normal.y>.9&&sceneFarWaterRange>0.0){
        float planar=max(abs(eyeDelta.x),abs(eyeDelta.z));
        float edge=max(32.0,sceneFarWaterRange);
        float handoff=smoothstep(max(24.0,edge*.35),max(32.0,edge*.95),planar);
        opacity=mix(opacity,1.0,handoff*.78);
    }
    if((kind&8u)!=0u && isBlended!=0u && alphaScale<.99 && normal.y>.9 && sky>=.8){
        float mist=waterMorningMist(worldPosition,projection.eyeAmbient.xyz,sun);
        shaded=mix(shaded,atmosphericFogColor(mix(projection.fogColorStart.rgb,vec3(.76,.80,.81),.55),eyeDelta,sun,mist),mist);
        opacity=mix(opacity,1.0,mist*.70);
    }
    if((kind&8u)==0u && sky>.84 && range>44.0 && sceneCloudiness>.31){
        float shaft=distantRain(projection.eyeAmbient.xyz,eyeDelta/range,range,sun,time,sceneCloudiness);
        shaded=mix(shaded,profileDisplayToLinear(distantRainTint()),shaft*smoothstep(.84,.99,sky)*(1.0-fogAmount));
    }
    color=vec4(shaded,opacity);
}
