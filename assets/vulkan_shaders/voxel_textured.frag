#version 450
#extension GL_GOOGLE_include_directive : require
#define SCENE_LIGHT_SET 2
#include "dynamic_light.glsl"
#include "voxel_address.glsl"
#include "chunk_appearance.glsl"
layout(early_fragment_tests) in;
layout(set=1,binding=0) uniform sampler2D atlas;
layout(set=SCENE_LIGHT_SET,binding=1) uniform sampler2D cloudMask;

// CLOUD_LOWER_FIELD_BEGIN
// Same world scale, direction and speed for the sky and terrain.
vec2 lowCloudUv(vec2 worldXZ,vec2 horizontalSlope,float time){
    return horizontalSlope*.087+worldXZ/3200.0+vec2(time*.00092,time*.00027)+vec2(.36,.51);
}
float lowCloudBody(float density,float cloudiness){
    float threshold=mix(.66,.25,cloudiness);
    return smoothstep(threshold,threshold+.20,density);
}
// CLOUD_LOWER_FIELD_END

// CLOUD_SHADOW_BEGIN
float cloudSolarOcclusion(sampler2D mask,vec2 worldXZ,vec3 sun,vec3 normal,float sky,
                         float time,float cloudiness){
    if(cloudiness<=0.0 || sun.y<=.13 || sky<=.85)return 0.0;
    float facing=max(dot(normal,sun),0.0);
    if(facing<=0.0)return 0.0;
    // The lower sky deck uses a fixed angular projection; applying the same
    // slope from each world XZ column keeps the footprint independent of the camera.
    float density=textureLod(mask,lowCloudUv(worldXZ,sun.xz/sun.y,time),0.0).a;
    float body=lowCloudBody(density,cloudiness);
    // Rain already dims the sky; leave broad shade for broken cloud cover.
    float contrast=.47*mix(.70,1.0,smoothstep(.08,.45,cloudiness))
                       *(1.0-.8*smoothstep(.50,.95,cloudiness));
    return contrast*body*smoothstep(.13,.43,sun.y)*smoothstep(.85,1.0,sky)*sqrt(facing);
}
// CLOUD_SHADOW_END

