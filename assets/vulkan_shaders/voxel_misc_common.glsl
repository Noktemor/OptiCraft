#include "voxel_address.glsl"
// Full block geometry ABI. Unlike the minimal opaque-cube mesher, this path
// handles alpha cubes, plants, fluid surfaces and all shaped block variants.
// No CPU triangles/mesh are constructed. Count and emit use identical logic.
struct MiscSlot {
    uvec4 source;   // blockBase (u32), metaBase(u32), faceBase (uvec4), faceCapacity
    ivec4 origin;   // world voxel origin
    ivec4 neighborsXA; // -X +X -Y +Y blockBase, -1 = empty
    ivec4 neighborsZB; // -Z +Z spare spare blockBase
    ivec4 neighborsMetaA; // -X +X -Y +Y metaBase
    ivec4 neighborsMetaB; // -Z +Z spare spare metaBase
};
struct Material {uint faceBase; uint metaStride; uint shape; uint flags;};
struct ShapeRange {uint first; uint count;};
struct ShapeBox {uint lo; uint hi;};
layout(std430,set=0,binding=0) readonly buffer BlockWords {uint blocks[];};
layout(std430,set=0,binding=1) readonly buffer MetaWords {uint metaWords[];};
layout(std430,set=0,binding=2) readonly buffer Slots {MiscSlot slots[];};
layout(std430,set=0,binding=3) readonly buffer Materials {Material materials[];};
layout(std430,set=0,binding=4) readonly buffer ShapeRanges {ShapeRange shapeRanges[];};
layout(std430,set=0,binding=5) readonly buffer ShapeBoxes {ShapeBox shapeBoxes[];};
layout(std430,set=0,binding=6) buffer Counts {uint counts[];};
layout(std430,set=0,binding=7) buffer Geometry {uvec4 quads[];}; // TWO uvec4 per quad
layout(std430,set=0,binding=8) readonly buffer JobSlots {uint jobSlots[];};
layout(push_constant) uniform Params {uint firstJob; uint jobCount; uint fastBase; uint fastCapacity;} params;
const uint K_OPAQUE=1u, K_ALPHA=2u, K_FLORA=4u, K_LIQUID=8u, K_SHAPED=16u, K_OCCLUDES=32u;
const ivec3 DIRS[6] = ivec3[6](ivec3(1,0,0),ivec3(-1,0,0),
 ivec3(0,1,0),ivec3(0,-1,0),ivec3(0,0,1),ivec3(0,0,-1));
