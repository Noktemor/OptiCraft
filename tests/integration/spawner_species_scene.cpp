#include "mobs/Spawner_Rules.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Block_Entity_Store.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <chrono>
#include <thread>
#include <stdexcept>
using B=Block_Types;namespace S=Spawner_Rules;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static W::Group group(S::Owner o){switch(o){
    case S::Owner::Pig:return W::Group::Pig;case S::Owner::Passive:return W::Group::Passive;
    case S::Owner::Horse:return W::Group::Horse;case S::Owner::Hostile:return W::Group::Hostile;case S::Owner::Fauna:return W::Group::Fauna;
    }throw std::runtime_error("invalid owner");}
static unsigned count(std::istream& in,B egg){const auto* sp=S::find(egg);ck(sp!=nullptr,"registered cage species");W::Store p;p.load(in);unsigned n=0;p.each([&](auto&r){if(r.group==group(sp->owner)&&r.kind==sp->kind)++n;});return n;}
static unsigned count(Mobs_Update& m,B egg){std::stringstream out;m.save_wild(out);ck(bool(out),"save actual spawn");return count(out,egg);}
static void native(const std::filesystem::path& root){
    ck(std::filesystem::create_directory(root),"fresh native");
    ck(S::species.size()==18&&!S::supports(B::Knight_Spawn_Egg)&&!S::supports(B::Moon_Princess_Spawn_Egg)&&!S::supports(Fauna_Egg_Items::villager),"18 ordinary species, no bosses or separate village owner");
    Block_Entity_Map entities;for(unsigned i=0;i<S::species.size();++i){const auto e=S::species[i];ck(S::find(e.egg)==&S::species[i],"exact table membership");for(unsigned j=0;j<i;++j)ck(S::species[j].egg!=e.egg,"unique egg");
        auto be=Block_Entity::make(Block_Entity_Type::Mob_Spawner);be.spawner_egg=e.egg;be.spawner_ticks=uint16_t(400+i);entities.emplace(glm::ivec3{i,7,2},std::move(be));}
    auto codec=root/"cages.json";Block_Entity_Map restored;ck(Block_Entity_Store::save(codec,entities)&&Block_Entity_Store::load(codec,restored),"actual 18 selections persisted");
    for(unsigned i=0;i<S::species.size();++i){const auto& e=restored.at(glm::ivec3{i,7,2});ck(e.spawner_egg==S::species[i].egg&&e.spawner_ticks==400+i&&e.slots.empty(),"exact clock and selection");}
    World_File f(root/"world.json");World_Settings st;st.seed=31337;st.generation_algorithm=9;st.hydrology_revision=2;st.dimension="superflat";ck(f.save(st),"settings");
    auto g=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,6,z,B::Stone);
    // Fully enclosed cave with roof and a two-layer water tank.
    for(int x=10;x<=22;++x)for(int z=16;z<=28;++z){b.set(x,11,z,B::Stone);if(x==10||x==22||z==16||z==28)for(int y=7;y<=10;++y)b.set(x,y,z,B::Stone);}
    for(int x=20;x<=28;++x)for(int z=4;z<=12;++z)for(int y=7;y<=8;++y)b.set(x,y,z,B::Water);
    b.set(8,7,8,B::Dungeon_Spawner);b.set(16,7,22,B::Dungeon_Spawner);b.set(24,7,8,B::Dungeon_Spawner);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),b)&&f.flush_chunks(g->get_storage_key()),"arena");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(2);
    for(int i=0;i<2500&&(!w.is_chunk_loaded(0,0,0)||!w.light_stable_for_simulation());++i){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0)&&w.light_stable_for_simulation(),"resident light");
    const glm::ivec3 land{8,7,8},cave{16,7,22},tank{24,7,8};
    const std::array<B,9> added{B::Horse_Spawn_Egg,B::Pack_Donkey_Spawn_Egg,Fauna_Egg_Items::wolf,Fauna_Egg_Items::ocelot,Fauna_Egg_Items::rabbit,Fauna_Egg_Items::squid,Fauna_Egg_Items::llama,B::Bat_Spawn_Egg,B::Crested_Whistler_Spawn_Egg};
    for(B egg:added){Mobs_Update m;const auto site=egg==B::Bat_Spawn_Egg?cave:egg==Fauna_Egg_Items::squid?tank:land;const auto observer=glm::vec3(site)+glm::vec3(.5f,0,5.5f);
        uint16_t clock=1;auto roll=[](unsigned lo,unsigned){return lo;};auto attempt=[&]{return m.spawn_from_cage(egg,site,observer,w);};
        const unsigned n=S::tick(egg,clock,true,attempt,roll);
        std::cout<<"egg "<<unsigned(egg)<<" first "<<n<<" saved count "<<count(m,egg)<<'\n';
        ck(n==4&&count(m,egg)==4&&clock==200,"actual four of selected species");
        clock=1;ck(S::tick(egg,clock,true,attempt,roll)==2&&count(m,egg)==6,"local cap exact for new species");
        ck(!attempt(),"capped");m.shutdown();
    }
    {Mobs_Update m;ck(!m.spawn_from_cage(Fauna_Egg_Items::squid,land,{8.5f,7,13.5f},w),"dry cage no squid");
     ck(!m.spawn_from_cage(B::Horse_Spawn_Egg,tank,{24.5f,7,13.5f},w),"wet cage no horse");
     ck(!m.spawn_from_cage(B::Bat_Spawn_Egg,land,{8.5f,7,13.5f},w),"sunlight no bat");
     ck(!m.spawn_from_cage(B::Knight_Spawn_Egg,land,{8.5f,7,13.5f},w),"boss denied");}
    {Mobs_Update m;std::stringstream data;data<<W::magic<<'\n';for(int i=0;i<6;++i){W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(Aquatic::Kind::Wolf);r.hp=16;r.position={8.5f+float(i%3),7,8.5f+float(i/3)};W::write(data,r);}m.load_wild(data);
     ck(!m.spawn_from_cage(Fauna_Egg_Items::wolf,land,{8.5f,7,13.5f},w),"sleeping fauna counts toward cap");}
    std::cout<<"PASS all 18 codec rows; 54 new-owner actual spawns, habitat and sleeping cap.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);if(mode=="native"){native(root);return 0;}
    World_File f(root/"world.json");World_Settings s;
    if(mode=="verify"){ck(f.load(s)&&!s.game_rules.enabled(World_Game_Rules::Rule::Mob_Spawning),"natural spawn off");
        std::ifstream horses(root/"wild_mobs.txt"),wolves(root/"wild_mobs.txt");
        ck(bool(horses)&&bool(wolves)&&count(horses,B::Horse_Spawn_Egg)==4&&count(wolves,Fauna_Egg_Items::wolf)==4,"exact eight spawned owners");
        std::cout<<"PASS four horses and four wolves in configured cages with natural spawning off.\n";return 0;}
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh");
    s.name="Cage species";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="creative";
    s.has_player_position=true;s.player_x=14.5f;s.player_y=705.f;s.player_z=14.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    b.set(8,1,8,B::Dungeon_Spawner);b.set(20,1,8,B::Dungeon_Spawner);
    ck(f.save_chunk(0,22,0,key,b)&&f.flush_chunks(key),"arena");
    Block_Entity_Map map;for(auto [pos,egg]:{std::pair{glm::ivec3{8,705,8},B::Horse_Spawn_Egg},std::pair{glm::ivec3{20,705,8},Fauna_Egg_Items::wolf}}){
        auto e=Block_Entity::make(Block_Entity_Type::Mob_Spawner);e.spawner_egg=egg;e.spawner_ticks=20;map.emplace(pos,std::move(e));}
    ck(Block_Entity_Store::save(root/("block_entities_"+key+".json"),map),"actual settings");
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
