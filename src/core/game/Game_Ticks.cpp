#include "world/crafting/Chorus_Cultivation.h"
#include <limits>
#include "mobs/Entity_Cramming.h"
#include "physics/Falling_Support.h"
#include "physics/Lava_Fire.h"
#include "world/crafting/Soil_Compaction.h"
#include "entities/effects/Suffocation.h"
#include "entities/hostile/Zombie_Fire_Contact.h"
#include "world/blocks/Shield_Banner_Rules.h"
#include "world/progression/Material_Advancements.h"
#include "world/logic/Cauldron_Quench.h"
#include "world/crafting/Leaf_Decay.h"
#include "world/decoration/Headwear_Rules.h"
#include "world/enchanting/Anvil_Wear.h"
#include "entities/items/Experience_Flask.h"
#include "world/portals/Fire_Charge.h"
#include "mobs/Fauna_Egg_Items.h"
#include "mobs/Spawner_Rules.h"
#include "world/crafting/Double_Flower.h"
#include "world/crafting/Double_Flower_Fertilizer.h"
#include "world/blocks/Ladder_Mount.h"
#include "world/crafting/Mushroom_Growth.h"
#include "world/decoration/Precipitation_Climate.h"
#include "world/decoration/Snowfall.h"
#include "utils/profiling/Profiler.h"
#include "core/game/Game.h"
#include "world/structures/Beacon_Logic.h"
#include "world/structures/Depth_Hum.h"
#include "core/game/Gameplay_Step_Dispatch.h"

#include "core/game/Game_Copper_Events.h"
#include "core/game/World_Audio_Cues.h"
#include "audio/Resonator_Timbre.h"
#include "entities/effects/Environment_Damage.h"
#include "entities/effects/Status_Effects.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
#include "entities/effects/Beacon_Arrow.h"
#include "entities/hostile/Hostile_Extras.h"
#include "entities/hostile/Dune_Worn.h"
#include "entities/hostile/Mine_Spinner.h"
#include "entities/hostile/Rime_Archer.h"
#include "entities/player/Thorn_Crown.h"
#include "mobs/Effect_Particles.h"
#include "utils/configs/Config_Camera.h"
#include "utils/configs/Config_Capture.h"
#include "utils/configs/Config_Effects.h"
#include "utils/configs/Config_Items.h"
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_Player.h"
#include "utils/configs/Config_Render.h"
#include "utils/configs/Config_Window.h"
#include "utils/configs/Config_World.h"
#include "utils/logging/Logger.h"
#include "utils/text/Localization.h"
#include "world/blocks/Record_Player.h"
#include "world/combat/Egg_Hatch.h"
#include "world/crafting/Smelting.h"
#include "world/crafting/Cocoa_Pods.h"
#include "world/crafting/Grass_Bonemeal.h"
#include "world/fluids/Liquid_Bucket.h"
#include "world/logic/Cauldron_Logic.h"
#include "world/logic/Compost_Transfer.h"
#include "world/logic/Copper_Assembler.h"
#include "world/logic/Copper_Automation.h"
#include "world/logic/Copper_Meter.h"
#include "world/logic/Copper_Wire_Visual.h"
#include "world/logic/Dispenser_Exchange.h"
#include "world/logic/Dispenser_Flask.h"
#include "world/logic/Echo_Sensor.h"
#include "world/logic/Hopper.h"
#include "world/portals/Portal_Ignition.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <iterator>
#include <optional>
#include <random>
#include <charconv>
#include <stdexcept>
#include <string_view>
#include <utility>

