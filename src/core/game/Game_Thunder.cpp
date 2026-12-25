#include "core/game/Game.h"
#include "mobs/Storm_Raid_Rules.h"
#include "entities/effects/Environment_Damage.h"
#include "physics/Liquid_Physics.h"
#include "utils/logging/Logger.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace {
// Physical strike eligibility needs an exact exposed column, not a raw
// lighting value which can lag on the GL or Vulkan propagation queues.
bool lightning_exposed(Chunk_Manager& world,glm::vec3 at){
    const auto q=glm::ivec3(glm::floor(at));
    return Environment_Damage::resident_block(world,q.x,q.y,q.z).has_value()&&
           !Liquid_Physics::point_in_water(world,at)&&world.precipitation_open_column(q);
}
bool outside(Chunk_Manager& world,glm::vec3 eye){
    const auto q=glm::ivec3(glm::floor(eye));
    return Environment_Damage::resident_block(world,q.x,q.y,q.z).has_value()&&
           !Liquid_Physics::point_in_water(world,eye)&&
           (world.get_packed_light_world(q.x,q.y,q.z)>>4)==15&&world.precipitation_open_column(q);
}
std::optional<glm::vec3> find_impact(Chunk_Manager& world,glm::vec3 player,uint32_t key){
    if(!std::isfinite(player.x)||!std::isfinite(player.y)||!std::isfinite(player.z)||
       std::abs(player.x)>8.e6f||std::abs(player.z)>8.e6f||
       player.y<Config::world_min_y+8||player.y>Config::world_max_y-24)return {};
    const auto at=glm::ivec3(glm::floor(player));
    const int lo=std::max(Config::world_min_y,at.y-7),hi=std::min(Config::world_max_y,at.y+16);
    for(unsigned attempt=0;attempt<18;++attempt){
        key=Thunderstorm::mix(key+0x9e3779b9u+attempt);
        const int dx=int(key%59u)-29,dz=int((key>>11)%59u)-29;
        const int r2=dx*dx+dz*dz;
        if(r2<9*9||r2>29*29)continue;
        const int x=at.x+dx,z=at.z+dz;
        bool solid=false;
        const auto y=world.rain_visual_floor(x,z,lo,hi,&solid);
        if(!y||!solid)continue;
        const auto head=Environment_Damage::resident_block(world,x,*y,z);
        const auto floor=Environment_Damage::resident_block(world,x,*y-1,z);
        if(!head||!floor||*head!=Block_Types::Air||!get_block_props(*floor).is_solid||
           (world.get_packed_light_world(x,*y,z)>>4)!=15)continue;
        return glm::vec3(x+.5f,float(*y)+.02f,z+.5f);
    }
    return {};
}
}

