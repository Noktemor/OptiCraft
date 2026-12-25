// Real plant managers, fault-injected owner-thread model of transactional grid writes.
#define OPTICRAFT_PLANT_INDEX_HELPERS_ONLY
#include "plant_index_failure.cpp"
#undef OPTICRAFT_PLANT_INDEX_HELPERS_ONLY
// The comparison route uses the previous sequential Block_Interaction order.
static bool plant_crop(Crop_Manager& c, glm::ivec3 p, Crop_Kind k, Chunk_Manager& w) {
#ifdef OPTICRAFT_COMPARE_PREVIOUS_PLANT_ORDER
    if(!w.set_block_world(p.x,p.y,p.z,Crop_Manager::crop_block(k,0)))return false;
    c.plant(p,k);return true;
#else
    return c.plant_world(p,k,w);
#endif
}
static bool plant_sapling(Sapling_Manager& s, glm::ivec3 p, Block_Types t, Chunk_Manager& w) {
#ifdef OPTICRAFT_COMPARE_PREVIOUS_PLANT_ORDER
    if(!w.set_block_world(p.x,p.y,p.z,t))return false;
    s.plant(p,t);return true;
#else
    return s.plant_world(p,t,w);
#endif
}
static bool till(Crop_Manager& c, glm::ivec3 p, Block_Types t, Chunk_Manager& w,bool clear) {
#ifdef OPTICRAFT_COMPARE_PREVIOUS_PLANT_ORDER
    if(!w.set_block_world(p.x,p.y,p.z,t))return false;
    c.register_farmland(p,t==Block_Types::Farmland_Wet);
    if(clear)w.set_block_world(p.x,p.y+1,p.z,Block_Types::Air);
    return true;
#else
    return c.till_world(p,t,w,clear);
#endif
}
int main(){
    const glm::ivec3 soil{1,1,1}, pos{1,2,1};
    for(int f=0;f<80;++f){
        Chunk_Manager w;w.loaded.insert({0,0,0});w.blocks[soil]=Block_Types::Farmland_Wet;
        Crop_Manager c;c.deserialize("F 1 1 1 4 100 3\n");const auto old=c.serialize();
        bool ok=false;fault(f,[&]{ok=plant_crop(c,pos,Crop_Kind::Carrot,w);});
        const auto b=w.get_block_world(pos.x,pos.y,pos.z);
        check(ok?(b==Block_Types::Carrot_Crop_0 && c.size()==1):(b==Block_Types::Air && c.serialize()==old),"crop + existing soil fault");
        
    }
    for(int f=0;f<80;++f){
        Chunk_Manager w;w.loaded.insert({0,0,0});w.blocks[soil]=Block_Types::Farmland;
        Crop_Manager c;bool ok=false;fault(f,[&]{ok=plant_crop(c,pos,Crop_Kind::Wheat,w);});
        check(ok?(w.blocks[pos]==Block_Types::Wheat_Crop_0 && c.size()==1 && c.serialize().find("F 1 1 1 ")!=std::string::npos):
            (w.get_block_world(1,2,1)==Block_Types::Air && c.serialize().empty()),"crop + new soil fault");
    }
    for(int f=0;f<100;++f){
        Chunk_Manager w;w.loaded.insert({0,0,0});Sapling_Manager s;
        for(int x=0;x<2;++x)for(int z=0;z<2;++z){w.blocks[{x,1,z}]=Block_Types::Dirt;if(x!=1||z!=1){w.blocks[{x,2,z}]=Block_Types::Spruce_Sapling;s.plant({x,2,z},Block_Types::Spruce_Sapling);}}
        const auto old=s.serialize();bool ok=false;fault(f,[&]{ok=plant_sapling(s,pos,Block_Types::Spruce_Sapling,w);});
        check(ok?(w.blocks[pos]==Block_Types::Spruce_Sapling && valid(s,square(2))):(w.get_block_world(1,2,1)==Block_Types::Air && s.serialize()==old),"sapling group admission fault");
    }
    for(int f=0;f<80;++f){
        Chunk_Manager w;w.loaded.insert({0,0,0});w.blocks[soil]=Block_Types::Dirt;Crop_Manager c;
        bool ok=false;fault(f,[&]{ok=till(c,soil,Block_Types::Farmland_Wet,w,true);});
        check(ok?(w.blocks[soil]==Block_Types::Farmland_Wet && c.serialize().find("F 1 1 1 ")!=std::string::npos):(w.blocks[soil]==Block_Types::Dirt && c.serialize().empty()),"till two-cell fault");
    }
    std::cout<<"COMPARABLE "<<passed<<'/'<<total<<'\n';
#ifndef OPTICRAFT_COMPARE_PREVIOUS_PLANT_ORDER
    for(int f=0;f<80;++f){
        Chunk_Manager w;w.loaded.insert({0,0,0});w.blocks[soil]=Block_Types::Farmland_Wet;w.blocks[pos]=Block_Types::Wheat_Crop_3;
        Crop_Manager c;c.plant(pos,Crop_Kind::Wheat);const auto old=c.serialize();
        bool ok=false;fault(f,[&]{ok=c.plant_world(pos,Crop_Kind::Wheat,w,true);});
        check(ok?(w.blocks[pos]==Block_Types::Wheat_Crop_0&&c.size()==1):(w.blocks[pos]==Block_Types::Wheat_Crop_3&&c.serialize()==old),"mature replant fault preserves previous crop");
    }
    {Chunk_Manager w;w.loaded.insert({0,0,0});w.blocks[soil]=Block_Types::Farmland;w.blocks[pos]=Block_Types::Wheat_Crop_3;Crop_Manager c;w.reject_edit=true;
     check(!c.plant_world(pos,Crop_Kind::Wheat,w,true)&&c.serialize().empty()&&w.blocks[pos]==Block_Types::Wheat_Crop_3,"replant rejected grid leaves mature crop");
     w.reject_edit=false;check(!c.plant_world(pos,Crop_Kind::Potato,w,true)&&c.plant_world(pos,Crop_Kind::Wheat,w,true)&&!c.plant_world(pos,Crop_Kind::Wheat,w,true),"replant admits only matching mature crop once");}
    {Chunk_Manager w;w.loaded.insert({0,0,0});w.blocks[soil]=Block_Types::Farmland;Crop_Manager c;w.reject_edit=true;
     check(!c.plant_world(pos,Crop_Kind::Potato,w)&&c.serialize().empty()&&w.get_block_world(1,2,1)==Block_Types::Air,"rejected grid rolls back both indices");
     w.reject_edit=false;check(c.plant_world(pos,Crop_Kind::Potato,w)&&!c.plant_world(pos,Crop_Kind::Potato,w),"duplicate planting rejected");}
    {Chunk_Manager w;w.loaded.insert({0,1,0});Crop_Manager c;Sapling_Manager s;
     check(!c.plant_world({1,32,1},Crop_Kind::Wheat,w)&&!s.plant_world({1,32,1},Block_Types::Spruce_Sapling,w)&&w.unloaded_reads==0,"unloaded support rejected");}
#endif
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}
