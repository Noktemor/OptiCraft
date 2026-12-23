// Headless, production-linked projectile-owner test. Pass one new scratch
// world path; no render context or player world is used.
// From source: python3 tools/link_mesh_fixture.py BUILD OUT tests/integration/ember_trail_owners.cpp
// Then from BUILD: /absolute/path/OUT /absolute/path/to/new-scratch-world
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "entities/items/Dropped_Item.h"
#include "entities/effects/Ember_Arrow.h"
#include "entities/hostile/Hostile_Extras.h"
#include "entities/effects/Lingering_Potion_Cloud.h"
#include "world/crafting/Recipe.h"
#include "world/combat/Shield_Guard.h"
#include "mobs/Mobs_Update.h"
#include "mobs/village/Village_System.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <thread>

namespace fs=std::filesystem;
using B=Block_Types;
using Mark=Rime_Archer::Arrow_Mark;
using namespace std::chrono_literals;

static std::vector<Wild_Mob_Save::Record> saved_wild(const Mobs_Update& owner){
    std::ostringstream out;owner.save_wild(out);std::istringstream in(out.str());std::string line;
    assert(std::getline(in,line)&&line==Wild_Mob_Save::v9_magic);
    std::vector<Wild_Mob_Save::Record> rows;
    while(std::getline(in,line)){
        std::istringstream row(line);Wild_Mob_Save::Record r;
        assert(Wild_Mob_Save::read(row,r,9));rows.push_back(r);
    }
    return rows;
}
static Wild_Mob_Save::Record wild_record(const Mobs_Update& owner,Wild_Mob_Save::Group g){
    const auto rows=saved_wild(owner);
    for(const auto& r:rows)if(r.group==g)return r;
    assert(false);return {};
}
static float village_hp(const Village_System& owner,char kind='R'){
    std::istringstream in(owner.serialize());std::string row;
    while(std::getline(in,row))if(row.size()>2&&row[0]==kind&&row[1]==' '){
        std::istringstream fields(row);std::string skip;
        for(int i=0;i<(kind=='R'?15:8);++i)assert(fields>>skip);
        float hp=0;assert(fields>>hp);return hp;
    }
    return 0.f;
}
int main(int argc,char** argv){
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const auto path=fs::absolute(argv[1]);
    assert(!fs::exists(path)&&fs::create_directories(path));
    World_Settings st;st.seed=31337;st.dimension="superflat";st.generation_algorithm=9;
    World_File file(path/"world.json");assert(file.save(st));
    auto generator=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);
    generator->set_generation_algorithm(9);
    Chunk_Manager chunks(1,false);
    chunks.set_world_generator(generator);chunks.set_world_storage(file,generator->get_storage_key());
    chunks.set_vertical_radius(1);
    const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");assert(atlas);chunks.set_texture_atlas(*atlas);
    constexpr glm::vec3 feet{12.5f,8.f,8.5f};
    const auto ready_by=std::chrono::steady_clock::now()+30s;
    while(!chunks.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<ready_by){
        chunks.update_player_position(feet.x,feet.y,feet.z);std::this_thread::sleep_for(9ms);
    }
    assert(chunks.is_chunk_loaded(0,0,0));
    const auto set=[&](int x,int y,int z,B type){
        if(chunks.get_block_world(x,y,z)!=type)assert(chunks.set_block_world(x,y,z,type));
        assert(chunks.get_block_world(x,y,z)==type);
    };
    for(int x=5;x<=15;++x)for(int z=7;z<=9;++z){
        set(x,7,z,B::Stone);
        for(int y=8;y<=11;++y)set(x,y,z,B::Air);
    }

    const auto budget=[](const Status_Effects& e){
        const auto bytes=e.serialize();const auto p=bytes.find(" ember ");
        return p==std::string::npos?0:std::stoi(bytes.substr(p+7));
    };
    const auto read=[&](const Wild_Mob_Save::Record& r){
        Status_Effects out;if(!out.deserialize(r.effects)){std::cerr<<"invalid actor effects: ["<<r.effects<<"]\n";assert(false);}return out;
    };
    Ember_Arrow::Ignition ignite{&chunks,false};
    Status_Effects state;
    assert(state.deserialize("1 0 0 0 0")&&state.serialize()=="1 0 0 0 0");
    ignite.apply(state,feet,1.8f,false);
    assert(budget(state)==4&&state.serialize()=="1 0 0 0 0 ember 4");
    assert(Ember_Arrow::pulse(chunks,state,feet,1.8f,false)==1&&budget(state)==3);
    auto serialized=state.serialize();
    for(auto malformed:{"1 0 0 0 0 ember 5","1 0 0 0 0 ember -1","1 0 0 0 0 ember 2 ember 2",
                        "1 0 0 0 0 ember 3.5","1 0 0 0 0 burn 3"}){
        assert(!state.deserialize(malformed)&&state.serialize()==serialized);
    }
    Status_Effects reopened;assert(reopened.deserialize(serialized)&&budget(reopened)==3);
    assert(Ember_Arrow::pulse(chunks,reopened,{8000.5f,8.f,8000.5f},1.8f,false)==0&&budget(reopened)==3);
    for(int i=0;i<3;++i)assert(Ember_Arrow::pulse(chunks,reopened,feet,1.8f,false)==1);
    assert(!Ember_Arrow::pulse(chunks,reopened,feet,1.8f,false)&&reopened.serialize()=="1 0 0 0 0");
    ignite.apply(state,feet,1.8f,false);assert(budget(state)==4);
    ignite.apply(state,feet,1.8f,false);assert(budget(state)==4);
    state.apply(Status_Effect::Fire_Resistance,30.f,0);
    assert(Ember_Arrow::pulse(chunks,state,feet,1.8f,false)==0&&budget(state)==0);
    ignite.apply(state,feet,1.8f,false);assert(budget(state)==0);
    state.clear();
    ignite.apply(state,feet,1.8f,true);assert(budget(state)==0);
    ignite.apply(state,feet,1.8f,false);assert(budget(state)==4);
    set(12,8,8,B::Water);set(12,9,8,B::Water);
    assert(Ember_Arrow::pulse(chunks,state,feet,1.8f,false)==0&&budget(state)==0);
    ignite.apply(state,feet,1.8f,false);assert(budget(state)==0);
    set(12,8,8,B::Air);set(12,9,8,B::Air);
    assert(chunks.get_block_world(12,8,8)==B::Air&&chunks.get_block_world(12,9,8)==B::Air);
    {
        assert(generator->try_biome_id(12,9,8)==Biome_Id::Plains);
        assert(chunks.precipitation_open_column({12,9,8}));
        assert(ignite.apply(state,feet,1.8f,false));
        assert(!Ember_Arrow::pulse(chunks,state,feet,1.8f,true)&&budget(state)==0);
        const Ember_Arrow::Ignition wet_sky{&chunks,true};
        assert(!wet_sky.apply(state,feet,1.8f,false));
        set(12,11,8,B::Stone);
        assert(!chunks.precipitation_open_column({12,9,8}));
        assert(wet_sky.apply(state,feet,1.8f,false)&&Ember_Arrow::pulse(chunks,state,feet,1.8f,true)==1);
        set(12,11,8,B::Air);
        state.clear();
        generator->set_biome(Biome_Id::Desert);
        assert(wet_sky.apply(state,feet,1.8f,false)&&Ember_Arrow::pulse(chunks,state,feet,1.8f,true)==1);
        generator->set_biome(Biome_Id::Plains);
        state.clear();
    }
    // Real projectile owner, with a fixed target plane isolating hit order.
    // Ember is provenance, separate from whether Second Flight permits pickup.
    using Shot=Ember_Arrow::Shot;
    constexpr glm::vec3 from(6.5f,8.55f,8.5f), velocity(30.f,0.f,0.f);
    const auto trace=[](glm::vec3 start,glm::vec3 dir,float reach,bool){
        if(dir.x<=0.f)return -1.f;
        const float d=(8.25f-start.x)/dir.x;
        return d>=0.f&&d<=reach?d:-1.f;
    };
    const auto simulated=[&](int water_x,Arrow_Recovery recovery,B type){
        if(water_x>=0)set(water_x,8,8,B::Water);
        Dropped_Item_Manager shots;
        assert(shots.spawn_thrown({type,1},from,velocity,false,5.f,false,false,Mark::None,recovery,Shot::Player_Bow));
        for(int i=0;i<9;++i){
            shots.update(.09f,chunks,feet,1.8f,nullptr,trace);
            auto events=shots.take_thrown_hits();
            if(events.empty())continue;
            if(water_x>=0)set(water_x,8,8,B::Air);
            assert(events.size()==1&&events[0].entity&&!events[0].hostile&&events[0].type==type&&events[0].recovery==recovery);
            return events[0].ember;
        }
        assert(false);return Shot::None;
    };
    assert(simulated(-1,Arrow_Recovery::Normal,B::Arrow)==Shot::Player_Bow);
    assert(simulated(7,Arrow_Recovery::Normal,B::Arrow)==Shot::None);
    assert(simulated(9,Arrow_Recovery::Normal,B::Arrow)==Shot::Player_Bow);
    assert(simulated(-1,Arrow_Recovery::No_Item,B::Arrow)==Shot::Player_Bow);
    assert(simulated(-1,Arrow_Recovery::Normal,B(1266))==Shot::Player_Bow);
    {
        Dropped_Item_Manager shots;
        const auto launch=[&](B t,int count,bool hostile,bool automatic,bool guardian,Mark mark){
            return shots.spawn_thrown({t,count},from,velocity,hostile,5.f,automatic,guardian,mark,
                                      Arrow_Recovery::Normal,Shot::Player_Bow);
        };
        assert(!launch(B::Snowball,1,false,false,false,Mark::None));
        assert(!launch(B::Arrow,2,false,false,false,Mark::None));
        assert(!launch(B::Arrow,1,true,false,false,Mark::None));
        assert(!launch(B::Arrow,1,false,true,false,Mark::None));
        assert(!launch(B::Arrow,1,false,false,true,Mark::None));
    }
    namespace G=Wild_Mob_Save;
    const auto fire_at=[&](Mobs_Update& mob,Dropped_Item_Manager& drops,bool enabled){
        const glm::vec3 eye=feet+glm::vec3(-2.5f,.7f,0.f),dir(1.f,0.f,0.f);
        assert(mob.aim(eye,dir,4.f)>=0.f);
        Mob_Interact_Input input;
        input.left_click=input.block_targets_entity=input.survival=input.player.survival=true;
        input.eye=eye;input.look_dir=dir;input.player.position=eye-glm::vec3(0.f,1.62f,0.f);
        input.projectile_damage=1.f;input.world=&chunks;
        if(enabled)input.projectile_ignition=ignite;
        (void)mob.interact(input,drops);
    };
    {
        Dropped_Item_Manager drops;Mobs_Update ordinary,ember;
        assert(ordinary.spawn_from_egg(B::Pig_Spawn_Egg,feet,chunks)&&ember.spawn_from_egg(B::Pig_Spawn_Egg,feet,chunks));
        fire_at(ordinary,drops,false);fire_at(ember,drops,true);
        auto a=wild_record(ordinary,G::Group::Pig),b=wild_record(ember,G::Group::Pig);
        assert(a.hp==b.hp&&budget(read(a))==0&&budget(read(b))==4);
        const float hp=b.hp;
        for(int i=1;i<=4;++i){
            ember.damage_environment(feet,chunks,drops,false);
            b=wild_record(ember,G::Group::Pig);
            assert(std::abs(b.hp-(hp-i))<.0001f&&budget(read(b))==4-i);
        }
        ember.damage_environment(feet,chunks,drops,false);
        assert(wild_record(ember,G::Group::Pig).hp==b.hp);
        ordinary.damage_environment(feet,chunks,drops,false);
        assert(wild_record(ordinary,G::Group::Pig).hp==a.hp);
        assert(chunks.get_block_world(12,8,8)==B::Air&&chunks.get_block_world(12,9,8)==B::Air);
    }
    {
        Dropped_Item_Manager drops;Mobs_Update ember;
        assert(ember.spawn_from_egg(B::Pig_Spawn_Egg,feet,chunks));fire_at(ember,drops,true);
        ember.damage_environment(feet,chunks,drops,false);
        auto b=wild_record(ember,G::Group::Pig);assert(budget(read(b))==3);
        std::ostringstream out;ember.save_wild(out);
        Mobs_Update saved;std::istringstream in(out.str());saved.load_wild(in);
        Mob_Player_View view;view.position=feet+glm::vec3(0.f,0.f,3.f);view.survival=true;
        saved.update_tick(.05f,view,chunks,drops);
        assert(budget(read(wild_record(saved,G::Group::Pig)))==3);
        saved.damage_environment(feet,chunks,drops,false);
        const auto restored=wild_record(saved,G::Group::Pig);
        assert(std::abs(restored.hp-(b.hp-1.f))<.0001f&&budget(read(restored))==2);
    }
    {
        const std::string text="VILLAGE_1 43\nR 42 10.5 8 8.5 1 0 0 0 0 0 0 0 0 520 18 0 \"1 0 0 0 0\"\n";
        Village_System owner;owner.deserialize(text);
        const glm::vec3 eye(8.f,8.9f,8.5f);
        assert(village_hp(owner)==18.f&&owner.aim(eye,{1,0,0},4.f)>=0);
        std::string feedback;
        assert(owner.interact(false,true,eye,{},true,feedback,2.f,{},nullptr,ignite));
        assert(village_hp(owner)==16.f&&owner.serialize().find(" ember 4")!=std::string::npos);
        owner.damage_environment(feet,chunks,false);
        const auto checkpoint=owner.serialize();
        assert(village_hp(owner)==15.f&&checkpoint.find(" ember 3")!=std::string::npos);
        Village_System restored;restored.deserialize(checkpoint);
        for(int i=0;i<4;++i)restored.damage_environment(feet,chunks,false);
        assert(village_hp(restored)==12.f&&restored.serialize().find(" ember ")==std::string::npos);
    }
    {
        // Resume a valid arena checkpoint just before a lethal pulse; the
        // actual environment path must use the existing trophy transaction.
        Boss_State_Save::Boss_Record row;
        row.kind=unsigned(Boss_Kind::Rift_Watch);row.name="Ember audit Watch";row.position=feet;
        row.health=.5f;row.effects="1 0 0 0 0 ember 2";
        std::stringstream input;input<<Boss_State_Save::magic<<'\n';Boss_State_Save::write(input,row);
        Mobs_Update arena;Mobs_Update::Prepared_Bosses loaded;Dropped_Item_Manager drops;
        assert(arena.prepare_bosses(&input,loaded));arena.install_prepared_bosses(std::move(loaded));
        auto core_count=[&]{int count=0;for(const auto& item:drops.get_items()){
            assert(!item.experience); if(item.stack.type==B::Rift_Watch_Core)count+=item.stack.count;
        }return count;};
        assert(core_count()==0&&!arena.take_rift_watch_victory());
        arena.damage_environment(feet,chunks,drops,false);
        assert(core_count()==1&&arena.take_rift_watch_victory()&&!arena.take_rift_watch_victory());
        arena.damage_environment(feet,chunks,drops,false);
        assert(core_count()==1&&!arena.take_rift_watch_victory());
    }
    std::cout<<"PASS landed mob/resident and actual owner reopen, four pulses/no redo, strict ember codec, immunity, water, unknown sections and no fire blocks.\n";
}
