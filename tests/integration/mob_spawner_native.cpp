#include "mobs/Mobs_Update.h"
#include "mobs/Spawner_Rules.h"
#include "mobs/Wild_Mob_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Block_Entity_Store.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using namespace std::chrono_literals;namespace S=Spawner_Rules;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static unsigned pigs(std::string saved){
    std::istringstream in(saved);W::Store store;store.load(in);unsigned n=0;
    store.each([&](const auto&r){if(r.group==W::Group::Pig)++n;});return n;
}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    Inventory creative;creative.set_mode(Game_Mode::Creative);creative.set_creative_category(5);bool found=false;
    for(size_t pg=0;pg<creative.get_page_count();++pg){for(size_t i=0;i<Inventory::k_palette_slots;++i)found|=creative.get_palette_slot(i).type==B::Dungeon_Spawner;creative.next_page();}ck(found,"creative rune cage");
    ck(!S::supports(B::Knight_Spawn_Egg)&&!S::supports(B::Stone_Colossus_Spawn_Egg)&&S::supports(B::Pig_Spawn_Egg)&&S::hostile(B::Zombie_Spawn_Egg),"allowed species");
    unsigned delay_calls=0;
    auto lower=[&](unsigned lo,unsigned hi){ck(lo==200&&hi==799,"delay bounds");++delay_calls;return lo;};
    auto upper=[&](unsigned lo,unsigned hi){ck(lo==200&&hi==799,"delay bounds");++delay_calls;return hi;};
    uint16_t clock=S::initial_ticks;unsigned calls=0;auto spawn=[&]{++calls;return true;};
    for(int i=0;i<50;++i)ck(!S::tick(B::Pig_Spawn_Egg,clock,false,spawn,lower)&&clock==S::initial_ticks,"distant clock frozen");
    for(unsigned i=1;i<S::initial_ticks;++i)ck(!S::tick(B::Pig_Spawn_Egg,clock,true,spawn,lower),"initial delay");
    ck(S::tick(B::Pig_Spawn_Egg,clock,true,spawn,lower)==4&&calls==4&&clock==200,"success burst, minimum interval");
    for(unsigned i=1;i<200;++i)ck(!S::tick(B::Pig_Spawn_Egg,clock,true,spawn,lower),"no premature spawn");
    ck(!S::tick(B::Pig_Spawn_Egg,clock,true,[&]{++calls;return false;},upper)&&clock==S::retry_ticks&&calls==5&&delay_calls==1,"failed attempt retry interval");
    clock=1;unsigned budget=2;ck(S::tick(B::Pig_Spawn_Egg,clock,true,[&]{++calls;if(!budget)return false;--budget;return true;},upper)==2&&clock==799&&calls==8&&delay_calls==2,"partial cycle and maximum interval");
    const std::string mode=argc==2?"native":argv[1];const std::filesystem::path root=argv[argc-1];
    const bool verify=mode=="verify";if(!verify)ck(std::filesystem::create_directory(root),"fresh world");
    World_File file(root/"world.json");World_Settings s;s.name="Mob spawner";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="creative";s.has_player_position=true;s.player_x=8.5f;s.player_y=705;s.player_z=12.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);
    if(verify)ck(file.load(s),"saved settings");else ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    if(!verify){Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        // A generated-style marker has no configurable entity. Block every outlet of a second cage.
        b.set(25,1,5,B::Dungeon_Spawner);for(int x=21;x<=29;++x)for(int z=21;z<=29;++z)for(int y=1;y<=3;++y)if(x!=25||z!=25)b.set(x,y,z,B::Stone);
        // Roofed native chamber; no natural authored cage here.
        if(mode=="native")for(int x=16;x<=24;++x)for(int z=6;z<=14;++z){
            b.set(x,4,z,B::Stone);
            if(x==16||x==24||z==6||z==14)for(int y=1;y<=3;++y)b.set(x,y,z,B::Stone);
        }
        ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"fixture");}
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    const glm::vec3 player{8.5f,705,14.5f};auto stop=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(8ms);}
    ck(w.is_chunk_loaded(0,22,0),"resident");
    const glm::ivec3 site{8,705,10},blocked{25,705,25};
    ck(w.get_block_world(25,705,5)==B::Dungeon_Spawner&&!w.get_block_entity(25,705,5),"natural marker has no editable owner");
    if(verify){
        const auto* e=w.get_block_entity(site.x,site.y,site.z);
        const auto* b=w.get_block_entity(blocked.x,blocked.y,blocked.z);
        ck(e&&e->type==Block_Entity_Type::Mob_Spawner&&e->spawner_egg==B::Pig_Spawn_Egg&&e->spawner_ticks>0&&e->spawner_ticks<=S::max_success_ticks,"configured spawner persists");
        ck(b&&b->spawner_egg==B::Cow_Spawn_Egg&&b->spawner_ticks==20,"distant blocked cage remains paused");
        std::ifstream in(root/"wild_mobs.txt");ck(bool(in),"saved mobs");
        ck(pigs(std::string(std::istreambuf_iterator<char>(in),{}))==4,"four exact pigs before cooldown");
        std::cout<<"PASS saved configured cage, four pigs, paused distant cage, untouched generated cage.\n";return 0;
    }
    ck(w.set_block_world(site.x,site.y,site.z,B::Dungeon_Spawner)&&w.set_block_world(blocked.x,blocked.y,blocked.z,B::Dungeon_Spawner),"placed cages");
    auto* e=w.get_block_entity(site.x,site.y,site.z);auto* b=w.get_block_entity(blocked.x,blocked.y,blocked.z);
    ck(e&&e->type==Block_Entity_Type::Mob_Spawner&&e->spawner_egg==B::Air&&e->slots.empty()&&b,"placed owner and no inventory");
    b->spawner_egg=B::Cow_Spawn_Egg;b->spawner_ticks=20;
    if(mode=="seed"){ck(w.save_all(),"saved unconfigured cage");std::cout<<"PASS seeded configurable block and inactive controls.\n";return 0;}
    Mobs_Update mobs;
    ck(!mobs.spawn_from_cage(B::Knight_Spawn_Egg,site,player,w)&&!mobs.spawn_from_cage(B::Pig_Spawn_Egg,site,{40,705,40},w),"boss and distance gates");
    ck(!mobs.spawn_from_cage(B::Cow_Spawn_Egg,blocked,{24,705,20},w),"blocked cage preserved");
    auto actual=[&]{return mobs.spawn_from_cage(B::Pig_Spawn_Egg,site,player,w);};
    clock=1;ck(S::tick(B::Pig_Spawn_Egg,clock,true,actual,lower)==4&&clock==200,"first actual four-owner burst");
    clock=1;ck(S::tick(B::Pig_Spawn_Egg,clock,true,actual,upper)==2&&clock==799,"second actual burst stops at cap six");
    ck(!mobs.spawn_from_cage(B::Pig_Spawn_Egg,site,player,w),"local cap six");
    std::ostringstream out;mobs.save_wild(out);ck(pigs(out.str())==6,"exact six pigs");
    mobs.set_hostiles_enabled(true);
    ck(w.set_block_world(20,705,10,B::Dungeon_Spawner),"dark cage");
    // Allow the native light pipeline to publish its resident proof.
    stop=std::chrono::steady_clock::now()+20s;
    while(!w.light_stable_for_simulation()&&std::chrono::steady_clock::now()<stop){
        w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(8ms);
    }
    ck(w.light_stable_for_simulation(),"native block light ready");
    ck(!mobs.spawn_from_cage(B::Zombie_Spawn_Egg,site,player,w),"sunlit hostile cage refused");
    ck(mobs.spawn_from_cage(B::Zombie_Spawn_Egg,{20,705,10},{15.5f,705,10.5f},w),"dark hostile cage actually spawns");
    std::ostringstream hostile_out;mobs.save_wild(hostile_out);std::istringstream hostile_in(hostile_out.str());W::Store hostile_store;hostile_store.load(hostile_in);unsigned zombies=0;
    hostile_store.each([&](const auto& r){if(r.group==W::Group::Hostile&&r.kind==unsigned(Hostile_Kind::Zombie))++zombies;});ck(zombies==1,"exact hostile owner");
    e->spawner_egg=B::Pig_Spawn_Egg;e->spawner_ticks=799;
    Block_Entity_Map input,loaded;input.emplace(site,*e);input.emplace(blocked,*b);
    auto path=root/"spawner-codec.json";ck(Block_Entity_Store::save(path,input)&&Block_Entity_Store::load(path,loaded),"actual codec roundtrip");
    ck(loaded.at(site).spawner_egg==B::Pig_Spawn_Egg&&loaded.at(site).spawner_ticks==799&&loaded.at(site).slots.empty(),"exact cooldown/selection");
    std::ifstream codec(path);std::string corrupt(std::istreambuf_iterator<char>(codec),{});auto needle=std::string("\"spawner_egg\":")+std::to_string(unsigned(B::Pig_Spawn_Egg));
    auto at=corrupt.find(needle);ck(at!=std::string::npos,"actual field");corrupt.replace(at,needle.size(),"\"spawner_egg\":"+std::to_string(unsigned(B::Knight_Spawn_Egg)));std::ofstream(path)<<corrupt;
    loaded.clear();ck(Block_Entity_Store::load(path,loaded)&&loaded.at(site).spawner_egg==B::Air,"invalid boss record inert");
    ck(Block_Entity_Store::save(path,input),"restore codec");
    std::ifstream clock_file(path);std::string bad_clock(std::istreambuf_iterator<char>(clock_file),{});
    const auto clock_at=bad_clock.find("\"spawner_ticks\":799");ck(clock_at!=std::string::npos,"timed field");
    bad_clock.replace(clock_at,std::string("\"spawner_ticks\":799").size(),"\"spawner_ticks\":800");std::ofstream(path)<<bad_clock;
    loaded.clear();ck(Block_Entity_Store::load(path,loaded)&&loaded.at(site).spawner_ticks==S::initial_ticks,"invalid timer resets to initial");
    ck(w.set_block_world(site.x,site.y,site.z,B::Air)&&!w.get_block_entity(site.x,site.y,site.z),"break removes owner and future tick");
    std::cout<<"PASS six actual pigs, bounded blocked/distant/boss controls, exact codec, removal.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
