#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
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
#include <stdexcept>
#include <iostream>
using B=Block_Types;namespace W=Wild_Mob_Save;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr int xs[]={2,6,10,14,18,22,26,30};
static constexpr int z=8;
static constexpr const char* names[]={"Falling pig","Falling cow","Falling lamb","Falling chicken","Falling skeleton","Falling horse","Standing pig","Water cow"};
static bool tramples(unsigned i){return i==0||i==1||i==4||i==5;}
static void records(std::ostream& out){
    out<<W::magic<<'\n';
    for(unsigned i=0;i<8;++i){
        W::Record r;r.group=i==0||i==6?W::Group::Pig:i==4?W::Group::Hostile:i==5?W::Group::Horse:W::Group::Passive;
        r.kind=i==2?unsigned(Passive_Kind::Sheep):i==3?unsigned(Passive_Kind::Chicken):i==4?unsigned(Hostile_Kind::Skeleton):0;
        r.tier=2;r.hp=i==5?20:i==4?16:i==2?8:i==3?4:10;r.custom_name=names[i];
        r.position={xs[i]+.5f,i==6?7.f:11.f,z+.5f};
        if(i==2)r.breeding.make_baby();
        W::write(out,r);
    }
}
template<class Get> static void verify_world(Get&& get,const Dropped_Item_Manager& drops){
    for(unsigned i=0;i<8;++i){
        if(i==5){
            unsigned converted=0;
            for(int xx=22;xx<=23;++xx)for(int zz=8;zz<=9;++zz){
                const auto floor=get(xx,6,zz),plant=get(xx,7,zz);
                if(floor==B::Dirt){ck(plant==B::Air,"horse crop removed");++converted;}
                else ck(Crop_Manager::is_farmland(floor)&&plant==B::Wheat_Crop_3,"other horse pen tiles untouched");
            }
            std::cout<<"Horse transformed "<<converted<<" cells\n";ck(converted==1,"one horse contact");continue;
        }
        const auto floor=get(xs[i],6,z),plant=get(xs[i],7,z);
        std::cout<<names[i]<<" soil "<<unsigned(floor)<<" plant "<<unsigned(plant)<<'\n';
        if(tramples(i))ck(floor==B::Dirt&&plant==B::Air,"adult actual fall destroys crop and soil");
        else ck(Crop_Manager::is_farmland(floor)&&plant==(i==7?B::Water:B::Wheat_Crop_3),"baby/chicken/standing/water controls retained");
    }
    int wheat=0,seeds=0;
    for(const auto& item:drops.get_items()){
        ck(item.experience==0,"environmental crops do not award XP");
        if(item.stack.type==B::Wheat)wheat+=item.stack.count;
        if(item.stack.type==B::Wheat_Seeds)seeds+=item.stack.count;
    }
    ck(wheat==4&&seeds>=4&&seeds<=12,"one mature crop loot for each actual fall");
    std::cout<<"PASS four soil/crop edits, "<<wheat<<" wheat and "<<seeds<<" seeds, four unaffected controls.\n";
}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];const std::string mode=argc==3?argv[2]:"native";
    World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    World_File f(root/"world.json");
    if(mode=="verify"){
        Chunk_Block_Grid b;ck(f.load_chunk(0,0,0,key,b),"persistent section");
        std::ifstream in(root/"dropped_items_superflat.txt");Dropped_Item_Manager drops;ck(bool(in)&&drops.load(in),"persistent crop drops");
        verify_world([&](int x,int y,int z){return b.get(x,y,z);},drops);return 0;
    }
    ck(mode=="native"||mode=="seed","mode");ck(std::filesystem::create_directories(root),"fresh fixture");
    World_Settings s;s.name="Mob farmland";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=17.5f;s.day_time=.75f;
    ck(f.save(s),"settings");Chunk_Block_Grid b;
    for(int x=0;x<32;++x)for(int zz=0;zz<32;++zz)for(int y=0;y<=6;++y)b.set(x,y,zz,B::Stone);
    for(unsigned i=0;i<8;++i){
        if(i==5){
            for(int xx=21;xx<=24;++xx)for(int zz=7;zz<=10;++zz){
                if(xx==21||xx==24||zz==7||zz==10){
                    for(int yy=7;yy<=13;++yy)b.set(xx,yy,zz,B::Stone);
                }else{b.set(xx,6,zz,B::Farmland_Wet);b.set(xx,7,zz,B::Wheat_Crop_3);}
            }
            continue;
        }
        b.set(xs[i],6,z,B::Farmland_Wet);b.set(xs[i],7,z,i==7?B::Water:B::Wheat_Crop_3);
        for(auto d:std::array<glm::ivec2,4>{{{1,0},{-1,0},{0,1},{0,-1}}})
            for(int yy=7;yy<=13;++yy)b.set(xs[i]+d.x,yy,z+d.y,B::Stone);
        if(i==6)b.set(xs[i],8,z,B::Stone); // standing control cannot jump upward
    }
    ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"section");
    if(mode=="seed"){
        std::ofstream mobs(root/"wild_mobs_superflat.txt");records(mobs);ck(bool(mobs),"fixture records");return 0;
    }
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(f,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_vertical_radius(1);
    auto until=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){w.update_player_position(16.5f,7,17.5f);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;Crop_Manager crops;
    std::stringstream seed;records(seed);mobs.load_wild(seed);
    Mob_Player_View p;p.position={16.5f,7,17.5f};p.difficulty=0;p.overworld=false;p.survival=false;p.spawn_radius=32;p.night=true;p.sky_brightness=0;
    unsigned edits=0;
    for(int i=0;i<100;++i){
        mobs.update_frame(.05f,p,[](auto){return false;},w,&drops);
        auto r=mobs.update_tick(.05f,p,w,drops,&crops);edits+=r.trampled_crop_edits.size();
    }
    std::cout<<"Owner edit count "<<edits<<'\n';
    verify_world([&](int x,int y,int z){return w.get_block_world(x,y,z);},drops);ck(edits==8,"exact two changed cells per adult impact");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
