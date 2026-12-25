#include "mobs/village/Village_Farming.h"
#include "mobs/village/Village_System.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <thread>
namespace fs=std::filesystem;using B=Block_Types;using V=glm::vec3;using I=glm::ivec3;namespace S=Village_Seeds;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V player{9.5f,705,13.5f},farmer{9.5f,705,10.5f},other{19.5f,705,10.5f};
static constexpr I job{8,705,10},a{10,705,12},b{11,705,12};
static const std::string residents="VILLAGE_1 3\nR 1 9.5 705 10.5 1 0 0 0 0 8 705 10 1 600 20 0\nR 2 19.5 705 10.5 0 0 0 0 0 0 0 0 0 600 20 0\n";
static void rules(){
    unsigned count=0;
    for(size_t i=0;i<4;++i)for(unsigned n=0;n<=S::capacity;++n)for(int input=1;input<=64;++input){
        S::Stock s;s.count[i]=n;Item_Stack item{S::types[i],input};bool took=s.take(item);int left=item.is_empty()?0:item.count;
        ck(s.count[i]+left==n+input&&s.count[i]<=S::capacity&&took==(left<input),"exact stock balance");
        std::ostringstream o;s.write(o,1);auto raw=o.str();if(!raw.empty()){S::Stock loaded;uint64_t id;std::istringstream in(raw.substr(2));ck(S::Stock::read(in,id,loaded)&&id==1&&loaded.count==s.count,"stock round trip");}
        ++count;
    }
    for(auto str:{"0 1 0 0 0","1 0 0 0 0","1 5 0 0 0","1 1 0 0 0 3","1 1 0 0 -1"}){
        S::Stock s;s.count[0]=2;uint64_t id;std::istringstream row(str);ck(!S::Stock::read(row,id,s)&&s.count[0]==2,"bad seed record");
    }
    std::cout<<"PASS "<<count<<" stock balances and save records\n";
}
static S::Stock stock(const Village_System& v,uint64_t wanted){
    std::istringstream in(v.serialize());std::string line;while(std::getline(in,line))if(line.starts_with("P ")){S::Stock s;uint64_t id;std::istringstream row(line.substr(2));ck(S::Stock::read(row,id,s),"valid owner record");if(id==wanted)return s;}return {};
}
static void drop(Dropped_Item_Manager& d,V at,B type,int count){
    std::array<Item_Stack,1> items={Item_Stack{type,count}};std::function<void()> pub;
    ck(d.prepare_stack_batch(items,at,{0,0,0},0,pub)&&bool(pub),"drop");pub();
}
static int quantity(Dropped_Item_Manager& d,B type){int n=0;for(const auto& i:d.get_items())if(i.stack.type==type)n+=i.stack.count;return n;}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");rules();std::string mode=argv[1];fs::path root=argv[2];World_File f(root/"world.json");
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    if(mode=="verify"){
        Chunk_Block_Grid g;ck(f.load_chunk(0,22,0,key,g),"saved farmland");ck(g.get(a.x,1,a.z)==B::Wheat_Crop_0&&g.get(b.x,1,b.z)==B::Air,"one seed one plant, other plot empty");
        std::ifstream in(root/"villagers.txt"),items(root/"dropped_items.txt");ck(bool(in)&&bool(items),"durable owners");Village_System v;v.deserialize(std::string(std::istreambuf_iterator<char>(in),{}));Dropped_Item_Manager d;ck(d.load(items)&&quantity(d,B::Wheat_Seeds)==0,"no duplicate seed");ck(stock(v,1).count[0]==0,"stock spent");
        std::cout<<"PASS actual one physical seed, one planted wheat, other field empty.\n";return 0;
    }
    ck((mode=="seed"||mode=="native")&&fs::create_directories(root),"fresh");World_Settings s;s.name="Farmer seeds";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.game_rules.random_tick_speed=0;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
    Chunk_Block_Grid room;for(int x=0;x<32;++x)for(int z=0;z<32;++z)room.set(x,0,z,B::Stone);
    room.set(job.x,1,job.z,B::Composter);room.set(a.x,0,a.z,B::Farmland_Wet);room.set(b.x,0,b.z,B::Farmland_Wet);room.set(10,0,11,B::Water);room.set(9,1,12,B::Glowstone);room.set(12,1,12,B::Glowstone);
    ck(f.save_chunk(0,22,0,key,room)&&f.flush_chunks(key),"farm");
    if(mode=="seed"){
        std::ofstream villagers(root/"villagers.txt");villagers<<residents;ck(bool(villagers),"residents");
        Dropped_Item_Manager d;drop(d,farmer,B::Wheat_Seeds,1);std::ofstream out(root/"dropped_items.txt");d.save(out);ck(bool(out),"physical seed");return 0;
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int n=0;n<4000&&(!w.is_chunk_loaded(0,22,0)||!Farming_Rules::can_plant(w.get_packed_light_world(a.x,a.y,a.z)));++n){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,22,0)&&Farming_Rules::can_plant(w.get_packed_light_world(a.x,a.y,a.z)),"resident lit soil");
    Crop_Manager crops;S::Stock seeds;ck(!Village_Farming::work_once(w,crops,job,seeds),"no free plant");Item_Stack seed{B::Wheat_Seeds,1};ck(seeds.take(seed)&&seed.is_empty(),"one seed supplied");
    auto p=Village_Farming::work_once(w,crops,job,seeds);ck(p&&p->planted&&p->kind==Crop_Kind::Wheat&&seeds.count[0]==0,"exact successful plant and cost");
    ck(!Village_Farming::work_once(w,crops,job,seeds)&&w.get_block_world(b.x,b.y,b.z)==B::Air,"second plot empty");
    ck(w.set_block_world(a.x,a.y,a.z,B::Wheat_Crop_3),"mature crop");auto h=Village_Farming::work_once(w,crops,job,seeds);
    ck(h&&!h->planted&&h->surplus==1&&h->extra_seed==B::Wheat_Seeds&&w.get_block_world(a.x,a.y,a.z)==B::Wheat_Crop_0,"actual harvest replant with extra seed");
    Village_System v;v.deserialize(residents);Dropped_Item_Manager d;drop(d,farmer,B::Wheat_Seeds,7);drop(d,other,B::Beetroot_Seeds,3);
    ck(v.collect_food(player,w,d)==1&&stock(v,1).count[0]==4&&stock(v,2).count[3]==0&&quantity(d,B::Wheat_Seeds)==3&&quantity(d,B::Beetroot_Seeds)==3,"physical farmer uptake, surplus and nonfarmer control");
    Village_System saved;saved.deserialize(v.serialize()+"P 1 1 0 0 0\nP 2 9 0 0 0\n");ck(stock(saved,1).count[0]==4&&stock(saved,2).count[0]==0,"durable stock");
    std::cout<<"PASS real funded planting, empty control, atomic mature replant, pickup and save\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
