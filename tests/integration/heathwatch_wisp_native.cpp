#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/hostile/Heathwatch_Wisp.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using K=Hostile_Kind;namespace W=Wild_Mob_Save;namespace R=Heathwatch_Wisp;using namespace std::chrono_literals;
static void ck(bool b,const char* why){if(!b)throw std::runtime_error(why);}
static W::Record caster(glm::vec3 p){W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(K::HeathwatchWeaver);r.hp=24;r.position=p;r.tier=2;r.custom_name="Weaver";return r;}
static void seed(Mobs_Update& m,glm::vec3 p){std::ostringstream out;out<<W::magic<<'\n';W::write(out,caster(p));std::istringstream in(out.str());m.load_wild(in);m.set_hostiles_enabled(true);}
static unsigned count_saved(Mobs_Update& m){
    std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());W::Store store;store.load(in);
    unsigned n=0;store.each([&](const auto& r){ck(r.kind!=unsigned(K::HeathwatchWisp),"spell not wild-saved");if(r.kind==unsigned(K::HeathwatchWeaver))++n;});return n;
}
static void direct_lifetime(Chunk_Manager& w){
    Hostile_Mob minion(K::HeathwatchWisp,"Rune Wisp",{9.5f,707,9.5f},2,false);
    ck(minion.load_model()&&minion.fits_at(minion.get_position(),w),"actual rig and resident body");
    minion.arm_wisp(123);
    Hostile_Context ctx;ctx.player_alive=false;
    // A spell is held in the air, not pushed through the floor by gravity.
    auto p=minion.get_position();
    for(unsigned i=0;i<R::life_ticks-1;++i){minion.update(.05f,w,ctx);ck(!minion.is_dying(),"alive through lifetime");}
    ck(glm::distance(p,minion.get_position())<.001f&&minion.wisp_ticks()==1,"hover and exact timer");
    minion.update(.05f,w,ctx);ck(minion.is_dying(),"expired on exact tick");
    std::cout<<"PASS exact 600-tick hover lifetime.\n";
}
static void actual_summon(Chunk_Manager& w){
    Mobs_Update m;Dropped_Item_Manager drops;seed(m,{9.5f,705,9.5f});
    Mob_Player_View p;p.position={9.5f,705,15.5f};p.overworld=true;p.survival=true;p.night=true;p.spawn_radius=6;
    bool summoned=false,hit=false;
    for(int tick=0;tick<170;++tick){
        auto outcome=m.update_tick(.05f,p,w,drops);
        auto n=m.debug_counts().hostile;
        if(n>=3)summoned=true;
        ck(n<=3,"one caster at most two active minions");
        if(summoned&&outcome.player_damage>0)for(auto& hit0:outcome.player_hits)if(hit0.body_contact&&hit0.damage==3)hit=true;
        if(summoned&&hit)break;
    }
    ck(summoned&&hit&&m.debug_counts().hostile==3,"actual caster spawns and flying minion attacks");
    ck(count_saved(m)==1,"caster only persists, ephemeral construct never duplicated");
    // Aim at the original named caster, not a summoned minion.
    Mob_Interact_Input input;input.player=p;input.survival=true;input.left_click=true;input.projectile_damage=1000;input.block_targets_entity=true;input.world=&w;
    bool aimed=false;
    for(auto off:{glm::vec3(0,0,2.5f),glm::vec3(2.5f,0,0),glm::vec3(0,0,-2.5f),glm::vec3(-2.5f,0,0)})if(!aimed){
        auto eye=glm::vec3(9.5f,706.2f,9.5f)+off;auto look=glm::normalize(-off);
        if(m.aim(eye,look,4.f)<0)continue;auto name=m.target_name_label();
        if(name&&name->text=="Weaver"){input.eye=eye;input.look_dir=look;input.player.position=eye-glm::vec3(0,1.6f,0);aimed=true;}
    }
    ck(aimed,"caster ray");m.interact(input,drops);ck(count_saved(m)==0,"caster defeated");
    m.update_tick(.05f,p,w,drops);ck(m.debug_counts().hostile==0,"owner death dismisses both minions");
    std::cout<<"PASS actual rune summon, independent attacks, no save duplicates and owner-death cleanup.\n";
}
static void seed_visual(const std::filesystem::path& root){
    ck(std::filesystem::create_directories(root),"fresh scene");
    World_Settings s;s.name="Rune spirit scene";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=9.5f;s.player_y=705;s.player_z=15.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    ck(file.save_chunk(0,22,0,g.get_storage_key(),b)&&file.flush_chunks(g.get_storage_key()),"fixture floor");
    std::ofstream out(root/"wild_mobs.txt");out<<W::magic<<'\n';W::write(out,caster({9.5f,705,9.5f}));ck(bool(out),"saved caster");
    std::cout<<"PASS seeded rune caster.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    std::filesystem::path root=argv[2];std::string mode=argv[1];
    if(mode=="seed"){seed_visual(root);return 0;}
    if(mode=="verify"){std::ifstream in(root/"wild_mobs.txt");ck(bool(in),"wild checkpoint");W::Store w;w.load(in);unsigned count=0;
        w.each([&](const auto&r){ck(r.kind!=unsigned(K::HeathwatchWisp),"transient minion not saved");if(r.kind==unsigned(K::HeathwatchWeaver))++count;});
        ck(count==1,"one caster saved");std::cout<<"PASS caster saved without spell minions.\n";return 0;}
    static_assert(!W::valid_hostile_kind(unsigned(K::HeathwatchWisp)));
    ck(R::may_summon(0,6,0)&&!R::may_summon(1,0,0)&&!R::may_summon(0,7,0)&&!R::may_summon(0,0,1),"bounded summon rules");
    ck(std::filesystem::create_directory(root),"fresh world");
    World_Settings s;s.name="Rune wisp native";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";
    World_File file(root/"world.json");ck(file.save(s),"settings");auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    ck(file.save_chunk(0,22,0,g->get_storage_key(),b)&&file.flush_chunks(g->get_storage_key()),"floor");Chunk_Manager world(1,false);
    world.set_world_generator(g);world.set_world_storage(file,g->get_storage_key());world.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));world.set_load_radius(1);world.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;while(!world.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){world.update_player_position(9,705,15);std::this_thread::sleep_for(8ms);}ck(world.is_chunk_loaded(0,22,0),"resident");
    direct_lifetime(world);actual_summon(world);
    std::cout<<"PASS stage666 native rune wisp systems.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
