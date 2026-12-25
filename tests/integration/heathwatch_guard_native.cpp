#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/hostile/Heathwatch_Garrison.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/structures/Temple_Regions.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <map>
using B=Block_Types;using K=Hostile_Kind;using V=glm::ivec3;namespace W=Wild_Mob_Save;using namespace std::chrono_literals;
static void ck(bool b,const char* why){if(!b)throw std::runtime_error(why);}
static W::Record guard(glm::vec3 p){W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(K::HeathwatchGuard);r.hp=24;r.position=p;r.tier=2;r.custom_name="Forest Guard";return r;}
static std::string snapshot(Mobs_Update& m){std::ostringstream out;m.save_wild(out);return out.str();}
static std::array<unsigned,2> count(const std::string& s){std::istringstream in(s);W::Store store;store.load(in);std::array<unsigned,2> n{};
    store.each([&](const W::Record&r){if(r.group==W::Group::Hostile&&r.kind==unsigned(K::HeathwatchWeaver))++n[0];if(r.group==W::Group::Hostile&&r.kind==unsigned(K::HeathwatchGuard))++n[1];});return n;}
static void seed(Mobs_Update& m,glm::vec3 p){std::ostringstream out;out<<W::magic<<'\n';W::write(out,guard(p));std::istringstream in(out.str());m.load_wild(in);m.set_hostiles_enabled(true);}
static void policy_and_model(){
    using namespace Heathwatch_Garrison;
    static_assert(W::valid_hostile_kind(23)&&!W::valid_hostile_kind(22)&&W::hostile_kind_count==24);
    Nearby n;ck(n.choose()==K::HeathwatchWeaver,"empty cage caster");
    n.observe(K::HeathwatchWisp,true);n.observe(K::HeathwatchWisp,true);ck(n.durable==0,"spell no permanent slot");
    n.observe(K::HeathwatchWeaver,true);ck(n.choose()==K::HeathwatchGuard,"one caster -> guard");
    n.observe(K::HeathwatchGuard,false);ck(n.choose()==K::HeathwatchGuard,"dead guard no slot");
    n.observe(K::HeathwatchGuard,true);ck(!n.choose(),"both permanent defenders cap");
    Nearby reverse;reverse.observe(K::HeathwatchGuard,true);ck(reverse.choose()==K::HeathwatchWeaver,"guard only -> caster");
    Mob asset;ck(asset.load("assets/mobs/heathwatch_guard.glb")&&asset.has_skeleton(),"actual guard rig");
    for(auto s:{"Idle","Walk","Attack"})ck(asset.has_animation(s),"guard clip");
    glm::vec3 lo,hi;ck(asset.get_local_bounds(lo,hi)&&lo.y==0.f&&hi.y>1.75f&&hi.y<1.77f,"correct height and feet");
    asset.play_animation("Attack",false);std::array<int,1> arm{asset.bone_index("Arm.R")};ck(arm[0]>=0,"weapon joint");
    std::array<glm::mat4,1> a{},b{};ck(asset.sample_joint_transforms(arm,.18f,{0,0,0},0,a)&&asset.sample_joint_transforms(arm,.35f,{0,0,0},0,b),"actual attack samples");
    auto swing=glm::vec3(b[0]*glm::vec4(0,-.5f,.12f,1))-glm::vec3(a[0]*glm::vec4(0,-.5f,.12f,1));
    ck(swing.z>.5f,"visible forward axe swing");
    std::cout<<"PASS exact durable role quota, original model and real attack arm swing.\n";
}
static void combat(Chunk_Manager& w){
    Mobs_Update m;Dropped_Item_Manager drops;const glm::vec3 origin{9.5f,705,9.5f};seed(m,origin);
    Mob_Player_View p;p.position=origin+glm::vec3(0,0,2.5f);p.survival=true;p.overworld=false;p.spawn_radius=8;p.night_light_floor=15;
    bool hit=false;for(int i=0;i<110;++i){auto r=m.update_tick(.05f,p,w,drops);
        for(auto& v:r.player_hits)if(v.body_contact&&v.damage==6)hit=true;if(hit)break;}
    ck(hit,"actual melee with six damage, not caster rune");ck(count(snapshot(m))[1]==1,"guard persistent");
    Mobs_Update reload;std::istringstream saved(snapshot(m));reload.load_wild(saved);reload.update_tick(.05f,p,w,drops);ck(count(snapshot(reload))[1]==1,"guard wake and save exact kind");
    std::cout<<"PASS actual guard navigates, melee contact 6 HP and durable roundtrip.\n";
    unsigned emeralds=0;
    for(int i=0;i<48;++i){
        Mobs_Update enemy;Dropped_Item_Manager reward;seed(enemy,origin);p.position=origin+glm::vec3(0,0,2.5f);p.survival=false;
        enemy.update_tick(.05f,p,w,reward);
        Mob_Interact_Input a;a.player=p;a.player.survival=true;a.survival=true;a.world=&w;a.left_click=true;a.block_targets_entity=true;a.projectile_damage=1000;
        a.uncredited_projectile=i>=40;a.eye=p.position+glm::vec3(0,1.3f,0);a.look_dir=glm::normalize(origin+glm::vec3(0,1.0f,0)-a.eye);
        ck(enemy.aim(a.eye,a.look_dir,4.f)>=0,"weapon target");enemy.interact(a,reward);
        ck(enemy.debug_counts().hostile==0,"actual death");
        unsigned n=0;for(auto& x:reward.get_items())if(x.stack.type==B::Emerald)n+=x.stack.count;
        ck(n<=1&&(i<40||n==0),"player credit emerald bounds");emeralds+=n;
    }
    ck(emeralds>0,"actual emerald drops");std::cout<<"PASS 48 actual kill checks with credited emeralds="<<emeralds<<", 8 uncredited.\n";
}
static int div32(int v){return v>=0?v/32:(v-31)/32;}
static void garrison(const std::filesystem::path& root){
    ck(std::filesystem::create_directory(root),"fresh garrison world");
    auto gen=std::make_shared<World_Generator>("Classic",96,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_classic_landmarks(true);gen->set_heathwatch_landmarks(true);
    const auto found=gen->locate_heathwatch_landmark(0,0);ck(found.has_value(),"real authored woodland site");
    using namespace Temple_Regions;
    const auto base=*found-V{heathwatch_entry_x,heathwatch_entry_y,heathwatch_entry_z};
    const V cage=base+V{16,6,15};const V second=base+V{32,6,15};
    const V player=cage-V{9,0,0};
    auto sites=gen->nearby_heathwatch_spawners(player.x,player.y,player.z,26);ck(std::find(sites.begin(),sites.end(),cage)!=sites.end(),"genuine authored coordinate");
    World_Settings st;st.seed=96;st.generation_algorithm=9;st.dimension="overworld";st.classic_landmarks=st.heathwatch_landmarks=true;
    World_File file(root/"world.json");ck(file.save(st),"settings");
    const auto key=gen->get_storage_key();
    // Disposable closed chamber at the real authored cage coordinate; this
    // isolates spawn logic from unrelated terrain, lighting and other cages.
    std::map<std::array<int,3>,Chunk_Block_Grid> sections;
    auto put=[&](V p,B type){V c{div32(p.x),div32(p.y),div32(p.z)};auto l=p-c*32;sections[{c.x,c.y,c.z}].set(l.x,l.y,l.z,type);};
    for(int x=cage.x-20;x<=cage.x+12;++x)for(int z=cage.z-12;z<=cage.z+12;++z){
        put({x,cage.y-1,z},B::Stone);put({x,cage.y+4,z},B::Stone);
        if(x==cage.x-20||x==cage.x+12||z==cage.z-12||z==cage.z+12)
            for(int y=cage.y;y<cage.y+4;++y)put({x,y,z},B::Stone);
    }
    put(cage,B::Dungeon_Spawner);put(second,B::Air);
    for(auto& [k,b]:sections)ck(file.save_chunk(k[0],k[1],k[2],key,b),"chamber section");
    ck(file.flush_chunks(key),"flush chamber");
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(2);w.set_vertical_radius(1);
    auto until=std::chrono::steady_clock::now()+40s;
    auto loaded=[&](){for(auto offset:{V{0,0,0},V{2,0,0},V{-2,0,0},V{0,0,2},V{0,0,-2}}){auto p=cage+offset;auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);if(!w.is_chunk_loaded(c.x,c.y,c.z))return false;}return true;};
    while(!loaded()&&std::chrono::steady_clock::now()<until){w.update_player_position(player.x+.5f,player.y,player.z+.5f);std::this_thread::sleep_for(8ms);}
    ck(loaded()&&w.get_block_world(cage.x,cage.y,cage.z)==B::Dungeon_Spawner,"resident authored cage");
    Mobs_Update mobs;Dropped_Item_Manager drops;mobs.set_hostiles_enabled(true);
    Mob_Player_View p;p.position=glm::vec3(player)+glm::vec3(.5f,0,.5f);p.overworld=true;p.survival=false;p.spawn_radius=16;p.night=false;p.night_light_floor=15;
    for(int i=0;i<350;++i)mobs.update_tick(.05f,p,w,drops);
    auto n=count(snapshot(mobs));if(n!=std::array<unsigned,2>{1,1})std::cerr<<"cage "<<cage.x<<","<<cage.y<<","<<cage.z<<" alive "<<n[0]<<","<<n[1]<<" light "<<unsigned(w.get_packed_light_world(cage.x+2,cage.y,cage.z))<<"\n";
    ck(n==std::array<unsigned,2>{1,1},"authored cage creates one caster and one melee guard, no duplicates");
    std::cout<<"PASS real cage admission at authored coordinate "<<cage.x<<" "<<cage.y<<" "<<cage.z<<" after 350 ticks.\n";
}
static void visual_seed(const std::filesystem::path& root){
    ck(std::filesystem::create_directories(root),"fresh scene");
    World_Settings s;s.name="Forest guard test";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=9.5f;s.player_y=705;s.player_z=14.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);ck(file.save_chunk(0,22,0,g.get_storage_key(),b)&&file.flush_chunks(g.get_storage_key()),"floor");
    std::ofstream out(root/"wild_mobs.txt");out<<W::magic<<'\n';W::write(out,guard({9.5f,705,9.5f}));ck(bool(out),"saved guard");
    std::cout<<"PASS seeded forest guard.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    std::filesystem::path root=argv[2];std::string mode=argv[1];
    if(mode=="seed"){visual_seed(root);return 0;}
    if(mode=="verify"){std::ifstream in(root/"wild_mobs.txt");ck(bool(in),"checkpoint");auto n=count(std::string(std::istreambuf_iterator<char>(in),{}));ck(n[1]==1,"one saved guard");std::cout<<"PASS one persistent guard in checkpoint.\n";return 0;}
    policy_and_model();ck(std::filesystem::create_directory(root),"fresh fixture");
    World_Settings s;s.name="Guard combat";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";World_File file(root/"world.json");ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"test floor");
    {Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    const auto stop=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(9,705,12);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,22,0),"resident");combat(w);}
    garrison(root/"authored");
    std::cout<<"PASS stage667 native forest guard systems.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