// --- Тики -------------------------------------------------------------------------------
// Системы, которые живут в тиках (20 в секунду). Порядок: Pre -> Simulate -> Post.
// Животные — отдельным модулем (mobs/Mobs_Update.h). Ввод, камера и отрисовка сюда не входят.
namespace {
    struct Combat_Damage {
        int damage;std::optional<glm::vec3> toward_attacker;
        std::optional<Potion_Info> projectile_effect{};
        Melee_Affliction affliction=Melee_Affliction::None;
        bool rime_slow=false;
        bool physical_arrow=false;
        std::uint64_t body_contact=0;
        bool axe_strike=false;
        std::uint64_t pet_source=0; // arrow owner, not a reflective melee contact
    };
    struct Jellyfish_Sting { int damage; };
    struct Copper_Triggered { glm::ivec3 position; };
    struct Cocoa_Support_Changed { glm::ivec3 position; };
    struct Wart_Support_Changed { glm::ivec3 position; };
    struct Ladder_Support_Changed { glm::ivec3 position; };
    struct Double_Flower_Changed { glm::ivec3 base; };
    struct Copper_Daylight_Sampler {
        const Chunk_Manager& chunks;
        Dimension_Id dimension;
        double phase;
        bool rain;
        mutable std::optional<Copper_Automation::Daylight_Curve> curve{};
        int operator()(glm::ivec3 p,bool inverse) const {
            if(dimension==Dimension_Id::End){
                const int sky=chunks.get_rift_sensor_sky(p);
                return inverse?15-sky:sky;
            }
            if(!curve)curve=Copper_Automation::daylight_curve(phase,rain);
            return curve->signal(chunks.get_packed_light_world(p.x,p.y,p.z)>>4,inverse);
        }
    };
    void attach_daylight(Logic_Manager::World_Access& access,const Chunk_Manager& chunks,
                         const Dimension_Info& dimension,double phase,bool rain) {
        // In skyless dimensions only a manual toggle applies the zero-sky
        // value in Logic_Manager. It does not enable the periodic ticker.
        if(dimension.id==Dimension_Id::End||dimension.has_sky_light)
            access.daylight_signal=Copper_Daylight_Sampler{
                chunks,dimension.id,phase,dimension.id==Dimension_Id::Overworld&&rain};
    }
}
void Game::attachment_arrival_notice(std::vector<glm::ivec3> ladders,std::vector<glm::ivec3> flowers){
    m_tick.events().emit_batch(std::move(ladders),[](glm::ivec3 cell){return Ladder_Support_Changed{cell};});
    m_tick.events().emit_batch(std::move(flowers),[](glm::ivec3 base){return Double_Flower_Changed{base};});
}
void Game::block_change_tick_notice(glm::ivec3 p,std::optional<Logic_Manager::Previous_Block> previous) {
    auto& chunks=*m_chunk_manager_ptr;
    const auto type=chunks.get_block_world(p.x,p.y,p.z);
    if(m_crops_ptr){
        if(previous&&previous->first!=type&&(Leaf_Decay::log(previous->first)||Leaf_Decay::leaf(previous->first)))
            m_crops_ptr->notify_tree_removed(p,chunks,true);
        else if(!previous&&type==Block_Types::Air)m_crops_ptr->notify_tree_removed(p,chunks,false);
    }
    if(m_crops_ptr&&previous&&previous->first==Block_Types::Chorus_Plant&&
       (previous->second==Chorus_Cultivation::root||Chorus_Cultivation::is_stem(previous->second))&&
       (type!=Block_Types::Chorus_Plant||chunks.get_block_meta_world(p.x,p.y,p.z)!=previous->second))
        m_crops_ptr->notify_chorus_removed(p);
    if(previous&&previous->first==Block_Types::Jungle_Log&&type!=Block_Types::Jungle_Log)
        m_tick.events().emit(Cocoa_Support_Changed{p});
    if(previous&&previous->first==Block_Types::Soul_Sand&&type!=Block_Types::Soul_Sand)
        m_tick.events().emit(Wart_Support_Changed{p});
    // Listener runs inside the edit journal: only enqueue, never edit here.
    // No activity on ordinary unchanged solid supports.
    if(Ladder_Mount::ladder(type))
        m_tick.events().emit(Ladder_Support_Changed{p});
    if(!Ladder_Mount::supports(type)&&(!previous||Ladder_Mount::supports(previous->first))){
        for(const auto delta:Ladder_Mount::directions){
            const auto cell=p-delta;
            const auto neighbor=inspect_block_at(cell.x,cell.y,cell.z);
            if(neighbor&&Ladder_Mount::ladder(*neighbor)&&
               Ladder_Mount::offset(chunks.get_block_meta_world(cell.x,cell.y,cell.z))==delta)
                m_tick.events().emit(Ladder_Support_Changed{cell});
        }
    }
    if(type!=Wall_Vine::block&&(!previous||previous->first==Wall_Vine::block)){
        const auto below=p-glm::ivec3(0,1,0);
        const auto neighbor=inspect_block_at(below.x,below.y,below.z);
        if(neighbor&&*neighbor==Wall_Vine::block)
            m_tick.events().emit(Ladder_Support_Changed{below});
    }
    if(Double_Flower::part(type))m_tick.events().emit(Double_Flower_Changed{Double_Flower::base(p,type)});
    if(previous&&Double_Flower::part(previous->first)&&previous->first!=type)
        m_tick.events().emit(Double_Flower_Changed{Double_Flower::base(p,previous->first)});
    if(!previous||Double_Flower::possible_soil(previous->first)||Double_Flower::part(previous->first)){
        for(const int dy:{-1,1}){
            const auto cell=p+glm::ivec3(0,dy,0);const auto part=inspect_block_at(cell.x,cell.y,cell.z);
            if(part&&Double_Flower::part(*part))m_tick.events().emit(Double_Flower_Changed{Double_Flower::base(cell,*part)});
        }
    }
    if(m_world_container.touches(p)){
        if(previous&&previous->first!=type)detach_world_container();
        else validate_world_container();
    }
    const auto shape=get_block_props(type).shape;
    if(shape!=Block_Shape::Sign&&shape!=Block_Shape::HangingSign){
        m_sign_text.erase(p);
        if(m_sign_edit && m_sign_edit->p==p)close_container();
    }
    // Подающее устройство читает квазипитание в момент настоящего NC.
    if(type==Cauldron_Logic::block||(previous&&previous->first==Cauldron_Logic::block))
        m_rain_cauldron_index.track(p,type==Cauldron_Logic::block);
    m_logic.notify_block_changed(p,type,chunks.get_block_meta_world(p.x,p.y,p.z),chunks,previous);
    // Schedule on the actual block commit, not on the player's placement
    // input. Converted paths are written after the edit journal drains.
    if(!previous||previous->first!=type){
        if(p.y>Config::world_min_y&&Soil_Compaction::cover(type)){
            const auto below=inspect_block_at(p.x,p.y-1,p.z);
            if(!below||*below==Block_Types::Tamped_Path)m_covered_paths.push_back(p-glm::ivec3(0,1,0));
        }
        // A path itself may be placed beneath an existing cover (commands,
        // creative or a secondary edit). Unknown vertical neighbors defer.
        if(type==Block_Types::Tamped_Path&&p.y<Config::world_max_y){
            const auto above=inspect_block_at(p.x,p.y+1,p.z);
            if(!above||Soil_Compaction::cover(*above))m_covered_paths.push_back(p);
        }
    }
    if(Color_Workshop::powder(type)||Anvil_Wear::is_anvil(type))m_falling_blocks.notify(p);
    else if(type==Block_Types::Water){
        // Wake concrete on fluid edits, including flowing water, in adjacent loaded cells.
        constexpr std::array<std::array<int,3>,6> offsets={{{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{0,1,0},{0,-1,0}}};
        for(const auto& v:offsets){
            const auto q=p+glm::ivec3(v[0],v[1],v[2]);
            if(Color_Workshop::powder(chunks.get_block_world(q.x,q.y,q.z)))m_falling_blocks.notify(q);
        }
    }
}

void Game::play_copper_resonator(glm::ivec3 pos,unsigned note) {
    const auto below=m_chunk_manager_ptr->get_block_world(pos.x,pos.y-1,pos.z);
    const auto sound=m_chunk_manager_ptr->get_block_world(pos.x,pos.y,pos.z)==Block_Types::Bell?
        Audio::Sound::Resonator_Bell:Copper_Resonator::timbre(below,get_block_props(below).effective_tool);
    const float factor=std::exp2(float(note)/12.f);
    const auto played=m_audio.played();
    m_audio.play(sound,glm::vec3(pos)+glm::vec3(.5f,1.f,.5f),.8f,2,false,factor);
    if(std::getenv("OPTICRAFT_CMDFILE"))
        LOG_INFO("[Copper Resonator] note="+std::to_string(note)+" timbre="+std::to_string(static_cast<unsigned>(sound))+
            " audio="+(played!=m_audio.played()?"played":"unavailable-or-budgeted"));
}

void Game::register_tick_systems() {
    m_tick.events().subscribe<Jellyfish_Sting>([this](const Jellyfish_Sting& e) {
        if(m_game_mode==Game_Mode::Survival && m_player_ptr->is_alive()){m_player_ptr->take_damage(e.damage);m_audio.play(Audio::Sound::Sting,glm::vec3(0),.85f,4,true);}
    });
    m_tick.events().subscribe<Combat_Damage>([this](const Combat_Damage& e) { apply_combat_damage(e.damage,e.toward_attacker,e.projectile_effect,e.affliction,e.rime_slow,e.physical_arrow,e.body_contact,e.axe_strike,e.pet_source); });
    m_tick.events().subscribe<Thrown_Hit>([this](const Thrown_Hit& hit) {
        using B=Block_Types;
        auto& chunks=*m_chunk_manager_ptr;
        if(m_logic.has_echo_sensors()&&(Arrow_Ammo::arrow(hit.type)||hit.type==B::Snowball||hit.type==B::Egg||hit.type==Experience_Flask::item||hit.type==Fire_Charge::item||hit.type==Water_Splash::item||is_potion(hit.type))){
            const auto world=make_chunk_world(chunks);
            m_logic.notify_impact_vibration(world,hit.impact_origin.value_or(hit.position));
        }
        if(const auto& anchor=hit.button_anchor){
            const auto p=anchor->pos;
            auto world=make_chunk_world(chunks);
            if(world.loaded(p.x,p.y,p.z)&&world.type(p.x,p.y,p.z)==anchor->type&&
               (world.meta(p.x,p.y,p.z)&7u)==anchor->mount)
                m_logic.interact(world,p);
            return; // The existing pin owns the visual/hold; never spawn a second item.
        }
        if(const auto& impact=hit.signal_impact){
            const auto world=make_chunk_world(chunks);
            const bool accepted=m_logic.hit_signal_target(world,impact->cell,impact->level,Arrow_Ammo::arrow(hit.type));
            if(accepted&&std::getenv("OPTICRAFT_CMDFILE"))
                LOG_INFO("[Signal Target] level "+std::to_string(impact->level));
        }
        const auto read=[&](glm::ivec3 p)->std::optional<B>{auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);if(!chunks.is_chunk_loaded(c.x,c.y,c.z))return {};return chunks.get_block_world(p.x,p.y,p.z);};
        const auto visible=[&](glm::vec3 from,glm::vec3 to){return Hostile_Extras::clear_segment(from,to,[&](glm::ivec3 p){auto b=read(p);return b&&!get_block_props(*b).is_solid;});};
        const bool survival=m_game_mode==Game_Mode::Survival;
        if(hit.type==Fire_Charge::item){
            // A game dispenser publishes one transient charge. The ordinary
            // fire owner alone decides whether the last free cell can ignite.
            if(hit.automated&&!hit.entity){
                const auto place=glm::ivec3(glm::floor(hit.position+glm::vec3(0,Config::dropped_item_size*.5f,0)));
                if(read(place)==B::Air){
                    bool lit=false;
                    if(const auto f=Portal_Ignition::at_opening(place,read))
                        lit=activate_nether_frame(f->start,f->along_z);
                    else lit=m_fire.ignite(place,chunks);
                    if(lit&&std::getenv("OPTICRAFT_CMDFILE"))
                        LOG_INFO("[Fire Charge] Dispenser impact "+std::to_string(place.x)+" "+std::to_string(place.y)+" "+std::to_string(place.z));
                }
            }
            return;
        }
        if(hit.type==Experience_Flask::item){
            // One admitted projectile impact publishes the ordinary XP-orb
            // transaction; never grant direct XP or return the flask itself.
            if(!hit.hostile||hit.automated)try{
                const auto origin=hit.entity?hit.position:hit.position-hit.direction*.25f;
                static thread_local std::mt19937 rng(std::random_device{}());
                auto staged=rng;
                const int xp=Experience_Flask::amount([&](int lo,int hi){return std::uniform_int_distribution<int>(lo,hi)(staged);});
                std::function<void()> commit;
                if(m_dropped_items_ptr->prepare_mob_rewards(origin,{},xp,commit)){
                    commit();rng=staged;
                    m_audio.play(Audio::Sound::Crystal,hit.position,.6f,2);
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Experience Flask] XP "+std::to_string(xp)+" at "+std::to_string(origin.x)+" "+std::to_string(origin.y)+" "+std::to_string(origin.z));
                }
            }catch(const std::bad_alloc&){}
            return;
        }
        if(hit.type==B::Egg){
            try{m_audio.play(Audio::Sound::Snow,hit.position,.5f,2);}catch(...){}
            // Eggs have the ordinary small horizontal projectile impulse,
            // but never snowball-specific thermal damage or a melee action.
            if(hit.entity&&hit.hostile){
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Egg] Player contact");
            }else if(hit.entity&&!hit.guardian){
                const float mob=m_mobs.aim(hit.segment_start,hit.direction,hit.reach);
                const float resident=m_world_session.settings().dimension=="overworld"?
                    m_villages.aim(hit.segment_start,hit.direction,hit.reach):-1.f;
                const bool village=resident>=0.f&&(mob<0.f||resident<=mob);
                const float target=village?resident:mob;
                if(target>=0.f&&target<=glm::length(hit.position-hit.segment_start)+.003f){
                    if(village){
                        if(m_villages.snowball_contact(hit.direction)&&std::getenv("OPTICRAFT_CMDFILE"))
                            LOG_INFO("[Egg] Village contact");
                    }else{
                        Mob_Interact_Input input;input.left_click=true;input.block_targets_entity=true;input.survival=survival;
                        input.projectile_egg=true;input.look_dir=hit.direction;input.uncredited_projectile=hit.automated;
                        input.world=m_chunk_manager_ptr.get();input.player=mob_view();input.player.position=hit.segment_start;
                        apply_mob_result(m_mobs.interact(input,*m_dropped_items_ptr));
                    }
                }
                m_mobs.aim(tick_player_eye(),Game_Frame_View::vector3(m_simulation_step_view.look.front));
                if(m_world_session.settings().dimension=="overworld")
                    m_villages.aim(tick_player_eye(),Game_Frame_View::vector3(m_simulation_step_view.look.front),Config::player_attack_reach);
            }

            try{
                static thread_local std::mt19937 eggs(std::random_device{}());
                const unsigned count=Egg_Hatch::count(eggs());
                if(count){
                    const auto foot=Egg_Hatch::spot(hit.position,hit.direction,[&](glm::vec3 at){
                        const auto lo=glm::ivec3(glm::floor(at-glm::vec3(.16f,0,.16f)));
                        const auto hi=glm::ivec3(glm::floor(at+glm::vec3(.16f,.40f,.16f)));
                        for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
                            if(y<Config::world_min_y||y>Config::world_max_y)return false;
                            const auto b=read({x,y,z});
                            if(!b||get_block_props(*b).is_solid||*b==B::Lava||*b==B::Fire)return false;
                        }
                        return true;
                    });
                    if(foot&&m_mobs.hatch_chicks(*foot,count)&&std::getenv("OPTICRAFT_CMDFILE"))
                        LOG_INFO("[Egg] chicks " + std::to_string(count));
                }
            }catch(const std::bad_alloc&){}
            return;
        }
        if(hit.type==B::Rift_Crystal&&!hit.hostile){
            if(!m_player_ptr->is_alive()||m_spectator||m_mobs.is_riding())return;
            const auto fits=[&](glm::vec3 p){const float r=Config::player_width*.5f-.001f;
                auto lo=glm::ivec3(glm::floor(p+glm::vec3(-r,.001f,-r))),hi=glm::ivec3(glm::floor(p+glm::vec3(r,m_player_ptr->get_height()-.001f,r)));
                for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){auto b=read({x,y,z});if(!b||get_block_props(*b).is_solid||get_block_props(*b).state==Block_State::Liquid||*b==B::Fire||*b==B::Nether_Portal||*b==B::End_Portal)return false;}return true;};
            // Try a nearby supported position on the visible side of the impact. Never generate terrain.
            for(int down=0;down<=3;++down)for(auto offset:{glm::vec2(0),glm::vec2(.45f,0),glm::vec2(-.45f,0),glm::vec2(0,.45f),glm::vec2(0,-.45f)}){
                glm::vec3 p(hit.position.x+offset.x,std::floor(hit.position.y)+.01f-float(down),hit.position.z+offset.y);
                auto b=read(glm::ivec3(glm::floor(p-glm::vec3(0,.08f,0))));
                if(b&&get_block_props(*b).is_solid&&fits(p)&&visible(hit.position,p+glm::vec3(0,.15f,0))){teleport_player(p);m_audio.play(Audio::Sound::RiftScarab,p,.8f,3);return;}
            }
            m_audio.play(Audio::Sound::Crystal,hit.position,.5f,2);return;
        }
        if(Arrow_Ammo::arrow(hit.type)||hit.type==B::Snowball){
            const bool arrow=Arrow_Ammo::arrow(hit.type);
            const auto effect=Arrow_Ammo::effect(hit.type);
            const float damage=arrow?(hit.damage>0.f?hit.damage:6.f):1.f;
            m_audio.play(arrow?Audio::Sound::Hit:Audio::Sound::Snow,hit.position,.65f,2);
            if(arrow&&hit.archer_owner&&hit.archer_target&&hit.entity&&!hit.hostile){
                if(hit.archer_domain==Archer_Target_Domain::Animal)m_mobs.damage_archer_animal(hit.archer_target,4.f,hit.segment_start,
                    *m_dropped_items_ptr,chunks,game_rule(World_Game_Rules::Rule::Mob_Loot));
                else if(hit.archer_domain==Archer_Target_Domain::Village)
                    m_villages.damage_archer_target(hit.archer_target,4.f,hit.segment_start);
                else m_mobs.damage_archer_target(hit.archer_owner,hit.archer_target,
                    4.f,hit.segment_start,
                    *m_dropped_items_ptr,game_rule(World_Game_Rules::Rule::Mob_Loot));
                return;
            }
            if(hit.guardian){
                if(hit.entity&&m_mobs.trace_guardian_shot(hit.segment_start,hit.direction,hit.reach,1.f,m_dropped_items_ptr.get())>=0.f&&
                   std::getenv("OPTICRAFT_CMDFILE")) LOG_INFO("[Snow Guardian] Hostile hit");
                return;
            }
            if(hit.hostile){
                if(!arrow&&!hit.llama_spit){
                    if(hit.entity&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Snowball] Player contact");
                    return;
                }
                if(hit.entity&&survival&&!m_spectator&&m_player_ptr->is_alive()){
                    if(hit.llama_spit&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Llama] Spit hit");
                    const bool rime=Rime_Archer::direct_player_arrow(hit.arrow_mark,hit.hostile,hit.entity,
                                                                   hit.automated,hit.guardian,hit.type==B::Arrow);
                    m_tick.events().emit(Combat_Damage{hit.llama_spit?1:hit.automated?static_cast<int>(damage):
                                                      Difficulty_Rules::hostile_damage(4,get_difficulty()),
                                                      -hit.direction,effect,Melee_Affliction::None,rime,arrow,0,false,hit.archer_owner});
                }
                return;
            }
            if(hit.entity){
                const float mob=m_mobs.aim(hit.segment_start,hit.direction,hit.reach);
                const float villager=m_world_session.settings().dimension=="overworld"?m_villages.aim(hit.segment_start,hit.direction,hit.reach):-1.f;
                const bool select_villager=villager>=0.f&&(mob<0.f||villager<=mob);
                const float target_distance=select_villager?villager:mob;
                if(arrow&&!hit.automated&&target_distance>=0.f&&target_distance<=glm::length(hit.position-hit.segment_start)+.003f&&milestone_actor_active())
                    award_advancement(Advancements::Id::Take_Aim);
                const bool physical_ember=survival&&!m_spectator&&hit.ember==Ember_Arrow::Shot::Player_Bow&&
                    Ember_Arrow::valid_source(hit.ember,arrow,hit.hostile,hit.automated,hit.guardian,
                                             hit.arrow_mark!=Rime_Archer::Arrow_Mark::None,1)&&
                    target_distance>=0.f&&target_distance<=glm::length(hit.position-hit.segment_start)+.003f;
                const bool beacon_mark=hit.type==B::Beacon_Arrow&&Beacon_Arrow::direct_player(
                    survival,m_spectator,m_player_ptr->is_alive(),hit.entity,hit.automated,
                    target_distance,glm::length(hit.position-hit.segment_start));
                const Ember_Arrow::Ignition ignition{
                    physical_ember?&chunks:nullptr,
                    m_world_session.settings().dimension=="overworld"&&m_weather.get_weather()==Weather::Rain};
                if(select_villager){
                    if(!arrow){
                        if(m_villages.snowball_contact(hit.direction)&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Snowball] Village contact");
                    }
                    else{
                        std::string feedback;
                        m_villages.interact(false,true,hit.segment_start,{},survival,feedback,damage,effect,nullptr,ignition,beacon_mark,&chunks,!hit.automated);
                    }
                }else if(mob>=0.f){
                    Mob_Interact_Input input;input.left_click=true;input.block_targets_entity=true;input.survival=survival;input.projectile_damage=damage;input.projectile_snowball=!arrow;input.look_dir=hit.direction;input.projectile_effect=effect;input.projectile_ignition=ignition;input.projectile_beacon_mark=beacon_mark;input.uncredited_projectile=hit.automated;input.world=m_chunk_manager_ptr.get();input.player=mob_view();input.player.position=hit.segment_start;
                    apply_mob_result(m_mobs.interact(input,*m_dropped_items_ptr));
                }
                m_mobs.aim(tick_player_eye(),Game_Frame_View::vector3(m_simulation_step_view.look.front));
                if(m_world_session.settings().dimension=="overworld")m_villages.aim(tick_player_eye(),Game_Frame_View::vector3(m_simulation_step_view.look.front),Config::player_attack_reach);
            }else if(!hit.entity&&survival&&arrow&&hit.recovery==Arrow_Recovery::Normal)
                m_dropped_items_ptr->spawn({hit.type,1},hit.position,glm::vec3(0),.5f);
            return;
        }
        if(hit.type==Water_Splash::item){
            const glm::vec3 impact=hit.position+glm::vec3(0,Config::dropped_item_size*.5f,0);
            unsigned fires=0,actors=0;
            for(const auto& p:Water_Splash::cells(impact))fires+=m_fire.extinguish(p,chunks);
            const auto quench=[&](glm::vec3 feet,float h,Status_Effects& effects){
                if(effects.ember_pulses_remaining()&&Water_Splash::reaches(impact,feet,h,visible)){
                    effects.clear_ember();++actors;
                }
            };
            m_mobs.visit_cloud_targets(quench);
            const unsigned water_hurt=m_mobs.splash_water_damage(impact,visible,*m_dropped_items_ptr);
            if(m_world_session.settings().dimension=="overworld")m_villages.visit_cloud_targets(quench);
            if(m_player_ptr->is_alive()&&!m_spectator&&m_player_burn.remaining()&&
               Water_Splash::reaches(impact,m_player_ptr->get_position(),m_player_ptr->get_height(),visible)){
                m_player_burn.clear();++actors;
            }
            m_audio.play(Audio::Sound::Potion,hit.position,.75f,3);
            if(std::getenv("OPTICRAFT_CMDFILE"))
                LOG_INFO("[Water Splash] fires="+std::to_string(fires)+" actors="+std::to_string(actors)+" hurt="+std::to_string(water_hurt)+
                         " at "+std::to_string(impact.x)+" "+std::to_string(impact.y)+" "+std::to_string(impact.z));
            return;
        }
        const auto potion=potion_of(hit.type);if(!potion)return;
        m_audio.play(Audio::Sound::Potion,hit.position,.75f,3);
        if(is_lingering(hit.type)){
            try{
                Lingering_Potion::Cloud cloud{hit.position,*potion};
                cloud.player_credit=potion->instant()&&!hit.automated&&!hit.hostile&&milestone_actor_active();
                if(!Lingering_Potion::valid(cloud))return;
                m_potion_clouds.push_back(std::move(cloud));
                if(!potion->instant())m_potion_clouds_dirty=true;
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Lingering] Cloud formed");
            }catch(const std::bad_alloc&){}
            return;
        }
        const float radius=potion->instant()?4.f:Config::potion_splash_radius;
        if(!hit.hostile||hit.automated){
            Mob_Result credited;
            const bool player_credit=!hit.automated&&!hit.hostile&&milestone_actor_active();
            m_mobs.splash_potion(hit.position,radius,*potion,visible,m_dropped_items_ptr.get(),0,game_rule(World_Game_Rules::Rule::Mob_Loot),player_credit?&credited.hunted_species:nullptr);
            if(credited.hunted_species)apply_mob_result(credited);
            if(m_world_session.settings().dimension=="overworld")m_villages.splash_potion(hit.position,radius,*potion,visible);
        }
        if(!m_player_ptr->is_alive()||m_spectator||(hit.hostile&&!hit.automated&&!survival))return;
        const auto feet=m_player_ptr->get_position();const float r=Config::player_width*.5f;
        const auto closest=glm::clamp(hit.position,feet-glm::vec3(r,0,r),feet+glm::vec3(r,m_player_ptr->get_height(),r));
        const float d=glm::distance(closest,hit.position);
        if(d<=radius&&visible(hit.position,closest)){
            const float strength=1.f-d/radius;
            const int hp_before=m_player_ptr->get_health();
            int intended=0;
            if(potion->instant()){
                const int hp=instant_health_delta(*potion,false,strength);intended=hp;
                if(hp>0)m_player_ptr->heal(hp);
                else if(hp<0&&survival)m_player_ptr->take_damage(-hp);
            }
            else m_player_ptr->effects().apply(potion->effect,potion->duration*std::clamp(strength,.25f,1.f),potion->amplifier);
            // Hostile potions use the same effect owner as other splash
            // potions, without an additional unrelated three-HP hit.
            if(hit.hostile&&!hit.automated&&std::getenv("OPTICRAFT_CMDFILE"))
                try{LOG_INFO("[Witch splash] Applied "+std::to_string(unsigned(hit.type))+" hp="+std::to_string(hp_before)+","+std::to_string(m_player_ptr->get_health())+" intended="+std::to_string(intended));}catch(...){}
        }
    });
    m_tick.events().subscribe<Copper_Interact>([this](const Copper_Interact& e) {
        const auto copper_input=m_logic.input_edit_scope();
        auto world=make_chunk_world(*m_chunk_manager_ptr);
        world.play_resonator=[this](glm::ivec3 p,unsigned note){play_copper_resonator(p,note);};
        const auto type=world.type(e.position.x,e.position.y,e.position.z);
        if(type==Block_Types::Copper_Daylight&&m_world_generator)
            attach_daylight(world,*m_chunk_manager_ptr,m_world_generator->get_dimension(),
                            m_day_night_cycle.get_normalized_time(),m_weather.get_weather()==Weather::Rain);
        if(m_logic.interact(world,e.position)&&type!=Block_Types::Copper_Resonator&&type!=Block_Types::Bell)
            m_audio.play(Audio::Sound::Click,glm::vec3(e.position)+glm::vec3(.5f),.6f,2);
    });
    m_tick.events().subscribe<Cocoa_Support_Changed>([this](const Cocoa_Support_Changed& event){
        if(!m_chunk_manager_ptr||!m_dropped_items_ptr)return;
        auto& world=*m_chunk_manager_ptr;
        const auto log=event.position;
        const auto former=inspect_block_at(log.x,log.y,log.z);
        if(!former||*former==Block_Types::Jungle_Log)return;
        for(const auto delta:Cocoa_Pods::directions){
            const auto pos=log+delta;
            const auto maybe=inspect_block_at(pos.x,pos.y,pos.z);
            if(!maybe||!Cocoa_Pods::pod(*maybe)||Cocoa_Pods::support(pos,*maybe)!=log)continue;
            std::function<void()> commit;
            if(!m_dropped_items_ptr->prepare_player_drops(pos,*maybe,true,0,{},commit))continue;
            try{
                if(!world.set_plant_block_world(pos,Block_Types::Air,0))continue;
            }catch(const std::bad_alloc&){continue;}
            commit();
            if(m_crops_ptr)m_crops_ptr->remove(pos);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Cocoa] Log removed; beans dropped");
        }
    });
    m_tick.events().subscribe<Wart_Support_Changed>([this](const Wart_Support_Changed& event){
        if(!m_chunk_manager_ptr||!m_dropped_items_ptr)return;
        using B=Block_Types;
        const auto base=event.position;
        const auto soil=inspect_block_at(base.x,base.y,base.z);
        if(!soil||*soil==B::Soul_Sand)return;
        const auto pos=base+glm::ivec3(0,1,0);
        const auto crop=inspect_block_at(pos.x,pos.y,pos.z);
        if(!crop||*crop<B::Nether_Wart_0||*crop>B::Nether_Wart_3)return;
        std::function<void()> commit;
        if(!m_dropped_items_ptr->prepare_player_drops(pos,*crop,true,0,{},commit))return;
        try{
            if(!m_chunk_manager_ptr->set_plant_block_world(pos,B::Air,0))return;
        }catch(const std::bad_alloc&){return;}
        commit();
        if(m_crops_ptr)m_crops_ptr->remove(pos);
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Nether Wart] Sand removed; wart dropped");
    });
    m_tick.events().subscribe<Ladder_Support_Changed>([this](const Ladder_Support_Changed& event){
        if(!m_chunk_manager_ptr||!m_dropped_items_ptr)return;
        const auto cell=event.position;
        const auto type=inspect_block_at(cell.x,cell.y,cell.z);
        if(!type||!Ladder_Mount::ladder(*type))return;
        const auto facing=m_chunk_manager_ptr->get_block_meta_world(cell.x,cell.y,cell.z);
        const auto support=Ladder_Mount::state(cell,facing,[&](glm::ivec3 q){return inspect_block_at(q.x,q.y,q.z);},*type);
        // Unknown is reconsidered on exact section arrival, not by polling.
        if(support!=Ladder_Mount::State::Missing)return;
        std::function<void()> publish;
        if(!m_dropped_items_ptr->prepare_player_drops(cell,*type,true,0,{},publish)||
           !m_chunk_manager_ptr->set_plant_block_world(cell,Block_Types::Air,0)){
            m_tick.events().emit_after(1,event);return;
        }
        publish();
        if(std::getenv("OPTICRAFT_CMDFILE")){if(*type==Wall_Vine::block)LOG_INFO("[Vine] Support removed");else LOG_INFO("[Ladder] Support removed; ladder dropped");}
    });
    m_tick.events().subscribe<Double_Flower_Changed>([this](const Double_Flower_Changed& event){
        if(!m_chunk_manager_ptr||!m_dropped_items_ptr)return;
        const auto bottom=event.base,top=bottom+glm::ivec3(0,1,0);
        const auto lo=inspect_block_at(bottom.x,bottom.y,bottom.z),hi=inspect_block_at(top.x,top.y,top.z);
        if(!lo||!hi)return; // exact counterpart required
        const bool lower=Double_Flower::lower(*lo),upper=Double_Flower::upper(*hi);
        if(!lower&&!upper)return;
        if(lower&&upper&&Double_Flower::other(*lo)==*hi){
            const auto soil=inspect_block_at(bottom.x,bottom.y-1,bottom.z);
            if(!soil||Double_Flower::soil_for(*lo,*soil))return;
        }
        // The lower half owns loot; an orphan upper never duplicates a drop
        // already committed by a piston/player that removed the lower half.
        std::vector<std::pair<glm::ivec3,Block_Types>> writes;
        if(lower)writes.emplace_back(bottom,Block_Types::Air);
        if(upper)writes.emplace_back(top,Block_Types::Air);
        std::function<void()> publish;
        if(lower&&!m_dropped_items_ptr->prepare_player_drops(bottom,*lo,true,0,{},publish)){
            m_tick.events().emit_after(1,event);return;
        }
        std::vector<glm::ivec3> changed;
        if(!m_chunk_manager_ptr->set_structure_blocks_world(writes,changed)){
            m_tick.events().emit_after(1,event);return;
        }
        if(publish)publish();
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Double Flower] Invalid pair removed at "+std::to_string(bottom.x)+","+std::to_string(bottom.y)+","+std::to_string(bottom.z)+
            " lo="+std::to_string(unsigned(*lo))+" hi="+std::to_string(unsigned(*hi)));
    });
    m_tick.events().subscribe<Copper_Placed>([this](const Copper_Placed& e) {
        m_logic.track_player_placement(make_chunk_world(*m_chunk_manager_ptr),e.position);
    });
    m_tick.events().subscribe<Copper_Triggered>([this](const Copper_Triggered& e) {
        m_tnt.arm(e.position,m_tick.current_tick(),1);
    });
    using Phase = Tick_Phase;
    // Frontend threads may only post commands. Execute in the simulation's
    // input phase, ahead of gameplay systems, preserving FIFO and world epochs.
    m_tick.add("frontend_world_commands", Phase::Input, -110, [this](float) {
        auto commands=m_simulation_commands.take();
        for (size_t i=0;i<commands.size();++i) {
            auto& command=commands[i];
            if (!m_simulation_commands.is_current(command.generation)) break;
            execute_owned_command(command.line);
            if(m_world_session.transition().pending()) {
                // Do not execute commands intended for a different dimension.
                if(i+1<commands.size())try {push_chat_message("Remaining queued commands cancelled by dimension request.",true);}catch(...){}
                break;
            }
        }
    });
    // Capture before every tick, including catch-up ticks in the same frame.
    m_tick.add("player_visual_snapshot", Phase::Input, -100, [this](float) {
        m_previous_player_pose = current_player_pose();
        m_audio.beginTick();
    });
    m_tick.add("player_physics", Phase::Physics, 0, [this](float dt) { tick_player_physics(dt); });
    m_tick.add("solar_afterimage", Phase::Simulate, 0, [this](float dt) { tick_solar_afterimage(dt); });
    m_tick.add("covered_paths",Phase::Simulate,12,[this](float){
        if(!m_chunk_manager_ptr)return;
        const auto count=std::min(size_t(64),m_covered_paths.size());
        for(size_t i=0;i<count;++i){
            const auto p=m_covered_paths.front();
            const auto path=inspect_block_at(p.x,p.y,p.z),cover=inspect_block_at(p.x,p.y+1,p.z);
            if(!path||!cover){
                m_covered_paths.push_back(p);
            }else if(*path==Block_Types::Tamped_Path){
                if(Soil_Compaction::cover(*cover)&&
                   !m_chunk_manager_ptr->set_plant_block_world(p,Block_Types::Dirt,0))
                    m_covered_paths.push_back(p);
            }
            m_covered_paths.pop_front();
        }
    });
    m_tick.add("cauldron_rain",Phase::Simulate,13,[this](float){
        if(m_world_session.settings().dimension!="overworld")return;
        auto& world=*m_chunk_manager_ptr;
        const bool rain=m_weather.get_weather()==Weather::Rain;
        const auto read=[&](glm::ivec3 p)->std::optional<uint8_t>{
            if(inspect_block_at(p.x,p.y,p.z)!=Cauldron_Logic::block)return {};
            return world.get_block_meta_world(p.x,p.y,p.z);
        };
        const auto pick=[] {
            if(std::getenv("OPTICRAFT_CMDFILE")&&std::getenv("OPTICRAFT_CAULDRON_RAIN_SMOKE"))return true;
            static thread_local std::mt19937 rng(std::random_device{}());
            return std::uniform_int_distribution<unsigned>(0,4095)(rng)==0;
        };
        const auto exposed=[&](glm::ivec3 p){
            return Precipitation_Climate::liquid_exposed(world,p+glm::ivec3(0,1,0));
        };
        m_rain_cauldron_index.tick(m_tick.current_tick(),rain,read,pick,exposed,[&](glm::ivec3 p,uint8_t level){
            if(world.set_plant_block_world(p,Cauldron_Logic::block,level)&&std::getenv("OPTICRAFT_CMDFILE"))
                LOG_INFO("[Rain Cauldron] level "+std::to_string(level)+" at "+std::to_string(p.x)+","+std::to_string(p.y)+","+std::to_string(p.z));
        });
    });
    m_tick.add("player_actions", Phase::Input, 0, [this](float dt) {
        m_input_ptr->begin_tick_input();
        m_mobs.advance_attack_cooldown(dt);
        m_player_actions.advance_impulse(dt);
        m_player_actions.advance_shield_tick();
        // Retry even with UI open / actions disabled. A pending primary edit
        // must not be superseded by another player edit before cleanup.
        const bool clean=flush_broken_block_effects();
        retry_deferred_break_effects();
        if (clean && m_tick_player_actions && !is_container_open()) tick_player_actions(dt);
        else m_player_actions.reset_shield();
    });
    m_tick.add("target_refresh", Phase::Post, 90, [this](float) {
        m_mobs.aim(tick_player_eye(), tick_look_front());
        if (m_world_session.settings().dimension == "overworld") m_villages.aim(tick_player_eye(),tick_look_front(),Config::player_attack_reach);
    });
    m_tick.add("fishing", Phase::Post, 92, [this](float) { tick_fishing_line(); });
    m_tick.add("festival_lights", Phase::Post, 93, [this](float) {
        m_festival_lights.step(m_tick.current_tick(),[this](const Festival_Light::Flight& f) {
            try {
                m_audio.play(Audio::Sound::Enchant,f.origin+glm::vec3(0,Festival_Light::rise_blocks,0),.45f,2);
                if(std::getenv("OPTICRAFT_CMDFILE"))
                    LOG_INFO(std::string("[Festival] Burst ")+Festival_Light::tone_name(f.tone));
            }catch(...){}
        });
    });
    m_tick.add("expedition_journal", Phase::Post, 94, [this](float) { sync_rift_watch_victory();tick_expedition();tick_crypt_expedition();poll_chart_trade();poll_rift_lens(); });
    m_tick.add("material_advancements", Phase::Post, 94, [this](float) {
        if(!milestone_actor_active()||!m_inventory_ptr)return;
        learn_inventory_recipes();
        // Single scan of committed owned stacks, no copies or preview slots.
        if(!Advancements::Material::any_pending(m_advancements))return;
        m_inventory_ptr->for_each_owned_stack([this](const Item_Stack& stack){
            const auto id=Advancements::Material::for_item(stack.type);
            if(id!=Advancements::Id::Count&&m_advancements.eligible(id))award_advancement(id);
        });
    });
    m_tick.add("minimap", Phase::Post, 95, [this](float) {
        m_minimap.bind(dimension_data_file("waypoints"),m_world_session.settings().seed);
        if(!m_minimap.enabled||!minimap_item_allowed())return;
        Minimap::GpuTile gpuTile;Minimap::GpuCaveTile gpuCave;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        if(m_simulation_step_view.vulkan){
            const int dim=static_cast<int>(m_world_generator->get_dimension_id());
            gpuTile=[this,dim](int x,int z,Minimap_Gpu_Inbox::Cells& tile){return m_minimap_gpu_tiles.request({dim,x,z,0,false},tile);};
            gpuCave=[this,dim](int x,int z,int y,Minimap_Gpu_Inbox::Cells& tile){return m_minimap_gpu_tiles.request({dim,x,z,y,true},tile);};
        }
#endif
        const auto mp=m_player_ptr->get_position();m_minimap.tick(*m_chunk_manager_ptr,mp,gpuTile,gpuCave);
        const int mx=int(std::floor(mp.x)),my=int(std::floor(mp.y)),mz=int(std::floor(mp.z));
        if(m_minimap.biome_info&&m_tick.current_tick()%20==0){const auto& dim=get_dimension_info(m_world_generator->get_dimension_id());if(dim.terrain==Terrain_Mode::Nether)m_minimap.information_biome=m_world_generator->get_biome_name(mx,my,mz);
            else if(dim.terrain!=Terrain_Mode::Noise)m_minimap.information_biome=dim.display_name;else if(auto biome=m_world_generator->try_biome_id(mx,my,mz))m_minimap.information_biome=biome_name(*biome);else m_minimap.information_biome="Biome: unknown";}
        if(m_minimap.light_info){int cx=Minimap::floor_div(mx,32),cy=Minimap::floor_div(my,32),cz=Minimap::floor_div(mz,32);auto* c=m_chunk_manager_ptr->get_chunk(cx,cy,cz);m_minimap.information_light=c?"Light: "+std::to_string(c->get_light(mx-cx*32,my-cy*32,mz-cz*32)):"Light: unknown";}
        if(m_minimap.time_info){int minutes=int(std::fmod(m_day_night_cycle.get_normalized_time()*24.f+6.f,24.f)*60.f);int hours=minutes/60;int display=m_minimap.time_12h?(hours%12?hours%12:12):hours;m_minimap.information_time="Time: "+std::to_string(display)+":"+(minutes%60<10?"0":"")+std::to_string(minutes%60)+(m_minimap.time_12h?(hours<12?" AM":" PM"):"");}
        if(m_minimap.angles_info)m_minimap.information_angles="Yaw "+std::to_string(int(m_simulation_step_view.look.yaw))+" Pitch "+std::to_string(int(m_simulation_step_view.look.pitch));
        m_minimap_entities.clear();
        if(m_minimap.radar&&!m_minimap.fair_play){
            m_mobs.minimap_positions(m_minimap_entities);
            if(m_world_session.settings().dimension=="overworld")m_villages.minimap_positions(m_minimap_entities);
            for(const auto& item:m_dropped_items_ptr->get_items()){
                if(m_minimap_entities.size()>=4096)break;
                if(item.collecting||item.shattered||item.stack.is_empty())continue;
                const auto p=glm::ivec3(glm::floor(item.position));
                const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(p.x,p.y,p.z);
                if(m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z))
                    m_minimap_entities.push_back({item.position,0xe84b4b,"Item",Minimap::Kind::Item});
            }
        }
    });
    // Capture at the end of entity/minimap work, before portal code may reload
    // the dimension. The render path consumes these values, never live managers.
    m_tick.add("beacons", Phase::Post, 96, [this](float){if((m_tick.current_tick()%20u)==0u)tick_beacons();});
    m_tick.add("survey_map",Phase::Post,96,[this](float){tick_survey_map();});
    m_tick.add("potion_clouds",Phase::Post,95,[this](float dt){
        if(m_block_interaction_ptr)m_block_interaction_ptr->tick_coffer_gas(dt);
        const auto instant_arena_resident=[&](const Lingering_Potion::Cloud& c){
            if(!m_chunk_manager_ptr)return false;
            const auto d=c.center-m_player_ptr->get_position();
            // Keep the dose inside the same wild-mob awake halo, with room
            // for the largest nearby actor. Do not reset actor keys via
            // hibernation while an instant cloud is still able to dose.
            const float limit=std::min(80.f,1.5f*std::clamp(mob_view().spawn_radius,1.f,96.f)-15.f);
            if(limit<=0.f||glm::dot(d,d)>limit*limit)return false;
            auto lo=glm::ivec3(glm::floor(c.center-glm::vec3(c.radius(),12.f,c.radius())));
            auto hi=glm::ivec3(glm::floor(c.center+glm::vec3(c.radius(),.5f,c.radius())));
            lo.y=std::clamp(lo.y,Config::world_min_y,Config::world_max_y);
            hi.y=std::clamp(hi.y,Config::world_min_y,Config::world_max_y);
            lo=m_chunk_manager_ptr->get_chunk_coords_for_world(lo.x,lo.y,lo.z);
            hi=m_chunk_manager_ptr->get_chunk_coords_for_world(hi.x,hi.y,hi.z);
            for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x)
                if(!m_chunk_manager_ptr->is_chunk_loaded(x,y,z))return false;
            return true;
        };
        for(auto& cloud:m_potion_clouds){
            if(cloud.effect.instant()&&!instant_arena_resident(cloud)){
                cloud.age=Lingering_Potion::Cloud::wait_ticks+Lingering_Potion::Cloud::active_ticks;
                continue;
            }
            if(!inspect_block_at(int(std::floor(cloud.center.x)),int(std::floor(cloud.center.y)),
                                 int(std::floor(cloud.center.z))))continue;
            if(!cloud.effect.instant())m_potion_clouds_dirty=true;
            if(!cloud.advance())continue;
            const auto clear=[&](glm::vec3 from,glm::vec3 to){
                return Hostile_Extras::clear_segment(from,to,[this](glm::ivec3 p){
                    const auto b=inspect_block_at(p.x,p.y,p.z);
                    return b&&!get_block_props(*b).is_solid;
                });
            };
            if(cloud.effect.instant()){
                try{
                    int count=0;
                    if(!m_spectator&&m_player_ptr->is_alive()&&m_game_mode==Game_Mode::Survival)
                        count+=cloud.apply_instant(m_player_ptr->get_position(),m_player_ptr->get_height(),
                            m_player_ptr->effects(),true,false,clear,[&](int hp){
                                if(hp>0)m_player_ptr->heal(hp);
                                else m_player_ptr->take_damage(-hp);
                            })?1:0;
                    Mob_Result credited;
                    count+=m_mobs.apply_instant_cloud(cloud,clear,m_dropped_items_ptr.get(),game_rule(World_Game_Rules::Rule::Mob_Loot),
                        cloud.player_credit&&milestone_actor_active()?&credited.hunted_species:nullptr);
                    if(credited.hunted_species)apply_mob_result(credited);
                    if(m_world_session.settings().dimension=="overworld")count+=m_villages.apply_instant_cloud(cloud,clear);
                    if(count&&std::getenv("OPTICRAFT_CMDFILE"))
                        LOG_INFO("[Lingering Instant] age="+std::to_string(cloud.age)+" targets="+std::to_string(count));
                }catch(const std::bad_alloc&){}
                continue;
            }
            const auto apply=[&](glm::vec3 feet,float height,Status_Effects& effects,bool player){
                if(cloud.apply_visible(feet,height,effects,player,clear)&&std::getenv("OPTICRAFT_CMDFILE"))
                    LOG_INFO("[Lingering] Effect applied at age " + std::to_string(cloud.age));
            };
            const auto visit=[&](glm::vec3 feet,float height,Status_Effects& effects){apply(feet,height,effects,false);};
            try{
                if(!m_spectator&&m_player_ptr->is_alive())
                    apply(m_player_ptr->get_position(),m_player_ptr->get_height(),m_player_ptr->effects(),true);
                m_mobs.visit_cloud_targets(visit);
                if(m_world_session.settings().dimension=="overworld")m_villages.visit_cloud_targets(visit);
            }catch(const std::bad_alloc&){}
        }
        std::erase_if(m_potion_clouds,[](const auto& cloud){return !cloud.alive();});
    });
    m_tick.add("entity_frame_publish", Phase::Post, 97, [this](float) { publish_entity_frame(); });
    m_tick.add("audio", Phase::Post, 98, [this](float dt) { tick_audio(dt); });
    m_tick.add("portal", Phase::Post, 100, [this](float dt) {
        if(!m_pending_bed_respawn&&!death_return_pending())tick_portal_travel(dt);
    });
    m_tick.add("day_night", Phase::Pre, 0, [this](float dt) {
        OC_ZONE("Tick::day_night");
        if(game_rule(World_Game_Rules::Rule::Daylight))m_day_night_cycle.update(dt);
        tick_thunder(dt);
    });
    m_tick.add("hunger", Phase::Pre, 10, [this](float dt) {
        OC_ZONE("Tick::hunger");
        apply_difficulty_policy();
        m_player_ptr->update_hunger(dt,get_difficulty(),game_rule(World_Game_Rules::Rule::Natural_Regeneration));
    });
    m_tick.add("block_entities", Phase::Simulate, 0, [this](float dt) {
        OC_ZONE("Tick::block_entities");
        Chunk_Manager::Furnace_Audio_Batch audio;audio.listener=tick_player_eye();
        m_chunk_manager_ptr->update_block_entities(dt,m_audio.available()&&m_audio.volume()>0.f?&audio:nullptr,
            [this](glm::ivec3 p){
                try{m_logic.notify_chest_signal(make_chunk_world(*m_chunk_manager_ptr),p);}
                catch(const std::bad_alloc&){} // the inventory commit must not be replayed
            },
            [this](glm::ivec3 p) noexcept {
                if(!m_advancements.eligible(Advancements::Id::Alchemy_Brew)||!milestone_actor_active())return;
                const auto offset=glm::vec3(p)+glm::vec3(.5f)-m_player_ptr->get_position();
                if(glm::dot(offset,offset)<=16.f*16.f)award_advancement(Advancements::Id::Alchemy_Brew);
            },
            [this](glm::ivec3 pos,Block_Entity& e){
                if(!Spawner_Rules::supports(e.spawner_egg)||m_spectator||!m_player_ptr->is_alive()||m_portal_transit.landing())return;
                const auto player=m_player_ptr->get_position();const auto d=player-glm::vec3(pos)-glm::vec3(.5f,0,.5f);
                static std::mt19937 delay_rng(std::random_device{}());
                const unsigned admitted=Spawner_Rules::tick(e.spawner_egg,e.spawner_ticks,Spawner_Rules::active(glm::dot(d,d)),[&]{
                    return m_mobs.spawn_from_cage(e.spawner_egg,pos,player,*m_chunk_manager_ptr);
                },[&](unsigned lo,unsigned hi){return std::uniform_int_distribution<unsigned>(lo,hi)(delay_rng);});
                if(admitted&&std::getenv("OPTICRAFT_CMDFILE"))
                    LOG_INFO("[Mob Spawner] Spawn "+std::to_string(unsigned(e.spawner_egg))+
                        " batch="+std::to_string(admitted)+" delay="+std::to_string(e.spawner_ticks));
            });
        for(unsigned i=0;i<audio.count;++i){
            const auto& e=audio.events[i];
            const auto pos=glm::vec3(e.position)+glm::vec3(.5f);
            if(e.record_track>=0){
                if(e.record_restart)m_ambience.stop_record_at(m_audio,e.position);
                if (!m_ambience.record_at(e.position) || !m_audio.recordPlaying())
                    m_ambience.play_record(m_audio, e.position, unsigned(e.record_track), pos);
            }else m_audio.play(e.completed?Audio::Sound::Furnace:Audio::Sound::Ignite,pos,.65f,1);
        }
    });
    m_tick.add("fluids", Phase::Simulate, 10, [this](float dt) {
        OC_ZONE("Tick::fluids");
        m_chunk_manager_ptr->update_fluids(dt);
        const auto center=glm::ivec3(glm::floor(m_player_ptr->get_position()));
        m_chunk_manager_ptr->tick_cold_melt(dt,center);
        Snowfall::tick(*m_chunk_manager_ptr,m_tick.current_tick(),m_weather.get_weather()==Weather::Rain,center);
    });
    m_tick.add("fire", Phase::Simulate, 15, [this](float dt) {
        OC_ZONE("Tick::fire");
        const bool rain_fire=m_world_generator&&m_world_generator->get_dimension().has_sky_light&&
            m_weather.get_weather()==Weather::Rain;
        const auto wet=[&](glm::ivec3 p){
            return rain_fire&&(m_chunk_manager_ptr->get_packed_light_world(p.x,p.y,p.z)>>4)==15&&
                Precipitation_Climate::liquid_exposed(*m_chunk_manager_ptr,p);
        };
        const bool automatic_fire=game_rule(World_Game_Rules::Rule::Fire_Tick);
        const auto doused=m_fire.tick(dt,*m_chunk_manager_ptr,wet,automatic_fire);
        const auto lit=Lava_Fire::tick(*m_chunk_manager_ptr,m_fire,
            glm::ivec3(glm::floor(m_player_ptr->get_position())),m_tick.current_tick(),
            automatic_fire&&random_tick_speed()!=0&&!m_portal_transit.landing(),wet);
        if(lit&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Fire] Lava ignited "+std::to_string(lit));
        if(doused&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Fire] Rain doused "+std::to_string(doused));
        m_fire_damage_timer -= dt;
        if (m_portal_transit.landing()) return;
        const bool contact_due=m_fire_damage_timer<=0.f;
        if(contact_due)m_fire_damage_timer=1.f;
        const bool overworld=m_world_session.settings().dimension=="overworld";
        const bool rainy=overworld&&m_weather.get_weather()==Weather::Rain;

        const bool survival=m_player_ptr->is_alive()&&m_game_mode==Game_Mode::Survival&&!m_spectator;
        const bool cactus=m_player_ptr->cactus_pulse(dt,*m_chunk_manager_ptr,survival,contact_due);
        if(!survival)m_player_burn.clear();
        else {
            const auto& effects=m_player_ptr->effects();
            const auto feet=m_player_ptr->get_position();
            const float height=m_player_ptr->get_height();
            const bool resistant=effects.has(Status_Effect::Fire_Resistance);
            const auto log_clear=[&](const char* reason) {
                if(std::getenv("OPTICRAFT_CMDFILE"))try{
                    LOG_INFO(std::string("[Player Burn] Clear reason=")+reason);
                }catch(...){}
            };
            const int contact=Environment_Damage::contact_body(*m_chunk_manager_ptr,feet,Config::player_width*.5f,height,effects);
            Player_Burn::Advance burn_event;
            if(resistant){
                if(m_player_burn.remaining())log_clear("resistance");
                m_player_burn.clear();
            }else if(contact||m_player_burn.remaining()){
                const glm::ivec3 center(glm::floor(feet+glm::vec3(0,height*.5f,0)));
                // An unavailable body pauses the tail. Share real waterline
                // and precipitation exposure with the existing ember arrows.
                if(Environment_Damage::resident_block(*m_chunk_manager_ptr,center.x,center.y,center.z)){
                    try{
                        const bool check_rain=rainy&&(m_player_burn.until_pulse()<=1||
                            m_player_burn.until_pulse()==Player_Burn::pulse_period||m_tick.current_tick()%4u==0);
                        if(Environment_Damage::doused(*m_chunk_manager_ptr,feet,height,check_rain)){
                            if(m_player_burn.remaining())log_clear("water_or_rain");
                            m_player_burn.clear();
                        }else if(m_player_burn.remaining()&&Cauldron_Quench::consume(*m_chunk_manager_ptr,feet)){
                            m_player_burn.clear();log_clear("cauldron");
                        }else{
                            const int rank=contact?m_inventory_ptr->strongest_heat_ward():0;
                            burn_event=m_player_burn.advance(contact,rank);
                            if(burn_event.ignited&&std::getenv("OPTICRAFT_CMDFILE"))
                                LOG_INFO(std::string("[Player Burn] Ignite contact=")+(contact==4?"lava":"fire")+
                                         " rank="+std::to_string(rank)+" ticks="+std::to_string(m_player_burn.remaining()));
                        }
                    }catch(const std::bad_alloc&){} // no pending hit on incomplete inspection
                }
            }
            const bool hot_floor=contact_due&&!resistant&&!m_player_ptr->is_crouching()&&m_player_ptr->is_on_ground()&&
                m_inventory_ptr->equipped_frost_step()==0&&
                Environment_Damage::magma_body(*m_chunk_manager_ptr,feet,Config::player_width*.5f,height,effects);
            const bool floor_hit=hot_floor&&!(contact&&contact_due)&&!burn_event.pulse;
            const int n=contact&&contact_due?contact:burn_event.pulse?1:floor_hit?1:0;
            if(n){
                const int points=m_inventory_ptr->armor_ward_points(Armor_Wards::Source::Fire);
                const int damage=m_fire_ward_credit.apply(n,points);
                const int before=m_player_ptr->get_health();
                if(damage)m_player_ptr->take_damage(damage);
                if(std::getenv("OPTICRAFT_CMDFILE"))try{
                    LOG_INFO(std::string(floor_hit?"[Magma] raw=":contact?"[Armor Ward] fire raw=":"[Player Burn] Pulse raw=")+
                             std::to_string(n)+" damage="+std::to_string(damage)+
                             " points="+std::to_string(points)+" hp="+std::to_string(before)+"->"+std::to_string(m_player_ptr->get_health()));
                }catch(...){}
            }
            if(!n&&cactus){
                const int before=m_player_ptr->get_health();
                m_player_ptr->take_damage(1);
                if(std::getenv("OPTICRAFT_CMDFILE"))try{
                    LOG_INFO("[Cactus] hp="+std::to_string(before)+"->"+std::to_string(m_player_ptr->get_health()));
                }catch(...){}
            }
            if(!n&&!cactus&&m_tick.current_tick()%Suffocation::player_period==0&&
               Suffocation::resident_head(*m_chunk_manager_ptr,feet+glm::vec3(0,m_player_ptr->get_eye_height(),0),
                                         Config::player_width*.5f)){
                const int before=m_player_ptr->get_health();
                m_player_ptr->take_damage(1);
                if(std::getenv("OPTICRAFT_CMDFILE"))try{
                    LOG_INFO("[Suffocation] hp="+std::to_string(before)+"->"+std::to_string(m_player_ptr->get_health()));
                }catch(...){}
            }
            if(burn_event.expired)log_clear("expired");
        }
        if(!contact_due)return;
        std::optional<Entity_Cramming::Snapshot> crowd;
        if(max_entity_cramming())try{
            crowd.emplace(max_entity_cramming(),m_player_ptr->get_position());
            m_mobs.append_cramming_bodies(*crowd,*m_chunk_manager_ptr);
            if(overworld)m_villages.append_cramming_bodies(*crowd,*m_chunk_manager_ptr);
            if(survival&&m_player_ptr->is_alive()&&!m_mobs.is_riding()&&!m_row_boats.ridden()&&!m_rail_carts.ridden())
                crowd->add(m_player_ptr.get(),m_player_ptr->get_position(),Config::player_width*.5f,m_player_ptr->get_height(),*m_chunk_manager_ptr);
            crowd->finish();
        }catch(const std::bad_alloc&){crowd.reset();}
        if(crowd&&crowd->crowded(m_player_ptr.get())){
            const int before=m_player_ptr->get_health();m_player_ptr->take_damage(Entity_Cramming::damage);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Cramming] player "+std::to_string(before)+"->"+std::to_string(m_player_ptr->get_health()));
        }
        m_mobs.damage_environment(m_player_ptr->get_position(),*m_chunk_manager_ptr,*m_dropped_items_ptr,rainy,game_rule(World_Game_Rules::Rule::Mob_Loot),crowd?&*crowd:nullptr);
        if(overworld)m_villages.damage_environment(m_player_ptr->get_position(),*m_chunk_manager_ptr,rainy,crowd?&*crowd:nullptr);
        // Nearby flames are enumerated only for audio; damage is sampled once per body.
        unsigned audible=0;
        m_fire.for_each_near(m_player_ptr->get_position(), 16.f, 16,
            [this,&audible](const glm::vec3& flame) {
                if(audible++<2)m_audio.play(Audio::Sound::Fire,flame,.50f,1);
            });
    });
    m_tick.add("mobs", Phase::Simulate, 20, [this](float dt) {
        OC_ZONE("Tick::mobs");
        apply_mob_result(m_mobs.update_tick(dt, mob_view(), *m_chunk_manager_ptr, *m_dropped_items_ptr,m_crops_ptr.get()));
    });
    m_tick.add("villages", Phase::Simulate, 24, [this](float dt) {
        if (m_world_session.settings().dimension != "overworld" || m_portal_transit.landing()) return;
        if(m_mobs.village_watch_tick_needed(m_day_night_cycle.get_day_count(),
             m_day_night_cycle.get_normalized_time()>=Config::night_start_normalized)){
            auto watch=m_mobs.update_village_watch(mob_view(),m_villages,*m_chunk_manager_ptr);
            if(watch.village_watch_cue!=Village_Watch_Cue::None||watch.audio_count)apply_mob_result(watch);
        }
        if(const auto turned=m_mobs.zombies_contact_villagers(m_villages,*m_chunk_manager_ptr,m_player_ptr->get_position(),get_difficulty())){
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Villager Curse] Turned");
            push_chat_message(tr("villager.curse.turned"));
        }
        const auto hostiles=m_mobs.hostile_positions();
        m_villages.set_trade_day(m_day_night_cycle.get_day_count(),m_day_night_cycle.get_normalized_time());
        const auto village_result=m_villages.tick(dt,m_player_ptr->get_position(),
            m_day_night_cycle.get_normalized_time()>=Config::night_start_normalized,
            *m_chunk_manager_ptr,m_mobs.navigation(),hostiles,
            [this](const glm::vec3& from,float radius,float damage) {
                return m_mobs.damage_hostile_near(from,radius,damage,*m_dropped_items_ptr);
            },m_player_ptr->effects().visibility_factor(),m_crops_ptr.get(),
            m_game_mode==Game_Mode::Survival&&!m_spectator&&m_player_ptr->is_alive()&&!Difficulty_Rules::is_peaceful(get_difficulty()),m_weather.thundering(),game_rule(World_Game_Rules::Rule::Mob_Griefing));
        if(m_dropped_items_ptr){
            if(game_rule(World_Game_Rules::Rule::Mob_Griefing))m_villages.collect_food(m_player_ptr->get_position(),*m_chunk_manager_ptr,*m_dropped_items_ptr);
            m_villages.collect_guardian_rewards(*m_chunk_manager_ptr,*m_dropped_items_ptr,game_rule(World_Game_Rules::Rule::Mob_Loot));
        }
        if(village_result.paid_recovered&&milestone_actor_active())award_advancement(Advancements::Id::Alchemy_Cure);
        if(village_result.recovered){
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Villager Curse] Recovered");
            push_chat_message(tr("villager.curse.recovered"));
        }
        if (m_dropped_items_ptr) for (const auto& [position,item]:village_result.farm_drops)
            m_dropped_items_ptr->spawn_from_mob(position,item);
        if (m_dropped_items_ptr) for(const auto& shot:village_result.snow_shots)
            if(m_dropped_items_ptr->spawn_thrown({Block_Types::Snowball,1},shot.origin,shot.velocity,false,1.f,false,true)&&
               std::getenv("OPTICRAFT_CMDFILE")) LOG_INFO("[Snow Guardian] Snowball");
        if(m_game_mode==Game_Mode::Survival && m_player_ptr->is_alive() && village_result.player_damage>0) {
            Mob_Result damage;
            damage.player_damage=village_result.player_damage;
            apply_mob_result(damage);
        }
    });
    m_tick.add("crops", Phase::Simulate, 30, [this](float dt) {
        OC_ZONE("Tick::crops");
        if (!m_crops_ptr) return;
        const float growth=World_Game_Rules::growth_scale(random_tick_speed());
        m_crops_ptr->discover_stack_plants(dt,*m_chunk_manager_ptr,glm::ivec3(glm::floor(m_player_ptr->get_position())),growth);
        std::vector<glm::ivec3> changed_blocks;
        m_crops_ptr->update(dt, *m_chunk_manager_ptr, changed_blocks,
            m_world_session.settings().dimension=="overworld" && m_weather.get_weather()==Weather::Rain,
            [this](glm::ivec3 p){return m_player_ptr->intersects_block_aabb(p.x,p.y,p.z);},growth);
        if(m_dropped_items_ptr)m_crops_ptr->tick_stack_plants(dt,*m_chunk_manager_ptr,*m_dropped_items_ptr,changed_blocks,growth);
        if(m_dropped_items_ptr)m_crops_ptr->tick_leaf_decay(dt*growth,*m_chunk_manager_ptr,*m_dropped_items_ptr,changed_blocks);
        for (const glm::ivec3& pos : changed_blocks) {
            invalidate_block_mesh(pos.x, pos.y, pos.z, *m_chunk_manager_ptr, *m_renderer_ptr);
        }
        });
    m_tick.add("saplings", Phase::Simulate, 35, [this](float dt) {
        OC_ZONE("Tick::saplings");
        if (!m_saplings_ptr) return;
        std::vector<glm::ivec3> changed_blocks;
        m_saplings_ptr->update(dt*World_Game_Rules::growth_scale(random_tick_speed()), *m_chunk_manager_ptr, changed_blocks);
        for (const glm::ivec3& pos : changed_blocks) {
            invalidate_block_mesh(pos.x, pos.y, pos.z, *m_chunk_manager_ptr, *m_renderer_ptr);
        }
    });
    // Медная логика: медно-тики, поиск узлов вокруг игрока (раз в секунду), обновление мешей.
    m_tick.add("copper_logic", Phase::Simulate, 37, [this](float dt) { tick_copper_logic(dt); });
    m_tick.add("armor_stand_gravity",Phase::Simulate,38,[this](float dt){
        if(m_chunk_manager_ptr&&!m_portal_transit.landing())
            m_armor_stands.tick_gravity(dt,*m_chunk_manager_ptr);
    });
    m_tick.add("falling_blocks", Phase::Simulate, 36, [this](float) {
        OC_ZONE("Tick::falling_blocks");
        const glm::ivec3 around(glm::floor(m_player_ptr->get_position()));
        auto read=[this](glm::ivec3 p)->std::optional<Falling_Blocks::Cell>{
            if(p.y<Config::world_min_y||p.y>Config::world_max_y)return {};
            const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(p.x,p.y,p.z);
            const auto* chunk=m_chunk_manager_ptr->get_chunk(c.x,c.y,c.z);
            if(!chunk)return {};
            const auto local=p-c*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
            return Falling_Blocks::Cell{chunk->get_block(local.x,local.y,local.z),
                                         chunk->get_meta(local.x,local.y,local.z)};
        };
        auto move=[this](glm::ivec3 from,glm::ivec3 to,Falling_Blocks::Cell top,Falling_Blocks::Cell bottom){
            // The simulation runs on the game tick thread; the chunk manager
            // marks remeshing itself and retains existing GPU COW generations.
            if(Anvil_Wear::is_anvil(top.type))
                return m_chunk_manager_ptr->move_gravity_anvil_world(from,to,top.type,top.meta,bottom.type,bottom.meta);
            if(!m_chunk_manager_ptr->set_block_world(to.x,to.y,to.z,top.type,top.meta))return false;
            const bool concrete=static_cast<Block_ID>(top.type)>=Color_Workshop::concrete_first&&
                static_cast<Block_ID>(top.type)<Color_Workshop::concrete_first+Color_Workshop::colors;
            const auto displaced=concrete&&bottom.type==Block_Types::Water?Falling_Blocks::Cell{}:bottom;
            if(!m_chunk_manager_ptr->set_block_world(from.x,from.y,from.z,displaced.type,displaced.meta)){
                m_chunk_manager_ptr->set_block_world(to.x,to.y,to.z,bottom.type,bottom.meta);
                return false;
            }
            return true;
        };
        const bool trace=std::getenv("OPTICRAFT_GRAVITY_TRACE")!=nullptr;
        const auto start=trace?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
        const auto moved=m_chunk_manager_ptr->with_granular_updates([&]{
        return m_falling_blocks.tick(around,read,move,[this](glm::ivec3 p,Block_Types hardened){
            return m_chunk_manager_ptr->set_block_world(p.x,p.y,p.z,hardened,0);
        },[&](glm::ivec3 p,Falling_Blocks::Cell attachment){
            auto support=read(p+(Trophy_Head::is_head(attachment.type)
                ?Trophy_Head::support(attachment.meta):Banner_Rules::support(attachment.meta)));
            if(!support)return false; // an unstreamed support is not air
            const auto& props=get_block_props(support->type);
            if(props.is_solid&&props.shape==Block_Shape::None)return false;
            std::function<void()> publish;
            if(!m_dropped_items_ptr->prepare_tile_drop(glm::vec3(p)+glm::vec3(.5f),Item_Stack{attachment.type,1},publish)
                ||!m_chunk_manager_ptr->set_plant_block_world(p,Block_Types::Air,0))return false;
            publish();return true;
        },[this](glm::ivec3 p,Falling_Blocks::Cell support,Falling_Blocks::Cell landed,unsigned distance){
            if(Anvil_Wear::is_anvil(landed.type)&&distance){
                auto& chunks=*m_chunk_manager_ptr;
                if(const int raw=Anvil_Wear::impact_damage(distance);raw>0&&m_game_mode==Game_Mode::Survival&&
                   !m_spectator&&m_player_ptr->is_alive()&&m_player_ptr->intersects_block_aabb(p.x,p.y,p.z)){
                    const auto head=m_inventory_ptr->get_armor_slot(0);
                    const auto& props=get_block_props(head.type);
                    const bool protected_head=!head.is_empty()&&props.armor_slot==Armor_Slot::Head&&props.max_durability>0;
                    const int before=m_player_ptr->get_health();
                    m_player_ptr->take_damage(protected_head?Anvil_Wear::helmet_damage(raw):raw);
                    if(protected_head)m_inventory_ptr->damage_armor_piece(0,raw);
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Anvil fall] impact distance="+std::to_string(distance)+
                        " hp="+std::to_string(before)+"->"+std::to_string(m_player_ptr->get_health()));
                }
                if(const int raw=Anvil_Wear::impact_damage(distance);raw>0){
                    const unsigned hits=(m_dropped_items_ptr?m_mobs.damage_by_anvil(p,raw,*m_dropped_items_ptr,game_rule(World_Game_Rules::Rule::Mob_Loot),m_chunk_manager_ptr.get()):0u)+
                        m_villages.damage_by_anvil(p,raw);
                    if(hits&&std::getenv("OPTICRAFT_CMDFILE"))
                        LOG_INFO("[Anvil fall] mobs="+std::to_string(hits)+" damage="+std::to_string(raw));
                }
                // Stable smoke overrides are diagnostic-only; ordinary landings
                // draw independently of renderer and the player's game mode.
                unsigned roll=100;
                if(std::getenv("OPTICRAFT_CMDFILE"))if(const char* value=std::getenv("OPTICRAFT_ANVIL_FALL_WEAR_SMOKE")){
                    const std::string_view text(value);unsigned parsed=100;
                    auto r=std::from_chars(text.data(),text.data()+text.size(),parsed);
                    if(r.ec==std::errc{}&&r.ptr==text.data()+text.size()&&parsed<100)roll=parsed;
                }
                if(roll==100){static thread_local std::mt19937 rng([]{
                    auto seed=std::uint32_t(std::chrono::steady_clock::now().time_since_epoch().count());
                    try{seed^=std::random_device{}();}catch(...){}
                    return seed;
                }());roll=std::uniform_int_distribution<unsigned>(0,99)(rng);}
                if(Anvil_Wear::wears_on_landing(distance,roll)){
                    auto* entity=chunks.get_block_entity(p.x,p.y,p.z);
                    const auto spill=glm::vec3(p)+glm::vec3(.5f,.6f,.5f);
                    if(chunks.advance_anvil_wear_world(p,entity,landed.type,[&](std::span<const Item_Stack> items,std::function<void()>& publish){
                        return m_dropped_items_ptr&&m_dropped_items_ptr->prepare_stack_batch(items,spill,{0,0,0},.25f,publish);
                    })&&std::getenv("OPTICRAFT_CMDFILE"))
                        LOG_INFO("[Anvil fall] wear distance="+std::to_string(distance)+" type="+std::to_string(unsigned(landed.type))+
                                 " next="+std::to_string(unsigned(Anvil_Wear::advanced(landed.type))));
                }
            }
            if(!m_logic.has_echo_sensors()||Echo_Sensor::wool(support.type))return;
            try{
                const auto world=make_chunk_world(*m_chunk_manager_ptr);
                m_logic.notify_landing_vibration(world,glm::vec3(p)+glm::vec3(.5f));
            }catch(const std::bad_alloc&){} // эхо не отменяет падение блока
        },[this](glm::ivec3 p,Falling_Blocks::Cell material,Falling_Blocks::Cell support){
            using Result=Falling_Blocks::Weak_Landing;
            if(!Falling_Support::weak(support.type,support.meta))return Result::NotApplicable;
            std::function<void()> publish;
            if(!m_dropped_items_ptr||
               !m_dropped_items_ptr->prepare_tile_drop(glm::vec3(p)+glm::vec3(.5f),Item_Stack{material.type,1},publish)||
               !m_chunk_manager_ptr->set_plant_block_world(p,Block_Types::Air,0))return Result::Retry;
            publish();
            if(std::getenv("OPTICRAFT_CMDFILE"))try{
                LOG_INFO("[Gravity] Weak landing "+std::to_string(p.x)+","+std::to_string(p.y)+","+std::to_string(p.z)+" type="+std::to_string(unsigned(material.type)));
            }catch(...){}
            return Result::Dropped;
        });
        });
        if(trace&&moved){
            const auto us=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
            LOG_INFO("[Gravity] tick="+std::to_string(m_tick.current_tick())+" moves="+std::to_string(moved)+" us="+std::to_string(us));
        }
    });
    m_tick.add("item_frame_support",Phase::Simulate,37,[this](float){tick_item_frame_support();});
    m_tick.add("tnt", Phase::Simulate, 38, [this](float) {
        OC_ZONE("Tick::tnt");
        m_tnt.step(m_tick.current_tick(),[this](glm::ivec3 p){
            if(p.y<Config::world_min_y||p.y>Config::world_max_y)return Tnt_Queue::State::Gone;
            const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(p.x,p.y,p.z);
            const auto* chunk=m_chunk_manager_ptr->get_chunk(c.x,c.y,c.z);
            if(!chunk)return Tnt_Queue::State::Missing;
            const auto l=p-c*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
            return chunk->get_block(l.x,l.y,l.z)==Block_Types::Dynamite?Tnt_Queue::State::Ready:Tnt_Queue::State::Gone;
        },[this](glm::ivec3 p){return detonate(p,4.f,14.f,Blast_Source::Stock_Queued);},[this](glm::ivec3 p){
            // Primed TNT falls under gravity, but never loads/generates a chunk.
            // It stays an ordinary block until its fuse reaches zero.
            if((m_tick.current_tick()&1u)!=0u||p.y<=Config::world_min_y)return p;
            const glm::ivec3 below=p-glm::ivec3(0,1,0);
            const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(below.x,below.y,below.z);
            if(!m_chunk_manager_ptr->get_chunk(c.x,c.y,c.z))return p;
            if(m_chunk_manager_ptr->get_block_world(below.x,below.y,below.z)!=Block_Types::Air||m_tnt.contains(below))return p;
            const uint8_t meta=m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z);
            try {
                m_falling_blocks.notify(p);
                if(!m_chunk_manager_ptr->set_blast_blocks_world({{below,Block_Types::Dynamite},{p,Block_Types::Air}},{meta,0}))return p;
            }catch(const std::bad_alloc&){return p;}
            return below;
        });
    });
    m_tick.add("dynamite_cart",Phase::Simulate,39,[this](float){
        // Reuse the game's existing resident-only blast transaction.
        m_rail_carts.tick_blasts([this](glm::ivec3 p){return inspect_block_at(p.x,p.y,p.z);},
            [this](glm::ivec3 p){
                if(!detonate(p,4.f,14.f,Blast_Source::Stock_Queued))return false;
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Dynamite Cart] Detonated");
                return true;
            });
    });
    m_tick.add("dropped_items", Phase::Simulate, 40, [this](float dt) {
        OC_ZONE("Tick::dropped_items");
        // Подбирать предметы можно только в Survival и пока жив.
        const glm::vec3 player_pos = m_player_ptr->get_position();
        if (!m_inventory_panel_open && !is_container_open())
            m_inventory_ptr->drop_carried_into_inventory();
        const int xp_before=m_inventory_ptr->xp_level();bool aimed_projectile=false;
        m_dropped_items_ptr->update(
            dt,
            *m_chunk_manager_ptr,
            player_pos,
            m_player_ptr->get_height(),
            (!m_spectator && m_player_ptr->is_alive()) ? m_inventory_ptr.get() : nullptr,
            [this,&aimed_projectile](glm::vec3 start,glm::vec3 dir,float reach,bool guardian) {if(guardian)return m_mobs.trace_guardian_shot(start,dir,reach);aimed_projectile=true;const float mob=m_mobs.aim(start,dir,reach),v=m_world_session.settings().dimension=="overworld"?m_villages.aim(start,dir,reach):-1.f;return mob<0.f?v:v<0.f?mob:std::min(mob,v);},
            [this](glm::vec3 start,glm::vec3 dir,float reach,uint64_t owner){
                auto best=m_mobs.trace_archer_arrow(start,dir,reach,owner);
                if(m_world_session.settings().dimension=="overworld"){
                    const auto village=m_villages.trace_archer_arrow(start,dir,best.target?best.distance:reach);
                    if(village.target&&(!best.target||village.distance<best.distance))best=village;
                }
                return best;
            });

        if(m_dropped_items_ptr->take_xp_sound())m_audio.play(m_inventory_ptr->xp_level()>xp_before?Audio::Sound::LevelUp:Audio::Sound::Experience,glm::vec3(0),.65f,3,true);
        if(m_dropped_items_ptr->take_pickup_sound())m_audio.play(Audio::Sound::Pickup,glm::vec3(0),.58f,2,true);
        // Разбившиеся шарики: эффект получают мобы и игрок в радиусе разлёта.
        m_tick.events().emit_batch(m_dropped_items_ptr->take_thrown_hits());
        if(aimed_projectile){m_mobs.aim(tick_player_eye(),tick_look_front());if(m_world_session.settings().dimension=="overworld")m_villages.aim(tick_player_eye(),tick_look_front(),Config::player_attack_reach);}
    });
}

