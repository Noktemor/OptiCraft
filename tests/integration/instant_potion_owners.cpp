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
static float wild_hp(const Mobs_Update& owner,Wild_Mob_Save::Group g){
    const auto rows=saved_wild(owner);
    for(const auto& r:rows)if(r.group==g){assert(r.effects.empty()||r.effects=="1 0 0 0 0");return r.hp;}
    return 0.f;
}
static float armor_factor(const Mobs_Update& owner){
    for(const auto& row:saved_wild(owner))if(row.group==Wild_Mob_Save::Group::Hostile){
        int points=0;
        for(std::size_t j=Wild_Mob_Save::armor_begin;j<row.equip.size();++j)
            if(row.equip[j])points+=std::max(0,get_block_props(B(row.equip[j])).armor_points);
        return std::max(.20f,1.f-.04f*points);
    }
    assert(false);return 1.f;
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
static void tipped(Mobs_Update& owner,glm::vec3 feet,B arrow,Dropped_Item_Manager& drops,int physical=1,float side=-1.f){
    const auto eye=feet+glm::vec3(side*2.5f,.7f,0);
    const glm::vec3 dir(-side,0.f,0.f);
    assert(owner.aim(eye,dir,4.f)>=0.f);
    Mob_Interact_Input input;
    input.left_click=input.block_targets_entity=input.survival=input.player.survival=true;
    input.eye=eye;input.look_dir=dir;input.player.position=eye-glm::vec3(0.f,1.62f,0.f);
    input.projectile_damage=float(physical);input.projectile_effect=Arrow_Ammo::effect(arrow);
    (void)owner.interact(input,drops);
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

    namespace G=Wild_Mob_Save;
    using E=Status_Effect;
    auto& recipes=Recipe_Registry::get_instance();
    for(unsigned i=0;i<4;i++){
        const B arrow=B(1272+i),lingering=B(1268+i);
        std::array<Item_Stack,9> grid;grid.fill({B::Arrow,1});grid[4]={lingering,1};
        const auto* rec=recipes.match(grid);
        assert(rec&&rec->output_type==arrow&&rec->output_count==8);
        assert(get_block_props(lingering).is_item&&max_stack_for(lingering)==1);
        assert(get_block_props(arrow).is_item&&max_stack_for(arrow)==64);
        grid[7]={arrow,1};assert(!recipes.match(grid));
    }
    // Exact module state is measured through its own saved actor records.
    const glm::vec3 pig{8.5f,8.f,8.5f},zombie{12.5f,8.f,8.5f};
    const auto visibility=[&](glm::vec3 a,glm::vec3 b){
        return Hostile_Extras::clear_segment(a,b,[&](glm::ivec3 p){
            const auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
            return chunks.is_chunk_loaded(c.x,c.y,c.z)&&
                   !get_block_props(chunks.get_block_world(p.x,p.y,p.z)).is_solid;
        });
    };
    {
        Mobs_Update live,undead;
        undead.set_hostiles_enabled(true);
        assert(live.spawn_from_egg(B::Pig_Spawn_Egg,pig,chunks)&&undead.spawn_from_egg(B::Zombie_Spawn_Egg,zombie,chunks));
        Dropped_Item_Manager drops;
        const float base=wild_hp(live,G::Group::Pig),un=wild_hp(undead,G::Group::Hostile);
        // Measure baseline physics through the actual owner, then check magical
        // changes beyond that exact physical delta; further doses use fresh actors.
        tipped(live,pig,B::Arrow,drops);
        tipped(undead,zombie,B::Arrow,drops);
        const float physical_l=base-wild_hp(live,G::Group::Pig),physical_u=un-wild_hp(undead,G::Group::Hostile);
        assert(physical_l>0&&physical_u>0);
        Mobs_Update harm_live,harm_undead,heal_live,heal_undead;
        harm_undead.set_hostiles_enabled(true);heal_undead.set_hostiles_enabled(true);
        assert(harm_live.spawn_from_egg(B::Pig_Spawn_Egg,pig,chunks)&&heal_live.spawn_from_egg(B::Pig_Spawn_Egg,pig,chunks));
        assert(harm_undead.spawn_from_egg(B::Zombie_Spawn_Egg,zombie,chunks)&&heal_undead.spawn_from_egg(B::Zombie_Spawn_Egg,zombie,chunks));
        tipped(harm_live,pig,B(1274),drops);tipped(heal_live,pig,B(1272),drops);
        tipped(harm_undead,zombie,B(1274),drops);tipped(heal_undead,zombie,B(1272),drops);
        const auto hl=wild_hp(harm_live,G::Group::Pig),gl=wild_hp(heal_live,G::Group::Pig),
            hu=wild_hp(harm_undead,G::Group::Hostile),gu=wild_hp(heal_undead,G::Group::Hostile);
        std::cout<<"VALUES living base/"<<base<<" plain/"<<base-physical_l<<" harm/"<<hl<<" heal/"<<gl
                 <<"; undead base/"<<un<<" plain/"<<un-physical_u<<" harm/"<<hu<<" heal/"<<gu<<"\n";
        assert(std::abs(hl-(base-physical_l-6.f))<.01f&&gl==base);
        const float physical_undeath=physical_u/armor_factor(undead)*armor_factor(heal_undead);
        assert(std::abs(gu-(un-physical_undeath-6.f))<.01f&&hu==un);
    }

    {
        // Living resident accepts instant potion application, nonliving golem
        // preserves its existing immunity to both benevolent and harmful HP magic.
        const std::string villagers_text="VILLAGE_1 43\nR 42 10.5 8 8.5 1 0 0 0 0 0 0 0 0 520 18 0 \"1 0 0 0 0\"\n";
        for(B arrow:{B(1272),B(1274)}){
            Village_System villagers;villagers.deserialize(villagers_text);
            assert(village_hp(villagers)==18.f);
            assert(villagers.aim({8.f,8.9f,8.5f},{1,0,0},4.f)>=0);
            std::string feedback;
            assert(villagers.interact(false,true,{8.f,8.9f,8.5f},{},true,feedback,2.f,Arrow_Ammo::effect(arrow)));
            assert(village_hp(villagers)==(arrow==B(1272)?20.f:10.f));
        }
        for(B arrow:{B(1272),B(1274)}){
            Village_System cursed;
            cursed.deserialize(villagers_text.substr(0,villagers_text.size()-1)+" curse 1 0\n");
            assert(village_hp(cursed)==18.f);
            assert(cursed.aim({8.f,8.9f,8.5f},{1,0,0},4.f)>=0);
            std::string feedback;
            assert(cursed.interact(false,true,{8.f,8.9f,8.5f},{},true,feedback,2.f,Arrow_Ammo::effect(arrow)));
            assert(village_hp(cursed)==(arrow==B(1272)?10.f:20.f));
        }
        Village_System villagers;villagers.deserialize(villagers_text);
        Lingering_Potion::Cloud cloud{{10.5f,8.3f,8.5f},*potion_of(B(1271))};
        while(!cloud.advance()){}
        villagers.apply_instant_cloud(cloud,visibility);
        assert(village_hp(villagers)==12.f);
        for(int i=0;i<25;++i)if(cloud.advance())villagers.apply_instant_cloud(cloud,visibility);
        assert(village_hp(villagers)==12.f);
        for(B arrow:{B(1272),B(1274)}){
            Village_System golem;
            golem.deserialize("VILLAGE_1 43\nG 42 10.5 8 8.5 10.5 8 8.5 40 \"1 0 0 0 0\"\n");
            assert(village_hp(golem,'G')==40.f);
            assert(golem.aim({8.f,8.9f,8.5f},{1,0,0},4.f)>=0);
            std::string feedback;
            assert(golem.interact(false,true,{8.f,8.9f,8.5f},{},true,feedback,2.f,Arrow_Ammo::effect(arrow)));
            assert(village_hp(golem,'G')==38.f);
            Lingering_Potion::Cloud mist{{10.5f,8.3f,8.5f},*potion_of(B(1271))};
            while(!mist.advance()){}
            golem.apply_instant_cloud(mist,visibility);
            assert(village_hp(golem,'G')==38.f);
        }
    }
    {
        Mobs_Update mixed; mixed.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        const glm::vec3 live{9.5f,8.f,8.5f},undead{11.5f,8.f,8.5f};
        assert(mixed.spawn_from_egg(B::Pig_Spawn_Egg,live,chunks)&&mixed.spawn_from_egg(B::Zombie_Spawn_Egg,undead,chunks));
        const auto ph=wild_hp(mixed,G::Group::Pig),zh=wild_hp(mixed,G::Group::Hostile);
        // Damaged undead has room to heal from the same Harming cloud that
        // injures the pig; reset its impact is unnecessary for magic.
        tipped(mixed,undead,B::Arrow,drops,4,1.f);
        const float prior_z=wild_hp(mixed,G::Group::Hostile);
        assert(prior_z<zh);
        Lingering_Potion::Cloud cloud{{10.5f,8.3f,8.5f},*potion_of(B(1271))};
        while(!cloud.advance()){}
        mixed.apply_instant_cloud(cloud,visibility,&drops);
        assert(wild_hp(mixed,G::Group::Pig)==ph-6.f&&wild_hp(mixed,G::Group::Hostile)==std::min(zh,prior_z+4.f));
        const float after_z=wild_hp(mixed,G::Group::Hostile);
        for(int i=0;i<25;++i)if(cloud.advance())mixed.apply_instant_cloud(cloud,visibility,&drops);
        assert(wild_hp(mixed,G::Group::Pig)==ph-6.f&&wild_hp(mixed,G::Group::Hostile)==after_z);
    }
    {
        Mobs_Update enclosed; enclosed.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        assert(enclosed.spawn_from_egg(B::Zombie_Spawn_Egg,zombie,chunks));
        const float base=wild_hp(enclosed,G::Group::Hostile);
        Lingering_Potion::Cloud cloud{{10.5f,8.3f,8.5f},*potion_of(B(1268))};
        while(!cloud.advance()){}
        set(11,8,8,B::Stone);
        const auto radius=cloud.radius_milli;
        enclosed.apply_instant_cloud(cloud,visibility,&drops);
        assert(wild_hp(enclosed,G::Group::Hostile)==base&&cloud.radius_milli==radius);
        set(11,8,8,B::Air);
        enclosed.apply_instant_cloud(cloud,visibility,&drops);
        assert(wild_hp(enclosed,G::Group::Hostile)==base-3.f);
    }

    {
        // Rift Watch's distinct one-time victory and reward use their existing
        // transactional owner gate even when the extra tipped damage is lethal.
        constexpr auto watch=Boss_Kind::Rift_Watch;
        const auto make=[&](Mobs_Update& mob,float hp){
            Boss_State_Save::Boss_Record row;
            row.kind=unsigned(watch);row.name="Instant Audit Watch";row.position={24.5f,8,8.5f};row.health=hp;
            std::stringstream data;data<<Boss_State_Save::magic<<'\n';Boss_State_Save::write(data,row);
            Mobs_Update::Prepared_Bosses loaded;
            assert(mob.prepare_bosses(&data,loaded));mob.install_prepared_bosses(std::move(loaded));
        };
        const auto core_count=[](const Dropped_Item_Manager& drops){
            int n=0;for(const auto& row:drops.get_items())if(row.stack.type==B::Rift_Watch_Core)n+=row.stack.count;return n;
        };
        const auto aim=[&](Mobs_Update& mob){
            for(float d:{1.6f,2.3f,3.f})for(float side:{-1.f,1.f}){
                const glm::vec3 eye{24.5f+side*3.f,8.f+d,8.5f};
                const glm::vec3 dir{-side,0,0};if(mob.aim(eye,dir,5.f)>=0)return std::pair{eye,dir};
            }
            assert(false);return std::pair{glm::vec3{},glm::vec3{}};
        };
        for(int mode=0;mode<2;++mode){
            Mobs_Update mob;Dropped_Item_Manager drops;make(mob,5.f);
            if(mode==0){
                const auto [eye,dir]=aim(mob);Mob_Interact_Input input;
                input.left_click=input.block_targets_entity=input.survival=input.player.survival=true;
                input.eye=eye;input.look_dir=dir;input.player.position=eye-glm::vec3(0,1.62f,0);
                input.projectile_damage=1.f;input.projectile_effect=Arrow_Ammo::effect(B(1274));
                (void)mob.interact(input,drops);
                (void)mob.interact(input,drops);
            }else{
                Lingering_Potion::Cloud mist{{24.5f,8.3f,8.5f},*potion_of(B(1271))};
                while(!mist.advance()){}
                mob.apply_instant_cloud(mist,visibility,nullptr); // deny lethal, no place to publish reward
                assert(!mob.take_rift_watch_victory());
                mob.apply_instant_cloud(mist,visibility,&drops);
                assert(core_count(drops)==0); // failed admission cannot be repeated by the same cloud
                Lingering_Potion::Cloud fresh{{24.5f,8.3f,8.5f},*potion_of(B(1271))};
                while(!fresh.advance()){}
                mob.apply_instant_cloud(fresh,visibility,&drops);
                mob.apply_instant_cloud(fresh,visibility,&drops);
            }
            assert(core_count(drops)==1&&mob.take_rift_watch_victory()&&!mob.take_rift_watch_victory());
        }
    }
    std::cout<<"PASS exact recipe registry and branded HP via production owners, physical once and inversion\n";
}
