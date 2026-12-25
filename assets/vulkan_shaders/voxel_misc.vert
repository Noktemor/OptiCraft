#version 450
#extension GL_GOOGLE_include_directive : require
#include "voxel_address.glsl"
#include "chunk_appearance.glsl"
// One 32-byte GPU-produced record -> two triangles. Used for every non-opaque-
// cube placed block including ALL game Block_Shape variants, plants and fluids.
struct MiscSlot {uvec4 source; ivec4 origin; ivec4 neighborA; ivec4 neighborB;
                 ivec4 metaA; ivec4 metaB;};
struct Material {uint faceBase; uint metaStride; uint shape; uint flags;};
struct FaceUv {vec4 uv; uvec4 options;};
layout(std430,set=0,binding=2) readonly buffer Slots {MiscSlot slots[];};
layout(std430,set=0,binding=3) readonly buffer Materials {Material materials[];};
layout(std430,set=0,binding=7) readonly buffer Geometry {uvec4 quads[];};
layout(std430,set=0,binding=9) readonly buffer UvTable {FaceUv faces[];};
layout(std430,set=0,binding=10) readonly buffer LightWords {uint lights[];};
layout(std430,set=2,binding=0) readonly buffer AlphaOrder {uint alphaOrder[];};
// Prefix of the frame's shared scene-light packet: clock and flora radius.
layout(std430,set=3,binding=0) readonly buffer SceneClock {uvec4 sceneHeader;};
layout(push_constant) uniform Projection {mat4 vp; vec4 eyeAmbient; vec4 fogColorStart; vec4 fogEnd; vec4 heldLight;} projection;
layout(location=0) out vec2 texCoord;
layout(location=1) out vec3 normal;
layout(location=2) flat out uint kind;
layout(location=3) flat out uint isBlended;
layout(location=4) flat out uint packedLight;
const vec2 CORNERS[6] = vec2[6](vec2(0,0),vec2(1,0),vec2(1,1),
                                          vec2(0,0),vec2(1,1),vec2(0,1));
float coord(uint bits,uint axis){return float((bits>>(7u*axis))&127u)/64.0;}
layout(location=5) out vec3 worldPosition;
layout(location=6) out vec3 localPosition;
layout(location=7) flat out uint chunkSlot;
layout(location=8) flat out float alphaScale;
layout(location=9) out vec2 liquidLocal;
layout(location=10) flat out vec4 liquidRect;
layout(location=11) flat out vec2 appearance; // progress and stable voxel hash
layout(location=12) flat out uint liquidFalls;
layout(constant_id=0) const int ALPHA_PASS=0;
// MEADOW_GUST_BEGIN
// One world-cell anchor for both crossed plant cards. Bend only their tips;
// roots, texture UVs and the light-sampling position stay fixed.
vec2 meadowGust(vec3 plantBase,vec3 eye,float seconds){
    vec3 d=plantBase+vec3(.5)-eye;
    float distance2=dot(d,d);
    if(distance2>=5184.0)return vec2(0.0);
    const vec2 wind=vec2(.94,.342);
    const vec2 side=vec2(-.342,.94);
    vec2 anchor=plantBase.xz;
    // A slow crosswind bows the front and changes its timing along the slope.
    float eddy=sin(dot(anchor,side)*.10+seconds*.37);
    float front=sin(dot(anchor,wind)*.105-seconds*.91+.76*eddy);
    float swell=smoothstep(.22,.91,front);
    float plant=.80+.30*fract(dot(anchor,vec2(.75488,.56984)));
    float fade=1.0-smoothstep(2304.0,5184.0,distance2);
    return fade*plant*(wind*(.025+.32*swell)
                         +side*eddy*(.018+.024*swell));
}
// MEADOW_GUST_END