Mob_Player_View Game::mob_view() const {
    Mob_Player_View view;
    const bool vulkan=simulation_owns_view()?m_simulation_step_view.vulkan:is_vulkan_renderer();
    view.spawn_radius = static_cast<float>(Visual_Render_Distance::interactive(m_options.render_distance,vulkan) * Config::chunk_size) * 2.0f / 3.0f;
    view.difficulty = get_difficulty();
    view.natural_spawning=game_rule(World_Game_Rules::Rule::Mob_Spawning);
    view.mob_griefing=game_rule(World_Game_Rules::Rule::Mob_Griefing);
    view.mob_loot=game_rule(World_Game_Rules::Rule::Mob_Loot);
    view.position = m_player_ptr->get_position();
    view.eye_height = m_player_ptr->get_eye_height();
    view.alive = m_player_ptr->is_alive();
    view.overworld = m_world_session.settings().dimension=="overworld";
    view.survival = m_game_mode==Game_Mode::Survival && !m_spectator;
    const bool land_controls = view.survival && !m_row_boats.ridden() && !m_rail_carts.ridden() &&
        !m_player_ptr->is_flying() && !m_player_ptr->is_gliding() &&
        !m_world_session.transition().pending() && !m_portal_transit.landing();
    view.can_mount_pig=land_controls;
    view.bird_shoulders_allowed=!m_spectator&&view.alive&&m_player_ptr->is_on_ground()&&
        !m_player_ptr->is_in_liquid()&&!m_player_ptr->is_flying()&&!m_player_ptr->is_gliding()&&
        !m_player_ptr->is_crouching()&&!m_mobs.is_riding()&&!m_row_boats.ridden()&&!m_rail_carts.ridden()&&
        !m_world_session.transition().pending()&&!m_portal_transit.landing();
    view.pig_guidance = m_mobs.riding_pig() && land_controls && m_tick_player_actions &&
        !is_container_open() && m_inventory_ptr->get_selected_block()==Block_Types::Root_Guide;
    view.caravan_limit=m_options.pack_caravan_limit;
    view.caravan_guide=land_controls&&m_tick_player_actions&&!is_container_open()&&!m_inventory_panel_open&&
        m_inventory_ptr->get_selected_block()==Animal_Lead::item;
    view.body_height = m_player_ptr->get_height();
    for(size_t i=0;i<Inventory::k_armor_count;++i) {
        const auto item=m_inventory_ptr->get_armor_slot(i);
        view.armor[i]=item.is_empty()?Block_Types::Air:item.type;
        if(!item.is_empty()&&(item.type==Block_Types::Iron_Helmet||item.type==Block_Types::Iron_Chestplate||item.type==Block_Types::Iron_Leggings||item.type==Block_Types::Iron_Boots))++view.iron_armor_pieces;
    }
    const auto& effects=m_player_ptr->effects();
    view.melee_strength=effects.melee_modifier();
    view.health=m_player_ptr->get_health();
    view.slowed=effects.has(Status_Effect::Slowness);
    view.poisoned=effects.has(Status_Effect::Poison);
    view.weakened=effects.has(Status_Effect::Weakness);
    for(const auto& effect:effects.slots())if(effect.effect==Status_Effect::Reef_Pressure){
        view.reef_pressure_active=true;
        view.reef_pressure_remaining=effect.remaining;
        break;
    }
    // The crown supplies rank I Strength only until a timed dose takes over.
    // It never adds a second copy of a rank already displayed as a potion.
    if(m_player_ptr->wears_thorn_crown()&&!effects.has(Status_Effect::Strength))
        view.melee_strength+=Thorn_Crown::strength_damage;
    view.wears_moon_amulet=m_inventory_ptr->has_amulet(Block_Types::Moon_Amulet);
    view.sneaking = m_player_ptr->is_crouching();
    view.visibility_factor=m_player_ptr->effects().visibility_factor();
    view.forward = simulation_owns_view() ? Game_Frame_View::vector3(m_simulation_step_view.look.front) : m_camera_ptr->get_front();
    view.velocity = m_player_ptr->get_velocity();
    view.horizontal_speed = m_player_ptr->get_horizontal_speed();
    view.day_count=m_day_night_cycle.get_day_count();
    view.night = m_day_night_cycle.get_normalized_time() >= Config::night_start_normalized;
    view.sky_brightness = m_day_night_cycle.get_sky_brightness();
    view.night_light_floor = m_day_night_cycle.get_night_light_floor();
    return view;
}

