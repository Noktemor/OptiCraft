#include "world/logic/Cart_Overhead_Intake.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/transport/Rail_Carts.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include <chrono>
#include <thread>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using E=Block_Entity_Type;using V=glm::vec3;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Item_Stack named(B b,int n,const char* label){Item_Stack s{b,n};s.custom_name=label;return s;}
static int count(const Block_Entity&e,const char* name){int n=0;for(const auto&s:e.slots)if(s.custom_name==name)n+=s.count;return n;}
static int count(const Dropped_Item_Manager& d,const char* name){int n=0;for(auto&i:d.get_items())if(!i.shattered&&i.stack.custom_name==name)n+=i.stack.count;return n;}
static void seed(Dropped_Item_Manager&d){
    d.spawn(named(B::Dirt,3,"Full roof"),{8.5f,9.01f,8.5f},{},0);
    d.spawn(named(B::Stick,2,"Seam"),{9.02f,9.01f,8.5f},{},0);
    d.spawn(named(B::Carrot,4,"Farmland"),{16.5f,8.95f,8.5f},{},0);
    d.spawn(named(B::Gravel,5,"Lower slab"),{24.5f,8.51f,8.5f},{},0);
    d.spawn(named(B::Stone,6,"Two layers"),{8.5f,10.01f,16.5f},{},0);
    d.spawn(named(B::Sand,7,"Ordinary hopper"),{24.5f,9.01f,16.5f},{},0);
}
static void native(Chunk_Manager&world){
    using Cart_Overhead_Intake::top;ck(top(B::Stone,0)==1.f&&top(B::Farmland_Wet,0)==.9375f&&top(B::Soul_Sand,0)==.875f&&top(B::Stone_Slab,0)==.5f&&top(B::Stone_Slab,Half_Block::upper_bit)==1.f&&!top(B::Torch,0),"five precise support tops and thin control");
    Dropped_Item_Manager d;seed(d);auto a=Block_Entity::make(E::Hopper),b=Block_Entity::make(E::Hopper),c=Block_Entity::make(E::Hopper),two=Block_Entity::make(E::Hopper),ordinary=Block_Entity::make(E::Hopper);
    auto index=d.hopper_index();
    ck(d.collect_cart_hopper({8.5f,7.08f,8.5f},a,index,&world)&&count(a,"Full roof")==3&&count(a,"Seam")==2,"full and two-column seam");
    ck(d.collect_cart_hopper({16.5f,7.08f,8.5f},b,index,&world)&&count(b,"Farmland")==4,"farm material");
    ck(d.collect_cart_hopper({24.5f,7.08f,8.5f},c,index,&world)&&count(c,"Lower slab")==5,"lower slab");
    ck(!d.collect_cart_hopper({8.5f,7.08f,16.5f},two,index,&world)&&count(d,"Two layers")==6,"second layer excluded");
    ck(!d.collect_hopper({24,7,16},ordinary,index,&world)&&count(d,"Ordinary hopper")==7,"normal hopper cannot reach through roof");
    Dropped_Item_Manager partial;partial.spawn(named(B::Dirt,7,"Cap"),{8.5f,9.01f,8.5f},{},0);
    auto full=Block_Entity::make(E::Hopper);for(auto& slot:full.slots)slot={B::Stone,64};full.slots[0]=named(B::Dirt,59,"Cap");
    ck(partial.collect_cart_hopper({8.5f,7.08f,8.5f},full,partial.hopper_index(),&world)&&count(full,"Cap")==64&&count(partial,"Cap")==2,"partial capacity exact");
    Dropped_Item_Manager unsupported;unsupported.spawn(named(B::Dirt,2,"Air"),{16.5f,9.01f,16.5f},{},0);unsupported.spawn(named(B::Dirt,2,"Unknown"),{1000.5f,9.01f,1000.5f},{},0);
    auto empty=Block_Entity::make(E::Hopper);
    ck(!unsupported.collect_cart_hopper({16.5f,7.08f,16.5f},empty,unsupported.hopper_index(),&world)&&!unsupported.collect_cart_hopper({1000.5f,7.08f,1000.5f},empty,unsupported.hopper_index(),&world),"air and unknown controls");
    std::cout<<"PASS real overhead, seam, slab, farmland, partial, ordinary/second layer/unknown controls\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string mode=argv[1];auto root=fs::path(argv[2]);
    World_File f(root/"world.json");auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();const auto stored=root/("block_entities_"+key+".json");
    if(mode=="verify"){
        Rail_Carts carts;ck(carts.open(root/"rail_carts_superflat.txt")&&carts.carts().size()==4,"four carts");
        const auto& c=carts.carts();ck(c[0].cargo&&count(*c[0].cargo,"Full roof")==3&&count(*c[0].cargo,"Seam")==2,"full plus seam");
        ck(c[1].cargo&&count(*c[1].cargo,"Farmland")==4,"farmland");ck(c[2].cargo&&count(*c[2].cargo,"Lower slab")==5,"slab");ck(c[3].cargo&&count(*c[3].cargo,"Two layers")==0,"two layers blocked");
        Block_Entity_Map map;ck(Block_Entity_Store::load(stored,map)&&map.contains(glm::ivec3(24,7,16)),"stationary hopper");ck(count(map.at({24,7,16}),"Ordinary hopper")==0,"normal hopper stayed empty");
        std::ifstream in(root/"dropped_items_superflat.txt");Dropped_Item_Manager d;ck(in&&d.load(in),"physical drops");
        ck(count(d,"Full roof")==0&&count(d,"Seam")==0&&count(d,"Farmland")==0&&count(d,"Lower slab")==0&&count(d,"Two layers")==6&&count(d,"Ordinary hopper")==7,"exact items");
        std::cout<<"PASS 14 items harvested through 1 layer, 13 protected by controls\n";return 0;
    }
    ck((mode=="seed"||mode=="native")&&fs::create_directories(root),"fresh fixture");World_Settings s;s.name="Cart overhead intake";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=20.5f;s.player_y=8.f;s.player_z=20.5f;s.game_rules.random_tick_speed=0;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    for(auto p:{glm::ivec3(8,7,8),glm::ivec3(16,7,8),glm::ivec3(24,7,8),glm::ivec3(8,7,16)})grid.set(p.x,p.y,p.z,B::Mine_Rail);
    grid.set(8,8,8,B::Stone);grid.set(9,8,8,B::Stone);grid.set(16,8,8,B::Farmland_Wet);grid.set(24,8,8,B::Stone_Slab);
    grid.set(8,8,16,B::Stone);grid.set(8,9,16,B::Stone);grid.set(24,7,16,B::Hopper);grid.set(24,8,16,B::Stone);
    Block_Entity_Map map;map.emplace(glm::ivec3(24,7,16),Block_Entity::make(E::Hopper));
    ck(f.save_chunk(0,0,0,key,grid)&&f.flush_chunks(key)&&Block_Entity_Store::save(stored,map),"grid");
    if(mode=="native"){
        Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
        for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
        ck(w.is_chunk_loaded(0,0,0),"resident");native(w);return 0;
    }
    Rail_Carts carts;for(auto p:{glm::ivec3(8,7,8),glm::ivec3(16,7,8),glm::ivec3(24,7,8),glm::ivec3(8,7,16)})ck(carts.spawn(p,0,false,false,true),"cart");
    std::ofstream rail(root/"rail_carts_superflat.txt");carts.write(rail);ck(bool(rail),"carts");
    Dropped_Item_Manager d;seed(d);std::ofstream out(root/"dropped_items_superflat.txt");d.save(out);ck(bool(out),"drops");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
