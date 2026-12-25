#include "mobs/Mobs_Update.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Snow_Layers.h"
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
static Wild_Mob_Save::Record borer(glm::vec3 p,const char* name){
    Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(K::StoneBorer);
    r.position=p;r.hp=6;r.tier=2;r.custom_name=name;return r;
}
static void write_borer(std::ostream& out,glm::vec3 p,const char* name){
    out<<Wild_Mob_Save::magic<<'\n';Wild_Mob_Save::write(out,borer(p,name));ck(bool(out),"borer record");
}
static void native(Chunk_Manager&w){
    const glm::ivec3 a(23,7,20),b(24,7,20),far(30,7,30);
    const auto put=[&](glm::ivec3 p,B type){ck(w.set_plant_block_world(p,type,0),"fixture edit");};
    const auto at=[&](glm::ivec3 p){return w.get_block_world(p.x,p.y,p.z);};
    for(int mode=0;mode<7;++mode){
        put(a,B::Infested_Stone);put(b,B::Infested_Stone);put(far,B::Infested_Stone);
        if(mode==4){for(auto p:{a,b})for(auto d:{glm::ivec3(1,0,0),glm::ivec3(-1,0,0),glm::ivec3(0,0,1),glm::ivec3(0,0,-1)})if(p+d!=a&&p+d!=b)put(p+d,B::Stone);}
        Mobs_Update owner;Dropped_Item_Manager drops;
        owner.set_hostiles_enabled(true);
        std::ostringstream os;write_borer(os,{20.5f,7,20.5f},"alarm");std::istringstream in(os.str());owner.load_wild(in);
        Mob_Player_View v;v.position={20.5f,7,23.5f};v.survival=false;v.overworld=false;v.night=true;v.natural_spawning=false;v.mob_griefing=mode!=1;
        for(int t=0;t<10&&owner.hostile_positions().empty();++t)owner.update_tick(.05f,v,w,drops);
        ck(owner.hostile_positions().size()==1,"awake borer");
        if(mode>=5){
            const auto center=owner.hostile_positions().front()+glm::vec3(2,0,0);
            Hunting::Mask credited=0;
            ck(owner.splash_potion(center,4,*potion_of(B::Harming_Splash),[](auto,auto){return true;},&drops,0,true,mode==5?&credited:nullptr)==1,"nonlethal magical contact");
        }else if(mode!=3){
            const auto p=owner.hostile_positions().front();const auto eye=p+glm::vec3(0,.15f,2);
            ck(owner.aim(eye,{0,0,-1},4)>=0,"actual borer ray");
            Mob_Interact_Input attack;attack.left_click=true;attack.block_targets_entity=true;attack.survival=true;attack.player.position=eye;attack.projectile_damage=mode==2?20:1;
            owner.interact(attack,drops);
        }
        for(int i=0;i<19;++i)owner.update_tick(.05f,v,w,drops);
        ck(at(a)==B::Infested_Stone&&at(b)==B::Infested_Stone,"one-second delay");
        for(int i=0;i<30;++i)owner.update_tick(.05f,v,w,drops);
        const unsigned opened=unsigned(at(a)==B::Air)+unsigned(at(b)==B::Air);
        ck(opened==unsigned(mode==0||mode>=5),"only one eligible nest");
        ck(at(far)==B::Infested_Stone,"distant nest untouched");
        ck(owner.hostile_positions().size()==unsigned((mode==0||mode>=5)?2:mode==2?0:1),"exact living owners");
        if(mode==4){for(auto p:{a,b})for(auto d:{glm::ivec3(1,0,0),glm::ivec3(-1,0,0),glm::ivec3(0,0,1),glm::ivec3(0,0,-1)})if(p+d!=a&&p+d!=b)put(p+d,B::Air);}
    }
    put(a,B::Air);put(b,B::Air);put(far,B::Air);
    std::cout<<"PASS genuine hit, delay, griefing off, lethal, no hit, blocked exit, two magical origins and distant nest.\n";
}
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    ck(argc==3,"arguments");const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="seed"){
        ck(std::filesystem::create_directories(root),"fresh world");
        World_Settings s;s.name="Stone alarm";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=10.5f;s.player_y=7;s.player_z=14.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
        Chunk_Block_Grid floor;
        for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)floor.set(x,y,z,B::Stone);
        for(int y=7;y<=8;++y){
            floor.set(11,y,10,B::Stone);floor.set(10,y,9,B::Stone);floor.set(10,y,11,B::Stone);
        }
        floor.set(10,7,10,Snow_Layers::block);floor.set_meta(10,7,10,1);
        floor.set(13,7,10,B::Infested_Stone);floor.set(16,7,10,B::Infested_Stone);
        ck(f.save_chunk(0,0,0,key,floor)&&f.flush_chunks(key),"floor");
        std::ofstream out(root/"wild_mobs_superflat.txt");write_borer(out,{10.5f,7.25f,10.5f},"Dispenser borer");
    }else{
        std::ifstream in(root/"wild_mobs_superflat.txt");Wild_Mob_Save::Store store;store.load(in);
        unsigned count=0,original=0;store.each([&](const auto&r){
            if(r.group==Wild_Mob_Save::Group::Hostile&&r.kind==unsigned(K::StoneBorer)){++count;if(r.custom_name=="Dispenser borer"){ck(r.hp>0&&r.hp<6,"nonlethal projectile");++original;}}
        });ck(count==2&&original==1,"two persistent borers");
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(10,7,14);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(mode=="seed"){
        native(w);
        ck(w.set_block_world(9,7,10,B::Copper_Dispenser,1),"dispenser");auto* e=w.get_block_entity(9,7,10);ck(e,"entity");e->slots[0]={B::Arrow,1};ck(w.save_all(),"fixture saved");
    }else{
        auto* e=w.get_block_entity(9,7,10);ck(e&&e->slots[0].is_empty(),"one projectile used");
        ck(w.get_block_world(13,7,10)==B::Air&&w.get_block_world(16,7,10)==B::Infested_Stone,"only nearest nest opened");
        std::cout<<"PASS exact nearest nest consumed and two persisted borers.\n";
    }
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