Mob_Blocked_Fn Game::mob_blocked_fn() const {
    return [this](const glm::vec3& position) {
        return m_player_ptr->check_collision(position, *m_chunk_manager_ptr);
    };
}

// Применяет результат Mobs_Update к игроку, камере, блок-взаимодействию и инвентарю.
void Game::apply_mob_result(const Mob_Result& result) {
    if(result.hunted_species&&milestone_actor_active()){
        award_advancement(Advancements::Id::Hunt_First);
        m_advancements.record_hunting(result.hunted_species);
        award_advancement(Advancements::Id::Hunt_All);
    }
    if((result.tamed_animal||result.bred_species)&&milestone_actor_active()){
        if(result.tamed_animal)award_advancement(Advancements::Id::Tame_Animal);
        if(result.bred_species){
            award_advancement(Advancements::Id::Breed_Animal);
            m_advancements.record_breeding(result.bred_species);
            award_advancement(Advancements::Id::Breed_All);
        }
    }
    if(m_chunk_manager_ptr&&m_renderer_ptr)for(unsigned i=0;i<result.rabbit_crop_count;++i){
        const auto p=result.rabbit_crop_edits[i];invalidate_block_mesh(p.x,p.y,p.z,*m_chunk_manager_ptr,*m_renderer_ptr);
    }
    if(m_chunk_manager_ptr&&m_renderer_ptr)for(const auto& p:result.trampled_crop_edits)
        invalidate_block_mesh(p.x,p.y,p.z,*m_chunk_manager_ptr,*m_renderer_ptr);
    if(result.caravan_broken)push_chat_message(tr("pack_caravan.broken"));
    if(result.cold_family_warning)push_chat_message(tr("cold.aurochs.warning"));
    if(result.village_watch_cue==Village_Watch_Cue::Alarm)push_chat_message(tr("village.watch.alarm"));
    if(result.village_watch_cue==Village_Watch_Cue::Clear)push_chat_message(tr("village.watch.clear"));
    // Перемещение игрока — только одна из возможных частей результата мобов.
    // Урон/истощение/износ предметов не должны зависеть от set_player_position:
    // обычная атака врага возвращает только player_damage.
    if (result.cancel_block_actions) m_block_interaction_ptr->cancel_actions();
    if(result.pack_cargo)(void)open_pack_cargo(result.pack_cargo);
    if(result.hostile_explosion)detonate(*result.hostile_explosion,3.f,14.f,Blast_Source::Mob);
    if (m_chunk_manager_ptr) for (unsigned i=0;i<result.sun_fire_count;++i) {
        const glm::ivec3 center=glm::floor(result.sun_fire_impacts[i]);
        constexpr std::array<glm::ivec3,5> offsets{{{0,0,0},{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}}};
        for (const auto offset:offsets)
            for (int y=1;y>=-2;--y)
                if (m_fire.ignite(center+offset+glm::ivec3(0,y,0),*m_chunk_manager_ptr)) break;
    }
    if (const auto& blast = result.solar_death_blast) {
        const float radius = Celestial_Death::blast_radius(blast->night);
        if (detonate(blast->center, radius, float(Celestial_Death::blast_damage(blast->night)))) {
            // Без успешной записи взрыв не завершает фазу смерти.
            m_mobs.confirm_solar_blast();
            const auto to_blast = glm::vec3(blast->center) + glm::vec3(.5f) - tick_player_eye();
            if (glm::dot(to_blast, to_blast) <= Celestial_Death::solar_radius * Celestial_Death::solar_radius)
                m_solar_afterimage.blast(solar_screen_position(to_blast));
            // Поджигаем поверхность и дно воронки, а не воздух. Проб не больше
            // 64, огней не больше 32; таймеры и распространение ведёт Fire_Simulation.
            auto& chunks = *m_chunk_manager_ptr;
            unsigned lit = 0;
            for (unsigned ring = 0; ring < 4 && lit < 32; ++ring) {
                const float distance = radius * (.22f + .27f * float(ring));
                for (unsigned spoke = 0; spoke < 16 && lit < 32; ++spoke) {
                    const float angle = (float(spoke) + .5f * float(ring & 1u)) * (6.2831853f / 16.f);
                    const glm::vec3 probe{
                        float(blast->center.x) + .5f + std::cos(angle) * distance,
                        float(blast->center.y) + 5.5f,
                        float(blast->center.z) + .5f + std::sin(angle) * distance};
                    const auto ground = Boss_Wave_Effect::ground_under(chunks, probe, radius + 8.f);
                    if (!ground) continue;
                    const glm::ivec3 flame{int(std::floor(probe.x)), int(*ground), int(std::floor(probe.z))};
                    if (m_fire.ignite(flame, chunks)) ++lit;
                }
            }
            if (std::getenv("OPTICRAFT_CMDFILE"))
                LOG_INFO("[Solar Finale] "+std::string(blast->night?"night":"day")+
                         " ignited "+std::to_string(lit)+" blocks");
        }
    }
    if(!m_spectator&&m_dropped_items_ptr)
        for(const auto& shot:result.witch_throws){
            if(m_game_mode!=Game_Mode::Survival&&!shot.aimed_contact)continue;
            const bool fired=m_dropped_items_ptr->spawn_thrown(Item_Stack{shot.type,1},shot.origin,shot.velocity,
                                            true,0.f,false,false,shot.arrow_mark,Arrow_Recovery::Normal,Ember_Arrow::Shot::None,false,shot.archer_owner);
            if(fired&&shot.archer_owner&&std::getenv("OPTICRAFT_CMDFILE")){
                LOG_INFO("[Archer Arrow] launch "+std::to_string(shot.archer_owner)+" at "+std::to_string(shot.origin.x)+" "+std::to_string(shot.origin.y)+" "+std::to_string(shot.origin.z));
                if(shot.aimed_contact)LOG_INFO("[Mob revenge] Arrow released "+std::to_string(shot.archer_owner)+" toward "+std::to_string(shot.aimed_contact));
            }
            if(fired&&shot.type!=Block_Types::Arrow&&std::getenv("OPTICRAFT_CMDFILE"))
                try{LOG_INFO("[Witch throw] "+std::to_string(unsigned(shot.type)));}catch(...){}
        }
    if (result.set_player_position) {
        m_player_ptr->set_position(result.player_position);
        if (!simulation_owns_view()) m_camera_ptr->set_position(result.player_position + glm::vec3(0.0f, m_player_ptr->get_eye_height(), 0.0f));
    }
    if(m_carrier_cargo && (!m_mobs.riding_slime()||!m_mobs.ridden_cargo()))close_container();
    if (result.set_riding) {m_player_ptr->set_riding(result.riding);m_audio.play(Audio::Sound::Cloth,glm::vec3(0),.55f,2,true);}
    if (result.damage_held_tool && m_inventory_ptr->damage_selected_tool(1))m_audio.play(Audio::Sound::ToolBreak,{},.8f,3,true);
    for(unsigned i=0;i<result.audio_count;++i){const auto& cue=result.audio[i];m_audio.play(cue.sound,cue.position,cue.gain,cue.priority,false,cue.pitch);}
    if (result.exhaustion > 0.0f) m_player_ptr->add_exhaustion(result.exhaustion);
    if(result.reef_pressure&&m_game_mode==Game_Mode::Survival&&!m_spectator&&m_player_ptr->is_alive()&&
       !m_player_ptr->effects().has(Status_Effect::Reef_Pressure))try{
        m_player_ptr->effects().apply(Status_Effect::Reef_Pressure,Depth_Hum::seconds,0);
        m_audio.play(Audio::Sound::Jelly,*result.reef_pressure,.62f,3);
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Depth Hum] Applied");
    }catch(const std::bad_alloc&) {}
    if(result.jellyfish_hits.size()==1)m_tick.events().emit(Jellyfish_Sting{result.jellyfish_hits.front()});
    else if(!result.jellyfish_hits.empty())m_tick.events().emit_batch(result.jellyfish_hits,
        [](int damage){return Jellyfish_Sting{damage};});
    // Creative/spectator still show boss behaviour, but don't enqueue attacks
    // that cannot damage the player. Check again at delivery (mode can change).
    if(m_game_mode == Game_Mode::Survival && !m_spectator && m_player_ptr->is_alive()){
        const auto feet=m_player_ptr->get_position();
        const auto event=[feet](const Mob_Result::Player_Hit& hit){
            return Combat_Damage{hit.damage,hit.source?std::optional<glm::vec3>(*hit.source-feet):std::nullopt,
                                 {},hit.affliction,false,false,hit.body_contact,hit.axe_strike};
        };
        if(result.player_hits.size()==1)m_tick.events().emit(event(result.player_hits.front()));
        else if(!result.player_hits.empty())m_tick.events().emit_batch(result.player_hits,event);
        else if(result.player_damage>0)m_tick.events().emit(Combat_Damage{result.player_damage,{}});
    }
}

