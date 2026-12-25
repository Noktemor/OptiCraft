#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <map>
namespace W=Wild_Mob_Save;using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static auto records(Mobs_Update& m){
    std::ostringstream out;m.save_wild(out);ck(bool(out),"saved wild");
    std::istringstream in(out.str());W::Store s;s.load(in);
    std::map<std::string,W::Record> result;s.each([&](const auto&r){result[r.custom_name]=r;});return result;
}
int main(int argc,char**argv)try{
    W::Record boar;boar.group=W::Group::Hostile;boar.kind=unsigned(Hostile_Kind::Emberback);boar.position={16.5f,705,14.5f};boar.hp=14;boar.custom_name="converted";
    for(unsigned profile=0;profile<=601;++profile){
        boar.lightning_profile=profile;std::ostringstream out;W::write(out,boar,25);ck(bool(out),"V25 encode");
        W::Record decoded;std::istringstream in(out.str());ck(W::read(in,decoded,25)&&decoded.lightning_profile==profile,"V25 exact profile");
        if(profile){std::ostringstream legacy;W::write(legacy,boar,24);ck(!legacy,"reject profile loss");}
    }
    boar.lightning_profile=602;ck(!W::valid(boar),"range");
    boar.lightning_profile=1;boar.kind=unsigned(Hostile_Kind::Zombie);ck(!W::valid(boar),"wrong species");
    boar.kind=unsigned(Hostile_Kind::Emberback);boar.natural_ambient=true;ck(!W::valid(boar),"never ambient");
    boar.natural_ambient=false;
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];
    if(argc==3&&std::string(argv[2])=="--verify"){
        std::ifstream in(root/"wild_mobs.txt");W::Store store;store.load(in);
        unsigned changed=0,sheltered=0;
        store.each([&](const W::Record& r){
            if(r.custom_name=="open"&&r.group==W::Group::Hostile&&r.kind==unsigned(Hostile_Kind::Emberback)&&r.lightning_profile==1)++changed;
            if(r.custom_name=="roof"&&r.group==W::Group::Pig&&r.hp==10)++sheltered;
        });
        ck(changed==1&&sheltered==1,"exact durable transformed and roof pig");
        std::cout<<"PASS exact persisted lightning pig and sheltered control.\n";return 0;
    }
    ck(std::filesystem::create_directory(root),"fresh world");
    World_File file(root/"world.json");World_Settings s;s.name="Pig lightning";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=705.f;s.player_z=18.5f;ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    for(int x=20;x<24;++x)for(int z=12;z<17;++z)b.set(x,4,z,B::Stone);
    if(argc==3){
        for(auto p:std::array<glm::ivec2,4>{{{20,14},{22,14},{21,13},{21,15}}})
            for(int h=1;h<=2;++h)b.set(p.x,h,p.y,B::Stone);
    }
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"platform");
    if(argc==3){
        ck(std::string(argv[2])=="--setup","fixture mode");
        std::ofstream out(root/"wild_mobs.txt");out<<W::v11_magic<<'\n';
        auto pig=[](glm::vec3 p,const char* name){W::Record r;r.group=W::Group::Pig;r.position=p;r.hp=10;r.custom_name=name;return r;};
        auto open=pig({16.5f,705,14.5f},"open");open.pig_saddle=W::Pig_Saddle::Worn;open.leash={Animal_Lead::Mode::Held,true,{}};
        W::write(out,open,11);W::write(out,pig({21.5f,705,14.5f},"roof"),11);ck(bool(out),"seed");return 0;
    }
    Chunk_Manager chunks(1,false);chunks.set_world_generator(gen);chunks.set_world_storage(file,key);chunks.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));chunks.set_load_radius(1);chunks.set_vertical_radius(1);
    const auto stop=std::chrono::steady_clock::now()+30s;
    while((!chunks.is_chunk_loaded(0,22,0)||!chunks.precipitation_open_column({16,705,14}))&&std::chrono::steady_clock::now()<stop){chunks.update_player_position(16.5f,705,18.5f);std::this_thread::sleep_for(8ms);}
    ck(chunks.is_chunk_loaded(0,22,0)&&chunks.precipitation_open_column({16,705,14})&&!chunks.precipitation_open_column({21,705,14}),"open/roof");
    auto pig=[](glm::vec3 p,const char* name){W::Record r;r.group=W::Group::Pig;r.position=p;r.hp=10;r.custom_name=name;return r;};
    auto open=pig({16.5f,705,14.5f},"open");
    open.pig_saddle=W::Pig_Saddle::Worn;open.leash={Animal_Lead::Mode::Held,true,{}};
    auto roof=pig({21.5f,705,14.5f},"roof");
    std::ostringstream seed;seed<<W::v11_magic<<'\n';W::write(seed,open,11);W::write(seed,roof,11);ck(bool(seed),"seed");
    Mobs_Update mobs;Dropped_Item_Manager drops;mobs.set_hostiles_enabled(true);
    std::istringstream in(seed.str());mobs.load_wild(in);
    Mob_Player_View player;player.position={16.5f,705,18.5f};player.overworld=true;player.survival=true;player.spawn_radius=32.f;player.natural_spawning=false;
    mobs.update_tick(.05f,player,chunks,drops);
    unsigned active=0;mobs.visit_pressure_bodies([&](glm::vec3,float){++active;});ck(active==2,"pigs awake");
    for(const auto& [n,r]:records(mobs))std::cout<<n<<" p="<<r.position.x<<","<<r.position.y<<","<<r.position.z<<" hp="<<r.hp<<" exposed="<<chunks.precipitation_open_column(glm::ivec3(glm::floor(r.position+glm::vec3(0,.5f,0))))<<std::endl;
    const auto hits=mobs.damage_in_radius({18.5f,705,14.5f},5.f,5.f,drops,false,&chunks,true);
    std::cout<<"strike hits="<<hits<<std::endl;
    ck(hits==1,"one exposed conversion");
    const auto saved=records(mobs);ck(saved.size()==2&&saved.at("open").group==W::Group::Hostile&&saved.at("open").lightning_profile==1&&saved.at("open").kind==unsigned(Hostile_Kind::Emberback)&&saved.at("roof").group==W::Group::Pig&&saved.at("roof").hp==10,"identity and shelter");
    ck(mobs.hostile_positions().empty(),"calm boar not danger");
    int saddles=0,leads=0,total=0;for(const auto& d:drops.get_items()){ck(!d.experience,"no XP");total+=d.stack.count;if(d.stack.type==B::Trail_Saddle)saddles+=d.stack.count;if(d.stack.type==Animal_Lead::item)leads+=d.stack.count;}
    ck(saddles==1&&leads==1&&total==2,"owned item restitution once");
    std::ostringstream checkpoint;mobs.save_wild(checkpoint);ck(checkpoint.str().starts_with(W::v25_magic),"V25 persisted");
    Mobs_Update restored;Dropped_Item_Manager no_drops;restored.set_hostiles_enabled(true);std::istringstream reopen(checkpoint.str());restored.load_wild(reopen);
    for(int i=0;i<20;++i)restored.update_tick(.05f,player,chunks,no_drops);
    ck(records(restored).at("open").lightning_profile==1&&restored.hostile_positions().empty()&&no_drops.get_items().empty(),"neutral after restore, no duplicate gear");
    // Player-credited melee triggers anger, not merely getting struck by weather.
    const auto pos=records(restored).at("open").position;
    player.position=pos+glm::vec3(0,0,2.f);
    Mob_Interact_Input attack;attack.player=player;attack.survival=true;attack.left_click=true;attack.block_targets_entity=true;
    attack.eye=pos+glm::vec3(0,.9f,2.f);attack.look_dir={0,0,-1};attack.world=&chunks;
    ck(restored.aim(attack.eye,attack.look_dir,3.f)>=0.f,"aim converted boar");
    restored.interact(attack,no_drops);
    ck(records(restored).at("open").lightning_profile==601&&!restored.hostile_positions().empty(),"credited hit makes anger visible");
    // Keep the player out of contact but within residency; anger expires on the simulation clock.
    player.position={16.5f,705,25.5f};player.survival=false;
    for(int i=0;i<600;++i)restored.update_tick(.05f,player,chunks,no_drops);
    ck(records(restored).at("open").lightning_profile==1&&restored.hostile_positions().empty(),"anger expires after 600 active ticks");
    std::cout<<"PASS 602 profiles and actual lightning conversion, shelter, gear, reentry.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
