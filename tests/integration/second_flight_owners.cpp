// Headless, production-linked projectile-owner test. Pass one new scratch
// world path; no render context or player world is used.
// From source: python3 tools/link_mesh_fixture.py BUILD OUT tests/integration/second_flight_owners.cpp
// Then from BUILD: /absolute/path/OUT /absolute/path/to/new-scratch-world
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "entities/items/Dropped_Item.h"
#include "world/enchanting/Enchanting.h"
#include "world/logic/Copper_Button.h"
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


    using K=Enchanting::Kind;
    constexpr K flight=K(16);
    constexpr B plain=B::Arrow, special=B(1275),button=B(302),target=B::Signal_Target;
    enum class Source {Player,Hostile,Automated,Guardian};
    const auto shoot=[&](Dropped_Item_Manager& drop,B t,Arrow_Recovery policy,Source from=Source::Player,
                          unsigned count=1,glm::vec3 source=glm::vec3(6.5f,9.15f,8.5f),glm::vec3 speed=glm::vec3(24,0,0)){
        return drop.spawn_thrown({t,int(count)},source,speed,from==Source::Hostile,5.f,
            from==Source::Automated,from==Source::Guardian,Rime_Archer::Arrow_Mark::None,policy);
    };
    const auto snapshot=[](const Dropped_Item_Manager& d){
        std::ostringstream out;d.save(out);assert(out);return out.str();
    };
    {
        Inventory inv;inv.set_mode(Game_Mode::Survival);
        auto* bow=inv.get_panel_slot_mutable(27);*bow={B::Bow,1,7};*inv.get_panel_slot_mutable(28)={plain,1};
        assert(Enchanting::apply(*bow,flight,1));
        inv.select_index(0);
        Dropped_Item_Manager shots; bool retained=false;B chosen=B::Air;
        auto send=[&](const Item_Stack& stack,bool value){
            chosen=stack.type;retained=value;
            return shots.spawn_thrown(stack,origin,velocity,false,5.f,false,false,
                Rime_Archer::Arrow_Mark::None,value?Arrow_Recovery::No_Item:Arrow_Recovery::Normal);
        };
        const auto before=inv.serialize();
        assert(!inv.use_bow_ammo_after_commit(Arrow_Ammo::arrow,[](const Item_Stack&,bool){return false;}));
        assert(inv.serialize()==before&&shots.size()==0);
        {
            Dropped_Item_Manager cap;
            for(int j=0;j<Config::dropped_projectile_max_count;j++)
                assert(shoot(cap,plain,Arrow_Recovery::Normal));
            assert(!inv.use_bow_ammo_after_commit(Arrow_Ammo::arrow,[&](const Item_Stack& s,bool keep){
                return cap.spawn_thrown(s,origin,velocity,false,5.f,false,false,Rime_Archer::Arrow_Mark::None,
                                         keep?Arrow_Recovery::No_Item:Arrow_Recovery::Normal);
            }));
            assert(inv.serialize()==before&&cap.size()==Config::dropped_projectile_max_count);
        }
        assert(inv.use_bow_ammo_after_commit(Arrow_Ammo::arrow,send)&&retained&&chosen==plain);
        assert(inv.get_hotbar_slot(1).count==1&&inv.get_selected_stack().damage==7&&shots.size()==1);
        assert(snapshot(shots)=="OC_DROPS 1 0\n");
        // Bow wear belongs to Player_Actions after publication; exercise its
        // actual inventory durability owner separately in this headless path.
        assert(!inv.damage_selected_tool(1)&&inv.get_selected_stack().damage==8);
        Item_Stack named{plain,1};named.custom_name="named witness";
        *inv.get_panel_slot_mutable(29)=named;inv.select_index(2);inv.swap_offhand();inv.select_index(0);
        assert(inv.use_bow_ammo_after_commit(Arrow_Ammo::arrow,send)&&!retained&&chosen==plain);
        assert(inv.offhand().is_empty()&&inv.get_hotbar_slot(1).count==1);
        *inv.get_panel_slot_mutable(29)={special,1};inv.select_index(2);inv.swap_offhand();inv.select_index(0);
        assert(inv.use_bow_ammo_after_commit(Arrow_Ammo::arrow,send)&&!retained&&chosen==special);
        assert(inv.offhand().is_empty()&&inv.get_hotbar_slot(1).count==1);
        *inv.get_panel_slot_mutable(28)={};unsigned publications=0;
        assert(!inv.use_bow_ammo_after_commit(Arrow_Ammo::arrow,
            [&](const Item_Stack&,bool){++publications;return true;})&&publications==0);
        inv.set_mode(Game_Mode::Creative);
        assert(inv.use_bow_ammo_after_commit(Arrow_Ammo::arrow,send)&&!retained&&chosen==plain);
        inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(28)={plain,1};*bow={B::Bow,1};
        assert(inv.use_bow_ammo_after_commit(Arrow_Ammo::arrow,send)&&!retained&&inv.get_hotbar_slot(1).is_empty());
    }
    {
        Dropped_Item_Manager shots;
        assert(!shoot(shots,special,Arrow_Recovery::No_Item));
        assert(!shoot(shots,B::Snowball,Arrow_Recovery::No_Item));
        assert(!shoot(shots,plain,Arrow_Recovery::No_Item,Source::Player,2));
        for(Source s:{Source::Hostile,Source::Automated,Source::Guardian})
            assert(!shoot(shots,plain,Arrow_Recovery::No_Item,s)&&shots.size()==0);
        Item_Stack named{plain,1};named.custom_name="not stock";
        assert(!shots.spawn_thrown(named,origin,velocity,false,5.f,false,false,
            Rime_Archer::Arrow_Mark::None,Arrow_Recovery::No_Item));
        assert(!shots.spawn_thrown({plain,1},origin,velocity,false,5.f,false,false,
            Rime_Archer::Arrow_Mark::Rime,Arrow_Recovery::No_Item));
    }
    {
        // Real physical mob collision yields exactly one hit and retains
        // normal damage, type and range, but different recovery policy.
        const auto witness=[](glm::vec3 from,glm::vec3 dir,float reach,bool guardian){
            assert(!guardian);const auto t=(11.f-from.x)/dir.x;
            return t>=0&&t<=reach?t:-1.f;
        };
        Dropped_Item_Manager a,b;
        assert(shoot(a,plain,Arrow_Recovery::Normal)&&shoot(b,plain,Arrow_Recovery::No_Item));
        const auto aa=next_hit(a,witness),bb=next_hit(b,witness);
        assert(aa.entity&&bb.entity&&!bb.hostile&&aa.position==bb.position&&aa.type==bb.type&&aa.damage==bb.damage);
        assert(aa.recovery==Arrow_Recovery::Normal&&bb.recovery==Arrow_Recovery::No_Item);
        assert(snapshot(b)=="OC_DROPS 1 0\n");
    }
    {
        for(int y=8;y<=11;++y)set(9,y,8,B::Stone);
        Dropped_Item_Manager a,b;
        assert(shoot(a,plain,Arrow_Recovery::Normal)&&shoot(b,plain,Arrow_Recovery::No_Item));
        const auto aa=next_hit(a),bb=next_hit(b);
        assert(!aa.entity&&!bb.entity&&aa.position==bb.position&&aa.recovery==Arrow_Recovery::Normal&&bb.recovery==Arrow_Recovery::No_Item);
        assert(b.size()==0&&snapshot(b)=="OC_DROPS 1 0\n");
        set(9,9,8,target);
        assert(shoot(b,plain,Arrow_Recovery::No_Item,Source::Player,1,{6.5f,9.7f,8.5f}));
        const auto scored=next_hit(b);
        assert(scored.signal_impact&&scored.signal_impact->cell==glm::ivec3(9,9,8));
        assert(scored.recovery==Arrow_Recovery::No_Item&&b.size()==0);
        for(int y=8;y<=11;++y)set(9,y,8,B::Air);
    }
    {
        // A wall-mounted Oak button at x=9 is genuine small collision geometry.
        assert(Copper_Button::wooden(button));set(9,9,8,button);set(10,9,8,B::Stone);
        if(chunks.get_block_meta_world(9,9,8)!=0)assert(chunks.set_block_meta_world(9,9,8,0));
        const glm::vec3 mouth{8.2f,9.50f,8.5f};
        Dropped_Item_Manager stock,virtual_pin;
        assert(shoot(stock,plain,Arrow_Recovery::Normal,Source::Player,1,mouth));
        assert(shoot(virtual_pin,plain,Arrow_Recovery::No_Item,Source::Player,1,mouth));
        const auto a=next_hit(stock),b=next_hit(virtual_pin);
        assert(a.button_anchor&&b.button_anchor&&a.button_anchor==b.button_anchor&&a.position==b.position);
        assert(a.recovery==Arrow_Recovery::Normal&&b.recovery==Arrow_Recovery::No_Item);
        assert(stock.size()==1&&virtual_pin.size()==1);
        assert(!stock.get_items().front().thrown&&virtual_pin.get_items().front().thrown);
        assert(stock.get_items().front().button_anchor&&virtual_pin.get_items().front().button_anchor);
        assert(snapshot(stock).starts_with("OC_DROPS 1 1\n")&&snapshot(virtual_pin)=="OC_DROPS 1 0\n");
        Dropped_Item_Manager reloaded;std::istringstream in(snapshot(virtual_pin));
        assert(reloaded.load(in)&&reloaded.size()==0);
        Dropped_Item_Manager physical_reloaded;std::istringstream pinned(snapshot(stock));
        assert(physical_reloaded.load(pinned)&&physical_reloaded.size()==1&&
               physical_reloaded.get_items().front().button_anchor==a.button_anchor);
        Inventory pc;pc.set_mode(Game_Mode::Survival);
        assert(chunks.set_block_meta_world(9,9,8,8)); // pressing preserves mount
        for(int i=0;i<24;++i)virtual_pin.update(.05f,chunks,{9.5f,9.f,8.5f},1.8f,&pc,{});
        assert(virtual_pin.size()==1&&virtual_pin.get_items().front().button_anchor&&!pc.has_resource(plain));
        assert(virtual_pin.hopper_index().empty());
        assert(!virtual_pin.trace_fishing_item({8.f,9.5f,8.5f},{1,0,0},2.f));
        assert(virtual_pin.refresh_residency(chunks)&&virtual_pin.dormant_size()==0);
        assert(chunks.set_block_meta_world(9,9,8,1)); // reorientation expires the virtual pin
        virtual_pin.update(.05f,chunks,{9.5f,9.f,8.5f},1.8f,&pc,{});
        assert(virtual_pin.size()==0&&!pc.has_resource(plain));
        // The old, physical control arrow remains a real item after detachment.
        stock.update(.05f,chunks,{15.f,9.f,8.5f},1.8f,nullptr,{});
        assert(stock.size()==1&&!stock.get_items().front().button_anchor);
        assert(chunks.set_block_meta_world(9,9,8,0));
        assert(shoot(virtual_pin,plain,Arrow_Recovery::No_Item,Source::Player,1,mouth));
        assert(next_hit(virtual_pin).button_anchor&&virtual_pin.size()==1);
        virtual_pin.update(Config::dropped_projectile_lifetime+.1f,chunks,{9.5f,9.f,8.5f},1.8f,&pc,{});
        assert(virtual_pin.size()==0&&!pc.has_resource(plain));
        assert(shoot(virtual_pin,plain,Arrow_Recovery::No_Item,Source::Player,1,mouth));
        assert(next_hit(virtual_pin).button_anchor);
        set(9,9,8,B::Air);
        virtual_pin.update(.05f,chunks,{9.5f,9.f,8.5f},1.8f,&pc,{});
        assert(virtual_pin.size()==0&&!pc.has_resource(plain));
    }
    std::cout<<"PASS survival template selection/rollback, strict sources, real mob/solid/signal/wood collisions and no virtual pickup, hook, hopper or reload\n";
}
