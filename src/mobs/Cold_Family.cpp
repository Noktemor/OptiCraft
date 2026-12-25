#include "physics/Soul_Sand_Surface.h"
#include "physics/Surface_Drag.h"
#include "mobs/Cold_Family.h"
#include "mobs/Mobs_Update.h"
#include "entities/effects/Environment_Damage.h"
#include "utils/logging/Logger.h"
#include "mobs/Mob_Voxel_Vision.h"
#include "world/blocks/Block_Shapes.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include <array>
#include <cstdlib>
#include <limits>

namespace Cold_Family {
namespace {
using B=Block_Types;
using Cold_Family_Save::Member;
using Cold_Family_Save::Record;
constexpr float epsilon=.011f;
float flat_sq(glm::vec3 a,glm::vec3 b){const float x=a.x-b.x,z=a.z-b.z;return x*x+z*z;}
bool close(glm::vec3 a,glm::vec3 b,float distance){return flat_sq(a,b)<=distance*distance;}
struct Cell {B type;uint8_t meta;};
std::optional<Cell> cell(const Chunk_Manager& chunks,int x,int y,int z){
    if(y<Config::world_min_y||y>Config::world_max_y)return {};
    const auto k=chunks.get_chunk_coords_for_world(x,y,z);
    const auto* c=chunks.get_chunk(k.x,k.y,k.z);
    if(!c)return {};
    const int lx=x-k.x*Config::chunk_size,ly=y-k.y*Config::chunk_height,lz=z-k.z*Config::chunk_size;
    return Cell{c->get_block(lx,ly,lz),c->get_meta(lx,ly,lz)};
}
bool dry(Cell c){
    const auto& props=get_block_props(c.type);
    return c.type!=B::Fire&&props.state!=Block_State::Liquid&&!Waterlogged::any_water(c.type,props.shape,c.meta);
}
std::optional<float> support(Cell c){
    if(!dry(c))return {};
    const auto& p=get_block_props(c.type);
    if(c.type==B::Soul_Sand)return Soul_Sand_Surface::height;
    if(Shallow_Contact::low_soil(c.type))return Shallow_Contact::soil_height;
    if(p.shape==Block_Shape::SnowLayer)return Snow_Layers::collision_height(c.meta);
    if(p.is_solid&&p.shape==Block_Shape::None)return 1.f;
    return {};
}
bool body(const Chunk_Manager& chunks,glm::vec3 feet,bool calf){
    if(!Cold_Family_Save::valid_position(feet))return false;
    const float r=calf?.48f:.77f,h=calf?.82f:1.37f;
    const auto lo=feet-glm::vec3(r,-epsilon,r),hi=feet+glm::vec3(r,h-epsilon,r);
    const glm::ivec3 low=glm::floor(lo),high=glm::floor(hi);
    for(int y=low.y;y<=high.y;++y)for(int z=low.z;z<=high.z;++z)for(int x=low.x;x<=high.x;++x){
        const auto c=cell(chunks,x,y,z);
        if(!c||!dry(*c))return false;
        const auto& p=get_block_props(c->type);
        if(!p.is_solid&&p.shape!=Block_Shape::SnowLayer)continue;
        if(Shallow_Contact::layered(c->type)){
            if(Shallow_Contact::overlaps(y,feet.y,feet.y+h,Shallow_Contact::height(c->type,c->meta)))return false;
            continue;
        }
        if(p.shape==Block_Shape::None)return false;
        Shape_Box boxes[16];
        const auto n=shape_boxes(p.shape,c->meta,boxes);
        if(!n&&p.is_solid)return false;
        const glm::vec3 offset(x,y,z);
        for(int i=0;i<n;++i)
            if(glm::all(glm::lessThan(lo,offset+boxes[i].hi))&&
               glm::all(glm::greaterThan(hi,offset+boxes[i].lo)))return false;
    }
    return true;
}
bool grounded(const Chunk_Manager& chunks,glm::vec3 p,bool calf){
    if(!body(chunks,p,calf))return false;
    const auto q=glm::ivec3(glm::floor(p-glm::vec3(0,epsilon,0)));
    const auto c=cell(chunks,q.x,q.y,q.z);
    if(!c)return false;
    const auto height=support(*c);
    return height&&std::abs(float(q.y)+*height-p.y)<.025f;
}
std::optional<glm::vec3> ground(const Chunk_Manager& chunks,glm::vec3 p,bool calf,float up,float down,bool snowy){
    const int x=int(std::floor(p.x)),z=int(std::floor(p.z));
    for(int y=int(std::floor(p.y+up));y>=int(std::floor(p.y-down))-1;--y){
        const auto c=cell(chunks,x,y,z);
        if(!c)continue;
        const auto h=support(*c);
        if(!h)continue;
        const float feet=float(y)+*h;
        if(feet>p.y+up+.002f||feet<p.y-down-.002f)continue;
        const auto type=get_block_props(c->type).shape;
        if(snowy&&c->type!=B::Ice&&c->type!=B::Snow_Block&&type!=Block_Shape::SnowLayer)continue;
        const glm::vec3 land(p.x,feet,p.z);
        if(grounded(chunks,land,calf))return land;
    }
    return {};
}
bool visible(const Chunk_Manager& chunks,glm::vec3 from,glm::vec3 to){
    // Identical crossed-cell LOS used by ordinary mob perception, with
    // explicit unknown/solid denial, including any solid transparent roof.
    return Mob_Vision::clear({from.x,from.y,from.z},{to.x,to.y,to.z},[&](int x,int y,int z){
        const auto c=cell(chunks,x,y,z);
        return !c||get_block_props(c->type).is_solid;
    });
}
glm::vec3 eye(Animal& a){return a.get_position()+glm::vec3(0,a.height()*.74f,0);}
void face(Animal& a,glm::vec3 target){
    const auto d=target-a.get_position();
    if(std::abs(d.x)+std::abs(d.z)>.03f)a.value.yaw=glm::degrees(std::atan2(d.x,d.z));
}
bool move(Animal& a,glm::vec3 target,float speed,float dt,const Chunk_Manager& chunks,glm::vec3 home,float tether){
    glm::vec3 d=target-a.get_position(); d.y=0.f;
    const float distance=glm::length(d);
    if(distance<.15f)return false;
    const float step=std::min({distance,speed*std::clamp(a.effects().speed_factor(),.25f,1.8f)*Surface_Drag::ground(chunks,a.get_position(),true)*dt,.16f});
    const glm::vec3 unit=d/distance;
    // Short resident-only body sweeps with a bounded side step. Never
    // teleport through a wall, force generation, or jump an unknown drop.
    for(const auto dir:{unit,glm::vec3(unit.z,0,-unit.x),glm::vec3(-unit.z,0,unit.x)}){
        const auto x=a.get_position()+dir*step;
        if(!close(x,home,tether))continue;
        if(const auto g=ground(chunks,x,a.calf,.54f,.56f,false)){
            const auto mid=(a.get_position()+*g)*.5f;
            if(!body(chunks,{mid.x,std::max(a.get_position().y,g->y),mid.z},a.calf))continue;
            face(a,*g);a.value.position=*g;return true;
        }
    }
    return false;
}
std::unique_ptr<Animal> make(bool calf,uint64_t id,Member member){
    auto a=std::make_unique<Animal>(calf,id,member);
    if(!a->load())return {};
    a->resident=true;
    return a;
}
bool cold(Biome_Id b){return b==Biome_Id::Ice_Fields||b==Biome_Id::Tundra;}
uint32_t mixed(uint32_t x){x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;return x^(x>>16);}
std::optional<glm::vec3> qualify(Chunk_Manager& chunks,const World_Generator& gen,glm::vec3 at,bool young){
    const auto x=int(std::floor(at.x)), z=int(std::floor(at.z));
    // The precise biome lookup is non-generating, and the actual floor must
    // be the generated contour near the loading player. Both are required.
    const auto region=chunks.get_chunk_coords_for_world(x,int(at.y),z);
    if(!chunks.get_chunk(region.x,region.y,region.z))return {};
    const auto marker=gen.try_biome_id(x,int(at.y),z);
    if(!marker||!cold(*marker))return {};
    const int expected=gen.get_height(x,z)+1;
    if(std::abs(float(expected)-at.y)>10.f)return {};
    const auto p=ground(chunks,{at.x,float(expected),at.z},young,.97f,1.05f,true);
    if(!p)return {};
    const auto floor=glm::ivec3(glm::floor(*p-glm::vec3(0,epsilon,0)));
    const auto source_floor=gen.get_block(floor.x,floor.y,floor.z);
    if(source_floor!=B::Ice&&source_floor!=B::Snow_Block&&get_block_props(source_floor).shape!=Block_Shape::SnowLayer)return {};
    const auto pt=glm::ivec3(glm::floor(*p+glm::vec3(0,1.48f,0)));
    if((chunks.get_packed_light_world(pt.x,pt.y,pt.z)>>4)<15u)return {};
    if(!chunks.precipitation_open_column(pt))return {};
    return p;
}
const char* clip(Mode m,bool moving,bool calf){
    return (!calf&&m==Mode::Warning)?"Attack":moving?"Walk":"Idle";
}
void trace(std::string message) {
    if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Snow Aurochs] "+message);}catch(...){}
}
std::string point(glm::vec3 p){
    return std::to_string(p.x)+","+std::to_string(p.y)+","+std::to_string(p.z);
}
}
bool Animal::load(){
    if(!visual.load(calf?"assets/mobs/snow_aurochs_calf.glb":"assets/mobs/snow_aurochs.glb"))return false;
    sync();if(visual.has_animation("Idle"))visual.play_animation("Idle");return true;
}
void Animal::sync()noexcept{
    visual.set_position(value.position);visual.set_yaw_degrees(value.yaw);
    visual.set_hurt_flash(std::min(1.f,recent_hit*5.f));
    visual.set_roll_degrees(is_dying()?(1.f-death_left/.45f)*70.f:0.f);
}
void Animal::heal_potion(int hp) noexcept{
    if(!is_dying()&&hp>0)value.hp=std::min(calf?calf_hp:adult_hp,value.hp+float(hp));
}
bool Animal::take_damage(float damage,glm::vec3,Death_Admission gate){
    if(is_dying()||!std::isfinite(damage)||damage<=0.f)return false;
    const float next=std::max(0.f,value.hp-damage*effects().damage_factor());
    if(next>=value.hp||(next==0.f&&!gate()))return false;
    value.hp=next;recent_hit=.22f;
    if(is_dying())death_left=.45f;
    return is_dying();
}
void Population::clear() noexcept {
    families.clear();next_id_=1;probe_=0;probe_time_=0.f;enabled_=false;had_snapshot_=false;
}
void Population::open(bool opt_in,const std::filesystem::path& path){
    clear();if(!opt_in)return;
    std::vector<Record> records;
    if(!Cold_Family_Save::load(path,records)){
        LOG_ERROR("Invalid cold family snapshot; snow aurochs disabled for this session (file preserved)");return;
    }
    families.reserve(records.size());
    for(const auto& r:records){
        const auto legal=[&](const auto& m,float hp){
            return !m||(m->hp<=hp&&close(m->position,r.anchor,home_limit+1.f));
        };
        if(!legal(r.adult,adult_hp)||!legal(r.calf,calf_hp)){
            clear();LOG_ERROR("Invalid snow aurochs member; family snapshot preserved");return;
        }
        if(r.id==std::numeric_limits<uint64_t>::max()){clear();return;}
        next_id_=std::max(next_id_,r.id+1);
        Family f;f.record=r;if(r.calf)f.calm_calf=r.calf->position;
        families.push_back(std::move(f));
    }
    enabled_=true;had_snapshot_=!records.empty();probe_time_=.8f;
}
bool Population::save(std::ostream& stream) const {
    std::vector<Record> records;records.reserve(families.size());
    for(const auto& f:families){
        auto r=f.record;
        const auto copy=[](const auto& live,auto& m){if(live){if(live->is_dying())m.reset();else m=live->value;}};
        copy(f.adult,r.adult);copy(f.calf,r.calf);
        if(r.adult||r.calf)records.push_back(r);
    }
    return Cold_Family_Save::write(stream,records);
}
unsigned Population::count_alive() const {
    unsigned n=0;visit([&](const Animal& a){if(!a.is_dying())++n;});return n;
}
Mode Population::mode(uint64_t id)const noexcept {
    for(const auto& f:families)if(f.record.id==id)return f.guard.mode;
    return Mode::Calm;
}
int Population::kill_all() noexcept {
    int n=0;
    for(auto& f:families) {
        n+=int(f.adult?!f.adult->is_dying():bool(f.record.adult));
        n+=int(f.calf?!f.calf->is_dying():bool(f.record.calf));
    }
    families.clear();probe_time_=40.f;return n;
}
void Population::tick(float dt,const Mob_Player_View& player,Chunk_Manager& chunks,Mob_Result& result,bool has_slots){
    if(!enabled_||!player.overworld||!std::isfinite(dt)||dt<=0.f)return;
    dt=std::min(dt,.1f);
    const auto* gen=chunks.world_generator();
    if(!gen||gen->get_dimension_id()!=Dimension_Id::Overworld)return;
    const auto p=player.position;
    if(!Cold_Family_Save::valid_position(p))return;
    const auto player_eye=p+glm::vec3(0,player.eye_height,0);
    unsigned nearby=0;
    for(auto& f:families){
        const auto anchor=f.record.anchor;
        const bool near=close(anchor,p,sleep_distance)&&std::abs(anchor.y-p.y)<=36.f;
        const bool awake=near&&close(anchor,p,wake_distance)&&std::abs(anchor.y-p.y)<=28.f;
        if(near&&close(anchor,p,60.f))++nearby;
        auto lease=[&](auto& a,auto& stored,bool calf){
            if(a){
                if(a->is_dying()){
                    stored.reset();a->death_left=std::max(0.f,a->death_left-dt);a->sync();
                    if(a->death_left<=0.f||!near)a.reset();
                    return;
                }
                // Hibernation snapshots the same slot, never re-admits
                // another family or a dead member. Invalid terrain is not air.
                stored=a->value;
                const auto at=glm::ivec3(glm::floor(a->get_position()));
                const bool loaded=cell(chunks,at.x,at.y,at.z).has_value();
                if(!near||!loaded){a.reset();return;}
                a->resident=true;
                a->recent_hit=std::max(0.f,a->recent_hit-dt);
                a->heal_potion(a->effects().update(dt));
                const int poison=a->effects().take_poison_ticks();
                if(poison>0&&a->get_health()>1.f)a->take_damage(std::min(float(poison),a->get_health()-1.f),{});
                const auto head=glm::ivec3(glm::floor(a->get_position()+glm::vec3(0,a->height()*.90f,0)));
                const auto wet=cell(chunks,head.x,head.y,head.z);
                if(wet){
                    const bool water=Waterlogged::any_water(wet->type,get_block_props(wet->type).shape,wet->meta);
                    const int pulses=a->breath.tick(dt,water&&!a->effects().has(Status_Effect::Water_Breathing),Config::breath_max_seconds);
                    if(pulses)a->take_drowning_damage(float(pulses)*Config::drown_damage);
                }
                if(!a->is_dying()){
                    const auto feet=a->get_position();
                    if(grounded(chunks,feet,calf)){a->fall_speed=0.f;}
                    else{
                        a->fall_speed=std::min(8.f,a->fall_speed+dt*12.f);
                        // Subdivide a falling tick. Missing cells or a
                        // freshly built obstruction stop the current step.
                        const float span=a->fall_speed*dt;
                        const auto max_step=.14f;
                        for(float remaining=span;remaining>1.e-4f;){
                            const auto at=a->get_position();
                            const auto step=std::min(remaining,max_step);
                            if(auto floor=ground(chunks,at,calf,.01f,step,false)){
                                a->value.position=*floor;
                                if(a->fall_speed>7.f)a->take_drowning_damage((a->fall_speed-7.f)*2.f);
                                a->fall_speed=0.f;break;
                            }
                            const auto lower=at-glm::vec3(0,step,0);
                            if(!body(chunks,lower,calf))break;
                            a->value.position=lower;remaining-=step;
                        }
                    }
                }
                a->sync();
            }else if(awake&&stored){
                const auto at=glm::ivec3(glm::floor(stored->position));
                if(!cell(chunks,at.x,at.y,at.z)||!cell(chunks,at.x,at.y+1,at.z))return;
                try {a=make(calf,f.record.id,*stored);}catch(const std::bad_alloc&){}
            }
        };
        lease(f.adult,f.record.adult,false);lease(f.calf,f.record.calf,true);
        auto* adult=f.adult.get();auto* calf=f.calf.get();
        const bool parents_ready=adult&&calf&&!adult->is_dying()&&!calf->is_dying()&&
            grounded(chunks,adult->get_position(),false)&&grounded(chunks,calf->get_position(),true);
        const bool may_defend=parents_ready&&player.alive&&player.survival&&player.visibility_factor>.30f;
        Observation q;
        if(may_defend&&close(calf->get_position(),p,release+.08f)&&close(anchor,p,home_limit)){
            q.eligible=true;q.family_link=true;
            q.calf_player=glm::distance(calf->get_position(),p);
            q.adult_calf=glm::distance(adult->get_position(),calf->get_position());
            q.adult_home=glm::distance(anchor,adult->get_position());
            q.player_home=glm::distance(anchor,p);
            q.adult_sees=visible(chunks,eye(*adult),player_eye);
            q.calf_sees=visible(chunks,eye(*calf),player_eye);
            q.can_hit=glm::distance(adult->get_position(),p)<1.95f&&
                std::abs(adult->get_position().y-p.y)<1.15f;
        }
        const auto decision=f.guard.step(q,dt);
        if(decision.warn) {
            result.cold_family_warning=true;
            result.sound(Audio::Sound::Cow,adult->get_position(),1.f,3);
            if(std::getenv("OPTICRAFT_CMDFILE"))trace("Warning id="+std::to_string(f.record.id)+" player="+point(p));
        }
        if(decision.settle&&std::getenv("OPTICRAFT_CMDFILE"))trace("Calm id="+std::to_string(f.record.id));
        if(decision.hit&&adult&&visible(chunks,eye(*adult),player_eye)){
            result.add_player_hit(guard_damage+std::clamp(player.difficulty,0,2)-1,adult->get_position());
            if(adult->visual.has_animation("Attack")){
                adult->visual.play_animation("Attack",false);
                adult->visual.seek_animation(0.f);
            }
            result.sound(Audio::Sound::Hoof,adult->get_position(),.78f,3);
            if(std::getenv("OPTICRAFT_CMDFILE"))trace("Guard hit id="+std::to_string(f.record.id));
        }
        bool adult_moves=false,calf_moves=false;
        if(adult&&!adult->is_dying()&&grounded(chunks,adult->get_position(),false)){
            if(decision.mode==Mode::Warning)face(*adult,p);
            else if(decision.mode==Mode::Guard){
                if(!q.can_hit)adult_moves=move(*adult,p,2.6f,dt,chunks,anchor,home_limit-.15f);
                else face(*adult,p);
            }else{
                if(f.roam_time>0.f)f.roam_time-=dt;
                else f.roam_time=14.f;
                const auto home=anchor+glm::vec3(std::cos(f.roam_time*.45f)*.8f,0,std::sin(f.roam_time*.45f)*.8f);
                const bool return_home=flat_sq(adult->get_position(),home)>.55f*.55f||
                    std::abs(adult->get_position().y-home.y)>.8f;
                if(return_home)adult_moves=move(*adult,home,.72f,dt,chunks,anchor,home_limit-.15f);
            }
        }
        if(calf&&!calf->is_dying()&&grounded(chunks,calf->get_position(),true)){
            glm::vec3 dest=f.calm_calf;
            float speed=.80f;
            if(decision.mode!=Mode::Calm){
                glm::vec3 away=calf->get_position()-p;away.y=0;
                if(glm::length(away)>.04f)dest=calf->get_position()+glm::normalize(away)*2.f;
                speed=1.05f; // less than an adult, so it never races away from its own family
            }
            if(!close(calf->get_position(),dest,.68f))calf_moves=move(*calf,dest,speed,dt,chunks,anchor,4.2f);
        }
        const auto pose=[&](auto* a,bool moving){
            if(!a||a->is_dying())return;
            const auto mode=decision.mode;
            const bool attacking=!a->calf&&mode==Mode::Guard&&a->visual.get_current_animation()=="Attack"&&!a->visual.is_animation_finished();
            if(!attacking)if(const auto name=clip(mode,moving,a->calf);a->visual.has_animation(name))
                a->visual.play_animation(name,mode!=Mode::Warning);
            a->visual.update(dt);a->sync();
        };
        pose(adult,adult_moves);pose(calf,calf_moves);
    }
    std::erase_if(families,[](const auto& f){return !f.adult&&!f.calf&&!f.record.adult&&!f.record.calf;});
    probe_time_-=dt;
    if(probe_time_>0.f)return;
    probe_time_=1.2f;
    if(!player.alive||!player.survival||nearby>=local_limit||!has_slots||
       families.size()>=Cold_Family_Save::max_records||next_id_==std::numeric_limits<uint64_t>::max())return;
    const auto grid=glm::ivec3(glm::floor(p));
    for(unsigned attempt=0;attempt<10;++attempt){
        const auto bits=mixed(gen->get_seed()^mixed(uint32_t(grid.x/8))^mixed(uint32_t(grid.z/8)*55u)^mixed(++probe_));
        const glm::vec3 at(float(grid.x+int(bits%55u)-27)+.5f,p.y,float(grid.z+int((bits>>8)%55u)-27)+.5f);
        if(!close(p,at,27.f)||close(p,at,9.f)||!Cold_Family_Save::valid_position(at))continue;
        bool occupied=false;
        for(const auto& f:families)if(close(f.record.anchor,at,spacing)){occupied=true;break;}
        if(occupied)continue;
        const auto grown=qualify(chunks,*gen,at,false);
        if(!grown)continue;
        static constexpr std::array<glm::vec3,8> offsets{{
            {3.f,0,0},{-3.f,0,0},{0,0,3.f},{0,0,-3.f},{2.f,0,2.f},{-2.f,0,2.f},{2.f,0,-2.f},{-2.f,0,-2.f}}};
        for(unsigned i=0;i<offsets.size();++i){
            const auto baby=qualify(chunks,*gen,*grown+offsets[(i+(bits>>16))%offsets.size()],true);
            if(!baby||std::abs(grown->y-baby->y)>.70f||close(p,*baby,8.f)||
               !visible(chunks,*grown+glm::vec3(0,1.f,0),*baby+glm::vec3(0,.6f,0)))continue;
            const auto delta=*baby-*grown;
            const float yaw=glm::degrees(std::atan2(delta.x,delta.z));
            Record r{next_id_,*grown,Member{*grown,yaw,adult_hp},Member{*baby,yaw+180.f,calf_hp}};
            try {
                Family f;f.record=r;f.calm_calf=*baby;
                f.adult=make(false,r.id,*r.adult);f.calf=make(true,r.id,*r.calf);
                if(!f.adult||!f.calf)return; // paired admission only
                families.push_back(std::move(f));++next_id_;had_snapshot_=true;
            }catch(const std::bad_alloc&){return;}
            probe_time_=4.f;
            if(std::getenv("OPTICRAFT_CMDFILE"))trace("Wild pair id="+std::to_string(r.id)+" adult="+point(*grown)+" calf="+point(*baby));
            return;
        }
    }
}
}