void Game::tick_thunder(float dt){
    const bool was=m_weather.thundering();
    const auto offered=m_weather.update(dt,game_rule(World_Game_Rules::Rule::Weather));
    const bool thunder=m_weather.thundering();
    const bool overworld=m_world_session.settings().dimension=="overworld"&&m_chunk_manager_ptr&&
        m_world_generator&&m_world_generator->get_dimension().has_sky_light;
    const bool trace=std::getenv("OPTICRAFT_CMDFILE")!=nullptr;
    if(overworld&&trace&&was!=thunder){
        LOG_INFO(std::string("[Thunder] ")+(thunder?"Started natural":"Ended")+" world_tick="+std::to_string(m_tick.total_ticks()));
    }
    if(!overworld||!thunder){m_lightning.reset();return;}
    auto& world=*m_chunk_manager_ptr;
    const auto eye=tick_player_eye();
    if(m_lightning){
        auto& strike=*m_lightning;
        ++strike.age;
        const glm::ivec3 here=glm::floor(eye);
        if(here!=strike.listener_cell||strike.age==2){
            strike.listener_cell=here;
            strike.sky_visible=outside(world,eye);
        }
        if(strike.age==strike.audio_at){
            const bool exposed=strike.sky_visible;
            const auto played=m_audio.played();
            m_audio.play(Audio::Sound::Thunder,strike.impact,exposed?.70f:.32f,3);
            if(trace)LOG_INFO("[Thunder] Audio "+std::string(m_audio.played()>played?"played":"not played")+
                " id="+std::to_string(strike.request.sequence)+" sheltered="+(exposed?"0":"1"));
        }
        if(strike.age>std::max(Thunderstorm::bolt_ticks,strike.audio_at))m_lightning.reset();
    }
    if(!offered)return;
    using namespace Lightning_Attraction;
    auto at=find_impact(world,m_player_ptr->get_position(),offered->shape_seed);
    const auto reference=at.value_or(m_player_ptr->get_position());
    auto conductor=m_mobs.lightning_conductor(m_player_ptr->get_position(),reference,world);
    if(const auto golem=m_villages.lightning_conductor(m_player_ptr->get_position(),reference,world))consider(conductor,*golem);
    if(m_game_mode==Game_Mode::Survival&&!m_spectator&&m_player_ptr->is_alive()&&lightning_exposed(world,eye)){
        std::array<Item_Stack,Inventory::k_armor_count> armor{};
        for(size_t i=0;i<armor.size();++i)armor[i]=m_inventory_ptr->get_armor_slot(i);
        if(const auto pieces=iron_count(armor))consider(conductor,{Kind::Player,0,eye,distance2(reference,eye),pieces});
    }
    if(conductor)at=conductor->impact;
    if(at){
        // Rod diversion remains the ordinary surface-strike path. Conductive
        // targets are intentional direct strikes, not splash around a rod.
        if(!conductor){
            const auto rod=m_logic.redirect_lightning(make_chunk_world(world),glm::ivec3(glm::floor(*at)),
                [&](glm::ivec3 above){return world.precipitation_open_column(above,true);});
            if(rod)*at=glm::vec3(*rod)+glm::vec3(.5f,1.f,.5f);
        }
        const auto delay=unsigned(std::clamp(int(glm::distance(*at,eye)*.23f),2,8));
        const bool exposed=outside(world,eye);
        m_lightning=Thunderstorm::Strike{*at,*offered,0u,delay,exposed,glm::ivec3(glm::floor(eye))};
        // Authoritative strike impact occurs exactly once, when the visual
        // request becomes a real position. Thunder audio/flash never reapply it.
        constexpr float strike_radius=3.f;
        constexpr int strike_damage=Lightning_Attraction::base_damage;
        const int before=m_player_ptr->get_health();
        unsigned hit=0;
        if(conductor){
            const int raw=damage_for(conductor->iron_pieces);
            if(conductor->kind==Kind::Player)m_player_ptr->take_damage(raw);
            else if(conductor->kind==Kind::Golem)hit=m_villages.hit_lightning_conductor(*conductor);
            else if(m_dropped_items_ptr)hit=m_mobs.hit_lightning_conductor(*conductor,*m_dropped_items_ptr,game_rule(World_Game_Rules::Rule::Mob_Loot),&world);
            if(trace)LOG_INFO(std::string("[Thunder] Conductor ")+
                (conductor->kind==Kind::Knight?"knight":conductor->kind==Kind::Player?"player":conductor->kind==Kind::Horse?"horse":conductor->kind==Kind::Golem?"golem":"hostile")+
                " pieces="+std::to_string(conductor->iron_pieces)+" raw="+std::to_string(raw));
        }else{
            if(m_game_mode==Game_Mode::Survival&&!m_spectator&&m_player_ptr->is_alive()&&
               glm::length(m_player_ptr->get_position()+glm::vec3(0,.85f,0)-*at)<strike_radius&&
               lightning_exposed(world,m_player_ptr->get_position()+glm::vec3(0,.85f,0)))
                m_player_ptr->take_damage(strike_damage);
            if(m_dropped_items_ptr)hit=m_mobs.damage_in_radius(*at,strike_radius,float(strike_damage),*m_dropped_items_ptr,false,&world,game_rule(World_Game_Rules::Rule::Mob_Loot));
            const auto village=m_villages.lightning_strike(*at,strike_radius,strike_damage,world,
                [&](glm::vec3 p){return m_mobs.admit_lightning_witch(p,world);});
            if(trace&&(village.transformed||village.damaged))
                LOG_INFO("[Thunder] Village transformed="+std::to_string(village.transformed)+" damaged="+std::to_string(village.damaged));
        }
        // Find at most one exposed supported air cell near the accepted
        // lightning spot. A rod stays intact; the ordinary fire owner handles
        // flammability, persistence and rain extinguishing.
        bool lit=false;
        const auto cell=glm::ivec3(glm::floor(*at));
        constexpr std::array<glm::ivec3,5> around={{{0,0,0},{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}}};
        // A targeted Knight strike never spills onto nearby players, including
        // through incidental ground fire. Other direct strikes hit one owner.
        if(!conductor)for(const auto offset:around){
            if(lit)break;
            for(int dy:{0,-1}){
                const auto p=cell+offset+glm::ivec3(0,dy,0);
                const auto b=Environment_Damage::resident_block(world,p.x,p.y,p.z);
                if(b&&*b==Block_Types::Air&&world.precipitation_open_column(p)&&m_fire.ignite(p,world)){
                    lit=true;break;
                }
            }
        }
        if(trace)LOG_INFO("[Thunder] Impact fire="+std::to_string(lit)+" mobs="+std::to_string(hit)+
            " hp="+std::to_string(before)+"->"+std::to_string(m_player_ptr->get_health()));
        const unsigned animals=m_mobs.startle_at_thunder(*at,world);
        if(exposed&&Storm_Raid::picked(offered->shape_seed,offered->sequence,offered->directed))
            m_mobs.offer_storm_raid(glm::ivec3(glm::floor(*at)),offered->sequence,mob_view(),world);
        if(trace)LOG_INFO("[Thunder] Strike "+std::string(offered->directed?"directed":"natural")+
            " id="+std::to_string(offered->sequence)+" x="+std::to_string(at->x)+
            " y="+std::to_string(at->y)+" z="+std::to_string(at->z)+
            " exposed="+(exposed?"1":"0")+" startled="+std::to_string(animals));
    }else if(trace)LOG_INFO("[Thunder] Offered without loaded exposed surface");
}