void Game::apply_combat_damage(int raw_damage,std::optional<glm::vec3> toward_attacker,
                               std::optional<Potion_Info> projectile_effect,Melee_Affliction affliction,bool rime_slow,bool physical_arrow,
                               std::uint64_t body_contact,bool axe_strike,std::uint64_t pet_source) {
    if (raw_damage <= 0 || m_game_mode != Game_Mode::Survival || m_spectator || !m_player_ptr->is_alive()) return;
    if(toward_attacker&&m_player_actions.shield().blocks(tick_look_front(),*toward_attacker)){
        const bool off=m_player_actions.shield().hand()==Shield_Guard::Hand::Off;
        const auto guard_item=off?m_inventory_ptr->offhand().type:m_inventory_ptr->get_selected_block();
        if(Shield_Banner::shield(guard_item)){
            const int wear=Shield_Guard::wear(raw_damage);
            const bool broken=wear>0&&(off?m_inventory_ptr->damage_offhand(wear):m_inventory_ptr->damage_selected_tool(wear));
            if(broken)m_player_actions.reset_shield();
            if(axe_strike){
                // The first valid frontal block still succeeds and wears the
                // shield. A landed axe disables the item class in either hand.
                m_player_actions.disable_shield_by_axe();
                if(std::getenv("OPTICRAFT_CMDFILE"))try{
                    LOG_INFO("[Shield] Axe disabled "+std::to_string(Shield_Guard::axe_disable_ticks)+" ticks");
                }catch(...){}
            }
            if(body_contact&&!physical_arrow)m_mobs.shield_recoil(body_contact,m_player_ptr->get_position());
            award_advancement(Advancements::Id::Guard);
            m_audio.play(broken?Audio::Sound::ToolBreak:Audio::Sound::Metal,{},.75f,4,true);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Shield] Blocked "+std::to_string(raw_damage)+(off?" offhand":" main hand"));
            return;
        }
    }
    if(toward_attacker&&m_player_actions.shield().active()&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Shield] Rear or side hit");
    const int points = std::min(m_inventory_ptr->armor_points(), Config::armor_points_cap);
    const float reduction = static_cast<float>(points) / Config::armor_points_divisor;
    const int specialized=physical_arrow?m_inventory_ptr->armor_ward_points(Armor_Wards::Source::Projectile):0;
    const int generic=m_inventory_ptr->total_enchant_protection();
    const float extra=std::min(0.80f,0.04f*generic);
    static_assert(Config::armor_points_divisor==Armor_Wards::denominator);
    const int damage=specialized
        ?Armor_Wards::mitigate_projectile_round_up(raw_damage,points,generic+specialized)
        :static_cast<int>(std::ceil(static_cast<float>(raw_damage)*(1.0f-reduction)*(1.0f-extra)));
    const int hp=m_player_ptr->get_health();
    const auto absorption=m_player_ptr->absorption_health();
    const bool instant_tip=projectile_effect&&projectile_effect->instant()&&!rime_slow;
    const int instant_hp=instant_tip?instant_health_delta(*projectile_effect):0;
    // A harmful dose shares the accepted hit's damage admission, so it
    // cannot strike a player twice after a life charm has intervened.
    m_player_ptr->take_damage(std::max(damage,1)+std::max(0,-instant_hp));
    if((body_contact||pet_source)&&m_player_ptr->is_alive()&&
       (m_player_ptr->get_health()<hp||m_player_ptr->absorption_health()<absorption))
        m_mobs.focus_pet_target(pet_source?pet_source:body_contact,true);
    if(axe_strike&&std::getenv("OPTICRAFT_CMDFILE"))try{
        LOG_INFO("[Shield] Guard axe landed hp="+std::to_string(hp)+"->"+std::to_string(m_player_ptr->get_health())+
                 " disabled="+std::to_string(m_player_actions.shield().disabled_ticks()));
    }catch(...){}
    if(physical_arrow&&std::getenv("OPTICRAFT_CMDFILE"))try{
        LOG_INFO("[Armor Ward] projectile raw="+std::to_string(raw_damage)+" damage="+std::to_string(std::max(damage,1))+
                 " points="+std::to_string(specialized)+" hp="+std::to_string(hp)+"->"+std::to_string(m_player_ptr->get_health()));
    }catch(...){}
    if(instant_tip&&m_player_ptr->is_alive()&&(m_player_ptr->get_health()<hp||m_player_ptr->absorption_health()<absorption)){
        if(instant_hp>0)m_player_ptr->heal(instant_hp);
        if(std::getenv("OPTICRAFT_CMDFILE"))
            LOG_INFO("[Instant Arrow] HP before="+std::to_string(hp)+" after="+std::to_string(m_player_ptr->get_health()));
    }
    if(!instant_tip&&(projectile_effect||rime_slow)&&m_player_ptr->is_alive()&&
       (m_player_ptr->get_health()<hp||m_player_ptr->absorption_health()<absorption))try{
        const auto p=rime_slow?Potion_Info{Status_Effect::Slowness,Rime_Archer::slow_seconds,0}:*projectile_effect;
        m_player_ptr->effects().apply(p.effect,p.duration,p.amplifier);
        if(std::getenv("OPTICRAFT_CMDFILE"))
            LOG_INFO(rime_slow?"[Rime Archer] Slowness applied by arrow":"[Tipped Arrow] Effect applied to player");
    }catch(const std::bad_alloc&){}
    if(Zombie_Fire_Contact::landed(affliction==Melee_Affliction::Zombie_Fire,m_player_ptr->is_alive(),hp,
                                m_player_ptr->get_health(),absorption,m_player_ptr->absorption_health(),
                                m_player_ptr->effects().has(Status_Effect::Fire_Resistance))){
        m_player_burn.ignite_strike(m_inventory_ptr->strongest_heat_ward());
        if(std::getenv("OPTICRAFT_CMDFILE")) LOG_INFO("[Zombie Fire] Landed burning melee ticks="+
            std::to_string(m_player_burn.remaining()));
    }
    if(Dune_Worn::hunger_landed(affliction==Melee_Affliction::Dune_Hunger,m_player_ptr->is_alive(),hp,m_player_ptr->get_health(),
                              absorption,m_player_ptr->absorption_health()))try{
        m_player_ptr->effects().apply(Status_Effect::Hunger,Dune_Worn::hunger_seconds,0);
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Dune Worn] Hunger applied by melee");
    }catch(const std::bad_alloc&){}
    if(Mine_Spinner::poison_landed(affliction==Melee_Affliction::Mine_Poison,m_player_ptr->is_alive(),hp,
                                  m_player_ptr->get_health(),absorption,m_player_ptr->absorption_health()))try{
        const float poison=Mine_Spinner::poison_seconds(get_difficulty());
        if(poison>0.f)m_player_ptr->effects().apply(Status_Effect::Poison,poison,0);
        if(std::getenv("OPTICRAFT_CMDFILE")){
            if(poison>0.f)LOG_INFO("[Mine Spinner] Poison applied by melee");
            LOG_INFO("[Mine Spinner] Landed poison seconds="+std::to_string(int(poison)));
        }
    }catch(const std::bad_alloc&){}
    const auto tick=m_tick.current_tick();
    if(Bristle_Ward::contact_accepted(body_contact,m_player_ptr->is_alive(),hp,m_player_ptr->get_health(),
                                     absorption,m_player_ptr->absorption_health())&&m_bristle_ward_gate.ready(tick)){
        if(const auto worn=m_inventory_ptr->strongest_bristle_ward()){
            if(const auto reflected=m_mobs.retaliate_body_melee(body_contact,worn->rank,m_player_ptr->get_position(),*m_dropped_items_ptr,game_rule(World_Game_Rules::Rule::Mob_Loot))){
                m_bristle_ward_gate.commit(tick);
                m_inventory_ptr->wear_bristle_ward(worn->slot);
                if(reflected->hunted){Mob_Result credited;credited.hunted_species=reflected->hunted;apply_mob_result(credited);}
                if(std::getenv("OPTICRAFT_CMDFILE"))try{
                    LOG_INFO("[Bristle Ward] rank="+std::to_string(worn->rank)+" slot="+std::to_string(worn->slot)+
                             " hp="+std::to_string(reflected->before)+"->"+std::to_string(reflected->after)+
                             " tick="+std::to_string(tick)+" extra_wear="+std::to_string(Bristle_Ward::extra_wear)+
                             " killed="+(reflected->killed?"1":"0"));
                }catch(...) {}
            }
        }
    }
    m_audio.play(Audio::Sound::Hurt,glm::vec3(0),.85f,4,true);
    m_inventory_ptr->damage_armor(1);
}

void Game::commit_render_frame(bool vulkan) {
    m_render_frame.publish(m_frame_view.acquire(), m_world_frame.acquire(),
        m_entity_frame.acquire(), vulkan ? m_vulkan_chunk_capture.exchange().acquire() : nullptr);
}

void Game::reset_player_interpolation() {
    m_previous_player_pose = current_player_pose();
    // Respawn/teleport can reset interpolation inside a running tick. Let the
    // regular post-tick publication expose the completed player/HUD state.
    if (!simulation_owns_view()) publish_frame_view();
}

glm::vec2 Game::solar_screen_position(glm::vec3 direction) const {
    const auto& view = m_simulation_step_view;
    const float depth = glm::dot(direction, Game_Frame_View::vector3(view.look.front));
    if (depth <= .001f) return glm::vec2(.5f);
    const float scale = std::tan(glm::radians(view.fov) * .5f) * depth;
    const float aspect = float(std::max(1, view.width)) / float(std::max(1, view.height));
    return {.5f + .5f * glm::dot(direction, Game_Frame_View::vector3(view.look.right)) / (scale * aspect),
            .5f - .5f * glm::dot(direction, Game_Frame_View::vector3(view.look.up)) / scale};
}

void Game::tick_solar_afterimage(float dt) {
    m_solar_afterimage.advance(dt);
    const auto sun = m_day_night_cycle.get_sun_direction();
    float brightness = 0.f;
    if (m_player_ptr->is_alive() && m_chunk_manager_ptr &&
        m_world_session.settings().dimension == "overworld" && sun.y > .04f &&
        m_weather.get_weather() != Weather::Rain &&
        glm::dot(tick_look_front(), sun) > std::cos(glm::radians(5.f))) {
        const auto eye = tick_player_eye();
        const auto cell = glm::ivec3(glm::floor(eye));
        const auto block = m_chunk_manager_ptr->get_block_world(cell.x, cell.y, cell.z);
        const float reach = std::clamp((float(Config::world_max_y) + 1.f - eye.y) / sun.y, 1.f, 2048.f);
        if (get_block_props(block).state != Block_State::Liquid &&
            !Raycast::cast(eye, sun, reach, *m_chunk_manager_ptr).hit)
            brightness = (1.f - m_day_night_cycle.get_sun_darkness()) *
                         (m_weather.get_weather() == Weather::Clear ? 1.f : .4f);
    }
    m_solar_afterimage.look(dt, brightness, solar_screen_position(sun));
}

glm::vec3 Game::tick_look_front() const {
    const auto basis = m_input_ptr->tick_look_basis();
    return {basis.front[0], basis.front[1], basis.front[2]};
}

glm::vec3 Game::tick_look_right() const {
    const auto basis = m_input_ptr->tick_look_basis();
    return {basis.right[0], basis.right[1], basis.right[2]};
}

glm::vec3 Game::tick_action_front() const {
    const auto basis = m_input_ptr->tick_action_look_basis();
    return {basis.front[0], basis.front[1], basis.front[2]};
}

glm::vec3 Game::tick_player_eye() const {
    return m_player_ptr->get_position() + glm::vec3(0.0f, m_player_ptr->get_eye_height(), 0.0f);
}

void Game::submit_playing_input_while_presenting(float delta_time, bool active, bool player_actions) {
    if(m_world_session.transition().pending() || m_world_session.reload_incomplete())return;
    if(m_simulation_worker.state()!=Simulation_Worker::State::Running)return;
    // No worker start/resume, camera sync, world pointer, or GPU operation.
    // Simulation owns elapsed time; only the latest value-based view crosses.
    const auto step=capture_gameplay_step(delta_time,active,
        player_actions && m_frontend_input_active.load(std::memory_order_acquire));
    m_simulation_worker.submit(step);
}

