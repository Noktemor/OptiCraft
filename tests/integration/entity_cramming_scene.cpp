#include "mobs/Entity_Cramming.h"
#include "mobs/village/Village_System.h"
#include "mobs/Mobs_Update.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <thread>
#include <map>
#include <array>
using B=Block_Types;using V=glm::vec3;namespace fs=std::filesystem;namespace C=Entity_Cramming;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
struct Mock {
    glm::ivec3 get_chunk_coords_for_world(int x,int y,int z)const{return glm::ivec3(glm::floor(V(x,y,z)/32.f));}
    bool is_chunk_loaded(int x,int,int)const{return x<3;}
};
static void rules(){
    ck(World_Game_Rules::State{}.entity_cramming==24&&World_Game_Rules::valid_cramming(0)&&World_Game_Rules::valid_cramming(4096)&&!World_Game_Rules::valid_cramming(4097),"rule defaults and integer bounds");
    Mock world;std::array<int,260> id{};std::vector<C::Body> b;
    for(size_t i=0;i<id.size();++i){const V p{float(int(i%12)-6)*.25f,float(i%3)*.9f,float(i/40)*.5f};b.push_back({&id[i],p,.3f+float(i%2)*.2f,1.8f});}
    int comparisons=0;
    for(unsigned limit:{0u,1u,3u,8u,24u,64u,4096u}){
        C::Snapshot s(limit,{0,0,0});for(auto& a:b)s.add(a.key,a.feet,a.radius,a.height,world);s.finish();
        for(const auto& a:b){unsigned count=0;for(const auto& q:b)if(a.key!=q.key&&C::overlaps(a,q))++count;ck(s.crowded(a.key)==(limit&&count>=limit),"indexed/brute comparison");++comparisons;}
    }
    C::Snapshot exact(24,{0,0,0});for(int i=0;i<24;++i)exact.add(&id[i],{0,0,0},.3f,1.8f,world);exact.add(&id[0],{0,0,0},.3f,1.8f,world);exact.finish();ck(!exact.crowded(&id[0]),"24 safe even with duplicate identity");
    C::Snapshot excess(24,{0,0,0});for(int i=0;i<25;++i)excess.add(&id[i],{0,0,0},.3f,1.8f,world);excess.add(&id[25],{0,1.8f,0},.3f,1.8f,world);excess.finish();ck(excess.pulse(&id[0])==6&&!excess.crowded(&id[25]),"25 overlapping, exact vertical contact excluded");
    C::Snapshot unseen(1,{95,0,0});unseen.add(&id[0],{95,0,0},.3f,1.8f,world);unseen.add(&id[1],{95.8f,0,0},.5f,1.8f,world);unseen.finish();ck(!unseen.crowded(&id[0])&&!unseen.crowded(&id[1]),"unloaded boundary rejected");
    std::cout<<"PASS "<<comparisons<<" indexed/brute comparisons, 24/25 threshold, vertical and resident boundary.\n";
}
static constexpr V player{8.5f,705,8.5f};
static const std::string residents="VILLAGE_1 5\nR 1 8.5 705 8.5 0 0 0 0 0 0 0 0 0 600 20 0\nR 2 8.5 705 8.5 0 0 0 0 0 0 0 0 0 600 20 0\nR 3 14.5 705 8.5 0 0 0 0 0 0 0 0 0 600 20 0\nR 4 14.5 705 8.5 0 0 0 0 0 0 0 0 0 600 20 0\n";
static std::map<uint64_t,float> hp(const Village_System& v){
    std::map<uint64_t,float> result;std::istringstream input(v.serialize());std::string line;
    while(std::getline(input,line))if(line.starts_with("R ")){std::istringstream row(line.substr(2));uint64_t id;float x,y,z,age,health,cooldown;int p,hx,hy,hz,hh,jx,jy,jz,hj;ck(bool(row>>id>>x>>y>>z>>p>>hx>>hy>>hz>>hh>>jx>>jy>>jz>>hj>>age>>health>>cooldown),"resident row");result[id]=health;}
    return result;
}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");rules();
    std::string mode=argv[1];unsigned limit=std::stoul(argv[3]);fs::path root=argv[2];World_File file(root/"world.json");
    if(mode=="verify"){
        World_Settings saved;ck(file.load(saved)&&saved.game_rules.entity_cramming==limit,"saved rule");
        std::ifstream in(root/"villagers.txt");ck(bool(in),"villagers file");Village_System v;v.deserialize(std::string(std::istreambuf_iterator<char>(in),{}));auto h=hp(v);
        ck(h.size()==4&&h.at(3)==20&&h.at(4)==20,"exact two control residents unharmed");
        if(limit)ck(h.at(1)<20&&h.at(2)<20&&h.at(1)==h.at(2),"crowded residents damaged");
        else ck(h.at(1)==20&&h.at(2)==20,"disabled no damage");
        std::cout<<"PASS actual world rule "<<limit<<" and resident health "<<h.at(1)<<","<<h.at(2)<<","<<h.at(3)<<","<<h.at(4)<<"\n";return 0;
    }
    ck((mode=="seed"||mode=="native")&&fs::create_directories(root),"fresh root");
    World_Settings s;s.name="Entity density";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.entity_cramming=limit;ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,0,z,B::Stone);
    for(int px:{8,14})for(int x=px-1;x<=px+1;++x)for(int z=7;z<=9;++z){
        if(x!=px||z!=8)for(int y=1;y<=2;++y)g.set(x,y,z,B::Stone);
        g.set(x,3,z,B::Stone);
    }
    ck(file.save_chunk(0,22,0,key,g)&&file.flush_chunks(key),"two sealed cells");
    if(mode=="seed"){std::ofstream out(root/"villagers.txt");out<<residents;ck(bool(out),"resident owner");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(file,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,22,0),"resident");
    Village_System v;v.deserialize(residents);int player_id=0;
    C::Snapshot snap(limit,player);v.append_cramming_bodies(snap,w);snap.add(&player_id,player,.3f,1.8f,w);snap.finish();ck(snap.crowded(&player_id)==bool(limit),"actual mixed owner player overlap");
    v.damage_environment(player,w,false,&snap);auto h=hp(v);ck(h.at(1)==(limit?14:20)&&h.at(2)==(limit?14:20)&&h.at(3)==20&&h.at(4)==20,"actual resident pulse 6 and controls");
    Mobs_Update mobs;Dropped_Item_Manager drops;
    ck(mobs.spawn_from_egg(B::Pig_Spawn_Egg,player,w)&&mobs.spawn_from_egg(B::Pig_Spawn_Egg,{20.5f,705,8.5f},w),"actual pigs");
    auto pig_health=[&](bool first){
        std::ostringstream out;mobs.save_wild(out);std::istringstream in(out.str());Wild_Mob_Save::Store store;store.load(in);float health=-1;
        store.each([&](const Wild_Mob_Save::Record& r){if(r.group==Wild_Mob_Save::Group::Pig&&(r.position.x<14)==first)health=r.hp;});return health;
    };
    const float before=pig_health(true),control=pig_health(false);ck(before>6&&control>6,"live pig owners");
    C::Snapshot mixed(limit,player);v.append_cramming_bodies(mixed,w);mobs.append_cramming_bodies(mixed,w);mixed.add(&player_id,player,.3f,1.8f,w);mixed.finish();
    mobs.damage_environment(player,w,drops,false,true,&mixed);
    ck(pig_health(true)==before-(limit?6:0)&&pig_health(false)==control,"actual mob cross-owner damage and independent control");
    World_Settings saved;ck(file.load(saved)&&saved.game_rules.entity_cramming==limit,"settings round trip");
    auto invalid=saved;invalid.game_rules.entity_cramming=4097;ck(!file.save(invalid)&&file.load(saved)&&saved.game_rules.entity_cramming==limit,"invalid world rule does not replace saved settings");
    std::cout<<"PASS native actual resident health, cross-owner player and persistence.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
