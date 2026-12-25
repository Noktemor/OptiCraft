#include "mobs/Mobs_Update.h"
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
#include <thread>
#include <stdexcept>
using B=Block_Types;using K=Hostile_Kind;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Wild_Mob_Save::Record borer(glm::vec3 p,float hp=6,const char* name=""){
    Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(K::StoneBorer);
    r.position=p;r.hp=hp;r.tier=2;r.custom_name=name;return r;
}
static constexpr std::array<glm::ivec3,5> sides{{{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{0,-1,0}}};
static void native(Chunk_Manager&w){
    const glm::ivec3 center(14,7,14);
    const auto put=[&](glm::ivec3 p,B type){ck(w.set_plant_block_world(p,type,0),"fixture edit");};
    const auto at=[&](glm::ivec3 p){return w.get_block_world(p.x,p.y,p.z);};
    for(int mode=0;mode<7;++mode){
        for(auto d:sides)put(center+d,mode==5?B::Cobblestone:B::Stone);
        Mobs_Update owner;Dropped_Item_Manager drops;owner.set_hostiles_enabled(true);
        std::ostringstream os;os<<Wild_Mob_Save::magic<<'\n';Wild_Mob_Save::write(os,borer({14.5f,7,14.5f},mode==2?2:6,mode==1?"Named":""));
        std::istringstream in(os.str());owner.load_wild(in);
        Mob_Player_View v;v.position=mode==4?glm::vec3(14.5f,7,17.5f):glm::vec3(1.5f,7,1.5f);
        v.survival=false;v.overworld=false;v.night=true;v.natural_spawning=false;v.mob_griefing=mode!=3;
        for(int t=0;t<10&&owner.hostile_positions().empty();++t)owner.update_tick(.05f,v,w,drops);
        ck(owner.hostile_positions().size()==1,"awake borer");
        if(mode==6){
            const auto center=owner.hostile_positions().front();
            ck(owner.splash_potion(center,4,*potion_of(B::Potion_Speed),[](auto,auto){return true;},&drops)==1,"active status effect");
        }
        for(int i=0;i<40;++i)owner.update_tick(.05f,v,w,drops);
        ck(owner.hostile_positions().size()==1,"calm dwell before hide");
        for(int i=0;i<65;++i)owner.update_tick(.05f,v,w,drops);
        unsigned nests=0;glm::ivec3 nest{};
        for(auto d:sides)if(at(center+d)==B::Infested_Stone){++nests;nest=center+d;}
        ck(nests==unsigned(mode==0),"exact natural host transfer");
        ck(owner.hostile_positions().size()==unsigned(mode!=0),"one owner state only");
        ck(drops.get_items().empty(),"no artificial loot or XP");
        if(mode==0){
            put(nest,B::Air);
            ck(owner.release_stone_borer(nest,w)&&owner.hostile_positions().size()==1,"breaking newly created nest restores one owner");
        }
    }
    for(auto d:sides)put(center+d,d.y<0?B::Stone:B::Air);
    std::cout<<"PASS three-second calm delay, named, injured, griefing, near-player, no-stone and active-effect controls, exact re-emergence.\n";
}
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    ck(argc==3,"arguments");const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="seed"){
        ck(std::filesystem::create_directories(root),"fresh world");
        World_Settings s;s.name="Stone hide";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=3.5f;s.player_y=7;s.player_z=3.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
        Chunk_Block_Grid floor;
        for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)floor.set(x,y,z,B::Stone);
        for(auto p:{glm::ivec3(20,7,20),glm::ivec3(24,7,20),glm::ivec3(20,7,24),glm::ivec3(6,7,3)})
            for(auto d:sides)if(d.y==0)floor.set(p.x+d.x,p.y,p.z+d.z,B::Stone);
        ck(f.save_chunk(0,0,0,key,floor)&&f.flush_chunks(key),"floor");
        std::ofstream out(root/"wild_mobs_superflat.txt");out<<Wild_Mob_Save::magic<<'\n';
        Wild_Mob_Save::write(out,borer({20.5f,7,20.5f}));Wild_Mob_Save::write(out,borer({24.5f,7,20.5f},6,"Named"));
        Wild_Mob_Save::write(out,borer({20.5f,7,24.5f},2));Wild_Mob_Save::write(out,borer({6.5f,7,3.5f}));
        ck(bool(out),"four owners");
    }else{
        std::ifstream in(root/"wild_mobs_superflat.txt");Wild_Mob_Save::Store store;store.load(in);
        unsigned count=0,named=0,injured=0,near=0;store.each([&](const auto&r){
            if(r.group==Wild_Mob_Save::Group::Hostile&&r.kind==unsigned(K::StoneBorer)){
                ++count;named+=r.custom_name=="Named";injured+=r.position.z>23.f&&r.hp==2;near+=r.position.x<10.f;
            }
        });ck(count==3&&named==1&&injured==1&&near==1,"three protected persistent owners");
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(3,7,3);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(mode=="seed"){
        native(w);ck(w.save_all(),"fixture saved");
    }else{
        unsigned count=0;
        for(auto p:{glm::ivec3(20,7,20),glm::ivec3(24,7,20),glm::ivec3(20,7,24),glm::ivec3(6,7,3)})
            for(auto d:sides)count+=w.get_block_world(p.x+d.x,p.y+d.y,p.z+d.z)==B::Infested_Stone;
        ck(count==1&&w.get_block_world(21,7,20)==B::Infested_Stone,"exact original block ownership persisted");
        std::cout<<"PASS one buried owner and three protected owners persisted.\n";
    }
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
