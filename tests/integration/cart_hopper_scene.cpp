#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/transport/Rail_Carts.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using E=Block_Entity_Type;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Item_Stack named(B b,int n,const char* label){Item_Stack s{b,n};s.custom_name=label;return s;}
static int count(const Block_Entity&e,const char* name){int n=0;for(const auto&s:e.slots)if(s.custom_name==name)n+=s.count;return n;}
static int count(const Dropped_Item_Manager& d,const char* name){int n=0;for(const auto&i:d.get_items())if(i.stack.custom_name==name)n+=i.stack.count;return n;}
static void native(){
    auto h=Block_Entity::make(E::Hopper);Dropped_Item_Manager d;
    d.spawn(named(B::Dirt,3,"Centre"),{8.25f,7.f,8.5f},{},0);
    d.spawn(named(B::Stone,2,"Edge"),{9.0f,7.f,8.5f},{},0);
    d.spawn(named(B::Dirt,4,"Outside"),{9.03f,7.f,8.5f},{},0);
    d.spawn(named(B::Dirt,5,"Above"),{8.25f,8.30f,8.5f},{},0);
    d.spawn(named(B::Stick,6,"Below"),{8.25f,6.6f,8.5f},{},0);
    ck(d.collect_cart_hopper({8.25f,7.08f,8.5f},h,d.hopper_index()),"intake");
    ck(count(h,"Centre")==3&&count(h,"Edge")==2&&count(d,"Centre")==0&&count(d,"Edge")==0,"positive overlap and cross-cell no duplicate");
    ck(count(d,"Outside")==4&&count(d,"Above")==5&&count(d,"Below")==6,"outside controls");
    auto full=Block_Entity::make(E::Hopper);for(auto& s:full.slots)s={B::Stone,64};full.slots[0]=named(B::Dirt,63,"Partial");
    Dropped_Item_Manager partial;partial.spawn(named(B::Dirt,3,"Partial"),{8.25f,7.f,8.5f},{},0);
    ck(partial.collect_cart_hopper({8.25f,7.08f,8.5f},full,partial.hopper_index()),"partially filled");
    ck(count(full,"Partial")==64&&count(partial,"Partial")==2,"partial conservation");
    std::cout<<"PASS fractional actual intake, cross-cell index, upper/lower controls, partial capacity.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];
    if(mode=="native"){native();return 0;}
    World_File file(root/"world.json");World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();const auto stored=root/("block_entities_"+key+".json");
    if(mode=="verify"){
        Rail_Carts carts;ck(carts.open(root/"rail_carts_superflat.txt")&&carts.carts().size()==3,"three carts");
        const auto& c=carts.carts();
        ck(c[0].derailed&&c[0].hopper&&count(*c[0].cargo,"Near")==3&&count(*c[0].cargo,"Outside")==0,"offrail actual collection");
        ck(c[1].derailed&&c[1].cargo&&count(*c[1].cargo,"Unload")==0,"offrail cargo emptied");
        ck(!c[2].derailed&&c[2].hopper&&count(*c[2].cargo,"Rail near")==2,"on-track loose collection preserved");
        Block_Entity_Map map;ck(Block_Entity_Store::load(stored,map),"world hopper");
        const auto it=map.find({16,6,8});ck(it!=map.end()&&count(it->second,"Unload")==2,"stationary hopper received two");
        std::ifstream in(root/"dropped_items_superflat.txt");Dropped_Item_Manager d;ck(in&&d.load(in),"saved drops");
        ck(count(d,"Near")==0&&count(d,"Rail near")==0&&count(d,"Outside")==4,"outside stack preserved");
        std::cout<<"PASS actual on/offrail loose items and stationary unloading, exact three/two/two/four conservation.\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh");
    World_Settings w;w.name="Offrail hopper";w.seed=31337;w.generation_algorithm=9;w.hydrology_revision=2;w.dimension="superflat";w.game_mode="creative";w.difficulty=0;
    w.has_player_position=true;w.player_x=20.5f;w.player_y=8.f;w.player_z=18.5f;w.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(w),"world");
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    Block_Entity_Map map;grid.set(16,6,8,B::Hopper);grid.set(24,7,8,B::Mine_Rail);map.emplace(glm::ivec3{16,6,8},Block_Entity::make(E::Hopper));
    ck(file.save_chunk(0,0,0,key,grid)&&file.flush_chunks(key)&&Block_Entity_Store::save(stored,map),"grid and hopper");
    Rail_Carts carts;ck(carts.spawn({8,7,8},0,false,false,true)&&carts.spawn({16,7,8},0,true)&&carts.spawn({24,7,8},0,false,false,true),"three carts");
    carts.carts()[1].cargo->slots[0]=named(B::Gold_Ingot,2,"Unload");
    std::ofstream c(root/"rail_carts_superflat.txt");carts.write(c);ck(bool(c),"carts");
    Dropped_Item_Manager d;d.spawn(named(B::Dirt,3,"Near"),{8.9f,7.08f,8.5f},{},0);d.spawn(named(B::Dirt,4,"Outside"),{9.8f,7.08f,8.5f},{},0);d.spawn(named(B::Gravel,2,"Rail near"),{24.9f,7.08f,8.5f},{},0);
    std::ofstream out(root/"dropped_items_superflat.txt");d.save(out);ck(bool(out),"drops");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