layout(location=0) in vec2 vTileUv;
layout(location=2) in vec4 vAtlasRect;
layout(location=3) flat in uint vPackedLight;
layout(location=1) in vec3 vNormal;
layout(location=0) out vec4 outColor;
layout(location=4) in vec3 worldPosition;
layout(location=5) in vec3 localPosition;
layout(location=6) flat in uint chunkSlot;
layout(location=7) flat in uint surfaceLod;
struct ChunkSlot {uvec4 source; ivec4 origin; ivec4 xa; ivec4 zb;};
struct Material {uint faceBase; uint metaStride; uint shape; uint flags;};
struct FaceUv {vec4 uv;uvec4 options;};
layout(std430,set=0,binding=0) readonly buffer ChunkSlots {ChunkSlot slots[];};
layout(std430,set=0,binding=2) readonly buffer MaterialTable {Material materials[];};
layout(std430,set=0,binding=6) readonly buffer Voxels {uint blocks[];};
layout(std430,set=0,binding=3) readonly buffer FaceTable {FaceUv faceUvs[];};
layout(std430,set=0,binding=4) readonly buffer MetaBytes {uint metadata[];};
layout(std430,set=0,binding=5) readonly buffer LightBytes {uint lightWords[];};
uint voxelIndex(ivec3 p){return uint((p.y*32+p.z)*32+p.x);}
uint lightAt(uint slot,ivec3 p){
    uint i=voxelIndex(p);ChunkSlot c=slots[slot];
    uint base=voxelIndirect(c.origin.w)?uint(c.zb.w):slot*8192u;
    return (VOXEL_WORD(lightWords,base,i>>2u,c.origin.w,VOXEL_UNIFORM_LIGHT)>>((i&3u)*8u))&255u;
}
void lodSurface(out vec2 tile,out vec4 rect,out uint packedLight){
    // Geometry is still at original voxel boundaries, so even mixed material
    // planes reconstruct the exact visible voxel's texture and illumination.
    ivec3 n=ivec3(round(vNormal));
    ivec3 p=clamp(ivec3(floor(localPosition-vec3(n)*0.001)),ivec3(0),ivec3(31));
    uint i=voxelIndex(p),slot=chunkSlot;
    ChunkSlot chunk=slots[slot];
    uint id=(VOXEL_WORD(blocks,chunk.source.x,i>>1u,chunk.origin.w,VOXEL_UNIFORM_BLOCK)>>((i&1u)*16u))&65535u;
    uint metaBase=voxelIndirect(chunk.origin.w)?uint(chunk.zb.z):slot*8192u;
    uint meta=(VOXEL_WORD(metadata,metaBase,i>>2u,chunk.origin.w,VOXEL_UNIFORM_META)>>((i&3u)*8u))&255u;
    uint face=n.x!=0?uint(n.x>0):n.y!=0?2u+uint(n.y>0):4u+uint(n.z>0);
    const uint toBlockFace[6]=uint[6](1u,0u,3u,2u,5u,4u);
    // Source revisions can advance before a replacement mesh is published.
    // In that interval use the old representative face rather than indexing
    // the UV table of an air/non-cube material.
    Material mat=materials[id];
    if((mat.flags&1u)==0u){tile=vTileUv;rect=vAtlasRect;packedLight=vPackedLight;return;}
    FaceUv uv=faceUvs[mat.faceBase+meta*mat.metaStride+toBlockFace[face]];
    if(face==0u)tile=localPosition.zy;
    else if(face==1u)tile=vec2(1.0-localPosition.z,localPosition.y);
    else if(face==2u)tile=localPosition.xz;
    else if(face==3u)tile=localPosition.zx;
    else if(face==4u)tile=vec2(1.0-localPosition.x,localPosition.y);
    else tile=localPosition.xy;
    if(uv.options.x!=0u)tile=vec2(tile.y,1.0-tile.x);
    rect=uv.uv;rect.y=1.0-rect.y;rect.w=1.0-rect.w;
    ivec3 q=p+n;
    if(any(lessThan(q,ivec3(0)))||any(greaterThanEqual(q,ivec3(32)))){
        int base=face<4u?chunk.xa[face]:chunk.zb[face-4u];
        if(base<0)q=p;
        else{slot=voxelNeighborSlot(chunk.origin.w,base);q=(q+32)%32;}
    }
    packedLight=lightAt(slot,q);
}
// xy = light, z = sample weight, w = opaque. Missing cells contribute neither.
vec4 lightTap(ChunkSlot cell,uint i){
    uint word=VOXEL_WORD(blocks,cell.source.x,i>>1u,cell.origin.w,VOXEL_UNIFORM_BLOCK);
    uint id=(word>>((i&1u)*16u))&65535u;
    if((materials[id].flags&32u)!=0u)return vec4(0,0,0,1);
    uint l=(VOXEL_WORD(lightWords,cell.zb.w,i>>2u,cell.origin.w,VOXEL_UNIFORM_LIGHT)>>((i&3u)*8u))&255u;
    return vec4(float(l>>4u),float(l&15u),1,0);
}
vec4 lightTapAt(ChunkSlot c,ivec3 p){
    uint slot=chunkSlot;
    if(any(greaterThanEqual(uvec3(p),uvec3(32)))){
        // Resolve crossed faces in XYZ order, including diagonal neighbours.
        for(int axis=0;axis<3;++axis){
            if(uint(p[axis])<32u)continue;
            int side=axis*2+int(p[axis]>=32);
            int base=side<4?c.xa[side]:c.zb[side-4];
            if(base<0)return vec4(0);
            slot=voxelNeighborSlot(c.origin.w,base);
            if(slot>=uint(slots.length()))return vec4(0);
            c=slots[slot];
        }
        p&=31;
    }
    if(!voxelIndirect(c.origin.w))c.zb.w=int(slot*8192u);
    return lightTap(c,voxelIndex(p));
}
vec3 cornerLight(vec4 center,vec4 a,vec4 b,vec4 diagonal,vec2 fallback){
    bool blocked=a.w*b.w>0.0;
    vec3 sum=center.xyz+a.xyz+b.xyz+(blocked?vec3(0):diagonal.xyz);
    float coverage=blocked?3.0:a.w+b.w+diagonal.w;
    return vec3(sum.z>0.0?sum.xy/sum.z:fallback,1.0-(.70/3.0)*coverage);
}
void smoothFaceLight(float range,inout vec2 light,out float ao){
    ivec3 n=ivec3(round(vNormal));
    ivec3 u=abs(n.zxy),v=abs(n.yzx);
    ivec3 cell=clamp(ivec3(floor(localPosition-vec3(n)*.001)),ivec3(0),ivec3(31));
    vec3 offset=localPosition-vec3(cell);
    vec2 f=clamp(vec2(dot(offset,vec3(u)),dot(offset,vec3(v))),0.0,1.0);
    ivec3 front=cell+n;
    // Orient the first quadrant toward the closest corner, so the far
    // filter and the transition reuse exactly the same four taps.
    if(f.x<.5)u=-u;
    if(f.y<.5)v=-v;
    vec2 t=abs(f-.5);
    ChunkSlot page=slots[chunkSlot];
    vec4 c=lightTapAt(page,front);
    vec4 a=lightTapAt(page,front+u);
    vec4 b=lightTapAt(page,front+v);
    vec4 d=lightTapAt(page,front+u+v);
    vec2 fallback=light*15.0;
    vec3 result=vec3(0);
    if(range<32.0){
        vec4 x=lightTapAt(page,front-u);
        vec4 y=lightTapAt(page,front-v);
        vec3 pp=cornerLight(c,a,b,d,fallback);
        vec3 np=cornerLight(c,x,b,lightTapAt(page,front-u+v),fallback);
        vec3 pn=cornerLight(c,a,y,lightTapAt(page,front+u-v),fallback);
        vec3 nn=cornerLight(c,x,y,lightTapAt(page,front-u-v),fallback);
        result=mix(mix(nn,pn,.5+t.x),mix(np,pp,.5+t.x),.5+t.y);
    }
    if(range>20.0){
        vec4 weights=vec4(1.0-t.x,t.x,1.0-t.x,t.x)*vec4(1.0-t.y,1.0-t.y,t.y,t.y);
        vec4 coarse=c*weights.x+a*weights.y+b*weights.z+d*weights.w;
        if(a.w*b.w>0.0)coarse.xyz-=d.xyz*weights.w;
        vec2 filtered=c.z>0.0?coarse.xy/coarse.z:fallback;
        float visibility=1.0-.70*coarse.w*(1.0-atmosphericDistance(range)*.20);
        result=mix(result,vec3(filtered,visibility),smoothstep(20.0,32.0,range));
    }
    light=result.xy/15.0;ao=result.z;
}
layout(push_constant) uniform View {mat4 vp; vec4 eyeAmbient; vec4 fogColorStart; vec4 fogEnd; vec4 heldLight;} camera;

