#include "world/decoration/Armor_Stands.h"
#include "physics/Mob_Fall_World.h"
#include "world/logic/Piston_Entities.h"

void Armor_Stands::tick_gravity(float dt,const Chunk_Manager& world){
    if(!ready_||stands_.empty()||!(dt>0.f)||!std::isfinite(dt))return;
    dt=std::min(dt,.1f);
    for(size_t i=0;i<stands_.size();++i){
        auto& s=stands_[i];
        const auto initial=s.base();
        if(!Mob_Fall::clear_body(world,initial,half_width,height))continue;
        float speed=std::max(Config::mob_max_fall_speed,s.fall_speed+Config::mob_gravity*dt);
        float remaining=-speed*dt;
        auto feet=initial;
        const auto fits=[&](float y){
            auto candidate=feet;candidate.y=y;
            auto cell=s.cell;cell.y=int(std::floor(y));
            if(!valid(cell)||!Mob_Fall::clear_body(world,candidate,half_width,height))return false;
            for(size_t j=0;j<stands_.size();++j)if(j!=i){
                const auto& other=stands_[j];
                if(body_overlap(candidate,other.base()))return false;
            }
            return true;
        };
        // Substeps keep missing residency or solid contact from being
        // jumped over, even at the maximum falling speed.
        while(remaining>1.e-5f){
            const float step=std::min(.5f,remaining),target=feet.y-step;
            remaining-=step;
            auto contact=Mob_Fall::world_contact(world,feet,target,half_width,fits);
            std::optional<float> landing=contact?std::optional<float>{contact->surface+Mob_Fall::epsilon}:std::nullopt;
            for(size_t j=0;j<stands_.size();++j)if(j!=i){
                const auto& other=stands_[j];
                if(!horizontal_overlap(feet,other.base()))continue;
                const float top=other.base().y+height+Mob_Fall::epsilon;
                if(top<=feet.y+Mob_Fall::epsilon&&top>target&&(!landing||top>*landing)&&fits(top))landing=top;
            }
            if(landing){feet.y=*landing;speed=0.f;break;}
            if(!fits(target)){speed=0.f;break;}
            feet.y=target;
        }
        if(feet.y!=initial.y||speed!=s.fall_speed){
            s.set_base(feet);s.fall_speed=speed;
            dirty_=true;
        }
    }
}

void Armor_Stands::stage_piston_entities(Piston_Entities::Transaction& tx){
    if(!ready_||!tx.valid()||stands_.empty())return;
    using namespace Piston_Entities;
    std::array<glm::vec3,limit> positions{};
    std::array<bool,limit> moved{};
    for(size_t i=0;i<stands_.size();++i){
        const auto at=stands_[i].base();
        const auto push=tx.preview(feet_box(at,half_width,height));
        positions[i]=at+push.delta;moved[i]=push.delta!=glm::vec3(0);
        if(moved[i]&&!valid(glm::ivec3(glm::floor(positions[i])))){tx.reject();return;}
    }
    // All destination poses are considered together; a stationary neighbour
    // must not be overwritten by a moved stand, and two moving owners must
    // remain distinct in the same atomic block/entity transaction.
    for(size_t i=0;i<stands_.size();++i)if(moved[i])
        for(size_t j=0;j<stands_.size();++j)if(j!=i&&body_overlap(positions[i],positions[j])){
            tx.reject();return;
        }
    for(size_t i=0;i<stands_.size()&&tx.valid();++i)if(moved[i]){
        const auto at=stands_[i].base();
        tx.consider(feet_box(at,half_width,height),[this,i](Push push){
            auto& s=stands_[i];s.set_base(s.base()+push.delta);
            if(push.delta.y!=0.f)s.fall_speed=0.f;
            dirty_=true;
        });
    }
}
