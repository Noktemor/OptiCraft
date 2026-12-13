#version 450
#extension GL_GOOGLE_include_directive : require
#define SCENE_LIGHT_SET 2
#include "dynamic_light.glsl"
#include "voxel_address.glsl"
#include "chunk_appearance.glsl"
layout(early_fragment_tests) in;
layout(set=1,binding=0) uniform sampler2D atlas;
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
// Sample a real cell from the current light grid. Missing pages and opaque
// cells are excluded from the corner average, not interpreted as black air.
// Return state: 0=missing, 1=light-bearing, 2=opaque.
uint sampleLight(uint slot,ivec3 p,out vec2 light){
    light=vec2(0);
    for(int axis=0;axis<3;++axis){
        if(p[axis]>=0 && p[axis]<32)continue;
        ChunkSlot c=slots[slot];
        int side=axis*2+int(p[axis]>=32);
        int base=side<4?c.xa[side]:c.zb[side-4];
        if(base<0)return 0u;
        slot=voxelNeighborSlot(c.origin.w,base);
        if(slot>=uint(slots.length()))return 0u;
        p[axis]=(p[axis]+32)%32;
    }
    uint i=voxelIndex(p);
    ChunkSlot cell=slots[slot];
    uint word=VOXEL_WORD(blocks,cell.source.x,i>>1u,cell.origin.w,VOXEL_UNIFORM_BLOCK);
    uint id=(word>>((i&1u)*16u))&65535u;
    if((materials[id].flags&32u)!=0u)return 2u;
    uint l=lightAt(slot,p);
    light=vec2(float(l>>4u),float(l&15u))/15.0;
    return 1u;
}
// Four-cell bilinear far filter. Missing/opaque cells never supply light.
void softFour(vec2 f,vec2 samples[4],uint states[4],vec2 fallback,out vec2 light,out float ao){
    vec2 t=abs(f-0.5);
    vec4 w=vec4((1.0-t.x)*(1.0-t.y),t.x*(1.0-t.y),(1.0-t.x)*t.y,t.x*t.y);
    bool a=states[1]==2u,b=states[2]==2u,c=states[3]==2u;
    vec2 sum=vec2(0);float total=0.0;
    for(int k=0;k<4;++k){
        if(states[k]!=1u || (k==3 && a && b))continue;
        sum+=samples[k]*w[k];total+=w[k];
    }
    light=states[0]==1u && total>0.0?sum/total:fallback;
    // A weighted visibility field stays continuous across voxel edges.
    // Max(edge, corner) produced a different value on either side of a seam.
    float coverage=dot(w,vec4(states[0]==2u?1.0:0.0,a?1.0:0.0,b?1.0:0.0,c?1.0:0.0));
    ao=1.0-.70*coverage;
}
void smoothFaceLight(float range,inout vec2 light,out float ao){
    ivec3 n=ivec3(round(vNormal));
    int axis=n.x!=0?0:(n.y!=0?1:2);
    int u=(axis+1)%3,v=(axis+2)%3;
    ivec3 cell=clamp(ivec3(floor(localPosition-vec3(n)*.001)),ivec3(0),ivec3(31));
    vec2 f=clamp(vec2(localPosition[u]-float(cell[u]),localPosition[v]-float(cell[v])),0.0,1.0);
    ivec3 front=cell+n,du=ivec3(0),dv=ivec3(0);
    du[u]=f.x<.5?-1:1;dv[v]=f.y<.5?-1:1;
    vec2 four[4];uint fourStates[4];vec2 coarse;float coarseAO;
    if(range>=32.0){
        // If the entire four-sample stencil lies in a uniform, non-opaque page,
        // all four lights are identical and no AO exists. Uniform storage already
        // encodes the value in the slot: no block/light buffer reads required.
        ivec3 lo=min(front,min(front+du,min(front+dv,front+du+dv)));
        ivec3 hi=max(front,max(front+du,max(front+dv,front+du+dv)));
        if(lo[u]>=0 && hi[u]<32 && lo[v]>=0 && hi[v]<32){
            uint slot=chunkSlot;ChunkSlot page=slots[slot];
            if(front[axis]<0 || front[axis]>=32){
                int side=axis*2+int(front[axis]>=32);
                int link=side<4?page.xa[side]:page.zb[side-4];
                slot=link<0?uint(slots.length()):voxelNeighborSlot(page.origin.w,link);
                if(slot<uint(slots.length()))page=slots[slot];
            }
            uint flags=uint(page.origin.w);
            if(slot<uint(slots.length()) && (flags&(VOXEL_UNIFORM_BLOCK|VOXEL_UNIFORM_LIGHT))==(VOXEL_UNIFORM_BLOCK|VOXEL_UNIFORM_LIGHT)){
                uint id=page.source.x&65535u;
                if((materials[id].flags&32u)==0u){
                    uint value=uint(page.zb.w)&255u;
                    light=vec2(float(value>>4u),float(value&15u))/15.0;ao=1.0;return;
                }
            }
        }
        fourStates[0]=sampleLight(chunkSlot,front,four[0]);
        fourStates[1]=sampleLight(chunkSlot,front+du,four[1]);
        fourStates[2]=sampleLight(chunkSlot,front+dv,four[2]);
        fourStates[3]=sampleLight(chunkSlot,front+du+dv,four[3]);
        softFour(f,four,fourStates,light,coarse,coarseAO);
        light=coarse;ao=mix(coarseAO,1.0,atmosphericDistance(range)*.20);return;
    }
    vec2 samples[9];uint states[9];
    for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){
        ivec3 q=front;q[u]+=x;q[v]+=y;int k=(y+1)*3+x+1;
        states[k]=sampleLight(chunkSlot,q,samples[k]);
    }
    vec2 corners[4];float cornerAO[4];
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        int a=4+(x==0?-1:1),b=4+(y==0?-3:3),c=a+b-4;
        int indices[4]=int[4](4,a,b,c);vec2 sum=vec2(0);float count=0.0;
        bool sa=states[a]==2u,sb=states[b]==2u,sc=states[c]==2u;
        for(int j=0;j<4;++j){int k=indices[j];if(states[k]==1u && !(j==3 && sa && sb)){sum+=samples[k];count+=1.0;}}
        int k=y*2+x;corners[k]=count>0.0?sum/count:light;
        float level=sa&&sb?0.0:3.0-float(int(sa)+int(sb)+int(sc));
        cornerAO[k]=mix(.30,1.0,level/3.0);
    }
    vec2 fine=mix(mix(corners[0],corners[1],f.x),mix(corners[2],corners[3],f.x),f.y);
    float fineAO=mix(mix(cornerAO[0],cornerAO[1],f.x),mix(cornerAO[2],cornerAO[3],f.x),f.y);
    if(range<=20.0){light=fine;ao=fineAO;return;}
    int a=4+du[u],b=4+3*dv[v];int ids[4]=int[4](4,a,b,a+b-4);
    for(int k=0;k<4;++k){four[k]=samples[ids[k]];fourStates[k]=states[ids[k]];}
    softFour(f,four,fourStates,light,coarse,coarseAO);
    float fade=smoothstep(20.0,32.0,range);
    light=mix(fine,coarse,fade);ao=mix(fineAO,mix(coarseAO,1.0,atmosphericDistance(range)*.20),fade);
}
layout(push_constant) uniform View {mat4 vp; vec4 eyeAmbient; vec4 fogColorStart; vec4 fogEnd; vec4 heldLight;} camera;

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
    if(range>=camera.fogEnd.x){outColor=vec4(atmosphericFogColor(camera.fogColorStart.rgb,eyeDelta,camera.fogEnd.yzw,1.0),1.0);return;}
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
    vec3 lighting=atmosphericLight(light.x,light.y,camera.eyeAmbient.w,vNormal,camera.fogEnd.yzw,atmosphericDistance(range));
    vec3 directLighting=scenePointLightingAtRange(worldPosition,vNormal,light.y,range2);
    vec3 held=dynamicLightAtRange(worldPosition,vNormal,camera.eyeAmbient.xyz,camera.heldLight,range);
    vec3 shade=max(min(lighting+.40*directLighting,vec3(1.55)),held)*ao;
    float fogAmount=smoothstep(camera.fogColorStart.w,camera.fogEnd.x,range);
    vec3 fogTint=atmosphericFogColor(camera.fogColorStart.rgb,eyeDelta,camera.fogEnd.yzw,fogAmount);
    vec3 shaded=mix(texel.rgb*shade,fogTint,fogAmount);
    outColor=vec4(shaded,1.0);
}