// WET_SURFACE_BEGIN
// A frame-proven precipitation hit, not a skylight guess. Match both the
// exact X/Z cell and the height of the exposed top; lower roofs stay dry.
vec2 wetSurface(vec3 p,vec3 normal,vec3 eye,vec3 sun){
    if(wetParams.z<=0 || normal.y<.99)return vec2(1.0,0.0);
    ivec2 cell=ivec2(floor(p.xz))-wetParams.xy;
    if(any(lessThan(cell,ivec2(0)))||any(greaterThanEqual(cell,ivec2(16))))
        return vec2(1.0,0.0);
    int index=cell.x+16*cell.y;
    int encoded=wetTops[index/4][index&3];
    if(encoded<=0 || abs(float((encoded>>8)-2048)-p.y)>.025)return vec2(1.0,0.0);
    vec2 horizontal=abs(p.xz-eye.xz);
    float edge=1.0-smoothstep(4.4,7.35,max(horizontal.x,horizontal.y));
    float w=float(wetParams.z)*(1.0/1024.0)*float(encoded&255)*(1.0/255.0)*edge;
    if(w<=0.0)return vec2(1.0,0.0);
    vec3 delta=eye-p;
    vec3 view=delta*inversesqrt(max(dot(delta,delta),1e-6));
    vec3 lightDirection=normalize(vec3(sun.x,max(sun.y,.20),sun.z));
    vec3 h=lightDirection+view;
    float facing=max(0.0,h.y*inversesqrt(max(dot(h,h),1e-6)));
    // Broad sky sheen, not an environment reflection.
    float sheen=.16*w*smoothstep(.54,.97,facing)*smoothstep(-.08,.25,sun.y);
    return vec2(1.0-.28*w,sheen);
}
// WET_SURFACE_END