void Game::update_gameplay(float delta_time, bool simulation_active, bool player_actions) {
    OC_ZONE("Game::update_gameplay");
    poll_iso_capture_result();
    if (m_world_session.reload_incomplete() || m_world_event_delivery_failed) return;
    // A pending dimension request owns the next lifecycle boundary. Never
    // resume a parked worker into the source world before consuming it.
    if (m_world_session.transition().pending()) return;
    const auto step=capture_gameplay_step(delta_time,simulation_active,player_actions);
    if (m_simulation_backend_policy.worker(step.view.vulkan) && !m_simulation_worker_unavailable) {
        // Fail closed if a future construction route allows world-owner compute.
        // Its GL context / borrowed Vulkan runtime belong to the frontend.
        if (m_chunk_manager_ptr->legacy_gpu_worldgen_allowed() &&
            !m_chunk_manager_ptr->legacy_gpu_worldgen_graphics_owned())
            throw std::logic_error("Threaded simulation requires graphics-owned legacy column generation");
        using State=Simulation_Worker::State;
        auto state=m_simulation_worker.state();
        if (state==State::Stopped) {
            try {
                m_simulation_worker.start([this](Gameplay_Step_Request request){
                if (m_world_session.transition().pending()) return false;
                advance_gameplay_simulation(request);
                // Paused steps still drain UI and completed chunk jobs. Only
                // lifecycle requests yield ownership to the frontend.
                return !m_world_session.transition().pending();
            });
            } catch (const std::system_error& e) {
                // Failed thread creation leaves the worker Stopped. This is the only
                // safe automatic fallback; an exception inside a tick is not recoverable.
                m_simulation_worker_unavailable=true;
                LOG_WARN(std::string("[Simulation] Worker unavailable, using sequential mode: ")+e.what());
                advance_gameplay_simulation(step);
                sync_gameplay_camera();
                return;
            }
            m_experimental_worker_started=true;
            LOG_INFO(step.view.vulkan ? "[Simulation] Vulkan worker started" :
                     "[Simulation] OpenGL worker started");
            state=State::Parked;
        }
        if (state==State::Parked && !m_world_session.transition().pending()) {
            m_simulation_tps.invalidate(); // parked wall time is not TPS debt
            m_simulation_worker.resume(step);
        } else if (state==State::Running) m_simulation_worker.submit(step);
        // The Vulkan driver lane also services legacy material batches. GL
        // and the diagnostic synchronous Vulkan path retain the local owner.
        if (!step.view.vulkan || !m_async_vulkan_submission)
            m_chunk_manager_ptr->service_graphics_worldgen();
    } else {
        // Sequential mode remains available for diagnosis and Vulkan before
        // hardware acceptance. Park before a fallback or owner change.
        if (m_experimental_worker_started && !park_simulation_for_lifecycle()) return;
        advance_gameplay_simulation(step);
    }
    sync_gameplay_camera();
}

Gameplay_Step_Request Game::capture_gameplay_step(float delta_time, bool simulation_active, bool player_actions) {
    Gameplay_Step_Request step{Gameplay_Step_View::capture(*m_camera_ptr,*m_window_ptr),
        m_sim_frame_delta,delta_time,simulation_active,simulation_active && player_actions &&
        m_window_ptr->is_focused()};
    if (!m_input_ptr->latch_tick_input(step.player_actions, step.view.look)) {
        // No silent loss of mouse/Q edge events when render outpaces TPS.
        static auto last_overflow_warning = std::chrono::steady_clock::time_point{};
        const auto now = std::chrono::steady_clock::now();
        if (last_overflow_warning == std::chrono::steady_clock::time_point{} ||
            now - last_overflow_warning > std::chrono::seconds(1)) {
            LOG_WARN("Simulation input edge queue is full; new clicks could not be queued");
            last_overflow_warning = now;
        }
    }
    return step;
}

bool Game::advance_gameplay_simulation(Gameplay_Step_Request step) {
    const auto step_time = Game_Frame_View::Clock::now();
    // This scope also covers UI commands outside Tick::Input (e.g. waypoint
    // teleport). They must not access the frontend camera or publish a half-step.
    struct Step_Owner_Scope {
        bool& active;
        explicit Step_Owner_Scope(bool& flag):active(flag){active=true;}
        ~Step_Owner_Scope(){active=false;}
    } owner_scope(m_in_simulation_step);
    validate_world_container();
    (void)recover_detached_container_cursor();
    if (m_tick.has_carried_events()) {
        // Finish accepted effects before consuming fresh UI/world commands.
        // Callbacks still observe the view and tick that produced the effects.
        if (step.active) m_tick.defer_frame_for_event_delivery(step.elapsed);
        else { m_tick.pause(); m_tick.service_ready_events(); }
        sample_simulation_telemetry();
        publish_frame_view(m_simulation_step_view,step_time);
        publish_world_frame(m_simulation_step_view);
        commit_render_frame(m_simulation_step_view.vulkan);
        return true;
    }
    m_simulation_step_view=step.view;
    step.player_actions=dispatch_gameplay_step(step.active,step.player_actions,
        [this]{return !m_frontend_input_active.load(std::memory_order_acquire) || m_inventory_panel_open.load() || is_container_open() || minimap_panel_open() || m_crypt_menu;},
        [this]{return process_gameplay_frame_commands();},
        [this]{m_gameplay_inputs.reset();},
        [this,&step]{process_ui_actions(step.view.width,step.view.height);});
    if (!step.player_actions) {
        m_input_ptr->cancel_pending_tick_input(step.view.look);
        m_mobs.clear_ride_input();
    }
    process_tick_controls();
    if (step.active && m_chunk_manager_ptr && !m_pending_portal_companions.empty())
        m_mobs.place_portal_companions(m_pending_portal_companions,m_pending_companion_landing,*m_chunk_manager_ptr);
    m_tick_player_actions=step.player_actions;
    if(!m_tick_player_actions||is_container_open())m_player_actions.reset_shield();
    if (!m_tick_player_actions || is_container_open()) {m_player_actions.interrupt_use();}
    if (!step.active) {
        if(m_ambience.active())reset_audio_world();
        m_audio.beginTick();
        m_tick.pause();
        m_tick.service_ready_events();
        sample_simulation_telemetry();
        m_previous_player_pose=current_player_pose();
        publish_frame_view(step.view);
        m_chunk_manager_ptr->drain_deferred_gpu_claim_cancels();
        m_chunk_manager_ptr->drain_gpu_claim_publications();
        m_chunk_manager_ptr->drain_gpu_chunk_promotion_cancels();
        m_chunk_manager_ptr->drain_gpu_promotion_requests();
        m_chunk_manager_ptr->drain_gpu_promotion_commits();
        m_chunk_manager_ptr->drain_gpu_persistence_regions();
        m_chunk_manager_ptr->drain_retired_gpu_chunk_releases();
        m_chunk_manager_ptr->collect_finished_chunks();
        m_chunk_manager_ptr->collect_finished_mesh_jobs();
        publish_world_frame(step.view);
        commit_render_frame(step.view.vulkan);
        return false;
    }
    const auto front=Game_Frame_View::vector3(step.view.look.front);
    const auto up=Game_Frame_View::vector3(step.view.look.up);
    m_ambience.set_listener(m_audio, *m_chunk_manager_ptr, tick_player_eye(), front, up);
    m_tick.run_frame(step.elapsed);
    sample_simulation_telemetry();
    m_player_model.ensure_loaded();
    m_player_model.sync_armor(*m_inventory_ptr);
    m_player_model.update(step.presentation_delta, visual_player_pose().feet, glm::degrees(std::atan2(front.x, front.z)),
                          m_player_ptr->get_horizontal_speed() > 0.3f,m_player_ptr->get_height());
    publish_frame_view(step.view, step_time);
    m_ambience.set_listener(m_audio, *m_chunk_manager_ptr, tick_player_eye(), front, up);
    const auto player_pos=m_pending_bed_respawn?Bed_Respawn::focus(m_pending_bed_respawn->anchor):
        m_player_ptr->get_position();
    m_chunk_manager_ptr->set_surface_view_direction(front.x,front.z);
    m_chunk_manager_ptr->update_player_position(player_pos.x,player_pos.y,player_pos.z,m_player_ptr->get_height());
    for (const glm::ivec3& position : m_chunk_manager_ptr->take_unloaded_chunk_positions()) {
        m_renderer_ptr->invalidate_chunk_cache(position);
        m_vulkan_feed_lifecycle.chunkUnloaded({(m_world_generator?static_cast<int32_t>(m_world_generator->get_dimension_id()):0), position.x, position.y, position.z}, m_vulkan_feed_source_generation);
    }
    publish_world_frame(step.view);
    commit_render_frame(step.view.vulkan);
    return true;
}

void Game::sample_simulation_telemetry() {
    const auto ticks_now = m_tick.total_ticks();
    if (!m_simulation_tps.sample(ticks_now)) return;
    if (std::getenv("OPTICRAFT_TICK_TELEMETRY")) {
        std::cout << "\n[TICK] tps=" << m_simulation_tps.value() << " target=" << 20.0f * m_tick.speed()
                  << " total=" << ticks_now << " dropped=" << m_tick.dropped_ticks()
                  << " debt=" << m_tick.backlog_ticks() << " pending=" << m_tick.events().pending()
                  << " event_peak=" << m_tick.events().stats().high_water
                  << " event_delivered=" << m_tick.events().stats().delivered
                  << " event_budget_hits=" << m_tick.events().stats().budget_hits
              << " event_continuation_slices=" << m_tick.events().stats().continuation_slices << std::endl;
        for (const auto& t : m_tick.take_timings())
            std::cout << "[TICK_SYSTEM] " << t.name << " calls=" << t.calls
                      << " mean_ms=" << t.total_ms / t.calls << " max_ms=" << t.max_ms << '\n';
    }
}

void Game::sync_gameplay_camera() {
    // Do not move the frontend into a half-published simulation step.
    const auto frame=m_render_frame.acquire();
    if (frame && frame->game)
        m_camera_ptr->set_position(Game_Frame_View::vector3(frame->game->logical_eye));
}

void Game::tick_beacons(){
    if(!m_player_ptr->is_alive()||m_spectator){m_beacon_views.clear();return;}
    std::vector<Chunk_Manager::Beacon_Pulse> pulses;
    const auto position=m_player_ptr->get_position();
    m_chunk_manager_ptr->nearby_expedition_beacons(position,pulses);
    m_beacon_views.clear();
    unsigned mask=0;
    struct Grant{int amplifier=-1;float seconds=0;};
    std::array<Grant,Beacon_Logic::choices.size()> grants{};
    float regeneration=0;
    unsigned visual_count=0;
    for(const auto& pulse:pulses){
        if(visual_count<8){
            ++visual_count;
            int band=std::numeric_limits<int>::min();bool resident=false;
            Beacon_Beam::append(m_beacon_views,pulse.position,Config::world_max_y+1,[&](int y){
                const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(pulse.position.x,y,pulse.position.z);
                if(c.y!=band){band=c.y;resident=m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z);}
                // No generator/IO fallback on the simulation thread. Unresident
                // cells cannot introduce a new colour until their owner arrives.
                return resident?m_chunk_manager_ptr->get_block_world(pulse.position.x,y,pulse.position.z):Block_Types::Air;
            });
        }
        if(pulse.focus>=Beacon_Logic::choices.size()||!Beacon_Logic::in_range(position,pulse.position,pulse.tier))continue;
        mask|=Beacon_Logic::effect_mask(pulse.focus);
        const int level=pulse.upgrade?1:0;const float seconds=Beacon_Logic::effect_seconds(pulse.tier);
        auto& current=grants[pulse.focus];
        if(level>current.amplifier||(level==current.amplifier&&seconds>current.seconds))current={level,seconds};
        if(pulse.regeneration){mask|=Beacon_Logic::regen_mask;regeneration=std::max(regeneration,seconds);}
    }
    // Beam discovery still updates once per second; only the 80-tick
    // authoritative power pulse extends the timed status slots.
    if((m_tick.current_tick()%Beacon_Logic::pulse_ticks)==0u){
        auto& effects=m_player_ptr->effects();
        for(unsigned i=0;i<grants.size();++i)if(grants[i].amplifier>=0)
            effects.apply(Beacon_Logic::choices[i],grants[i].seconds,grants[i].amplifier);
        if(regeneration>0)effects.apply(Status_Effect::Regeneration,regeneration,0);
    }
    if(mask!=m_beacon_effect_mask&&std::getenv("OPTICRAFT_CMDFILE"))
        LOG_INFO("[Beacon] Nearby effect mask "+std::to_string(mask));
    m_beacon_effect_mask=mask;
    if(std::getenv("OPTICRAFT_CMDFILE")&&m_tick.current_tick()%80u==0u&&!m_beacon_views.empty()){
        std::string info="[Beacon] Beam spans";
        for(const auto& span:m_beacon_views)info+=" "+std::to_string(span.bottom.y)+":"+std::to_string(span.height)+":"+std::to_string(span.pigment);
        LOG_INFO(info);
    }
}
void Game::reset_audio_world() {
    m_beacon_views.clear();
    m_beacon_effect_mask = 0;
    m_ambience.reset(m_audio);
    m_player_actions.reset_sounds();
    m_echo_step = 0.f;
}

void Game::tick_audio(float dt) {
    if (!m_audio.available() || m_audio.volume() <= 0.f) return;
    const auto& player = *m_player_ptr;
    const World_Ambience::Frame frame{
        .position = player.get_position(),
        .eye = tick_player_eye(),
        .wet = player.is_in_liquid(),
        .grounded = player.is_on_ground(),
        .flying = player.is_flying(),
        .riding = player.is_riding(),
        .crouching = player.is_crouching(),
        .quiet_footsteps = player.wears_moon_mantle(),
        .on_boat = bool(m_row_boats.ridden()),
        .on_slime = m_mobs.riding_slime(),
        .overworld = m_world_session.settings().dimension == "overworld",
        .underwater = player.is_head_underwater(),
        .rain = m_weather.get_weather() == Weather::Rain,
        .selected_slot = m_inventory_ptr->get_selected_index(),
        .sky_brightness = m_day_night_cycle.get_sky_brightness(),
    };
    m_ambience.tick(dt, m_audio, frame, *m_chunk_manager_ptr, m_mobs);
}

