#pragma once

#include "mobs/Cold_Family_Rules.h"
#include "mobs/Cold_Family_Save.h"
#include "mobs/Mob.h"
#include "mobs/Death_Admission.h"
#include "entities/effects/Status_Effects.h"
#include "physics/Liquid_Physics.h"

class Chunk_Manager;
struct Mob_Result;
struct Mob_Player_View;

namespace Cold_Family {
struct Animal {
    Cold_Family_Save::Member value;
    bool calf=false, resident=false;
    uint64_t family_id=0;
    Mob visual;
    Status_Effects status;
    Liquid_Physics::Breath breath;
    float recent_hit=0.f,fall_speed=0.f;
    float death_left=0.f;
    explicit Animal(bool young, uint64_t family,Cold_Family_Save::Member pos):value(pos),calf(young),family_id(family){}
    bool load();
    bool is_dying()const noexcept {return value.hp<=0.f;}
    float height()const noexcept {return calf?.82f:1.37f;}
    float radius()const noexcept {return calf?.48f:.77f;}
    float get_health()const noexcept {return value.hp;}
    const glm::vec3& get_position()const noexcept {return value.position;}
    Status_Effects& effects() noexcept {return status;}
    const Status_Effects& effects()const noexcept {return status;}
    void heal_potion(int hp) noexcept;
    bool take_damage(float damage,glm::vec3,Death_Admission gate={});
    bool take_drowning_damage(float damage,Death_Admission gate={}) {return take_damage(damage,{},gate);}
    void sync() noexcept;
};
struct Family {
    Cold_Family_Save::Record record;
    std::unique_ptr<Animal> adult, calf;
    Guard guard;
    glm::vec3 calm_calf{};
    float roam_time=0.f;
};
class Population {
public:
    void clear() noexcept;
    void open(bool opt_in,const std::filesystem::path& path);
    bool needs_snapshot()const noexcept{return enabled_&&(!families.empty()||had_snapshot_);}
    bool save(std::ostream&)const;
    bool enabled()const noexcept{return enabled_;}
    void tick(float dt,const Mob_Player_View&,Chunk_Manager&,Mob_Result&,bool has_slots);
    int kill_all() noexcept;
    // Both views deliberately skip nonresident alive members. The records are
    // the sole saved owner; loaded animation poses never carry persistence.
    template<class Visit>void visit(Visit&& fn){
        for(auto& f:families){
            if(f.adult&&f.adult->resident)fn(*f.adult);
            if(f.calf&&f.calf->resident)fn(*f.calf);
        }
    }
    template<class Visit>void visit(Visit&& fn)const{
        for(const auto& f:families){
            if(f.adult&&f.adult->resident)fn(static_cast<const Animal&>(*f.adult));
            if(f.calf&&f.calf->resident)fn(static_cast<const Animal&>(*f.calf));
        }
    }
    unsigned count_alive()const;
    Mode mode(uint64_t family)const noexcept;
private:
    std::vector<Family> families;
    uint64_t next_id_=1;
    unsigned probe_=0;
    float probe_time_=0.f;
    bool enabled_=false,had_snapshot_=false;
};
}
