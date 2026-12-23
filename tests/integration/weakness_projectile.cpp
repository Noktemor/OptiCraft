// Headless, production-linked projectile-owner test. Pass one new scratch
// world path; no render context or player world is used.
// From source: python3 tools/link_mesh_fixture.py BUILD OUT tests/integration/weakness_projectile.cpp
// Then from BUILD: /absolute/path/OUT /absolute/path/to/new-scratch-world
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "entities/items/Dropped_Item.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
#include "entities/hostile/Hostile_Extras.h"
#include "entities/effects/Lingering_Potion_Cloud.h"
#include "world/crafting/Recipe.h"
#include "world/combat/Shield_Guard.h"
#include "mobs/village/Villager_Curse.h"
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
    constexpr glm::vec3 feet{12.5f,8.f,8.5f},origin{6.5f,9.15f,8.5f},velocity{24.f,0.f,0.f};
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
    const auto next_hit=[&](Dropped_Item_Manager& items,const Projectile_Trace& trace={}){
        for(int i=0;i<30;++i){
            items.update(.025f,chunks,feet,1.8f,nullptr,trace);
            const auto out=items.take_thrown_hits();
            if(!out.empty()){
                assert(out.size()==1&&items.take_thrown_hits().empty());
                return out.front();
            }
        }
        assert(false&&"projectile produced no collision");
        return Thrown_Hit{};
    };

    using E=Status_Effect;
    const auto type=B(1267);
    assert(Arrow_Ammo::arrow(type)&&Arrow_Ammo::effect(type)->duration==30.f);
    auto& recipes=Recipe_Registry::get_instance();
    for(unsigned i=0;i<2;i++){
        const auto expected=B(1266+i),lingering=B(1264+i);
        const auto& props=get_block_props(expected);
        assert(props.is_item&&!props.is_solid&&max_stack_for(expected)==64);
        assert(get_block_props(lingering).is_item&&max_stack_for(lingering)==1);
        std::array<Item_Stack,9> grid;grid.fill({B::Arrow,1});grid[4]={lingering,1};
        auto matched=recipes.match(grid);assert(matched&&matched->output_type==expected&&matched->output_count==8);
        grid[0]={expected,1};assert(!recipes.match(grid));
        grid[0]={B::Arrow,1};grid[4]={B::Weakness_Splash,1};assert(!recipes.match(grid));
    }
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    *inv.get_panel_slot_mutable(27)={B::Bow,1};
    *inv.get_panel_slot_mutable(28)={B::Arrow,2};
    *inv.get_panel_slot_mutable(29)={type,1};
    inv.select_index(2);inv.swap_offhand();inv.select_index(0);
    Inventory restored;restored.deserialize(inv.serialize());
    assert(restored.offhand().type==type&&restored.offhand().count==1);
    restored.set_mode(Game_Mode::Survival);restored.select_index(0);
    const auto before=restored.serialize();
    assert(!restored.use_first_ammo_after_commit(B::Bow,B::Arrow,Arrow_Ammo::arrow,
        [](const Item_Stack&){return false;})&&restored.serialize()==before);
    Dropped_Item_Manager fired;
    const auto launch=[&](const Item_Stack& s){return fired.spawn_thrown(s,origin,velocity,false,6.f,true);};
    assert(restored.use_first_ammo_after_commit(B::Bow,B::Arrow,Arrow_Ammo::arrow,launch));
    assert(restored.offhand().is_empty()&&restored.get_hotbar_slot(1).count==2);
    const auto hit=next_hit(fired);
    assert(hit.entity&&hit.automated&&hit.hostile&&hit.type==type&&hit.damage==6.f);
    for(int i=0;i<20;i++)fired.update(.025f,chunks,feet,1.8f,nullptr,{});
    assert(fired.take_thrown_hits().empty());
    assert(restored.use_first_ammo_after_commit(B::Bow,B::Arrow,Arrow_Ammo::arrow,launch));
    const auto plain=next_hit(fired);assert(plain.type==B::Arrow&&!Arrow_Ammo::effect(plain.type));
    assert(restored.get_hotbar_slot(1).count==1);
    {
        Shield_Guard guard;for(unsigned i=0;i<Shield_Guard::raise_ticks;i++)guard.update(Shield_Guard::Hand::Off,0);
        assert(guard.blocks(glm::vec3(-1,0,0),-hit.direction));
        assert(!guard.blocks(glm::vec3(1,0,0),-hit.direction));
        for(int y=8;y<=10;y++)set(9,y,8,B::Stone);
        assert(fired.spawn_thrown({type,1},origin,velocity,false,6.f,true));
        const auto miss=next_hit(fired);assert(!miss.entity&&miss.type==type&&miss.position.x<9.f);
        for(int y=8;y<=10;y++)set(9,y,8,B::Air);
    }
    {
        Status_Effects effects; Villager_Curse::State curse;
        assert(Villager_Curse::turn(curse));
        assert(!Villager_Curse::start(curse,effects.has(E::Weakness)));
        const auto p=Arrow_Ammo::effect(hit.type); assert(p);
        effects.apply(p->effect,p->duration,p->amplifier);
        Status_Effects deserialized;assert(deserialized.deserialize(effects.serialize())&&deserialized.has(E::Weakness));
        assert(deserialized.slots().front().remaining==30.f);
        assert(deserialized.attack_damage(7.f)==3.f);
        assert(Villager_Curse::start(curse,deserialized.has(E::Weakness)));
        assert(!Villager_Curse::start(curse,true));
        assert(!Villager_Curse::step(curse,19.f)&&Villager_Curse::step(curse,1.f));
        assert(!Villager_Curse::step(curse,1.f));
        deserialized.update(30.f);assert(!deserialized.has(E::Weakness));
    }

    {
        // Production tick uses this same traced visibility policy. A single
        // target at radius 2 must not consume cloud radius through a wall.
        const auto center=glm::vec3(8.5f,8.02f,8.5f);
        const auto nearby=glm::vec3(10.5f,8.f,8.5f);
        const auto visible=[&](glm::vec3 a,glm::vec3 b){
            return Hostile_Extras::clear_segment(a,b,[&](glm::ivec3 p){
                const auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
                return chunks.is_chunk_loaded(c.x,c.y,c.z)&&
                       !get_block_props(chunks.get_block_world(p.x,p.y,p.z)).is_solid;
            });
        };
        Lingering_Potion::Cloud c{center,*potion_of(B(1264))};
        while(!c.advance()){}
        Status_Effects npc,player;
        const int radius=c.radius_milli;
        set(9,8,8,B::Stone);
        assert(!c.apply_visible(nearby,1.8f,npc,false,visible)&&!npc.has(E::Weakness)&&c.radius_milli==radius);
        assert(!c.apply_visible(nearby,1.8f,player,true,visible)&&!player.has(E::Weakness)&&c.radius_milli==radius);
        set(9,8,8,B::Air);
        assert(c.apply_visible(nearby,1.8f,npc,false,visible)&&npc.has(E::Weakness)&&c.radius_milli==radius-500);
        assert(!c.apply_visible(nearby,1.8f,npc,false,visible)&&c.radius_milli==radius-500);
        assert(c.apply_visible(nearby,1.8f,player,true,visible)&&player.has(E::Weakness)&&c.radius_milli==radius-1000);
        set(9,8,8,B::Stone);
        Lingering_Potion::Cloud old{center,*potion_of(B::Lingering_First)};
        while(!old.advance()){}
        Status_Effects legacy;
        assert(old.apply_visible(nearby,1.8f,legacy,true,visible)&&legacy.has(E::Regeneration));
    }
    {
        Dropped_Item_Manager drops;drops.spawn({type,8},origin,{});drops.spawn({B(1264),1},feet,{});
        std::ostringstream out;drops.save(out);Dropped_Item_Manager reopened;
        std::istringstream in(out.str());assert(reopened.load(in));
        std::ostringstream checked;reopened.save(checked);assert(checked.str()==out.str());
    }
    std::cout<<"PASS registry both 8-arrow crafts/limits, real inventory offhand+rollback, projectile hit/single event/wall and cloud LOS, shield direction policy, saved item/effect and existing cure gate\n";
}
