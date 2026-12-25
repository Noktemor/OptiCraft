#include "mobs/village/Village_System.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <iomanip>
#include <thread>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr int y=705,cy=22;
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="seed"){
        ck(std::filesystem::create_directories(root),"fresh world");World_Settings s;s.name="Dispenser snow guardian";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="creative";s.difficulty=0;s.has_player_position=true;s.player_x=10.5f;s.player_y=y;s.player_z=13.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        for(int a:{4,12,20})for(int x=a;x<=a+2;++x)for(int z=7;z<=9;++z)for(int h=1;h<=4;++h)if(x==a||x==a+2||z==7||z==9)b.set(x,h,z,B::Stone);
        ck(f.save_chunk(0,cy,0,key,b)&&f.flush_chunks(key),"floor");
        std::ofstream out(root/"villagers.txt");out<<"VILLAGE_1 100\n";
        for(auto [id,x,hp,code]:{std::array<int,4>{41,5,4,2},{42,13,100,1},{43,21,4,3}})out<<"G "<<id<<" "<<x+.5f<<" "<<y<<" 8.5 "<<x+.5f<<" "<<y<<" 8.5 "<<hp<<" \"\" "<<code<<"\n";
        ck(bool(out),"guardian records");
    }else{
        std::ifstream in(root/"villagers.txt");ck(bool(in),"village file");std::string line;unsigned seen=0;
        while(std::getline(in,line)){std::istringstream row(line);std::string tag,fx;uint64_t id;float v;unsigned code=0;if(!(row>>tag>>id)||tag!="G")continue;if(id<41||id>43)continue;for(int i=0;i<7;++i)ck(bool(row>>v),"guardian positions");ck(bool(row>>std::quoted(fx)>>code),"guardian mask");ck(code==(id==42?1u:3u),"exact mask state");++seen;}
        ck(seen==3,"three guardians retained");
        std::ifstream d(root/"dropped_items.txt");std::string magic;unsigned version,count;ck(bool(d>>magic>>version>>count)&&magic=="OC_DROPS"&&version==1,"drops");unsigned masks=0;while(count--){Dropped_Item item;ck(Dropped_Item_Codec::read(d,item),"drop row");if(item.stack.type==B::Carved_Pumpkin)masks+=item.stack.count;}ck(masks==1,"one physical pumpkin");
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,cy,0);++i){w.update_player_position(10,y,13);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,cy,0),"resident");
    if(mode=="seed"){ck(w.set_block_world(4,y,8,B::Copper_Dispenser,1),"dispenser");auto* e=w.get_block_entity(4,y,8);ck(e,"entity");e->slots[0]={B::Shears,1};ck(w.save_all(),"dispenser owner");}
    else{auto* e=w.get_block_entity(4,y,8);ck(e&&e->slots[0].type==B::Shears&&e->slots[0].damage==1,"one durability");std::cout<<"PASS exact saved mask, one pumpkin and one shears wear.\n";}
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