void Game::tick_copper_logic(float dt) {
    OC_ZONE("Tick::copper_logic");
    // Wake before pistons/hoppers can inspect physical items. A failed wake
    // cannot be treated as absence of a body in the loaded chunk.
    if(m_dropped_items_ptr&&!m_dropped_items_ptr->refresh_residency(*m_chunk_manager_ptr))return;
    auto logic_world = make_chunk_world(*m_chunk_manager_ptr);
    const auto* copper_chunks=m_chunk_manager_ptr.get();
    logic_world.wire_world_scope=copper_chunks;
    logic_world.resident_type=[copper_chunks](int x,int y,int z){
        return copper_chunks->get_loaded_block_world(x,y,z);
    };
    logic_world.resident_meta=[copper_chunks](int x,int y,int z){
        return copper_chunks->get_block_meta_world(x,y,z);
    };
    logic_world.wire_resident_version=[copper_chunks]{return copper_chunks->copper_resident_version();};
    logic_world.wire_chunk_version=[copper_chunks](glm::ivec3 c){return copper_chunks->copper_chunk_version(c);};
    logic_world.play_resonator=[this](glm::ivec3 p,unsigned note){play_copper_resonator(p,note);};
    logic_world.pressure_signals=[this](std::span<const Pressure_Plate::Probe> probes,
                                        std::span<uint8_t> signals){
        using Body = Pressure_Contact_Sampler::Body;
        m_pressure_contacts.sample(probes, signals, [this](const auto& contact, bool accepts_items){
            const auto living = [&](glm::vec3 feet, float radius){contact(feet,radius,Body::Living);};
            if(!m_spectator&&m_player_ptr&&m_player_ptr->is_alive())
                living(m_player_ptr->get_position(),Config::player_width*.5f);
            m_mobs.visit_pressure_bodies(living);
            if(m_world_session.settings().dimension=="overworld")m_villages.visit_pressure_bodies(living);
            for(const auto& stand:m_armor_stands.stands())living(stand.base(),Armor_Stands::half_width);
            if(!accepts_items)return;
            if(m_dropped_items_ptr)for(const auto& item:m_dropped_items_ptr->get_items())
                if(!item.collecting&&!item.shattered)
                    contact(item.position,Config::dropped_item_size*.5f,Body::Other);
            for(const auto& cart:m_rail_carts.carts())contact(cart.position(),.48f,Body::Other);
            for(const auto& boat:m_row_boats.boats())contact(boat.position,Row_Boats::radius,Body::Other);
        });
    };
    using Detector_Cart=std::pair<std::array<int,3>,const Block_Entity*>;
    std::vector<Detector_Cart> detector_carts;
    m_rail_carts.visit_detectors(
        [&](glm::ivec3 p){return inspect_block_at(p.x,p.y,p.z);},
        [&](glm::ivec3 p,const auto& cart){
            detector_carts.emplace_back(std::array{p.x,p.y,p.z},cart.cargo.get());
        });
    std::ranges::sort(detector_carts,{},&Detector_Cart::first);
    logic_world.detector_cart_signal=[&](glm::ivec3 p)->std::optional<int>{
        const auto sample=std::ranges::equal_range(detector_carts,std::array{p.x,p.y,p.z},{},&Detector_Cart::first);
        if(sample.empty())return {};
        int power=0;
        for(const auto& e:sample)if(e.second)power=std::max(power,Copper_Meter::fullness(*e.second));
        return power;
    };

    if(!m_item_frames.frames().empty())
        logic_world.item_frame_signal=[this](glm::ivec3 support,glm::ivec3 outward){
            return m_item_frames.comparator_signal(support,outward);
        };
    { // One copper simulation step per fixed game tick.
        auto& chunks=*m_chunk_manager_ptr;
        logic_world.write_batch=[&](const std::vector<Logic_Manager::Block_Edit>& edits){
            std::vector<std::pair<glm::ivec3,Block_Types>> writes;
            std::vector<uint8_t> metadata;
            try {
                writes.reserve(edits.size());metadata.reserve(edits.size());
                for(const auto& e:edits){writes.emplace_back(e.pos,e.type);metadata.push_back(e.meta);}
            } catch (const std::bad_alloc&) { return false; }
            return chunks.set_piston_blocks_world(writes,metadata);
        };
        logic_world.prepare_piston_drops=[&](const std::vector<Logic_Manager::Block_Edit>& edits,
                                            std::function<void()>& commit){
            if(!m_dropped_items_ptr)return true;
            try {
                std::vector<std::pair<glm::ivec3,Block_Types>> blocks;
                blocks.reserve(edits.size());
                for(const auto& e:edits)blocks.emplace_back(e.pos,Logic_Manager::item_of(e.type));
                return m_dropped_items_ptr->prepare_piston_drops(blocks,commit);
            }catch(const std::bad_alloc&){return false;}
        };
        // Stage all impacted bodies before writing blocks, then commit.
        logic_world.piston_entities=[&](const std::vector<Logic_Manager::Block_Edit>& edits,
                const std::vector<Piston_Entities::Moving_Cell>& moving,glm::ivec3 motion,bool rail_rider_staged,
                std::function<void()>& commit){
            using namespace Piston_Entities;
            auto tx=std::make_shared<Transaction>(moving,motion,[&](glm::ivec3 p){
                if(!logic_world.loaded(p.x,p.y,p.z))return true;
                const auto it=std::find_if(edits.begin(),edits.end(),[&](const auto& e){return e.pos==p;});
                const auto t=it==edits.end()?logic_world.type(p.x,p.y,p.z):it->type;
                return t==Block_Types::Piston_Head||get_block_props(t).is_solid;
            });
            std::optional<Box> rider;
            std::function<void(Push)> move_rider;
            if(!rail_rider_staged&&!m_spectator&&m_player_ptr&&m_player_ptr->is_alive()){
                auto* player=m_player_ptr.get();
                const auto box=feet_box(player->get_position(),Config::player_width*.5f,player->get_height());
                if(m_mobs.is_riding()){
                    rider=box;move_rider=[player](Push p){player->set_position(player->get_position()+p.delta);};
                }else tx->consider(box,[player](Push p){player->set_position(player->get_position()+p.delta);if(p.slime)player->apply_impulse(p.delta,20.f);});
            }
            if(tx->valid())m_mobs.stage_piston_entities(*tx,rider,move_rider);
            if(tx->valid()&&m_world_session.settings().dimension=="overworld")m_villages.stage_piston_entities(*tx);
            if(tx->valid())m_armor_stands.stage_piston_entities(*tx);
            if(tx->valid()&&m_dropped_items_ptr)m_dropped_items_ptr->stage_piston_entities(*tx);
            if(!tx->valid())return false;
            commit=[tx]{tx->commit();};return true;
        };
        logic_world.piston_rail_carts=[this](const std::vector<Logic_Manager::Block_Edit>& edits,
                std::span<const glm::ivec3> rails,glm::ivec3 motion,bool& rider_staged,std::function<void()>& commit){
            try{
                const auto read=[&](glm::ivec3 q)->std::optional<Block_Types>{
                    const auto e=std::find_if(edits.begin(),edits.end(),[&](const auto& b){return b.pos==q;});
                    return e==edits.end()?inspect_block_at(q.x,q.y,q.z):std::optional(e->type);
                };
                std::vector<Rail_Carts::Rail_Move> staged;
                const auto seat_clear=[&](glm::vec3 seat){
                    using namespace Piston_Entities;
                    if(m_spectator||!m_player_ptr||!m_player_ptr->is_alive())return false;
                    return clear_box(feet_box(seat,Config::player_width*.5f,m_player_ptr->get_height()),
                        [&](glm::ivec3 q){
                            const auto t=read(q);
                            return !t||*t==Block_Types::Piston_Head||get_block_props(*t).is_solid;
                        });
                };
                const auto resident_clear=[&](uint64_t id,glm::vec3 seat,unsigned heading){
                    const auto* passenger=m_villages.boat_resident(id);
                    if(!m_row_boats.available()||!passenger||!passenger->aboard())return false;
                    const float scale=m_villages.boat_resident_scale(id);
                    return scale>0.f&&Row_Boats::resident_clear(seat,Rail_Carts::resident_heading(heading),scale,[&](glm::ivec3 q)->std::optional<Row_Boats::Cell>{
                        const auto t=read(q);if(!t)return {};
                        const auto& props=get_block_props(*t);
                        return Row_Boats::Cell{*t,0,props.is_solid||*t==Block_Types::Piston_Head,props.shape==Block_Shape::None};
                    });
                };
                const auto animal_clear=[&](uint64_t id,glm::vec3 seat,unsigned heading){
                    if(!m_row_boats.animal_token_allocated(id)||!m_mobs.boat_animals_ready())return false;
                    const auto shape=m_mobs.boat_animal(id);if(!shape||!shape->cart_pose_ready)return false;
                    if(shape->humanoid)seat-=glm::vec3(Rail_Carts::directions[heading&3u])*.16f;
                    return Row_Boats::body_clear(seat,{-shape->radius,0,-shape->radius},{shape->radius,shape->height,shape->radius},
                        [&](glm::ivec3 q)->std::optional<Row_Boats::Cell>{
                            const auto t=read(q);if(!t)return {};const auto& props=get_block_props(*t);
                            return Row_Boats::Cell{*t,0,props.is_solid||*t==Block_Types::Piston_Head,props.shape==Block_Shape::None};
                        });
                };
                if(!m_rail_carts.prepare_rail_move(rails,motion,read,staged,seat_clear,resident_clear,animal_clear))return false;
                std::optional<glm::vec3> rider_seat;
                for(const auto& move:staged)if(move.ridden)rider_seat=move.seat();
                if(!staged.empty())commit=[this,moved=std::move(staged),rider_seat]{
                    m_rail_carts.commit_rail_move(moved);
                    refresh_rail_cart_residents(false);
                    if(rider_seat)m_player_ptr->set_position(*rider_seat);
                };
                rider_staged=rider_seat.has_value();
                return true;
            }catch(const std::bad_alloc&){return false;}
        };
        std::optional<Dropped_Item_Manager::Hopper_Index> hopper_index;
        logic_world.update_hoppers=[&](const std::function<bool(glm::ivec3)>& powered,
                                              const std::function<void(glm::ivec3)>& chest_changed){
            const auto read=[&](glm::ivec3 p){return inspect_block_at(p.x,p.y,p.z);};
            const auto collect_loose=[&](glm::ivec3 p,Block_Entity& entity){
                if(!m_dropped_items_ptr)return false;
                if(!hopper_index)hopper_index=m_dropped_items_ptr->hopper_index();
                return m_dropped_items_ptr->collect_hopper(p,entity,*hopper_index,m_chunk_manager_ptr.get());
            };
            // Index once for this tick; stationary hoppers keep their ordinary
            // ordering, powered lock and cooldown when pulling from a cart.
            using Mobile_Cargo=std::map<std::array<int,3>,Block_Entity*>;
            std::optional<Mobile_Cargo> mobile_cargo;
            const auto cargo_at=[&](glm::ivec3 q)->Block_Entity*{
                if(!mobile_cargo){
                    Mobile_Cargo entries;
                    m_rail_carts.visit_cargo(read,[&](glm::ivec3 p,Rail_Carts::Cart& c){
                        entries.try_emplace({p.x,p.y,p.z},c.cargo.get());
                    });
                    mobile_cargo.emplace(std::move(entries));
                }
                const auto it=mobile_cargo->find({q.x,q.y,q.z});
                return it==mobile_cargo->end()?nullptr:it->second;
            };
            chunks.update_hoppers(powered,[&](glm::ivec3 p,Block_Entity& entity){
                if(auto* cargo=cargo_at(p+glm::ivec3(0,1,0));cargo&&Hopper::pull(*cargo,entity)){
                    m_rail_carts.cargo_changed();return true;
                }
                return collect_loose(p,entity);
            },{
                [&](glm::ivec3 p,Block_Entity& src){
                    if(!m_crops_ptr)return false;
                    const auto level=Farming_Rules::composter_level(chunks.get_block_meta_world(p.x,p.y,p.z));
                    return Compost_Transfer::feed_from_hopper(src,level,[&](Block_Types item){
                        return m_crops_ptr->use_composter(p,item,chunks)==Crop_Manager::Compost_Result::Fed;
                    });
                },
                [&](glm::ivec3 p,Block_Entity& dst){
                    if(!m_crops_ptr)return false;
                    const auto level=Farming_Rules::composter_level(chunks.get_block_meta_world(p.x,p.y,p.z));
                    return Compost_Transfer::collect_into_hopper(dst,level,[&]{
                        return m_crops_ptr->use_composter(p,Block_Types::Air,chunks)==Crop_Manager::Compost_Result::Collected;
                    });
                }
            },chest_changed,[&](glm::ivec3 target,Block_Entity& source){
                auto* cargo=cargo_at(target);
                if(!cargo||!Hopper::push(source,*cargo,false,Smelting_Registry::get_instance()))return false;
                m_rail_carts.cargo_changed();
                return true;
            });
            m_rail_carts.collect(read,[&](glm::ivec3 p,Rail_Carts::Cart& cart){
                auto& dst=*cart.cargo;
                try{
                    const auto above=p+glm::ivec3(0,1,0);
                    const auto block=read(above);
                    const auto type=block?block_entity_type_for(*block):Block_Entity_Type::None;
                    if(Hopper::storage(type)||type==Block_Entity_Type::Furnace||type==Block_Entity_Type::Infusion_Station){
                        if(auto* src=chunks.get_block_entity(above.x,above.y,above.z);src&&src->type==type){
                            auto* first=src;
                            Block_Entity* second=nullptr;
                            if(shared_chest_entity(type)&&src->has_pair()){
                                const auto other=above+glm::ivec3(src->paired_dx,0,src->paired_dz);
                                if(read(other)==block){
                                    auto* pair=chunks.get_block_entity(other.x,other.y,other.z);
                                    if(pair&&pair!=src&&pair->type==type&&pair->paired_dx==-src->paired_dx&&
                                       pair->paired_dz==-src->paired_dz){
                                        second=pair;
                                        if(Hopper::paired_partner_first(logic_world.meta(above.x,above.y,above.z),
                                                                       logic_world.meta(other.x,other.y,other.z),
                                                                       src->paired_dx,src->paired_dz))
                                            std::swap(first,second);
                                    }
                                }
                            }
                            if(Hopper::pull(*first,dst)||(second&&Hopper::pull(*second,dst))){
                                // A successful pull must remain successful even if
                                // allocating a comparator notification fails.
                                try{
                                    if(chest_changed){
                                        chest_changed(above);
                                        if(second)chest_changed(above+glm::ivec3(src->paired_dx,0,src->paired_dz));
                                    }
                                }catch(const std::bad_alloc&){}
                                return true;
                            }
                        }
                    }
                    if(!m_dropped_items_ptr)return false;
                    if(!hopper_index)hopper_index=m_dropped_items_ptr->hopper_index();
                    return m_dropped_items_ptr->collect_cart_hopper(cart.position(),dst,*hopper_index,m_chunk_manager_ptr.get());
                }catch(const std::bad_alloc&){return false;}
            });
        };
        attach_daylight(logic_world,chunks,m_world_generator->get_dimension(),
                        m_day_night_cycle.get_normalized_time(),m_weather.get_weather()==Weather::Rain);
        std::optional<std::vector<Copper_Logic_Key>> arrow_buttons;
        logic_world.button_has_arrow=[&](glm::ivec3 p){
            if(!arrow_buttons){
                arrow_buttons.emplace();
                if(m_dropped_items_ptr)for(const auto& item:m_dropped_items_ptr->get_items()){
                    if(!item.button_anchor||item.shattered||item.collecting)continue;
                    const auto& a=*item.button_anchor;
                    const auto q=a.pos;
                    if(logic_world.loaded(q.x,q.y,q.z)&&logic_world.type(q.x,q.y,q.z)==a.type&&
                       (logic_world.meta(q.x,q.y,q.z)&7u)==a.mount)
                        arrow_buttons->push_back({q.x,q.y,q.z});
                }
                std::sort(arrow_buttons->begin(),arrow_buttons->end());
            }
            return std::binary_search(arrow_buttons->begin(),arrow_buttons->end(),
                                      Copper_Logic_Key{p.x,p.y,p.z});
        };
        logic_world.fire_actuator=[&](glm::ivec3 p,Block_Types t,uint8_t meta)->Logic_Manager::Actuator_Result{
            auto* e=chunks.get_block_entity(p.x,p.y,p.z);
            if(!e||e->type!=block_entity_type_for(t))return false;
            const auto click=[&](float volume) noexcept {
                try { m_audio.play(Audio::Sound::Click,glm::vec3(p)+glm::vec3(.5f),volume,1); }
                catch(...) { } // audio is not part of the committed item transaction
            };
            if(t==Block_Types::Copper_Assembler){
                const auto d=Copper_Automation::direction(meta),q=p+d;
                if(q.y<Config::world_min_y||q.y>Config::world_max_y)return true;
                if(!logic_world.loaded(q.x,q.y,q.z))return false;
                const auto target=chunks.get_block_world(q.x,q.y,q.z);
                Logic_Manager::Actuator_Result receipt{false};
                const bool result=Copper_Assembler::fire(*e,[&](const auto& grid){
                    return Recipe_Registry::get_instance().match(grid);
                },[&](std::span<const Item_Stack> output){
                    auto* dest=chunks.get_block_entity(q.x,q.y,q.z);
                    std::optional<Block_Entity> staged,staged_pair;
                    Block_Entity* pair=nullptr;
                    if(dest&&dest!=e&&dest->type==block_entity_type_for(target)&&Hopper::storage(dest->type)){
                        staged=*dest;
                        if(shared_chest_entity(dest->type)&&dest->has_pair()){
                            const auto other=q+glm::ivec3(dest->paired_dx,0,dest->paired_dz);
                            if(!logic_world.loaded(other.x,other.y,other.z))return false;
                            pair=chunks.get_block_entity(other.x,other.y,other.z);
                            if(pair&&pair!=dest&&pair->type==dest->type&&pair->paired_dx==-dest->paired_dx&&
                               pair->paired_dz==-dest->paired_dz&&logic_world.type(other.x,other.y,other.z)==target)
                                staged_pair=*pair;
                        }
                    }
                    std::array<Item_Stack,2> remaining{};
                    size_t count=0;
                    bool container_inserted=false;
                    const bool partner_first=[&]{
                        if(!staged_pair)return false;
                        const auto q_other=q+glm::ivec3(dest->paired_dx,0,dest->paired_dz);
                        return Hopper::paired_partner_first(logic_world.meta(q.x,q.y,q.z),
                                                           logic_world.meta(q_other.x,q_other.y,q_other.z),
                                                           dest->paired_dx,dest->paired_dz);
                    }();
                    for(auto item:output){
                        const auto old_count=item.count;
                        if(partner_first)Hopper::insert_stack(item,*staged_pair);
                        if(staged&&!item.is_empty()){
                            if(staged->type==Block_Entity_Type::Copper_Assembler)
                                while(Hopper::insert_assembler(item,*staged)){}
                            else Hopper::insert_stack(item,*staged);
                        }
                        if(!item.is_empty()&&staged_pair&&!partner_first)Hopper::insert_stack(item,*staged_pair);
                        if(staged&&(item.is_empty()||item.count<old_count))container_inserted=true;
                        if(!item.is_empty())remaining[count++]=std::move(item);
                    }
                    std::function<void()> publish_drops;
                    if(count){
                        if(!m_dropped_items_ptr)return false;
                        const glm::vec3 dir(d);
                        const auto from=glm::vec3(p)+glm::vec3(.5f)+dir*.72f-glm::vec3(0,.125f,0);
                        if(!m_dropped_items_ptr->prepare_stack_batch({remaining.data(),count},from,
                             dir*2.f+glm::vec3(0,.2f,0),.5f,publish_drops))return false;
                    }
                    if(publish_drops)publish_drops();
                    // Публикуем слотами: размер вектора не меняется. Открытая панель
                    // продолжает читать те же записи. Этот этап не выделяет память.
                    const auto apply=[](Block_Entity& to,Block_Entity& from){
                        for(size_t j=0;j<to.slots.size();++j)to.slots[j]=std::move(from.slots[j]);
                    };
                    if(staged)apply(*dest,*staged);
                    if(staged_pair)apply(*pair,*staged_pair);
                    if(container_inserted){
                        receipt.container=q;
                        if(staged_pair)receipt.paired_container=q+glm::ivec3(dest->paired_dx,0,dest->paired_dz);
                    }
                    return true;
                });
                receipt.finished=result;
                if(result)click(.6f);
                return receipt;
            }
            std::array<size_t,9> choices{};size_t count=0;
            for(size_t i=0;i<e->slots.size()&&i<choices.size();++i)if(!e->slots[i].is_empty())choices[count++]=i;
            if(!count){click(.4f);return true;}
            static thread_local std::mt19937 rng(std::random_device{}());
            const auto selected=choices[std::uniform_int_distribution<size_t>(0,count-1)(rng)];
            auto& stack=e->slots[selected];
            const auto d=Copper_Automation::direction(meta),target=p+d;
            if(target.y<Config::world_min_y||target.y>Config::world_max_y)return true;
            if(!logic_world.loaded(target.x,target.y,target.z))return false;
            const auto target_type=chunks.get_block_world(target.x,target.y,target.z);
            // Creative boss eggs retain the existing item ejection route:
            // an automatic pulse must not bypass their dedicated encounters.
            const auto boss_egg=[&]{
                using B=Block_Types;
                return stack.type==B::Stone_Colossus_Spawn_Egg||stack.type==B::Shadow_Stalker_Spawn_Egg||
                       stack.type==B::Knight_Spawn_Egg||stack.type==B::Moon_Princess_Spawn_Egg||stack.type==B::Sun_Princess_Spawn_Egg;
            };
            if(t==Block_Types::Copper_Dispenser&&stack.type==Fauna_Egg_Items::villager){
                if(m_world_session.settings().dimension!="overworld"){click(.4f);return true;}
                const auto feet=glm::vec3(target)+glm::vec3(.5f,0,.5f)+glm::vec3(float(d.x)*.35f,0,float(d.z)*.35f);
                if(!m_villages.spawn_egg_resident(feet,chunks)){click(.4f);return true;}
                if(--stack.count<=0)stack={};
                click(.6f);
                if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Villager egg] Dispenser spawn");}catch(...){}
                return true;
            }
            if(t==Block_Types::Copper_Dispenser&&Mobs_Update::is_spawn_egg(stack.type)&&!boss_egg()){
                const glm::ivec3 head=target+glm::ivec3(0,1,0);
                if(head.y>Config::world_max_y){click(.4f);return true;}
                if(!logic_world.loaded(head.x,head.y,head.z))return false;
                if(get_block_props(target_type).is_solid||get_block_props(chunks.get_block_world(head.x,head.y,head.z)).is_solid){
                    click(.4f);
                    if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Dispenser egg] Blocked "+std::to_string(p.x)+" "+std::to_string(p.y)+" "+std::to_string(p.z));}catch(...){}
                    return true;
                }
                // Move horizontally clear of the nozzle, preserving exact
                // floor height and each species' ordinary spawn admission.
                const auto feet=glm::vec3(target)+glm::vec3(.5f,0,.5f)+glm::vec3(float(d.x)*.35f,0,float(d.z)*.35f);
                const auto type=stack.type;
                try {
                    if(!m_mobs.spawn_from_egg(type,feet,chunks)){click(.4f);return true;}
                }catch(const std::bad_alloc&){return false;}
                if(--stack.count<=0)stack={};
                click(.6f);
                if(std::getenv("OPTICRAFT_CMDFILE"))try{
                    LOG_INFO("[Dispenser egg] Spawn "+std::to_string(unsigned(type))+" "+
                        std::to_string(p.x)+" "+std::to_string(p.y)+" "+std::to_string(p.z));
                }catch(...){}
                return true;
            }
            if(t==Block_Types::Copper_Dispenser)if(const auto tone=Festival_Light::tone_for(stack.type)){
                namespace F=Festival_Light;
                // Festival lights rise vertically from the actual outlet. The
                // same fixed event owner handles manual and automatic lights.
                const glm::vec3 origin=glm::vec3(target)+glm::vec3(.5f,.15f,.5f);
                const auto tick=m_tick.current_tick();
                const auto outcome=m_festival_lights.launch(*tone,origin,tick,[&](glm::vec3 start){
                    return F::clear_column(start,Config::world_min_y,Config::world_max_y,[&](int x,int y,int z){
                        return logic_world.loaded(x,y,z)&&chunks.get_loaded_block_world(x,y,z)==Block_Types::Air;
                    });
                },[&]() noexcept{
                    if(stack.is_empty())return false;
                    if(--stack.count<=0)stack={};
                    return true;
                },true);
                if(outcome==F::Result::Busy||outcome==F::Result::Aborted)return false;
                click(outcome==F::Result::Launched?.6f:.4f);
                if(std::getenv("OPTICRAFT_CMDFILE"))try{
                    if(outcome==F::Result::Launched)
                        LOG_INFO(std::string("[Festival] Dispenser launch ")+F::tone_name(*tone)+" "+
                            std::to_string(p.x)+" "+std::to_string(p.y)+" "+std::to_string(p.z)+" tick="+std::to_string(tick));
                    else LOG_INFO("[Festival] Dispenser blocked "+std::to_string(p.x)+" "+std::to_string(p.y)+" "+std::to_string(p.z));
                }catch(...){}
                return true;
            }
            if(t==Block_Types::Copper_Dispenser&&stack.type==Block_Types::Carved_Pumpkin){
                const auto result=try_assemble_guardian(target,p);
                if(result==Guardian_Assembly_Result::Retry)return false;
                if(result==Guardian_Assembly_Result::Assembled){
                    if(--stack.count<=0)stack={};
                    click(.6f);
                    try{m_logic.notify_block_vibration(logic_world,target,Block_Types::Carved_Pumpkin,true);}
                    catch(...){} // A completed assembly must not replay.
                    Logic_Manager::Actuator_Result receipt{true};
                    receipt.container=p;
                    return receipt;
                }
                // If no guardian can be built, try equipping the pumpkin.
            }
            if(t==Block_Types::Copper_Dispenser&&stack.type==Block_Types::Dynamite){
                if(target_type!=Block_Types::Air)return true;
                try{
                    if(!m_tnt.place_and_arm(target,m_tick.current_tick(),Tnt_Queue::dispensed_delay,[&]{
                        return chunks.set_plant_block_world(target,Block_Types::Dynamite,0);
                    }))return false;
                    if(--stack.count<=0)stack={};
                    click(.6f);
                    return true;
                }catch(const std::bad_alloc&){return false;}
            }
            if(t==Block_Types::Copper_Dispenser&&Portal_Ignition::is_ignition_item(stack.type)){
                try{
                    const int durability=effective_max_durability(stack);
                    if(durability<=0||stack.damage>=durability)return true;
                    bool ignited=false;
                    if(target_type==Block_Types::Dynamite){
                        ignited=m_tnt.arm(target,m_tick.current_tick(),Tnt_Queue::dispensed_delay);
                    }else if(target_type==Block_Types::Air){
                        const auto read=[this](glm::ivec3 q){return inspect_block_at(q.x,q.y,q.z);};
                        if(const auto f=Portal_Ignition::at_opening(target,read)){
                            if(!activate_nether_frame(f->start,f->along_z))return false;
                            ignited=true;
                        }else ignited=m_fire.ignite(target,chunks);
                    }
                    if(ignited){
                        if(++stack.damage>=durability){
                            if(--stack.count<=0)stack={};else stack.damage=0;
                        }
                        click(.6f);
                    }
                    return true; // Неподходящая цель не выбрасывает и не изнашивает инструмент.
                }catch(const std::bad_alloc&){return false;}
            }
            if(t==Block_Types::Copper_Dispenser&&stack.type==Block_Types::Shears){
                if(!m_dropped_items_ptr)return false;
                const auto result=m_mobs.shear_at_dispenser(target,stack,*m_dropped_items_ptr,&chunks);
                if(result==Mobs_Update::Shear_Result::Applied){click(.6f);return true;}
                if(result==Mobs_Update::Shear_Result::Retry)return false;
                if(m_world_session.settings().dimension=="overworld"){
                    using R=Village_System::Dispenser_Mask_Result;
                    const auto mask=m_villages.shear_snow_guardian_at_dispenser(target,stack,*m_dropped_items_ptr);
                    if(mask==R::Applied){
                        click(.6f);
                        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Snow Guardian] Dispenser mask removed");
                    }
                    return mask!=R::Retry;
                }
                return true;
            }
            if(t==Block_Types::Copper_Dispenser&&stack.type==Block_Types::Bone_Meal){
                using Flower_Action=Double_Flower::Fertilizer_Action;
                const auto flower=Double_Flower::fertilizer_plan(target,target_type,[&](glm::ivec3 q)->std::optional<Block_Types>{
                    if(!logic_world.loaded(q.x,q.y,q.z))return {};
                    return chunks.get_block_world(q.x,q.y,q.z);
                });
                if(flower.action!=Flower_Action::Not_Applicable){
                    if(std::getenv("OPTICRAFT_CMDFILE"))try{
                        LOG_INFO("[Flower fertilizer plan] "+std::to_string(p.x)+" "+std::to_string(p.y)+" "+std::to_string(p.z)+" action="+std::to_string(unsigned(flower.action)));
                    }catch(...){}
                    if(flower.action==Flower_Action::Retry)return false;
                    if(flower.action==Flower_Action::Blocked){click(.4f);return true;}
                    try{
                        if(flower.action==Flower_Action::Grow){
                            std::vector<glm::ivec3> changed;
                            if(!chunks.set_structure_blocks_world({{flower.base,flower.lower},
                                {flower.base+glm::ivec3(0,1,0),Double_Flower::other(flower.lower)}},changed))return false;
                        }else{
                            if(!m_dropped_items_ptr)return false;
                            std::function<void()> publish;
                            if(!m_dropped_items_ptr->prepare_mob_drop(glm::vec3(target)+glm::vec3(.5f),{flower.lower,1},publish))return false;
                            publish();
                        }
                    }catch(const std::bad_alloc&){return false;}
                    if(--stack.count<=0)stack={};
                    click(.6f);
                    if(std::getenv("OPTICRAFT_CMDFILE"))try{
                        LOG_INFO("[Flower fertilizer] "+std::to_string(p.x)+" "+std::to_string(p.y)+" "+std::to_string(p.z));
                    }catch(...){}
                    return true;
                }
                if(Mushroom_Growth::small(target_type)){
                    if(Mushroom_Growth::grow(chunks,target,[&](glm::ivec3 q){return m_player_ptr->intersects_block_aabb(q.x,q.y,q.z);})){
                        if(--stack.count<=0)stack={};click(.6f);
                    }
                    return true;
                }
                if (target_type==Block_Types::Grass) {
                    const auto outcome=Grass_Bonemeal::dispense(chunks,target,stack);
                    if (outcome==Grass_Bonemeal::Result::Retry) return false;
                    if (outcome==Grass_Bonemeal::Result::Grew) click(.6f);
                    return true;
                }
                const bool sapling=Sapling_Manager::is_sapling(target_type);
                const bool applied=sapling
                    ? m_saplings_ptr&&m_saplings_ptr->fertilize(target,chunks)
                    : m_crops_ptr&&Crop_Manager::is_crop_block(target_type)&&m_crops_ptr->fertilize(target,chunks);
                if(applied){
                    if(--stack.count<=0)stack={};
                    try{if(!sapling)invalidate_block_mesh(target.x,target.y,target.z,chunks,*m_renderer_ptr);}
                    catch(...) {} // Удобрение уже применено: визуальная работа не повторяет импульс.
                    click(.6f);
                }
                return true; // Неподходящая или спелая цель: порция остаётся внутри.
            }
            if(t==Block_Types::Copper_Dispenser&&
               (stack.type==Block_Types::Sheep_Spawn_Egg||stack.type==Block_Types::Cow_Spawn_Egg||
                stack.type==Block_Types::Pig_Spawn_Egg||stack.type==Block_Types::Chicken_Spawn_Egg||
                stack.type==Block_Types::Zombie_Spawn_Egg||stack.type==Block_Types::Skeleton_Spawn_Egg)){
                auto feet=target;
                if(d.y==0&&get_block_props(target_type).is_solid)++feet.y;
                const auto head=feet+glm::ivec3(0,1,0);
                if(feet.y<Config::world_min_y||head.y>Config::world_max_y)return true;
                if(!logic_world.loaded(feet.x,feet.y,feet.z)||!logic_world.loaded(head.x,head.y,head.z))return false;
                if(get_block_props(logic_world.type(feet.x,feet.y,feet.z)).is_solid||
                   (head!=p&&get_block_props(logic_world.type(head.x,head.y,head.z)).is_solid))return true;
                try{
                    const auto spawn=glm::vec3(feet)+glm::vec3(.5f,0.f,.5f);
                    if(!m_mobs.spawn_from_egg(stack.type,spawn,chunks))return false;
                    if(--stack.count<=0)stack={};
                    click(.6f);
                    return true;
                }catch(const std::bad_alloc&){return false;}
            }
            if(t==Block_Types::Copper_Dispenser&&stack.type==Block_Types::Row_Boat){
                try{
                    const auto launched=m_row_boats.launch(p,d,[this](glm::ivec3 q){return boat_cell(q);});
                    if(launched==Row_Boats::Launch::Waiting)return false;
                    if(launched==Row_Boats::Launch::Spawned){
                        if(--stack.count<=0)stack={};
                        click(.6f);
                        return true;
                    }
                    if(launched==Row_Boats::Launch::Blocked)return true;
                    // Без воды обычный выпуск предмета, как у пустого причала.
                }catch(const std::bad_alloc&){return false;}
            }
            if(t==Block_Types::Copper_Dispenser&&
               (stack.type==Block_Types::Rail_Cart||stack.type==Rail_Carts::freight_item||
                stack.type==Rail_Carts::engine_item||stack.type==Rail_Carts::hopper_item||stack.type==Rail_Carts::blast_item)){
                const auto read=[&](glm::ivec3 q){return inspect_block_at(q.x,q.y,q.z);};
                const bool hopper=stack.type==Rail_Carts::hopper_item;
                const auto track=Rail_Carts::dispenser_track(target,read,hopper,stack.type==Rail_Carts::freight_item);
                if(track.waiting)return false;
                if(track.cell){
                    try{
                        if(m_rail_carts.spawn(*track.cell,Rail_Carts::heading_for(glm::vec3(d)),
                            stack.type==Rail_Carts::freight_item,stack.type==Rail_Carts::engine_item,hopper,stack.type==Rail_Carts::blast_item)){
                            if(--stack.count<=0)stack={};
                            click(.6f);
                        }
                    }catch(const std::bad_alloc&){return false;}
                    return true; // Занятый путь не расходует вторую вагонетку.
                }
            }
            if(t==Block_Types::Copper_Dispenser&&stack.type==Block_Types::Armor_Display){
                const auto read=[this](glm::ivec3 q){return inspect_block_at(q.x,q.y,q.z);};
                const auto body=[this](glm::ivec3 q){
                    return m_player_ptr&&!m_spectator&&m_player_ptr->is_alive()&&
                           m_player_ptr->intersects_block_aabb(q.x,q.y,q.z);
                };
                const auto room=m_armor_stands.check_placement(target,read,body);
                if(room==Armor_Stands::Placement::Waiting)return false;
                if(room==Armor_Stands::Placement::Ready)try{
                    if(m_armor_stands.place(target,Armor_Stands::outlet_facing(meta))){
                        if(--stack.count<=0)stack={};
                        click(.6f);
                    }
                }catch(const std::bad_alloc&){return false;}
                return true; // Не помещаем стойку внутрь блока или другой стойки.
            }
            if(t==Block_Types::Copper_Dispenser){
                try{
                    if(m_player_ptr&&m_inventory_ptr&&!m_spectator&&m_player_ptr->is_alive()&&
                       Headwear_Rules::wearable_slot(stack.type)!=Armor_Slot::None&&
                       m_player_ptr->intersects_block_aabb(target.x,target.y,target.z)&&
                       m_inventory_ptr->equip_armor_from(stack)){sync_thorn_crown();click(.6f);return true;}
                    if(m_armor_stands.equip_in_cell(target,stack)){click(.6f);return true;}
                    if(m_mobs.equip_mount_gear_in_cell(target,stack)){
                        click(.6f);
                        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Mount gear] Dispenser equipped");
                        return true;
                    }
                    if(get_block_props(stack.type).armor_slot!=Armor_Slot::None&&
                       m_mobs.equip_hostile_armor_in_cell(target,stack)){click(.6f);return true;}
                }catch(const std::bad_alloc&){return false;}
            }
            if(t==Block_Types::Copper_Dispenser&&stack.type==Block_Types::Carved_Pumpkin){
                click(.4f);
                return true; // No suitable guardian or wearer: keep it in the slot.
            }
            const auto prepare_ejection=[&](const Item_Stack& output,std::function<void()>& publish){
                if(!m_dropped_items_ptr)return false;
                const glm::vec3 dir(d);
                const auto origin=glm::vec3(p)+glm::vec3(.5f)+dir*.72f-glm::vec3(0,.125f,0);
                return m_dropped_items_ptr->prepare_stack_batch({&output,1},origin,
                    dir*2.f+glm::vec3(0,.2f,0),.5f,publish);
            };
            if(t==Block_Types::Copper_Dispenser&&
               (stack.type==Block_Types::Empty_Flask||stack.type==Block_Types::Water_Flask)){
                const auto target_meta=logic_world.meta(target.x,target.y,target.z);
                const auto plan=Dispenser_Flask::plan(stack.type,target_type,target_meta,get_block_props(target_type).shape);
                if(plan){
                    const bool committed=Dispenser_Flask::commit(*e,selected,*plan,prepare_ejection,[&](Block_Types changed) noexcept {
                        try{return chunks.set_plant_block_world(target,changed);}
                        catch(...){return false;}
                    });
                    if(!committed)return false;
                    click(.6f);
                    // The fluid event originates at the dispenser, not the target.
                    // Pickup and place share the break/place vibration classes.
                    try{m_logic.notify_block_vibration(logic_world,p,Block_Types::Water,plan->replacement!=Block_Types::Air);}
                    catch(...){} // Never replay a completed exchange for optional signal work.
                    Logic_Manager::Actuator_Result receipt{true};
                    receipt.container=p;
                    return receipt;
                }
            }
            if(t==Block_Types::Copper_Dispenser&&
               (stack.type==Block_Types::Iron_Bucket||Liquid_Bucket::liquid(Liquid_Bucket::contents(stack.type)))){
                const auto meta=logic_world.meta(target.x,target.y,target.z);
                const auto plan=Liquid_Bucket::dispenser(stack.type,target_type,meta,m_world_session.settings().dimension=="nether",get_block_props(target_type).shape);
                if(plan){
                    const bool committed=Dispenser_Exchange::exchange(*e,selected,plan->result,prepare_ejection,[&]() noexcept {
                        if(plan->steam||(plan->cell==target_type&&Liquid_Bucket::source(target_type,meta)))return true;
                        try{return chunks.set_plant_block_world(target,plan->cell,plan->meta);}
                        catch(...){return false;}
                    });
                    if(committed)click(.6f);
                    return committed;
                }
            }
            if(t==Block_Types::Copper_Dropper&&target_type==Block_Types::Composter){
                if(d.y==-1&&m_crops_ptr){
                    const auto level=Farming_Rules::composter_level(chunks.get_block_meta_world(target.x,target.y,target.z));
                    const bool moved=Compost_Transfer::feed_one(stack,level,[&](Block_Types item){
                        return m_crops_ptr->use_composter(target,item,chunks)==Crop_Manager::Compost_Result::Fed;
                    });
                    if(moved)click(.6f);
                }
                return true; // Боковой вход или отказ компостера не выбрасывает предмет.
            }
            if(t==Block_Types::Copper_Dropper&&block_entity_type_for(target_type)!=Block_Entity_Type::None){
                auto* dest=chunks.get_block_entity(target.x,target.y,target.z);
                if(!dest||dest->type!=block_entity_type_for(target_type))return false;
                bool moved=false;
                std::optional<glm::ivec3> paired_chest;
                if(dest->type==Block_Entity_Type::Copper_Assembler){
                    moved=Hopper::insert_assembler(stack,*dest);
                }else if(Hopper::storage(dest->type)){
                    Block_Entity* first=dest;
                    Block_Entity* second=nullptr;
                    bool partner_unloaded=false;
                    if(shared_chest_entity(dest->type)&&dest->has_pair()){
                        const auto q=target+glm::ivec3(dest->paired_dx,0,dest->paired_dz);
                        partner_unloaded=!logic_world.loaded(q.x,q.y,q.z);
                        if(!partner_unloaded){
                            auto* pair=chunks.get_block_entity(q.x,q.y,q.z);
                            if(pair&&pair!=dest&&pair->type==dest->type&&logic_world.type(q.x,q.y,q.z)==target_type&&
                               pair->paired_dx==-dest->paired_dx&&pair->paired_dz==-dest->paired_dz){
                                paired_chest=q;
                                second=pair;
                                if(Hopper::paired_partner_first(logic_world.meta(target.x,target.y,target.z),
                                                                logic_world.meta(q.x,q.y,q.z),dest->paired_dx,dest->paired_dz))
                                    std::swap(first,second);
                            }
                        }
                    }
                    moved=Hopper::insert_one(stack,*first,0,first->slots.size());
                    if(!moved&&second)moved=Hopper::insert_one(stack,*second,0,second->slots.size());
                    if(!moved&&partner_unloaded)return false;
                }else if(dest->type==Block_Entity_Type::Record_Player){
                    moved=Record_Player::insert_from_inventory(stack,*dest);
                }else if(dest->type==Block_Entity_Type::Infusion_Station){
                    using F=Hopper::Infusion_Face;
                    moved=Hopper::insert_infusion(stack,*dest,d.y<0?F::Top:(d.y>0?F::Bottom:F::Side));
                }else if(dest->type==Block_Entity_Type::Furnace&&d.y<=0){
                    const auto& recipes=Smelting_Registry::get_instance();
                    moved=Hopper::insert_furnace(stack,*dest,d.y<0,
                        [&](Block_Types t){return recipes.get_fuel_time(t)>0.f;});
                }
                if(!moved)return true; // Полный контейнер не расходует предмет.
                click(.6f);
                Logic_Manager::Actuator_Result result{true};
                result.container=target;
                if(shared_chest_entity(dest->type))result.paired_container=paired_chest;
                return result;
            }
            if(t==Block_Types::Copper_Dropper){
                const auto read=[this](glm::ivec3 q){return inspect_block_at(q.x,q.y,q.z);};
                if(auto* cargo=m_rail_carts.cargo_at(target,read)){
                    try{
                        if(Hopper::insert_one(stack,*cargo,0,cargo->slots.size())){
                            m_rail_carts.cargo_changed();
                            click(.6f);
                        }
                        return true; // Полная вагонетка: ничего не расходуется и не выпадает.
                    }catch(const std::bad_alloc&){return false;}
                }
            }
            // Сплошной блок не отменяет действие. Свободный предмет
            // вытесняется физикой, а снаряд проверяет попадание обычным
            // путём. Только выбрасыватель пробует вставку в контейнер.
            if(!m_dropped_items_ptr)return false;
            try{
                auto one=stack;one.count=1;
                // Питьевое зелье остаётся целой бутылочкой. Только
                // бросковые варианты идут через физику попаданий.
                const bool projectile=t==Block_Types::Copper_Dispenser&&
                    (Arrow_Ammo::arrow(one.type)||one.type==Block_Types::Snowball||one.type==Block_Types::Egg||one.type==Experience_Flask::item||one.type==Fire_Charge::item||one.type==Water_Splash::item||
                     (!is_drinkable(one.type)&&is_potion(one.type)));
                if(projectile){
                    const glm::vec3 direction(d);
                    const auto origin=glm::vec3(p)+glm::vec3(.5f)+direction*.72f-glm::vec3(0,.125f,0);
                    const bool arrow=Arrow_Ammo::arrow(one.type);
                    if(!m_dropped_items_ptr->spawn_thrown(one,origin,direction*(arrow?24.f:16.f),false,arrow?4.f:1.f,true))return false;
                }else{
                    std::function<void()> publish;
                    if(!prepare_ejection(one,publish)||!publish)return false;
                    publish();
                }
                if(--stack.count<=0)stack={};
                click(.6f);
                return true;
            }catch(const std::bad_alloc&){return false;}
        };
        m_logic.step(logic_world);
    }
    { // Spread the 25^3 discovery scan instead of stalling a single game tick.
        OC_ZONE("Tick::copper_logic discovery slice");
        if(m_logic_scan_timer==0)m_logic_scan_center=glm::ivec3(glm::floor(m_player_ptr->get_position()));
        if(m_logic_scan_timer<13){
            const int y=-12+static_cast<int>(m_logic_scan_timer)*2;
            logic_world.observe_cauldron=[this](glm::ivec3 p){m_rain_cauldron_index.track(p,true);};
            m_logic.discover_slice(logic_world,m_logic_scan_center,12,y,std::min(y+1,12));
        }
        m_logic_scan_timer=(m_logic_scan_timer+1)%20;
    }
    for (const glm::ivec3& pos : m_logic.take_changed()) {
        const auto audio_delta=glm::vec3(pos)-tick_player_eye();
        if(m_audio.available()&&m_audio.volume()>0.f&&glm::dot(audio_delta,audio_delta)<48.f*48.f){
            glm::ivec3 local;if(auto* c=audio_chunk(*m_chunk_manager_ptr,pos,local)){
                auto type=c->get_block(local.x,local.y,local.z);
                if(type==Block_Types::Piston||type==Block_Types::Sticky_Piston)m_audio.play(Audio::Sound::Piston,glm::vec3(pos)+glm::vec3(.5f),.75f,2);
            }
        }
        invalidate_block_mesh(pos.x, pos.y, pos.z, *m_chunk_manager_ptr, *m_renderer_ptr);
        m_falling_blocks.notify(pos); // pistons can remove the support of sand/gravel
    }
    // Динамит, на который пришёл сигнал медной логики, взрывается.
    m_tick.events().emit_batch(m_logic.take_triggered(),
        [](const glm::ivec3& pos){return Copper_Triggered{pos};});
}

