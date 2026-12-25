#include "mobs/Mobs_Update.h"
#include "mobs/Rabbit_Crop_Raid.h"
#include "mobs/Wild_Mob_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/crafting/Crop_Manager.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using K=Aquatic::Kind;using namespace std::chrono_literals;namespace R=Rabbit_Crop_Raid;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr glm::ivec3 target{11,705,10},young{12,705,10},wheat{10,705,12},unsupported{14,705,10},behind_wall{26,705,24};
static std::string rabbit(glm::vec3 pos,bool baby=false){
    W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(K::Rabbit);r.position=pos;r.hp=Aquatic::get(K::Rabbit).hp;r.custom_name="Garden Rabbit";
    if(baby)r.pet.baby=Pets::grow_ticks;
    std::ostringstream out;out<<W::magic<<'\n';W::write(out,r);return out.str();
}
static B at(Chunk_Manager& w,glm::ivec3 p){return w.get_block_world(p.x,p.y,p.z);}
static void row(const Crop_Manager& crops,bool exact){
    std::istringstream in(crops.serialize());std::string line;bool found=false;
    while(std::getline(in,line)){std::istringstream r(line);int x,y,z,k;float progress,total;
        if(!(r>>x>>y>>z>>k>>progress>>total)||glm::ivec3(x,y,z)!=target)continue;
        ck(!found&&k==int(Crop_Kind::Carrot)&&total>0&&progress>=total*.5f&&progress<total*.75f,"regrowth record");
        if(exact)ck(std::abs(progress-total*.5f)<.001f,"exact stage-two progress");
        found=true;
    }ck(found,"durable growth record");
}
static unsigned advance(Mobs_Update& mobs,Chunk_Manager& w,Crop_Manager& crops,Dropped_Item_Manager& drops,glm::vec3 player,unsigned ticks,bool stop_on_raid){
    Mob_Player_View view;view.position=player;view.overworld=true;view.survival=true;view.spawn_radius=20.f;
    unsigned count=0;for(unsigned i=0;i<ticks;++i){
        const auto r=mobs.update_tick(.05f,view,w,drops,&crops);count+=r.rabbit_crop_count;
        if(r.rabbit_crop_count&&stop_on_raid)break;
    }return count;
}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto mode=argc==2?std::string("native"):argv[1];const std::filesystem::path root=argv[argc-1];const bool verify=mode=="verify";
    if(!verify)ck(std::filesystem::create_directory(root),"fresh world");
    World_File file(root/"world.json");World_Settings s;s.name="Rabbit garden";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=19.5f;s.player_y=705;s.player_z=10.5f;
    if(verify)ck(file.load(s),"saved settings");else ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    if(!verify){
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        for(auto p:{target,young,wheat,behind_wall})b.set(p.x,0,p.z,B::Farmland_Wet);
        b.set(target.x,1,target.z,B::Carrot_Crop_3);b.set(young.x,1,young.z,B::Carrot_Crop_2);b.set(wheat.x,1,wheat.z,B::Wheat_Crop_3);b.set(unsupported.x,1,unsupported.z,B::Carrot_Crop_3);b.set(behind_wall.x,1,behind_wall.z,B::Carrot_Crop_3);
        for(int t=20;t<=29;++t)for(int y=1;y<=3;++y){b.set(20,y,t,B::Stone);b.set(29,y,t,B::Stone);b.set(t,y,20,B::Stone);b.set(t,y,29,B::Stone);b.set(24,y,t,B::Stone);}
        ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"garden fixture");
    }
    if(mode=="seed"){
        std::ofstream out(root/"wild_mobs.txt");out<<rabbit({8.5f,705,10.5f});ck(bool(out),"seed actual wild rabbit");
        std::cout<<"PASS seeded mature, immature and wheat controls, adult rabbit.\n";return 0;
    }
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(19.5f,705,10.5f);std::this_thread::sleep_for(8ms);}
    ck(w.is_chunk_loaded(0,22,0),"resident");
    auto controls=[&](){ck(at(w,young)==B::Carrot_Crop_2&&at(w,wheat)==B::Wheat_Crop_3&&Crop_Manager::is_farmland(at(w,target-glm::ivec3(0,1,0)))&&at(w,behind_wall)==B::Carrot_Crop_3,"other crops and soil intact");};
    if(verify){
        ck(at(w,target)==B::Carrot_Crop_2,"actual paid bite to stage2");controls();
        std::ifstream in(root/"crops.txt");ck(bool(in),"saved crops");Crop_Manager c;c.deserialize(std::string(std::istreambuf_iterator<char>(in),{}));row(c,false);
        std::ifstream di(root/"dropped_items.txt");if(di){Dropped_Item_Manager d;ck(d.load(di),"drops");for(auto& a:d.get_items())ck(a.stack.type!=B::Carrot,"no phantom carrot");}
        std::cout<<"PASS exact saved nibbled crop, growth record, no item duplication.\n";return 0;
    }
    auto read=[&](glm::ivec3 p)->std::optional<B>{const auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);if(!w.is_chunk_loaded(c.x,c.y,c.z))return{};return at(w,p);};
    ck(R::target({8.5f,705,10.5f},read,[](auto){return true;})==target,"nearest mature carrot");
    ck(!R::target({8.5f,705,10.5f},read,[](auto){return false;}),"blocked visibility");
    Crop_Manager crops;ck(!crops.rabbit_nibble(young,w)&&!crops.rabbit_nibble(wheat,w)&&!crops.rabbit_nibble(unsupported,w)&&!crops.rabbit_nibble({2048,705,2048},w)&&crops.size()==0,"crop owner rejects immature, wrong, unsupported, unloaded");
    Dropped_Item_Manager drops;Mobs_Update mobs;std::istringstream in(rabbit({8.5f,705,10.5f}));mobs.load_wild(in);
    ck(advance(mobs,w,crops,drops,{19.5f,705,10.5f},240,true)==1,"actual rabbit approaches and bites");
    ck(at(w,target)==B::Carrot_Crop_2&&!crops.rabbit_nibble(target,w),"one stage consumed");row(crops,true);controls();
    ck(advance(mobs,w,crops,drops,{19.5f,705,10.5f},30,false)==0,"no rapid repeat");
    for(auto& a:drops.get_items())ck(a.stack.type!=B::Carrot,"no carrot created");
    Crop_Manager restored;restored.deserialize(crops.serialize());row(restored,true);
    stop=std::chrono::steady_clock::now()+20s;while(!w.light_stable_for_simulation()&&std::chrono::steady_clock::now()<stop){w.update_player_position(19.5f,705,10.5f);std::this_thread::sleep_for(8ms);}
    ck(w.light_stable_for_simulation(),"light ready");std::vector<glm::ivec3> changed;
    restored.update(1000.f,w,changed,false);ck(at(w,target)==B::Carrot_Crop_3,"ordinary regrowth after reload");
    Mobs_Update baby;std::istringstream bi(rabbit({9.5f,705,10.5f},true));baby.load_wild(bi);
    ck(advance(baby,w,restored,drops,{19.5f,705,10.5f},90,false)==0&&at(w,target)==B::Carrot_Crop_3,"baby does not raid");
    Mobs_Update wall;std::istringstream wi(rabbit({22.5f,705,24.5f}));wall.load_wild(wi);
    ck(advance(wall,w,restored,drops,{15.5f,705,20.5f},180,false)==0&&at(w,behind_wall)==B::Carrot_Crop_3,"wall prevents raid");
    std::cout<<"PASS actual approach, bite, cooldown, exact saved progress, ordinary regrowth, baby and wall controls.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
