#include "utils/configs/Config_Player.h"
#include "core/game/Hud_Item_Slot.h"
#include "entities/player/Player.h"
#include "mobs/Mobs_Update.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/crafting/Furnace.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <cassert>
#include <cmath>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <thread>

using B=Block_Types;
using namespace Wild_Mob_Save;
constexpr glm::ivec3 oven{16,8,16};
int count(const Dropped_Item_Manager& drops,B t){
    int n=0;for(const auto& d:drops.get_items())if(!d.collecting&&d.stack.type==t)n+=d.stack.count;
    return n;
}
Record fixture(float x,float z,const char* name,bool wool=true,bool baby=false,float hp=8){
    Record r;r.group=Group::Passive;r.kind=1;r.hp=hp;r.position={x,8,z};
    r.wool=wool;r.wool_timer=wool?0:89.f;r.fleece_color=14;r.custom_name=name;
    if(baby)r.breeding.make_baby();
    return r;
}
Record find(const Mobs_Update& mobs,const char* name){
    std::stringstream saved;mobs.save_wild(saved);Store store;store.load(saved);
    std::optional<Record> r;store.each([&](auto& v){if(v.custom_name==name){assert(!r);r=v;}});
    assert(r);return *r;
}
int main(int argc,char** argv){
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const auto raw=get_block_props(B::Raw_Mutton),meal=get_block_props(B::Cooked_Mutton);
    assert(raw.is_item&&raw.food_points==2&&raw.food_saturation==1.2f);
    assert(meal.is_item&&meal.food_points==6&&meal.food_saturation==9.6f);
    assert(raw.uv_icon!=meal.uv_icon&&Pets::meat(B::Raw_Mutton)&&Pets::meat(B::Cooked_Mutton));
    assert(Localization::get().set_language("ru")&&make_hud_slot({B::Raw_Mutton,1}).name=="Сырая баранина");
    assert(make_hud_slot({B::Cooked_Mutton,1}).name=="Жареная баранина");
    assert(Localization::get().set_language("en")&&make_hud_slot({B::Cooked_Mutton,1}).name=="Cooked Mutton");
    Player player;player.set_hunger_enabled(true);
    assert(!player.eat_item(B::Raw_Mutton,raw.food_points,raw.food_saturation));
    player.add_exhaustion((player.get_saturation()+10.f)*Config::hunger_exhaustion_threshold);
    player.update_hunger(.01f);
    const auto baseline=player.get_food_level();
    assert(baseline<=12&&baseline>=8);
    assert(player.eat_item(B::Raw_Mutton,raw.food_points,raw.food_saturation)&&player.get_food_level()==baseline+2);
    assert(player.eat_item(B::Cooked_Mutton,meal.food_points,meal.food_saturation)&&player.get_food_level()==baseline+8);
    assert(std::abs(player.get_saturation()-10.8f)<.001f);
    const auto dir=std::filesystem::path(argv[1]);std::filesystem::create_directories(dir);
    const World_File file(dir/"world.json");World_Settings st;st.seed=31337;st.dimension="superflat";st.generation_algorithm=6;
    assert(file.save(st));
    auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);
    gen->set_generation_algorithm(6);
    auto load=[&](Chunk_Manager& w){
        w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(25);
        while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){
            w.update_player_position(14,8,13);std::this_thread::sleep_for(std::chrono::milliseconds(6));
        }
        assert(w.is_chunk_loaded(0,0,0));
    };
    {
        Chunk_Manager w(1,false);load(w);
        for(int x=7;x<=23;++x)for(int z=8;z<=19;++z)
            if(w.get_block_world(x,7,z)!=B::Stone)assert(w.set_block_world(x,7,z,B::Stone));
        Mobs_Update mobs;mobs.set_hostiles_enabled(false);
        Dropped_Item_Manager drops;
        std::stringstream input;input<<magic<<'\n';
        write(input,fixture(9.5f,10.5f,"Woolly"));
        write(input,fixture(12.5f,10.5f,"Shorn",false));
        write(input,fixture(15.5f,10.5f,"Lamb",true,true));
        write(input,fixture(18.5f,10.5f,"Fire",false,false,1));
        write(input,fixture(21.5f,10.5f,"Hot Hit"));
        mobs.load_wild(input);
        Mob_Player_View view;view.position={15.5f,8,14.5f};view.overworld=false;view.alive=false;
        for(int tick=0;tick<3;++tick)(void)mobs.update_tick(.05f,view,w,drops);
        const auto kill=[&](const char* who){
            const auto r=find(mobs,who);
            Mob_Interact_Input click;click.look_dir={0,0,-1};
            float hit=-1.f;
            for(const float f:{.76f,.64f,.9f,.54f}){
                click.eye=r.position+glm::vec3(0,f*r.breeding.size_factor(),2.f);
                hit=mobs.aim(click.eye,click.look_dir,4.f);
                if(hit>=0)break;
            }
            if(hit<0)std::cerr<<"Missing aim on "<<who<<" near "<<r.position.x<<","<<r.position.y<<","<<r.position.z<<'\n';
            assert(hit>=0);
            click.left_click=true;click.block_targets_entity=true;click.projectile_damage=30.f;
            click.survival=true;click.world=&w;click.player=view;click.player.alive=true;click.player.position=click.eye;
            (void)mobs.interact(click,drops);
        };
        kill("Woolly");
        const int first=count(drops,B::Raw_Mutton);assert(first>=1&&first<=2&&count(drops,B(262))==1);
        kill("Shorn");
        const int budget=count(drops,B::Raw_Mutton);assert(budget>=first+1&&budget<=first+2&&count(drops,B(262))==1);
        kill("Lamb");
        assert(count(drops,B::Raw_Mutton)==budget&&count(drops,B(262))==1);
        const auto add_heat=[&](const char* who){
            const auto p=glm::ivec3(glm::floor(find(mobs,who).position+glm::vec3(0,.1f,0)));
            assert(w.set_block_world(p.x,p.y,p.z,B::Fire));
        };
        add_heat("Hot Hit");kill("Hot Hit");
        const int hot=count(drops,B::Cooked_Mutton);assert(hot>=1&&hot<=2&&count(drops,B(262))==2);
        add_heat("Fire");
        mobs.damage_environment(view.position,w,drops);
        const int cooked=count(drops,B::Cooked_Mutton);
        assert(cooked>=hot+1&&cooked<=hot+2&&count(drops,B::Raw_Mutton)==budget&&count(drops,B(262))==2);
        mobs.damage_environment(view.position,w,drops);
        assert(count(drops,B::Cooked_Mutton)==cooked);
        mobs.shutdown();

        assert(w.set_block_world(oven.x,oven.y,oven.z,B::Furnace));
        auto* e=w.get_block_entity(oven.x,oven.y,oven.z);assert(e);
        const auto& recipes=Smelting_Registry::get_instance();
        e->slots[0]={B::Raw_Mutton,2};e->slots[1]={B::Charcoal,1};
        assert(Furnace::tick(*e,9.f,recipes).ignited&&e->slots[2].is_empty()&&e->cook_progress==9.f);
        assert(w.save_all());
    }
    {
        Chunk_Manager w(1,false);load(w);
        auto* e=w.get_block_entity(oven.x,oven.y,oven.z);assert(e&&e->cook_progress==9.f&&e->slots[0].type==B::Raw_Mutton);
        const auto& recipes=Smelting_Registry::get_instance();
        assert(Furnace::tick(*e,1.f,recipes).completed&&e->slots[0].count==1&&e->slots[2].type==B::Cooked_Mutton);
        assert(Furnace::tick(*e,10.f,recipes).completed&&e->slots[0].is_empty()&&e->slots[2].count==2);
        assert(w.save_all());
    }
    {
        Chunk_Manager w(1,false);load(w);
        auto* e=w.get_block_entity(oven.x,oven.y,oven.z);
        assert(e&&e->slots[2].type==B::Cooked_Mutton&&e->slots[2].count==2);
    }
    std::cout<<"PASS adult/sheared/baby drops, direct and lethal heat, no repeated death drop, furnace restart and cooked output, player food and pet food rule.\n";
}