void Game::publish_entity_frame() {
    std::vector<Minimap::Marker> markers;
    if (m_minimap.enabled && m_minimap.radar && !m_minimap.fair_play && minimap_item_allowed())
        markers = std::move(m_minimap_entities);
    auto bars = m_mobs.boss_bars(m_player_ptr->get_position());
    auto items = m_dropped_items_ptr->capture_visual(*m_chunk_manager_ptr);
    std::vector<OptiCraft::Vulkan::EntityDraw> draws;
    std::vector<Mob::GL_Draw> gl_draws;
    std::vector<Mob_Effect_Source> effects;
    const Shader unused_shader;
    const glm::vec3 eye=tick_player_eye();
    glm::vec3 front=tick_look_front();
    if(glm::dot(front,front)<1.e-8f) front=glm::vec3(0,0,-1);
    const glm::vec3 up=std::abs(front.y)>.99f?glm::vec3(0,0,1):glm::vec3(0,1,0);
    const glm::mat4 view=glm::lookAt(eye,eye+front,up);
    const glm::mat4 identity(1.f);
    const auto packed_light=[this](float x,float y,float z) {
        const auto sample=glm::ivec3(glm::floor(glm::vec3(x,y+.65f,z)));
        return m_chunk_manager_ptr->get_packed_light_world(sample.x,sample.y,sample.z);
    };
    const auto capture_entities=[&] {
        m_mobs.render(unused_shader,view,identity,1.f,nullptr,&effects);
        if(m_world_session.settings().dimension=="overworld")
            m_villages.render(unused_shader,view,identity,1.f,nullptr,&effects);
    };
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_simulation_step_view.vulkan) {
        const Mob::EntitySink capture=[&](OptiCraft::Vulkan::EntityDraw&& d) {
            d.pose.options[3]=1.f+float(packed_light(d.pose.model[12],d.pose.model[13],d.pose.model[14]));
            draws.push_back(std::move(d));
        };
        const Mob::ScopedEntitySink active(capture);
        capture_entities();
    } else
#endif
    {
        const Mob::GL_Entity_Sink capture=[&](Mob::GL_Draw&& d) {
            d.world_light=int(packed_light(d.transform[3].x,d.transform[3].y,d.transform[3].z));
            gl_draws.push_back(std::move(d));
        };
        const Mob::Scoped_GL_Entity_Sink active(capture);
        capture_entities();
    }
    for(const auto& cloud:m_potion_clouds)if(cloud.active()){
        const auto distance=cloud.center-eye;
        if(glm::dot(distance,distance)>96.f*96.f)continue;
        // Color proxy for the particle batch only; never attach a fake timed
        // effect to a target or write it to world state.
        const auto tint=cloud.effect.effect==Status_Effect::Instant_Health?Status_Effect::Regeneration:
                        cloud.effect.effect==Status_Effect::Instant_Damage?Status_Effect::Slowness:cloud.effect.effect;
        Status_Effects trail;trail.apply(tint,.5f,cloud.effect.amplifier);
        effects.push_back({std::move(trail),cloud.center,.38f,cloud.radius(),true});
    }
    if(m_block_interaction_ptr)m_block_interaction_ptr->coffer_vents().visual([&](glm::vec3 origin,float radius){
        const auto d=origin-eye;
        if(glm::dot(d,d)>48.f*48.f)return;
        Status_Effects gas;gas.apply(Status_Effect::Poison,1.f,0);
        effects.push_back({std::move(gas),origin,.72f,radius,true});
    });
    // All copper logic and chunk-shape queries execute on the simulation
    // owner. The render path receives only cells, shapes and power levels.
    const glm::ivec3 copper_center(glm::floor(tick_player_eye()));
    const auto candidates=m_logic.nearby_powered_wires(
        copper_center,Copper_Wire_Visual::radius,Copper_Wire_Visual::budget);
    std::vector<Copper_Wire_Frame::Wire> copper_wires;
    if(!candidates.empty()) {
        const auto world=make_chunk_world(*m_chunk_manager_ptr);
        const auto read=[&](glm::ivec3 cell) {
            return world.loaded(cell.x,cell.y,cell.z)
                ? world.type(cell.x,cell.y,cell.z) : Block_Types::Air;
        };
        const auto meta=[&](glm::ivec3 cell)->uint8_t {
            return world.loaded(cell.x,cell.y,cell.z)
                ? world.meta(cell.x,cell.y,cell.z) : 0;
        };
        copper_wires=Copper_Wire_Frame::capture(candidates,read,meta,
            [](Block_Types type){ return Logic_Manager::is_wire(type); },
            [](uint8_t mount, glm::ivec3 cell, const auto& read, const auto& meta) {
                return wire_shape_meta(mount,cell,read,meta);
            });
    }
    const bool underwater=is_camera_underwater(tick_player_eye());
    auto mob_name_label=m_mobs.target_name_label();
    if(mob_name_label){
        // The named mob must be aimed at and the label itself must not show through a wall.
        const auto to_label=mob_name_label->anchor-eye;
        const float len=glm::length(to_label);
        const auto view_block=Raycast::cast(eye,front,Config::player_attack_reach,*m_chunk_manager_ptr);
        if(len<.01f || Raycast::cast(eye,to_label/len,len,*m_chunk_manager_ptr).hit ||
           (view_block.hit && view_block.distance<=mob_name_label->aim_distance))mob_name_label.reset();
    }
    // HUD, skeletons, world overlays and water state belong to one tick.
    m_entity_frame.publish(m_tick.total_ticks(),std::move(markers),
        std::move(bars),std::move(items),std::move(draws),std::move(effects),
        std::move(copper_wires),underwater,std::move(gl_draws),m_world_session.generation(),Tick::SECONDS,
        std::chrono::steady_clock::now(),std::move(mob_name_label));
}
