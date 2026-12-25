#include "world/crafting/Leaf_Decay.h"
#include "world/crafting/Crop_Manager.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/chunks/Chunk.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <chrono>
#include <thread>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;namespace D=Leaf_Decay;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V origin{8,6,10},boundary{31,6,20},user_leaf{8,6,11},live_log{16,6,10},live_leaf{15,6,10};
static void support_controls(){
    auto read=[](V p)->std::optional<B>{
        if(p.y||p.z||p.x<1||p.x>6)return B::Air;
        return p.x==6?B::Birch_Log:B::Oak_Leaf;
    };
    ck(D::support({0,0,0},read)==D::Support::Attached,"six-step other species support");
    auto missing=[&](V p)->std::optional<B>{if(p==V{6,0,0})return {};return read(p);};
    ck(D::support({0,0,0},missing)==D::Support::Unknown,"unknown connected boundary");
    auto removed=[&](V p)->std::optional<B>{if(p==V{6,0,0})return B::Air;return read(p);};
    ck(D::support({0,0,0},removed)==D::Support::Detached,"known no support");
    ck(D::support({0,0,0},[](V p)->std::optional<B>{return p==V{1,1,0}?B::Oak_Log:B::Air;})==D::Support::Detached,"diagonal no direct connection");
    ck(D::offsets.size()==4990&&D::count_for(6)==376,"exact scan cardinality");
    auto palm=[](V p)->std::optional<B>{if(p.y||p.z||p.x<1||p.x>15)return B::Air;return p.x==15?B::Palm_Log:B::Palm_Leaves;};
    ck(D::support({0,0,0},palm,D::reach(B::Palm_Leaves))==D::Support::Attached,"long intact palm frond");
}
template<class Get,class Meta>
static void verify(Get get,Meta meta,bool cross){
    ck(get(origin)==B::Air,"cut log gone");
    // The main live tree reaches 6 links through 15..10; the two unsupported
    // leaves 9 and (8,9) are separated from it by an air gap at x=10.
    ck(get({9,6,10})==B::Air&&get({8,6,9})==B::Air&&get({8,6,8})==B::Air,"detached leaves and propagation");
    ck(get(live_log)==B::Birch_Log&&get(live_leaf)==B::Birch_Leaves&&get({14,6,10})==B::Birch_Leaves,"live canopy retained");
    ck(get(user_leaf)==B::Oak_Leaf&&(meta(user_leaf)&D::persistent_bit),"player-placed persistent leaf");
    if(cross){
        ck(get(boundary)==B::Air&&get({32,6,20})==B::Air&&get({33,6,20})==B::Air,"cross-section decay");
    }
}
static void make_grid(Chunk_Block_Grid& b,int cx,bool native){
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
    auto set=[&](V p,B type,uint8_t m=0){if(p.x/32!=cx)return;const auto x=p.x-cx*32;b.set(x,p.y,p.z,type);if(m)b.set_meta(x,p.y,p.z,m);};
    set(origin,B::Oak_Log);set({9,6,10},B::Oak_Leaf);set({10,6,10},B::Air);
    set({8,6,9},B::Oak_Leaf);set({8,6,8},B::Oak_Leaf);
    set(live_log,B::Birch_Log);set(live_leaf,B::Birch_Leaves);set({14,6,10},B::Birch_Leaves);
    if(native)set(user_leaf,B::Air);else set(user_leaf,B::Oak_Leaf,D::persistent_bit);
    if(native){
        set(boundary,B::Jungle_Log);set({32,6,20},B::Jungle_Leaves);set({33,6,20},B::Jungle_Leaves);
    }
}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    support_controls();
    const auto path=std::filesystem::absolute(argv[1]);const std::string mode=argc==3?argv[2]:"native";
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);
    gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    World_File f(path/"world.json");
    if(mode=="verify"){
        Chunk_Block_Grid b;ck(f.load_chunk(0,0,0,key,b),"saved section");
        verify([&](V p){return b.get(p.x,p.y,p.z);},[&](V p){return b.get_meta(p.x,p.y,p.z);},false);
        std::ifstream saved(path/"dropped_items_superflat.txt");Dropped_Item_Manager drops;
        if(saved)ck(drops.load(saved),"saved drops");
        for(const auto& item:drops.get_items())ck(!D::leaf(item.stack.type)&&item.experience==0,"no free leaf blocks or XP");
        std::cout<<"PASS persisted detached leaves, live canopy, placed leaf\n";return 0;
    }
    ck(mode=="native"||mode=="seed","mode");ck(std::filesystem::create_directories(path),"fresh world");
    World_Settings s;s.name="Foliage";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;
    s.player_x=8.5f;s.player_y=7.f;s.player_z=10.5f;s.day_time=.75f;ck(f.save(s),"settings");
    for(int cx=0;cx<=(mode=="native"?1:0);++cx){Chunk_Block_Grid b;make_grid(b,cx,mode=="native");ck(f.save_chunk(cx,0,0,key,b),"section");}
    ck(f.flush_chunks(key),"flush");if(mode=="seed")return 0;
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    const auto stop=std::chrono::steady_clock::now()+40s;
    while((!w.is_chunk_loaded(0,0,0)||!w.is_chunk_loaded(1,0,0))&&std::chrono::steady_clock::now()<stop){w.update_player_position(25.5f,7,18.5f);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0)&&w.is_chunk_loaded(1,0,0),"resident cross-section");
    ck(w.place_player_block_world(user_leaf,B::Oak_Leaf,0),"actual player placement path");
    ck(w.get_block_meta_world(user_leaf.x,user_leaf.y,user_leaf.z)&D::persistent_bit,"persistent provenance");
    Crop_Manager crops;Dropped_Item_Manager drops;std::vector<V> changed;
    auto prepare=[&](V p){ck(w.set_block_world(p.x,p.y,p.z,B::Air),"cut log");crops.notify_tree_removed(p,w,true);};
    prepare(origin);prepare(boundary);
    crops.tick_leaf_decay(.25f,w,drops,changed);
    ck(crops.leaf_pending()>0,"paced work not exhausted in a tick");
    const auto saved=crops.serialize();ck(saved.find("L ")!=std::string::npos,"partial scans serialized");
    Crop_Manager recovered;recovered.deserialize(saved);ck(recovered.leaf_pending()==crops.leaf_pending(),"exact pending recovery");
    for(int i=0;i<100&&recovered.leaf_pending();++i){
        const auto before=changed.size();recovered.tick_leaf_decay(.25f,w,drops,changed);
        ck(changed.size()-before<=D::check_budget,"per-phase decay budget");
    }
    auto get=[&](V p){return w.get_block_world(p.x,p.y,p.z);};
    auto meta=[&](V p){return w.get_block_meta_world(p.x,p.y,p.z);};verify(get,meta,true);
    // Missing sections may retain a small number of deferred records, but
    // all loaded affected foliage should be settled without extra mutations.
    const auto count=changed.size();ck(count==5,"exact detached cells");
    for(int i=0;i<20;++i)recovered.tick_leaf_decay(.25f,w,drops,changed);
    ck(changed.size()==count,"no repeat decay");
    for(const auto& item:drops.get_items())ck(!D::leaf(item.stack.type)&&item.experience==0,"no leaf block or XP");
    std::cout<<"PASS actual 5 detached cells, persistent and living canopy retained, cross-section, pending save/reload\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