void main(){
    // Draw-list partition ABI: firstVertex=0 for direct depth/alpha,
    // firstVertex=6 for indexed depth; Vulkan gl_VertexIndex includes it.
    uint vertex=uint(gl_VertexIndex);
    bool indexedDepth=vertex>=6u;
    uint quadIndex=(ALPHA_PASS!=0 || indexedDepth)?alphaOrder[gl_InstanceIndex]:uint(gl_InstanceIndex);
    uvec4 a=quads[quadIndex*2u];
    Material mat=materials[a.y];
    alphaScale=(mat.flags&256u)!=0u?0.78:1.0;
    isBlended = ((mat.flags & 128u) != 0u) ? 1u : 0u;
    // Safety guard; normally the partition excludes the other class entirely.
    // Also supports the diagnostic legacy unpartitioned depth list.
    uint face=a.w&15u;
    const bool potted=(a.w&0x04000000u)!=0u;
    bool distantFlora=false;
    if(face>=6u && !potted && sceneHeader.z!=0u){
        // Same horizontal square of chunk rings as OpenGL, including floors
        // at negative coordinates. Never apply the slider to cube foliage.
        vec2 cameraChunk=floor(projection.eyeAmbient.xz/32.0);
        vec2 plantChunk=vec2(slots[a.x].origin.xz)/32.0;
        vec2 delta=abs(plantChunk-cameraChunk);
        distantFlora=max(delta.x,delta.y)>float(sceneHeader.z);
    }
    if (distantFlora || ((isBlended != 0u) != (ALPHA_PASS != 0))) {
        gl_Position=vec4(2.0,0.0,0.0,1.0);
        texCoord=vec2(0);liquidLocal=vec2(0);liquidRect=vec4(0);normal=vec3(0);kind=0u;packedLight=0u;worldPosition=vec3(0);localPosition=vec3(0);chunkSlot=0u;
        appearance=vec2(0);liquidFalls=0u;
        return;
    }
    uvec4 b=quads[quadIndex*2u+1u];
    uint meta=(a.w>>8u)&255u;
    kind=(a.w>>16u)&31u;
    liquidFalls=uint(a.y==7u&&(kind&8u)!=0u&&(meta&8u)!=0u&&
        (a.w&(1u<<27u))==0u&&(face<2u||face>=4u));
    uint idx=a.z;
    MiscSlot cellSlot=slots[a.x];
    uint lightBase=voxelIndirect(cellSlot.origin.w)?uint(cellSlot.neighborB.z):a.x*8192u;
    uint packedValue=VOXEL_WORD(lights,lightBase,idx>>2u,cellSlot.origin.w,VOXEL_UNIFORM_LIGHT);
    packedLight=(packedValue>>((idx&3u)*8u))&255u;
    vec3 cell=vec3(float(idx&31u),float(idx>>10u),float((idx>>5u)&31u));
    vec3 low=vec3(coord(b.x,0u),coord(b.x,1u),coord(b.x,2u));
    vec3 high=vec3(coord(b.y,0u),coord(b.y,1u),coord(b.y,2u));
    if((a.w&0x02000000u)!=0u)high.y*=2.0;
    vec2 uv=CORNERS[indexedDepth?vertex-6u:vertex];
    vec3 p;
    if(face>=6u){
        p=vec3(face==6u?uv.x:1.0-uv.x,uv.y,uv.x);
        if(potted)p=mix(low,high,p);
        else if((a.w&(1u<<28u))!=0u)p.y-=.0625;
        normal=vec3(0,1,0); // two-sided flora pass
    }else{
        // Direction order: +X,-X,+Y,-Y,+Z,-Z. Textures use U across
        // the horizontal edge and V along height on ALL vertical faces.
        // Positive/negative faces have opposite winding even with culling off.
        if(face==0u)      p=vec3(high.x,mix(low.y,high.y,uv.y),mix(high.z,low.z,uv.x));
        else if(face==1u) p=vec3(low.x,mix(low.y,high.y,uv.y),mix(low.z,high.z,uv.x));
        else if(face==2u) p=vec3(mix(high.x,low.x,uv.x),high.y,mix(low.z,high.z,uv.y));
        else if(face==3u) p=vec3(mix(low.x,high.x,uv.x),low.y,mix(low.z,high.z,uv.y));
        else if(face==4u) p=vec3(mix(low.x,high.x,uv.x),mix(low.y,high.y,uv.y),high.z);
        else              p=vec3(mix(high.x,low.x,uv.x),mix(low.y,high.y,uv.y),low.z);
        normal=vec3(0);
        uint axis=face>>1u;
        normal[axis]=(face&1u)==0u?1.0:-1.0;
        // Fluid height indices are defined in PHYSICAL X/Z corner order,
        // not in rotated UV order: 00,10,01,11. This is what makes one
        // water surface continuous across all four cardinal orientations.
        if((kind&8u)!=0u && (a.w&(1u<<27u))==0u){
            if(face==2u || (axis!=1u && p.y>=high.y-0.00001)){
                uint c=uint(p.x>=0.5)+2u*uint(p.z>=0.5);
                uint packedValue=(c<2u)?b.z:b.w;
                uint h=(packedValue>>(16u*(c&1u)))&65535u;
                p.y=float(h)/65535.0;
            }else if(axis!=1u && p.y<=low.y+0.00001){
                // For falling water, the opaque-free skirt can descend below
                // the voxel to touch the top of the lower neighbour exactly.
                // It uses the same 32-byte quad (high bits of packed lo/hi).
                bool second=(face<2u)?p.z>=0.5:p.x>=0.5;
                uint depth=((second?b.y:b.x)>>21u)&2047u;
                // Side-to-side seal inside the same Y slice has a positive
                // lower edge. The regular waterfall skirt descends to Y-1.
                if((a.w&0x01000000u)!=0u)p.y+=float(depth)/2047.0;
                else p.y-=float(depth)/2047.0;
            }
        }
    }
    // On the sides of liquid blocks, keep the V coordinate proportional to
    // the actual Y position: sloping water is not stretched to a full tile.
    vec2 textureUv=uv;
    if((kind&16u)!=0u&&mat.shape==12u&&face<6u){
        const uint axis=face>>1u;
        textureUv=axis==0u?p.zy:axis==1u?p.xz:p.xy;
    }
    if((kind&8u)!=0u && face<6u && (face>>1u)!=1u)textureUv.y=clamp(p.y,0.0,1.0);
    uint uvFace=min(face,5u);
    // Cloth occupies [12,56]/64; the beam, pole and wall bracket use the timber tile.
    if((kind&16u)!=0u && mat.shape==33u)
        uvFace=(low.y==12.0/64.0 && high.y==56.0/64.0)?0u:2u;
    if((kind&16u)!=0u && (mat.shape==30u || mat.shape==35u)){
        bool cap=(low.y==40.0/64.0 && high.y==52.0/64.0) ||
                 (low.y==12.0/64.0 && high.y==24.0/64.0);
        // blocks.json puts the head sprite on +Y (2) and the timber on
        // the side faces (0). Select it for every face of that component.
        uvFace=cap?2u:0u;
    }
    const uint componentFace=(a.w>>4u)&7u;
    if(componentFace!=0u)uvFace=componentFace-1u;
    bool rotateGrain=false;
    if((kind&16u)!=0u&&(mat.shape==6u||mat.shape==8u)&&high.y-low.y<=3.0/16.0){
        const uint railAxis=high.x-low.x>=high.z-low.z?0u:2u;
        const uint axis=face>>1u;
        uvFace=axis==railAxis?2u:0u;
        rotateGrain=axis!=railAxis&&(axis!=1u||railAxis==0u);
    }
    FaceUv rect=faces[mat.faceBase+meta*mat.metaStride+uvFace];
    if((rect.options.x!=0u)!=rotateGrain) textureUv=vec2(textureUv.y,1.0-textureUv.x);
    // Game atlas UVs are authored for OpenGL textures loaded with STB vertical
    // flip. Vulkan uploads the PNG unchanged; invert V at sampling instead of
    // performing a full-frame CPU pixel swizzle during startup.
    texCoord=mix(rect.uv.xy,rect.uv.zw,textureUv);
    texCoord.y=1.0-texCoord.y;
    liquidLocal=textureUv;
    liquidRect=vec4(rect.uv.x,1.0-rect.uv.y,rect.uv.z,1.0-rect.uv.w);
    localPosition=cell+p;chunkSlot=a.x;
    vec3 origin=vec3(cellSlot.origin.xyz);
    float coverage=chunkAppearance(uint(cellSlot.metaB.z),sceneHeader);
    appearance=vec2(coverage,coverage<1.0?chunkAppearanceHash(origin+cell):0.0);
    worldPosition=origin+localPosition;
    if(face>=6u&&!potted&&((a.y>=1294u&&a.y<=1299u)||(a.y>=1322u&&a.y<=1325u))){
        const float halfIndex=float(a.y&1u);
        worldPosition.xz+=meadowGust(origin+cell-vec3(0,halfIndex,0),projection.eyeAmbient.xyz,
            uintBitsToFloat(sceneHeader.y))*(.5*(halfIndex+uv.y));
    }else if(face>=6u && !potted && uv.y>0.5){
        worldPosition.xz+=meadowGust(origin+cell,projection.eyeAmbient.xyz,uintBitsToFloat(sceneHeader.y));
    }
    // localPosition stays in the stationary voxel for light/AO sampling.
    // Negative held-light radius is reserved for the morning mist draw only.
    if(projection.heldLight.w<0.0){
        bool topWater=(kind&8u)!=0u && alphaScale<.99 && face==2u && (packedLight>>4u)>=12u;
        gl_Position=topWater?projection.vp*vec4(worldPosition+vec3(0,.85,0),1.0):vec4(2,0,0,1);
    }else gl_Position=projection.vp*vec4(worldPosition,1.0);
}