vec3 shaftOnOpaque(vec3 shaded,vec3 delta,float range,float sky){
    if(sky<=.84 || range<=44.0 || sceneCloudiness<=.31)return shaded;
    float shaft=distantRain(camera.eyeAmbient.xyz,delta/range,range,camera.fogEnd.yzw,
                            uintBitsToFloat(sceneCount.y),sceneCloudiness);
    return mix(shaded,profileDisplayToLinear(distantRainTint()),shaft*smoothstep(.84,.99,sky));
}
layout(location=8) flat in float appearance;
void main(){
    if(appearance<1.0 && (appearance<=0.0 ||
       chunkAppearanceHash(floor(worldPosition-vNormal*.001))>appearance))discard;
    // Explicit gradients avoid the implicit-derivative discontinuity at tile
    // repeats; mipmaps were built independently per atlas tile.
    vec3 eyeDelta=worldPosition-camera.eyeAmbient.xyz;
    float range2=dot(eyeDelta,eyeDelta),range=sqrt(range2),ao;
    vec2 tile=vTileUv;vec4 rect=vAtlasRect;uint packedLight=vPackedLight;
    if(surfaceLod!=0u)lodSurface(tile,rect,packedLight);
    vec2 scale=rect.zw-rect.xy;
    vec2 tiled=fract(tile);
    float coarseTexel=range>=320.0?4.0:(range>=128.0?2.0:1.0);
    vec2 texelHalf=(0.5*coarseTexel)/vec2(textureSize(atlas,0));
    vec2 uv=clamp(rect.xy+tiled*scale,
                  min(rect.xy,rect.zw)+texelHalf,
                  max(rect.xy,rect.zw)-texelHalf);
    // Compute derivatives before divergent return; fully fogged fragments
    // need neither the atlas sample nor any lighting/AO computation.
    vec2 dx=dFdx(tile)*scale,dy=dFdy(tile)*scale;
    if(range>=camera.fogEnd.x){outColor=vec4(camera.fogColorStart.w<0.0?camera.fogColorStart.rgb:atmosphericFogColor(camera.fogColorStart.rgb,eyeDelta,camera.fogEnd.yzw,1.0),1.0);return;}
    // The atlas already contains tile-isolated mipmaps. Increase the sampling
    // footprint only at distance to suppress subpixel texture noise without
    // interpolating neighbouring block tiles or changing the near pixel art.
    float mipScale=coarseTexel;
    vec4 texel=textureGrad(atlas,uv,dx*mipScale,dy*mipScale);
    vec2 light=vec2(float((packedLight>>4u)&15u),float(packedLight&15u))/15.0;
    if(range>=96.0){
        // At this distance per-pixel neighbour BFS light sampling is more
        // expensive than the visual contribution of fine ambient occlusion.
        // Keep the real front-cell sunlight/blocklight (not a guessed daylight).
        ao=1.0;
    }else smoothFaceLight(range,light,ao);
    float cloudShade=cloudSolarOcclusion(cloudMask,worldPosition.xz,camera.fogEnd.yzw,vNormal,light.x,
                                         uintBitsToFloat(sceneCount.y),sceneCloudiness);
    vec3 lighting=atmosphericLight(light.x,light.y,camera.eyeAmbient.w,vNormal,camera.fogEnd.yzw,atmosphericDistance(range),cloudShade);
    vec3 directLighting=scenePointLightingAtRange(worldPosition,vNormal,light.y,range2);
    vec3 held=dynamicLightAtRange(worldPosition,vNormal,camera.eyeAmbient.xyz,camera.heldLight,range);
    vec3 shade=(max(min(lighting+.40*directLighting,vec3(1.55)),held)+
                sceneSolarLighting(worldPosition,vNormal))*ao;
    if(camera.fogColorStart.w<0.0){outColor=vec4(waterOptics(texel.rgb*shade,camera.fogColorStart.rgb,range,camera.fogEnd.x),1.0);return;}
    float fogAmount=smoothstep(camera.fogColorStart.w,camera.fogEnd.x,range);
    vec3 fogTint=atmosphericFogColor(camera.fogColorStart.rgb,eyeDelta,camera.fogEnd.yzw,fogAmount);
    vec3 surface=caveDepth(texel.rgb*shade,eyeDelta,range,light.x,light.y,camera.eyeAmbient.w,camera.fogEnd.yzw);
    vec2 wet=wetSurface(worldPosition,vNormal,camera.eyeAmbient.xyz,camera.fogEnd.yzw);
    surface=mix(surface*(wet.x*wet.x),profileDisplayToLinear(vec3(.57,.65,.72)),wet.y);
    float mist=lowlandDawnMist(worldPosition.y,range,light.x,camera.fogEnd.yzw);
    if(mist>0.0){
        vec3 mistTint=atmosphericFogColor(mix(camera.fogColorStart.rgb,vec3(.76,.80,.81),.55),
                                          eyeDelta,camera.fogEnd.yzw,mist);
        surface=mix(surface,mistTint,mist);
    }
    surface=shaftOnOpaque(surface,eyeDelta,range,light.x);
    vec3 shaded=mix(surface,fogTint,fogAmount);
    outColor=vec4(shaded,1.0);
}