const uint N=32u;
uint atBlock(int offset,ivec3 pos) {
    if(offset<0)return 0u;
    uint idx=uint((pos.y*32+pos.z)*32+pos.x);
    uint w=blocks[uint(offset)+(idx>>1u)];
    return (idx&1u)!=0u?w>>16u:w&65535u;
}
uint atMeta(int offset,ivec3 pos) {
    if(offset<0)return 0u;
    uint idx=uint((pos.y*32+pos.z)*32+pos.x);
    return (metaWords[uint(offset)+(idx>>2u)]>>((idx&3u)*8u))&255u;
}
int offsetOf(MiscSlot s,ivec3 p,bool meta) {
    if(p.x<0) return meta?s.neighborsMetaA.x:s.neighborsXA.x;
    if(p.x>=32) return meta?s.neighborsMetaA.y:s.neighborsXA.y;
    if(p.y<0) return meta?s.neighborsMetaA.z:s.neighborsXA.z;
    if(p.y>=32) return meta?s.neighborsMetaA.w:s.neighborsXA.w;
    if(p.z<0) return meta?s.neighborsMetaB.x:s.neighborsZB.x;
    if(p.z>=32) return meta?s.neighborsMetaB.y:s.neighborsZB.y;
    return int(meta?s.source.y:s.source.x);
}
ivec3 local(ivec3 p){return (p+ivec3(32))%32;}
// Resolve diagonal/corner queries through the resident slot graph. The old
// single-neighbour wrap read the wrong page whenever TWO axes crossed 0/32.
// Legacy direct-page descriptors only expose face word offsets; a missing
// diagonal is unknown, not air from some unrelated page.
uint outsideAxes(ivec3 p){
    return uint(p.x<0||p.x>=32)+uint(p.y<0||p.y>=32)+uint(p.z<0||p.z>=32);
}
uint blockAt(MiscSlot s,ivec3 p){
    if(!voxelIndirect(s.origin.w)){
        if(outsideAxes(p)>1u)return 0u;
        return atBlock(offsetOf(s,p,false),local(p));
    }
    // Traversal order is stable: x, then y, then z. All positions reached
    // through the same physical neighbour regardless of the emitting cell.
    for(int axis=0;axis<3;++axis){
        if(p[axis]>=0 && p[axis]<32)continue;
        int link=offsetOf(s,p,false);
        if(link<0 || uint(link)>=uint(slots.length()))return 0u;
        s=slots[uint(link)];
        p[axis]=(p[axis]+32)%32;
    }
    uint idx=uint((p.y*32+p.z)*32+p.x);
    uint w=VOXEL_WORD(blocks,s.source.x,idx>>1u,s.origin.w,VOXEL_UNIFORM_BLOCK);
    return (w>>((idx&1u)*16u))&65535u;
}
uint metaAt(MiscSlot s,ivec3 p){
    if(!voxelIndirect(s.origin.w)){
        if(outsideAxes(p)>1u)return 0u;
        return atMeta(offsetOf(s,p,true),local(p));
    }
    for(int axis=0;axis<3;++axis){
        if(p[axis]>=0 && p[axis]<32)continue;
        int link=offsetOf(s,p,false);
        if(link<0 || uint(link)>=uint(slots.length()))return 0u;
        s=slots[uint(link)];
        p[axis]=(p[axis]+32)%32;
    }
    uint idx=uint((p.y*32+p.z)*32+p.x);
    uint w=VOXEL_WORD(metaWords,s.source.y,idx>>2u,s.origin.w,VOXEL_UNIFORM_META);
    return (w>>((idx&3u)*8u))&255u;
}
uint coord(uint packedValue,uint axis){return (packedValue>>(7u*axis))&127u;}
bool internalFace(ShapeRange r,ShapeBox box,uint face) {
    uint axis=face>>1u; bool positive=(face&1u)==0u;
    uint plane=positive?coord(box.hi,axis):coord(box.lo,axis);
    uint u=(axis+1u)%3u,v=(axis+2u)%3u;
    for(uint i=0u;i<r.count;i++){
        ShapeBox other=shapeBoxes[r.first+i];
        if(other.lo==box.lo&&other.hi==box.hi)continue;
        uint target=positive?coord(other.lo,axis):coord(other.hi,axis);
        if(target!=plane)continue;
        if(coord(other.lo,u)<=coord(box.lo,u)&&coord(other.hi,u)>=coord(box.hi,u)&&
           coord(other.lo,v)<=coord(box.lo,v)&&coord(other.hi,v)>=coord(box.hi,v))return true;
    }
    return false;
}
// Semantic liquid ID only: foliage material is still sampled for the sprite.
uint mediumId(uint id){return ((id>=182u && id<=188u)||id==1293u) ? 7u : id;}
uint mediumAt(MiscSlot s,ivec3 p){return mediumId(blockAt(s,p));}
bool loggedShape(uint shape,uint meta){
    return (meta&128u)!=0u&&(shape==1u||shape==2u||shape==6u||shape==7u||shape==12u);
}
bool loggedAt(MiscSlot s,ivec3 p,uint id){
    const uint shape=materials[id].shape;
    return (shape==1u||shape==2u||shape==6u||shape==7u||shape==12u)&&(metaAt(s,p)&128u)!=0u;
}
bool waterAt(MiscSlot s,ivec3 p){
    const uint id=blockAt(s,p);
    return mediumId(id)==7u||loggedAt(s,p,id);
}
bool joinsAbove(MiscSlot s,ivec3 p,uint self){
    const ivec3 above=p+ivec3(0,1,0);
    return self==7u?waterAt(s,above):mediumAt(s,above)==self;
}
bool exposed(MiscSlot s,ivec3 p,uint self,uint face,uint kind) {
    uint adjacent=blockAt(s,p+DIRS[face]);
    if(adjacent==0u)return true;
    uint flags=materials[adjacent].flags;
    if(kind==K_ALPHA) return adjacent!=self && (flags&K_OCCLUDES)==0u;
    if(kind==K_LIQUID) return mediumId(adjacent)!=self && (flags&K_OCCLUDES)==0u && !(self==7u&&loggedAt(s,p+DIRS[face],adjacent));
    return (flags&K_OCCLUDES)==0u;
}
// Match OpenGL's free 7/8 waterline and retain full-height vertical joins.
const int WATER_FREE_Y64=56;
const uint WATER_FREE_U16=(uint(WATER_FREE_Y64)*65535u+32u)/64u;
uint liquidHeightMeta(uint id,uint meta){
    uint level=meta&7u;
    return ((meta&8u)!=0u||level==0u)?(id==7u?WATER_FREE_U16:65535u):((8u-level)*65535u/9u);
}
uint liquidColumnHeight(MiscSlot s,ivec3 p,uint self){
    if(mediumAt(s,p)!=self)return 0u;
    if(joinsAbove(s,p,self))return 65535u;
    return liquidHeightMeta(self,metaAt(s,p));
}
void liquidCornerHeights(MiscSlot s,ivec3 p,uint self,out uvec4 heights){
    // A separable [1,3,3,1] filter covers a two-voxel approach to a river
    // drop; four corners reuse the SAME 5x5 block neighbourhood (25 reads,
    // not 4x16 independent reads). Each physical corner has exactly the same
    // stencil for all adjacent water cells, so no sub-voxel seams can form.
    uint sampleHeight[25];
    uint sampleValid[25];
    bool sampleJoinsAbove[25];
    for(int z=0;z<5;++z)for(int x=0;x<5;++x){
        ivec3 q=p+ivec3(x-2,0,z-2);
        const uint raw=blockAt(s,q);
        const uint block=mediumId(raw);
        uint i=uint(z*5+x);
        sampleValid[i]=0u;
        sampleHeight[i]=0u;
        sampleJoinsAbove[i]=false;
        const bool logged=self==7u&&loggedAt(s,q,raw);
        if(logged){
            const uint shape=materials[raw].shape;
            // Water under a top-half slab/stair doesn't contribute to
            // its high neighbour's free surface.
            if((shape==1u||shape==2u)&&(metaAt(s,q)&32u)!=0u)continue;
        }
        if(block==self||logged){
            sampleValid[i]=1u;
            sampleJoinsAbove[i]=joinsAbove(s,q,self);
            sampleHeight[i]=sampleJoinsAbove[i]?65535u:
                (logged?WATER_FREE_U16:liquidHeightMeta(self,metaAt(s,q)));
        }else if(block==0u && mediumAt(s,q+ivec3(0,-1,0))==self){
            // A one-block drop is a legitimate spill only if its rim touches
            // water at THIS Y level. Never bend a shoreline merely because
            // some lower, disconnected water happens to be two cells away.
            bool rim=mediumAt(s,q+ivec3(-1,0,0))==self ||
                     mediumAt(s,q+ivec3( 1,0,0))==self ||
                     mediumAt(s,q+ivec3(0,0,-1))==self ||
                     mediumAt(s,q+ivec3(0,0, 1))==self;
            if(rim)sampleValid[i]=1u;
        }
        // Solid banks and unrelated liquids are excluded, not treated as
        // low water that would pull the surface below a grass/dirt shoreline.
    }
    const uint kernel[4]=uint[4](1u,3u,3u,1u);
    for(int corner=0;corner<4;++corner){
        int cx=corner&1,cz=corner>>1;
        // Pin any corner actually touched by the next voxel up. Averaging
        // the shaft with a shallow fan or the spill rim creates see-through
        // gaps, as the upper voxel still starts on the integer Y plane.
        int center=(cz+1)*5+cx+1;
        if(sampleJoinsAbove[center]||sampleJoinsAbove[center+1]||
           sampleJoinsAbove[center+5]||sampleJoinsAbove[center+6]){
            heights[corner]=65535u;
            continue;
        }
        uint sum=0u,weight=0u;
        for(int z=0;z<4;++z)for(int x=0;x<4;++x){
            uint i=uint((z+cz)*5+x+cx);
            uint w=kernel[x]*kernel[z]*sampleValid[i];
            sum+=sampleHeight[i]*w;
            weight+=w;
        }
        heights[corner]=weight!=0u?(sum+weight/2u)/weight:
            liquidColumnHeight(s,p,self);
    }
}
uint boxHalfLo(uint face){return 0u;}
// Each voxel produces its set of quads identically during count and emit.
// For all passes the stream index is one per job; the caller allocates capacity
// after asynchronous count readback or reserves a disjoint bounded fast range.
// Overflow is counted exactly and the incomplete candidate is never published.
void add(uint job, MiscSlot s,uint slot,uint id,uint index,uint meta,uint kind,
         uint face,uint blo,uint bhi,uint h0,uint h1,uint h2,uint h3) {
    uint next=atomicAdd(counts[job],1u);
#ifdef MISC_EMIT
    if(next>=s.source.w)return; // caller validates counts before publishing
    uint outIndex=(s.source.z+next)*2u;
    quads[outIndex]=uvec4(slot,id,index,face | (meta<<8u) | (kind<<16u));
    quads[outIndex+1u]=uvec4(blo,bhi,h0 | (h1<<16u),h2 | (h3<<16u));
#endif
}
uint packPoint(ivec3 p){return uint(p.x|(p.y<<7)|(p.z<<14));}
bool freePart(ivec3 position,ShapeRange r){
    const uvec3 p=uvec3(position);
    for(uint i=0u;i<r.count;++i){
        ShapeBox b=shapeBoxes[r.first+i];
        const uvec3 lo=uvec3(coord(b.lo,0u),coord(b.lo,1u),coord(b.lo,2u));
        const uvec3 hi=uvec3(coord(b.hi,0u),coord(b.hi,1u),coord(b.hi,2u));
        if(all(greaterThanEqual(p,lo))&&all(lessThan(p,hi)))return false;
    }
    return true;
}
void emitLogged(uint job,uint slot,MiscSlot s,uint index,ivec3 p,uint shape,uint meta,ShapeRange r){
    const bool upper=(meta&32u)!=0u;
    const bool cut=shape==1u||shape==2u;
    const int count=cut?4:1;
    const int waterline=waterAt(s,p+ivec3(0,1,0))?64:WATER_FREE_Y64;
    for(int i=0;i<count;++i){
        const ivec3 lo=cut?ivec3((i&1)*32,upper?0:32,(i>>1)*32):ivec3(0);
        ivec3 hi=cut?lo+ivec3(32):ivec3(64);
        if(cut&&!freePart((lo+hi)/2,r))continue;
        const bool atTop=hi.y==64;
        if(atTop)hi.y=waterline;
        for(uint f=0u;f<6u;++f){
            const uint axis=f>>1u;
            const bool pos=(f&1u)==0u;
            const int border=pos?hi[axis]:lo[axis];
            if(border!=0&&border!=64&&!(axis==1u&&pos&&atTop))continue;
            if(!exposed(s,p,7u,f,K_LIQUID))continue;
            // Bit 27 marks fixed coordinates, not interpolated flow heights.
            add(job,s,slot,7u,index,0u,K_LIQUID,f|(1u<<27u),packPoint(lo),packPoint(hi),0u,0u,0u,0u);
        }
    }
}
void meshCell(uint job, uint slot, MiscSlot s, uint index) {
    ivec3 p=ivec3(int(index&31u),int(index>>10u),int((index>>5u)&31u));
    uint id=blockAt(s,p); if(id==0u)return;
    Material mat=materials[id];
    uint kind=mat.flags & (K_ALPHA|K_FLORA|K_LIQUID|K_SHAPED);
    if(kind==0u)return; // opaque cubes handled by PackedFace path
    uint meta=metaAt(s,p);
    const uint FULL=64u|(64u<<7u)|(64u<<14u);
    if(kind==K_FLORA){
        // Bit 28 is the lowered crop-root origin, independent of material/UV.
        uint root=0u;
        const bool crop=(id>=62u&&id<=69u)||(id>=617u&&id<=620u)||
            (id>=949u&&id<=956u)||(id>=1060u&&id<=1063u);
        if(crop){
            const uint soil=blockAt(s,p+ivec3(0,-1,0));
            if(soil>=59u&&soil<=61u&&materials[soil].shape==38u)root=1u<<28u;
        }
        add(job,s,slot,id,index,meta,kind,6u|root,0u,FULL,0u,0u,0u,0u);
        add(job,s,slot,id,index,meta,kind,7u|root,0u,FULL,0u,0u,0u,0u);
        if(mediumId(id)==id)return;
        id=mediumId(id);kind=K_LIQUID;
    }
    if(kind==K_SHAPED){
        uint shapeMeta=meta;
        // Neighbor-dependent stair corners/connectivity are resolved on GPU.
        if(mat.shape==2u){
            uint facing=meta&3u;
            ivec3 dir=DIRS[5]; // north = -Z
            if(facing==1u)dir=DIRS[0];
            else if(facing==2u)dir=DIRS[4];
            else if(facing==3u)dir=DIRS[1];
            uint l=(facing+3u)&3u, r=(facing+1u)&3u;
            uint front=blockAt(s,p+dir), back=blockAt(s,p-dir);
            const uint fm=metaAt(s,p+dir), bm=metaAt(s,p-dir);
            if((materials[front].flags&K_SHAPED)!=0u && materials[front].shape==2u && ((fm^meta)&32u)==0u){
                uint adj=fm&3u;
                if(adj==l)shapeMeta=(meta&224u)|facing|(1u<<2u);
                else if(adj==r)shapeMeta=(meta&224u)|facing|(1u<<2u)|(1u<<4u);
            }
            if(shapeMeta==meta && (materials[back].flags&K_SHAPED)!=0u && materials[back].shape==2u && ((bm^meta)&32u)==0u){
                uint adj=bm&3u;
                if(adj==l)shapeMeta=(meta&224u)|facing|(2u<<2u);
                else if(adj==r)shapeMeta=(meta&224u)|facing|(2u<<2u)|(1u<<4u);
            }
        }
        // Match Block_Shapes::shape_connection_meta and the working GL GPU mesher:
        // fence=6, wall=7, pane=12. Neighboring full cubes and matching shapes
        // connect even when the persisted metadata contains no connection bits.
        if(mat.shape==6u || mat.shape==7u || mat.shape==12u){
            const ivec3 horizontal[4]=ivec3[4](ivec3(0,0,-1),ivec3(1,0,0),
                                                 ivec3(0,0,1),ivec3(-1,0,0));
            shapeMeta=0u;
            for(uint d=0u;d<4u;++d){
                uint adjacent=blockAt(s,p+horizontal[d]);
                Material neighbor=materials[adjacent];
                bool connects=(neighbor.flags&K_OCCLUDES)!=0u ||
                    (mat.shape==6u && (neighbor.shape==6u || neighbor.shape==8u) &&
                     (neighbor.flags&K_SHAPED)!=0u) ||
                    (mat.shape==7u && neighbor.shape==7u && (neighbor.flags&K_SHAPED)!=0u) ||
                    (mat.shape==12u && ((neighbor.shape==12u && (neighbor.flags&K_SHAPED)!=0u)||adjacent==260u||(adjacent>=784u&&adjacent<=799u)));
                if(connects)shapeMeta|=1u<<d;
            }
        }
        // The legacy pressed button has its own ID; new buttons encode it in bit 3.
        if(mat.shape==4u && id==160u)shapeMeta|=8u;
        // Направления проводов вычисляются непосредственно на GPU.
        // Моделирование ступенек должно совпадать с Copper_Wire_Topology.h.
        if(mat.shape==5u){
            uint mount=meta&7u;
            if(mount>4u)mount=0u;
            const ivec3 floorDirs[4]=ivec3[4](ivec3(0,0,-1),ivec3(1,0,0),
                                               ivec3(0,0,1),ivec3(-1,0,0));
            const ivec3 wallXDirs[4]=ivec3[4](ivec3(0,0,-1),ivec3(0,1,0),
                                               ivec3(0,0,1),ivec3(0,-1,0));
            const ivec3 wallZDirs[4]=ivec3[4](ivec3(0,-1,0),ivec3(1,0,0),
                                               ivec3(0,1,0),ivec3(-1,0,0));
            const uint wallDir[4]=uint[4](4u,1u,3u,2u);
            uint arms=0u;
            uint rising=0u;
            // Ступени кодируются без отдельного бита ограниченного направления.
            for(uint d=0u;d<4u;++d){
                ivec3 step=(mount==1u||mount==2u)?wallXDirs[d]:
                           (mount==3u||mount==4u)?wallZDirs[d]:floorDirs[d];
                ivec3 q=p+step;
                uint neighbor=blockAt(s,q);
                Material nm=materials[neighbor];
                uint neighborMount=metaAt(s,q)&7u;
                bool direct=(nm.flags&K_SHAPED)!=0u && nm.shape==5u &&
                    (neighborMount==mount||(mount==0u&&neighborMount==wallDir[d]));
                bool up=false,down=false;
                if(mount==0u){
                    ivec3 high=q+ivec3(0,1,0);
                    ivec3 low=q-ivec3(0,1,0);
                    uint hi=blockAt(s,high),lo=blockAt(s,low);
                    Material hm=materials[hi],lm=materials[lo];
                    uint above=blockAt(s,p+ivec3(0,1,0));
                    uint below=blockAt(s,p-ivec3(0,1,0));
                    // Подъём допускается только по грани полного блока без перекрытия сверху.
                    up=(hm.flags&K_SHAPED)!=0u && hm.shape==5u &&
                        (metaAt(s,high)&7u)==0u &&
                        (((nm.flags&K_OCCLUDES)!=0u || neighbor==42u) || neighbor==260u || (neighbor>=784u && neighbor<=799u)) && nm.shape==0u &&
                        !(((materials[above].flags&K_OCCLUDES)!=0u || above==42u) && materials[above].shape==0u);
                    down=(lm.flags&K_SHAPED)!=0u && lm.shape==5u &&
                        (metaAt(s,low)&7u)==0u &&
                        (((materials[below].flags&K_OCCLUDES)!=0u || below==42u) || below==260u || (below>=784u && below<=799u)) && materials[below].shape==0u &&
                        !(((nm.flags&K_OCCLUDES)!=0u || neighbor==42u) && nm.shape==0u);
                }
                const bool diode=neighbor==163u||neighbor==164u||neighbor==680u;
                bool component=((nm.flags&K_SHAPED)!=0u&&(nm.shape==4u||nm.shape==11u))||
                    (neighbor>=157u && neighbor<=162u)||diode||
                    (neighbor>=965u && neighbor<=967u); // cell / detector rail
                if(mount==0u){
                    if(diode)component=all(equal(step,floorDirs[neighborMount&3u]))||
                        all(equal(step,-floorDirs[neighborMount&3u]));
                    else if(neighbor==511u)component=neighborMount<4u&&d==neighborMount;
                    else if(neighbor==1281u||neighbor==427u||neighbor==683u||neighbor==927u||neighbor==973u||(neighbor>=978u&&neighbor<=980u)||neighbor==983u)component=true;
                }
                if(direct||up||down||component)arms|=1u<<d;
                if(up)rising|=1u<<d;
            }
            // Индекс формы на GPU совпадает с Copper_Wire_Shape::encode_floor / encode_wall.
            if(mount==0u){
                const uint weights[4]=uint[4](1u,3u,9u,27u);
                if(arms==0u)arms=(meta&64u)!=0u?0u:15u;
                else if((arms&5u)==0u)arms=10u;
                else if((arms&10u)==0u)arms=5u;
                shapeMeta=0u;
                for(uint d=0u;d<4u;++d){
                    const uint bit=1u<<d;
                    shapeMeta+=((rising&bit)!=0u?2u:(arms&bit)!=0u?1u:0u)*weights[d];
                }
            }else{
                ivec3 away=mount==1u?ivec3(-1,0,0):
                    mount==2u?ivec3(1,0,0):
                    mount==3u?ivec3(0,0,-1):ivec3(0,0,1);
                uint nid=blockAt(s,p+away);
                bool bridge=(materials[nid].flags&K_SHAPED)!=0u&&
                    materials[nid].shape==5u&&(metaAt(s,p+away)&7u)==0u;
                shapeMeta=81u+(mount-1u)*32u+arms*2u+(bridge?1u:0u);
            }
        }
        // Keep the liquid only inside the bowl, in the same count/emit
        // branch. Shaped quads use fixed height instead of terrain water.
        if(id==418u && meta>=1u && meta<=4u){
            uint h=16u+12u*min(meta,3u);
            uint liquid=meta==4u?44u:7u;
            uint lo=8u|(h<<7u)|(8u<<14u),hi=56u|(h<<7u)|(56u<<14u);
            add(job,s,slot,liquid,index,0u,K_SHAPED,2u,lo,hi,0u,0u,0u,0u);
        }
        if(id==424u&&meta>=1u&&meta<=34u){
            const uint plants[34]=uint[34](9u,440u,445u,446u,441u,442u,443u,128u,129u,124u,130u,131u,132u,30u,33u,1087u,1089u,198u,199u,192u,191u,31u,200u,444u,209u,210u,211u,212u,213u,214u,215u,216u,220u,224u);
            uint plant=plants[meta-1u];
            if(plant==191u){
                const uint lo=24u|(12u<<7u)|(24u<<14u),hi=40u|(44u<<7u)|(40u<<14u);
                for(uint face=0u;face<6u;++face)
                    add(job,s,slot,plant,index,0u,K_SHAPED,face,lo,hi,0u,0u,0u,0u);
            }else{
                const uint lo=16u|(12u<<7u)|(16u<<14u),hi=48u|(44u<<7u)|(48u<<14u);
                const uint potted=0x04000000u|(3u<<4u); // fixed crossed sprite, top material face
                add(job,s,slot,plant,index,0u,K_FLORA,potted|6u,lo,hi,0u,0u,0u,0u);
                add(job,s,slot,plant,index,0u,K_FLORA,potted|7u,lo,hi,0u,0u,0u,0u);
            }
        }
        bool fullDoor=false;
        if(mat.shape==9u){
            const bool upper=(meta&8u)!=0u;
            const ivec3 other=p+ivec3(0,upper?-1:1,0);
            fullDoor=blockAt(s,other)==id&&((metaAt(s,other)^meta)&15u)==8u;
            if(fullDoor&&upper)return;
        }
        const bool logged=loggedShape(mat.shape,meta);
        ShapeRange r=shapeRanges[mat.shape*256u+(logged?(shapeMeta&127u):shapeMeta)];
        if(logged)emitLogged(job,slot,s,index,p,mat.shape,meta,r);
        for(uint b=0u;b<r.count;b++){
            ShapeBox box=shapeBoxes[r.first+b];
            for(uint face=0u;face<6u;face++){
                if(internalFace(r,box,face))continue;
                uint axis=face>>1u;
                // Cutout ladder only has the two broad wall-facing sides.
                if(mat.shape==13u&&axis!=((meta&1u)!=0u?0u:2u))continue;
                bool positive=(face&1u)==0u;
                uint border=positive?coord(box.hi,axis):coord(box.lo,axis);
                const bool boundary=(positive&&border==64u)||(!positive&&border==0u);
                if(!fullDoor&&boundary){
                    if(!exposed(s,p,id,face,kind))continue;
                }
                if(mat.shape==12u&&boundary){
                    const ivec3 n=p+DIRS[face];const uint nid=blockAt(s,n);
                    const Material nm=materials[nid];
                    const bool np=nm.shape==12u&&(nm.flags&K_SHAPED)!=0u;
                    const bool ng=nid==260u||(nid>=784u&&nid<=799u);
                    if(axis!=1u&&(np||ng))continue;
                    if(axis==1u&&np){
                        if(b==0u)continue;
                        const ivec3 d=coord(box.lo,0u)==0u?ivec3(-1,0,0):coord(box.hi,0u)==64u?ivec3(1,0,0):
                            coord(box.lo,2u)==0u?ivec3(0,0,-1):ivec3(0,0,1);
                        const uint nid2=blockAt(s,n+d);const Material nm2=materials[nid2];
                        if((nm2.flags&K_OCCLUDES)!=0u||(nm2.shape==12u&&(nm2.flags&K_SHAPED)!=0u)||
                            nid2==260u||(nid2>=784u&&nid2<=799u))continue;
                    }
                }
                // Bits 4..6 carry a material face + 1 for shaped components.
                // The physical face remains in bits 0..3.
                uint materialFace=mat.shape==23u?(b==0u?3u:(b==3u?4u:1u)):0u;
                if(mat.shape==9u||mat.shape==10u)
                    materialFace=coord(box.hi,axis)-coord(box.lo,axis)<=12u?
                        (fullDoor?5u:(mat.shape==9u&&(meta&8u)!=0u?4u:3u)):1u;
                const uint fullHeight=fullDoor?0x02000000u:0u;
                add(job,s,slot,id,index,meta,kind,face|(materialFace<<4u)|fullHeight,box.lo,box.hi,0u,0u,0u,0u);
            }
        }
        if(mediumId(id)!=id){id=mediumId(id);kind=K_LIQUID;}
    }
    if(kind==K_LIQUID){
        // Deep, fully enclosed water does not need 25 neighbourhood samples.
        uint visible=0u;
        for(uint face=0u;face<6u;face++)
            if(exposed(s,p,id,face,kind)) visible|=1u<<face;
        // Missing diagonal GPU pages can make two adjacent chunks disagree
        // about an edge's smoothed water height. Evaluate the boundary itself
        // before suppressing a same-ID interior face.
        bool atHorizontalEdge=p.x==0||p.x==31||p.z==0||p.z==31;
        // Missing pages are not proof of open air: don't draw a vertical
        // curtain at the streaming edge of a contiguous, full-source ocean.
        // Known neighbor air and real falling/flowing water keep their sides.
        if(id==7u && (meta&15u)==0u && atHorizontalEdge &&
           (waterAt(s,p+ivec3(0,-1,0))||waterAt(s,p+ivec3(0,1,0)))){
            for(uint f=0u;f<6u;++f){
                if(f==2u||f==3u)continue;
                ivec3 next=p+DIRS[f];
                if(outsideAxes(next)!=0u && offsetOf(s,next,false)<0 &&
                   waterAt(s,p-DIRS[f]))
                    visible&=~(1u<<f);
            }
        }
        if(visible==0u && !atHorizontalEdge)return;
        uvec4 heights;
        liquidCornerHeights(s,p,id,heights);
        // Identical physical X/Z corners on every face, independent of UV.
        for(uint face=0u;face<6u;face++){
            uint lo=0u,hi=FULL;
            uint extendedFace=face;
            if((visible&(1u<<face))==0u){
                // Only check external horizontal chunk edges. Inside a chunk
                // both cells see the same stencil and their shared edge is
                // guaranteed to be continuous (no extra blended walls).
                bool boundary=(face==0u&&p.x==31)||(face==1u&&p.x==0)||
                    (face==4u&&p.z==31)||(face==5u&&p.z==0);
                if(!boundary || !voxelIndirect(s.origin.w) ||
                   mediumAt(s,p+DIRS[face])!=id)continue;
                ivec3 neighborPos=p+DIRS[face];
                int nextSlot=offsetOf(s,neighborPos,false);
                if(nextSlot<0 || uint(nextSlot)>=uint(slots.length()))continue;
                // Reconstruct from the NEIGHBOR'S own graph, not ours. Only
                // then can we detect a missing backward/diagonal halo link.
                uvec4 other;
                liquidCornerHeights(slots[uint(nextSlot)],local(neighborPos),id,other);
                uint top0,top1,bottom0,bottom1;
                if(face==0u){top0=heights.y;top1=heights.w;bottom0=other.x;bottom1=other.z;}
                else if(face==1u){top0=heights.x;top1=heights.z;bottom0=other.y;bottom1=other.w;}
                else if(face==4u){top0=heights.z;top1=heights.w;bottom0=other.x;bottom1=other.y;}
                else {top0=heights.x;top1=heights.y;bottom0=other.z;bottom1=other.w;}
                if(top0<=bottom0+16u && top1<=bottom1+16u)continue;
                // 11-bit lower-edge levels share the box's otherwise-unused
                // high bits. Bit 24 of the face word selects positive (0..1)
                // lower edges, as opposed to the existing negative waterfall
                // skirt. No extra vertex buffer and no extra descriptor set.
                extendedFace|=0x01000000u;
                lo|=((min(bottom0,top0)*2047u+32767u)/65535u)<<21u;
                hi|=((min(bottom1,top1)*2047u+32767u)/65535u)<<21u;
            }
            // A one-block river step has water in the neighbouring cell at
            // Y-1 but AIR at our Y. Extending the side only to local Y=0
            // leaves a visible crack above that lower water's sloping top.
            // Encode the two missing skirt depths into the unused upper 11
            // bits of the packed box endpoints, without growing the quad ABI.
            if((visible&(1u<<face))!=0u && face!=2u && face!=3u){
                ivec3 next=p+DIRS[face];
                if(blockAt(s,next)==0u && mediumAt(s,next+ivec3(0,-1,0))==id){
                    uvec4 lower;
                    liquidCornerHeights(s,next+ivec3(0,-1,0),id,lower);
                    uint first,second;
                    if(face==0u){first=lower.x;second=lower.z;}
                    else if(face==1u){first=lower.y;second=lower.w;}
                    else if(face==4u){first=lower.x;second=lower.y;}
                    else {first=lower.z;second=lower.w;}
                    lo|=(((65535u-first)*2047u+32767u)/65535u)<<21u;
                    hi|=(((65535u-second)*2047u+32767u)/65535u)<<21u;
                }
            }
            add(job,s,slot,id,index,meta,kind,extendedFace,lo,hi,
                heights.x,heights.y,heights.z,heights.w);
        }
    }else if(kind==K_ALPHA){
        for(uint face=0u;face<6u;face++){
            if(exposed(s,p,id,face,kind))
                add(job,s,slot,id,index,meta,kind,face,0u,FULL,0u,0u,0u,0u);
        }
    }
}
