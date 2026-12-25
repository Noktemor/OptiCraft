#pragma once
#include "world/blocks/Block_Types.h"
#include "world/blocks/Packed_Ice.h"
#include "world/fluids/Waterlogged.h"
#include <array>
#include <span>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <cstdint>
#include <limits>
#include <vector>

class Row_Boats {
public:
    struct Cell {Block_Types type;uint8_t meta=0;bool solid=false;bool full_top=true;};
    struct Boat {
        glm::vec3 position{},previous{},velocity{};
        float heading=0,previous_heading=0;
        uint64_t resident=0; // durable Village_System::Resident ID; zero means free
        uint64_t animal=0; // token belonging to the separate ordinary animal owner
        float fall_speed=0.f; // separate from the horizontal drive and ice limit
        float fall_distance=0.f;
        bool pending_impact=false; // dry impact waits for the physical owner transaction
        bool occupied()const noexcept{return resident||animal;}
        glm::vec3 forward()const{return {std::sin(heading),0,-std::cos(heading)};}
    };
    struct Hit {size_t index;float distance;};
    enum class Launch { Spawned, No_Water, Blocked, Waiting };
    static constexpr size_t capacity=256;
    static constexpr float radius=.78f, seat_height=.12f;
    static constexpr float dt=.05f;
    static constexpr float fall_gravity=20.f,fall_terminal=24.f,fall_sweep=.15f;
    static constexpr float hard_landing_distance=3.f;
    static constexpr Block_Types crash_planks=static_cast<Block_Types>(57);
    enum class Landing { None, Dry, Water };
    static constexpr float passenger_offset=.42f;
    static glm::vec3 heading_vector(float heading){return {std::sin(heading),0,-std::cos(heading)};}
    static glm::vec3 player_seat(glm::vec3 p,float heading,uint64_t resident){
        return p+glm::vec3(0,seat_height,0)+(resident?heading_vector(heading)*passenger_offset:glm::vec3(0));
    }
    static glm::vec3 player_seat(const Boat& b){return player_seat(b.position,b.heading,b.occupied());}
    static glm::vec3 resident_seat(glm::vec3 p,float heading){
        return p+glm::vec3(0,seat_height,0)-heading_vector(heading)*passenger_offset;
    }
    static glm::vec3 resident_seat(const Boat& b){return resident_seat(b.position,b.heading);}
    // Quadrupeds occupy the broader centre of the rear bench. The more
    // rearward humanoid anchor would put their hind feet outside the hull.
    static glm::vec3 animal_seat(glm::vec3 p,float heading){
        return p+glm::vec3(0,seat_height,0)-heading_vector(heading)*.12f;
    }
    static glm::vec3 animal_seat(const Boat& b){return animal_seat(b.position,b.heading);}

    template<class Read> static bool body_clear(glm::vec3 feet,glm::vec3 low,glm::vec3 high,Read&& read){
        const auto lo=glm::ivec3(glm::floor(feet+low)),hi=glm::ivec3(glm::floor(feet+high-glm::vec3(.001f)));
        for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
            auto c=read({x,y,z});if(!c||c->solid||c->type==Block_Types::Lava||c->type==Block_Types::Fire)return false;
        }
        return true;
    }
    template<class Read> static bool resident_clear(glm::vec3 feet,float heading,float scale,Read&& read){
        const auto f=heading_vector(heading);const glm::vec3 right{-f.z,0,f.x};
        // Conservative AABB of the turned seated mesh including its knees.
        const auto center=feet+f*(.15f*scale);
        const auto extent=(glm::abs(f)*.5f+glm::abs(right)*.55f)*scale;
        return body_clear(center,{-extent.x,0,-extent.z},{extent.x,1.62f*scale,extent.z},read);
    }
    struct NoPassengerFit {bool operator()(uint64_t,glm::vec3,float) const noexcept{return true;}};
    static constexpr float ice_limit=40.f,ice_sweep=.30f;
    static constexpr bool ice_block(Block_Types b)noexcept{return b==Block_Types::Ice||b==Block_Types::Frost_Sheet||b==Packed_Ice::block;}

    // Same free surface as the liquid renderer. Falling columns are not launch surfaces.
    static float water_height(uint8_t meta){
        if(meta&Block_Meta::fluid_falling_bit)return 1.f;
        const unsigned level=meta&Block_Meta::fluid_level_mask;
        return level==0u?Lily_Pad::bottom:float(8u-level)/9.f;
    }
    template<class Read>
    static std::optional<float> surface(glm::ivec3 q,Read&& read,bool under_nozzle=false) {
        const auto cell=read(q),above=read(q+glm::ivec3(0,1,0));
        if(!cell||!above||Waterlogged::medium(cell->type)!=Block_Types::Water||Waterlogged::medium(above->type)==Block_Types::Water||
           (cell->meta&Block_Meta::fluid_falling_bit))return {};
        const float height=water_height(cell->meta);
        if(above->solid){
            if(!under_nozzle||above->type!=Block_Types::Copper_Dispenser)return {};
            return float(q.y)+std::min(height,.55f); // зазор для борта под раздатчиком
        }
        return float(q.y)+height;
    }
    template<class Read>
    static std::optional<float> placement_surface(glm::ivec3 q,Read&& read){
        const auto cell=read(q),above=read(q+glm::ivec3(0,1,0));
        if(!cell||!above)return {};
        if(cell->solid&&cell->full_top&&above->type==Block_Types::Air&&!above->solid)
            return float(q.y)+1.18f;
        return surface(q,read);
    }
    struct LeafContacts {
        std::array<glm::ivec3,16> cells;
        unsigned count=0;
    };
    struct NoLeafBreak {bool operator()(std::span<const glm::ivec3>) const noexcept{return false;}};
    template<class Read>
    static bool clear_hull(glm::vec3 p,Read&& read,LeafContacts* leaves=nullptr){
        const auto lo=glm::ivec3(glm::floor(p-glm::vec3(radius,.16f,radius)));
        const auto hi=glm::ivec3(glm::floor(p+glm::vec3(radius,.43f,radius)));
        for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
            const float dx=p.x-std::clamp(p.x,float(x),float(x+1));
            const float dz=p.z-std::clamp(p.z,float(z),float(z+1));
            if(dx*dx+dz*dz>=radius*radius)continue;
            for(int y=lo.y;y<=hi.y;++y){
                const glm::ivec3 at(x,y,z);
                const auto c=read(at);
                if(!c)return false;
                if(c->type==Lily_Pad::block){
                    if(!leaves||leaves->count>=leaves->cells.size()||c->meta!=0)return false;
                    leaves->cells[leaves->count++]=at;
                    continue;
                }
                if(c->solid||c->type==Block_Types::Lava)return false;
            }
        }
        return true;
    }
    template<class Read>
    bool spawn(glm::ivec3 water,glm::vec3 direction,Read&& read,float forward_offset=0.f,bool under_nozzle=false,bool allow_dry=true){
        if(!ready_||boats_.size()>=capacity)return false;
        const auto y=allow_dry&&!under_nozzle?placement_surface(water,read):surface(water,read,under_nozzle);
        if(!y)return false;
        glm::vec3 p{water.x+.5f+direction.x*forward_offset,*y,water.z+.5f+direction.z*forward_offset};
        if(!valid(p)||!clear_hull(p,read)||crowded(p,boats_.size()))return false;
        const float heading=std::atan2(direction.x,-direction.z);
        if(!std::isfinite(heading))return false;
        boats_.push_back({p,p,{},heading,heading});
        dirty_=true;return true;
    }
    template<class Read>
    Launch launch(glm::ivec3 nozzle,glm::ivec3 direction,Read&& read){
        const auto front=nozzle+direction;
        auto wet=front;
        auto cell=read(front);
        if(!cell)return Launch::Waiting;
        if(Waterlogged::medium(cell->type)!=Block_Types::Water){
            if(cell->type!=Block_Types::Air)return Launch::No_Water;
            --wet.y;
            if(wet.y<Config::world_min_y)return Launch::No_Water;
            cell=read(wet);
            if(!cell)return Launch::Waiting;
            if(Waterlogged::medium(cell->type)!=Block_Types::Water)return Launch::No_Water;
        }
        const auto head=wet+glm::ivec3(0,1,0);
        if(head.y>Config::world_max_y)return Launch::Blocked;
        if(!read(head))return Launch::Waiting;
        // Борт должен миновать корпус раздатчика. Вертикальный выход
        // оставляет лодку по центру воды и выбирает курс по умолчанию.
        const bool horizontal=direction.y==0;
        const auto heading=horizontal?glm::vec3(direction):glm::vec3(0,0,-1);
        return spawn(wet,heading,read,horizontal?.375f:0.f,head==nozzle,false)
            ? Launch::Spawned:Launch::Blocked;
    }
    bool board(size_t i){if(i>=boats_.size()||rider_||boats_[i].pending_impact)return false;rider_=i;return true;}
    void leave(){rider_.reset();}
    const Boat* ridden()const{return rider_?&boats_[*rider_]:nullptr;}
    bool has_resident(uint64_t id)const{
        return id&&std::any_of(boats_.begin(),boats_.end(),[&](const Boat& b){return b.resident==id;});
    }
    bool board_resident(size_t i,uint64_t id){
        if(i>=boats_.size()||!id||id==std::numeric_limits<uint64_t>::max()||boats_[i].occupied()||boats_[i].pending_impact||has_resident(id))return false;
        boats_[i].resident=id;dirty_=true;return true;
    }
    bool release_resident(size_t i,uint64_t id){
        if(i>=boats_.size()||!id||boats_[i].resident!=id)return false;
        boats_[i].resident=0;dirty_=true;return true;
    }
    bool has_animal(uint64_t id)const{
        return id&&std::any_of(boats_.begin(),boats_.end(),[&](const Boat& b){return b.animal==id;});
    }
    // One dimension-wide allocator for boat and rail-cart animal links.
    // The counter is saved even when no boat hull is present.
    uint64_t allocate_animal_token()noexcept{
        if(!ready_||!next_animal_||next_animal_==UINT64_MAX)return 0;
        dirty_=true;return next_animal_++;
    }
    bool animal_token_allocated(uint64_t id)const noexcept{return ready_&&id&&id<next_animal_;}
    uint64_t board_animal(size_t i){
        if(i>=boats_.size()||boats_[i].occupied()||boats_[i].pending_impact)return 0;
        const auto id=allocate_animal_token();if(id)boats_[i].animal=id;return id;
    }
    bool release_animal(size_t i,uint64_t id){
        if(i>=boats_.size()||!id||boats_[i].animal!=id)return false;
        boats_[i].animal=0;dirty_=true;return true;
    }
    bool player_rides(size_t i)const noexcept{return rider_&&*rider_==i;}
    bool erase(size_t i){
        if(i>=boats_.size()||boats_[i].occupied()||(rider_&&*rider_==i))return false;
        boats_.erase(boats_.begin()+i);
        if(rider_&&*rider_>i)--*rider_;
        dirty_=true;return true;
    }
    const auto& boats()const{return boats_;}
    bool available()const{return ready_;}
    bool dirty()const{return dirty_;}
    void clean(){dirty_=false;}
    std::optional<Hit> aim(glm::vec3 eye,glm::vec3 ray,float reach)const{
        std::optional<Hit> nearest;
        for(size_t i=0;i<boats_.size();++i){
            const auto& boat=boats_[i];const auto f=boat.forward();
            const glm::vec3 right{-f.z,0,f.x},d=eye-boat.position;
            const glm::vec3 pos{glm::dot(d,right),d.y,glm::dot(d,f)};
            const glm::vec3 dir{glm::dot(ray,right),ray.y,glm::dot(ray,f)};
            constexpr glm::vec3 low{-.48f,-.15f,-.67f},high{.48f,.43f,.67f};
            float a=0,b=reach;
            for(int j=0;j<3&&a<=b;++j){
                if(std::abs(dir[j])<1e-6f){if(pos[j]<low[j]||pos[j]>high[j])b=-1.f;continue;}
                const float s=(low[j]-pos[j])/dir[j],t=(high[j]-pos[j])/dir[j];
                a=std::max(a,std::min(s,t));b=std::min(b,std::max(s,t));
            }
            if(a<=b&&(!nearest||a<nearest->distance))nearest=Hit{i,a};
        }
        return nearest;
    }
    template<class Read,class RiderFits,class BreakLeaves=NoLeafBreak,class PassengerFits=NoPassengerFit,class AnimalFits=NoPassengerFit>
    void tick(glm::vec3 near,float forward,float strafe,Read&& read,RiderFits&& rider_fits,BreakLeaves&& break_leaves=NoLeafBreak{},PassengerFits&& passenger_fits=NoPassengerFit{},AnimalFits&& animal_fits=NoPassengerFit{}){
        ++phase_;
        for(size_t i=0;i<boats_.size();++i){
            auto& b=boats_[i];b.previous=b.position;b.previous_heading=b.heading;
            if(b.pending_impact)continue;
            const bool steering=rider_&&*rider_==i;
            if(!steering&&glm::distance(b.position,near)>72.f)continue;
            const auto centre=glm::ivec3(glm::floor(b.position-glm::vec3(0,.025f,0)));
            const auto cell=read(centre),under=read(centre-glm::ivec3(0,1,0));
            if(!cell||!under){b.velocity={};continue;}
            const bool wet=Waterlogged::medium(cell->type)==Block_Types::Water||
                           (Waterlogged::medium(under->type)==Block_Types::Water&&std::floor(b.position.y)-b.position.y>-.26f);
            const bool icy=!wet&&under->solid&&ice_block(under->type)&&
                           std::abs(b.position.y-(float(centre.y)+.18f))<.035f;
            const auto grounded=[&](){
                const auto q=glm::ivec3(glm::floor(b.position-glm::vec3(0,.20f,0)));
                const auto support=read(q);
                if(support&&support->solid&&std::abs(b.position.y-(float(q.y)+1.18f))<.025f)return Landing::Dry;
                for(int dy:{0,1,-1})if(const auto y=surface(q+glm::ivec3(0,dy,0),read,true);
                    y&&std::abs(*y-b.position.y)<.025f)return Landing::Water;
                return Landing::None;
            };
            // A supported idle hull keeps the inexpensive background cadence.
            // Removing its support wakes it immediately, even without a rider.
            if(!steering&&b.fall_speed==0.f&&b.fall_distance==0.f&&glm::dot(b.velocity,b.velocity)<.0001f&&
               ((phase_+i)%20)!=0&&grounded()!=Landing::None)continue;
            const auto record_fall=[&](float from,float to){
                const float drop=from-to;
                if(drop>0.f){
                    b.fall_distance=std::min(float(Config::world_height),b.fall_distance+drop);dirty_=true;
                }
            };
            const auto finish_landing=[&](Landing landing){
                if(landing==Landing::Dry&&b.fall_distance>hard_landing_distance+.001f){
                    b.pending_impact=true;b.velocity={};dirty_=true;
                }
                if(b.fall_distance!=0.f){b.fall_distance=0.f;dirty_=true;}
                if(b.fall_speed!=0.f){b.fall_speed=0.f;dirty_=true;}
            };
            if(steering){
                const float old=b.heading;
                b.heading=std::remainder(old+std::clamp(strafe,-1.f,1.f)*(wet?2.05f:icy?.95f:1.05f)*dt,6.2831853f);
                if(b.occupied()&&((b.resident&&!passenger_fits(b.resident,resident_seat(b),b.heading))||
                    (b.animal&&!animal_fits(b.animal,animal_seat(b),b.heading))||
                    !rider_fits(player_seat(b))))b.heading=old;
                dirty_|=b.heading!=old;
                b.velocity+=b.forward()*(std::clamp(forward,-.7f,1.f)*(wet?9.1f:icy?14.f:1.8f)*dt);
            }
            b.velocity*=wet?(steering&&std::abs(forward)>.01f?.94f:.88f):
                        icy?(steering&&std::abs(forward)>.01f?.987f:.982f):.74f;
            const float speed=glm::length(b.velocity),limit=wet?6.4f:icy?ice_limit:1.25f;
            if(speed>limit)b.velocity*=limit/speed;
            // Water/dry movement still takes its original one step. Ice speed
            // can cross more than a block in a tick; sweep the exact hull and
            // rider at intervals shorter than a voxel, never through unknowns.
            const int steps=icy?std::max(1,int(std::ceil(glm::length(b.velocity)*dt/ice_sweep))):1;
            const float part=dt/float(steps);
            for(int step=0;step<steps;++step){
                glm::vec3 next=b.position+b.velocity*part;
                const auto at=glm::ivec3(glm::floor(next-glm::vec3(0,.08f,0)));
                bool found=false,nextIce=false;
                for(int dy:{0,1,-1}){
                    const auto y=surface(at+glm::ivec3(0,dy,0),read,true);
                    if(y&&std::abs(*y-b.position.y)<.44f){next.y=*y;found=true;break;}
                }
                if(!found){
                    const auto support=read(glm::ivec3(glm::floor(next-glm::vec3(0,.20f,0))));
                    if(!support){b.velocity={};break;}
                    if(!support->solid)next.y=b.position.y; // descend once per tick below, not once per horizontal step
                    else{
                        const float rest=std::floor(next.y-.20f)+1.18f;
                        if(rest-b.position.y>.27f){b.velocity={};break;}
                        next.y=rest;nextIce=ice_block(support->type);
                    }
                }
                LeafContacts leaves;
                if(!valid(next)||!clear_hull(next,read,&leaves)||crowded(next,i)||
                   (steering&&!rider_fits(player_seat(next,b.heading,b.occupied())))||
                   (b.resident&&!passenger_fits(b.resident,resident_seat(next,b.heading),b.heading))||
                   (b.animal&&!animal_fits(b.animal,animal_seat(next,b.heading),b.heading))){
                    b.velocity={};break;
                }
                // The owner commits every touched leaf/water edit and staged
                // loot before motion. A wall, unknown cell or failed commit
                // stops the hull and leaves the plants intact.
                if(leaves.count&&!break_leaves(std::span<const glm::ivec3>(leaves.cells.data(),leaves.count))){
                    b.velocity={};break;
                }
                if(glm::distance(next,b.position)>.0002f){
                    if(b.fall_distance>0.f)record_fall(b.position.y,next.y);
                    b.position=next;dirty_=true;
                }
                // Immediate speed transition at the edge of the ice road,
                // rather than dragging an ice-speed substep into land.
                if(steps>1&&!nextIce){
                    const float limit=found?6.4f:1.25f,len=glm::length(b.velocity);
                    if(len>limit)b.velocity*=limit/len;
                    break;
                }
            }
            const auto set_fall=[&](float speed){if(b.fall_speed!=speed){b.fall_speed=speed;dirty_=true;}};
            if(const auto contact=grounded();contact!=Landing::None){finish_landing(contact);continue;}
            const float down=std::max(-fall_terminal,b.fall_speed-fall_gravity*dt);
            const int vertical_steps=std::max(1,int(std::ceil(-down*dt/fall_sweep)));
            const float vertical_delta=down*dt/float(vertical_steps);
            float committed_speed=down;
            for(int n=0;n<vertical_steps;++n){
                auto next=b.position+glm::vec3(0,vertical_delta,0);
                const auto q=glm::ivec3(glm::floor(next-glm::vec3(0,.20f,0)));
                const auto support=read(q);
                if(!support){committed_speed=0.f;break;}
                auto landed=Landing::None;
                if(support->solid){
                    const float top=float(q.y)+1.18f;
                    if(top>=next.y&&top<=b.position.y+.025f){next.y=top;landed=Landing::Dry;}
                }
                // A newly encountered water surface arrests the descent at
                // its exact height. Falling fluid columns remain traversable.
                for(int dy:{0,1,-1})if(const auto y=surface(q+glm::ivec3(0,dy,0),read,true);
                    y&&*y>=next.y&&*y<=b.position.y+.001f){next.y=*y;landed=Landing::Water;}
                LeafContacts leaves;
                if(!valid(next)||!clear_hull(next,read,&leaves)||crowded(next,i)||
                   (steering&&!rider_fits(player_seat(next,b.heading,b.occupied())))||
                   (b.resident&&!passenger_fits(b.resident,resident_seat(next,b.heading),b.heading))||
                   (b.animal&&!animal_fits(b.animal,animal_seat(next,b.heading),b.heading))||
                   (leaves.count&&!break_leaves(std::span<const glm::ivec3>(leaves.cells.data(),leaves.count)))){
                    committed_speed=0.f;break;
                }
                if(glm::distance(next,b.position)>.0002f){record_fall(b.position.y,next.y);b.position=next;dirty_=true;}
                if(landed!=Landing::None){finish_landing(landed);committed_speed=0.f;break;}
            }
            set_fall(committed_speed);
        }
    }
    void reset(){*this=Row_Boats{};}
    void write(std::ostream& out)const{
        out<<"OPTICRAFT_ROW_BOATS 5\n"<<boats_.size()<<' '<<next_animal_<<'\n'<<std::setprecision(9);
        for(const auto& b:boats_)out<<b.position.x<<' '<<b.position.y<<' '<<b.position.z<<' '<<b.heading<<' '<<b.resident<<' '<<b.animal<<' '<<b.fall_speed<<' '<<b.fall_distance<<' '<<unsigned(b.pending_impact)<<'\n';
    }
    bool read(std::istream& in){
        std::string magic;unsigned version=0,n=0;
        if(!(in>>magic>>version>>n)||magic!="OPTICRAFT_ROW_BOATS"||(version<1||version>5)||n>capacity)return false;
        uint64_t next=1;if(version>=3&&(!(in>>next)||!next))return false;
        std::vector<Boat> staged;staged.reserve(n);
        for(unsigned i=0;i<n;++i){
            Boat b;
            if(!(in>>b.position.x>>b.position.y>>b.position.z>>b.heading)||
                !valid(b.position)||!std::isfinite(b.heading)||std::abs(b.heading)>3.142f)return false;
            if(version>=2){
                if(!(in>>b.resident)||b.resident==std::numeric_limits<uint64_t>::max()||
                   (b.resident&&std::any_of(staged.begin(),staged.end(),[&](const Boat& old){return old.resident==b.resident;})))return false;
            }
            if(version>=3&&(!(in>>b.animal)||b.animal>=next||(b.animal&&b.resident)||
                 (b.animal&&std::any_of(staged.begin(),staged.end(),[&](const Boat& old){return old.animal==b.animal;}))))return false;
            if(version>=4&&(!(in>>b.fall_speed)||!std::isfinite(b.fall_speed)||
                          b.fall_speed>0.f||b.fall_speed< -fall_terminal))return false;
            if(version>=5){
                unsigned impact=0;
                if(!(in>>b.fall_distance>>impact)||!std::isfinite(b.fall_distance)||b.fall_distance<0.f||
                   b.fall_distance>float(Config::world_height)||impact>1||
                   (impact&&(b.fall_distance!=0.f||b.fall_speed!=0.f)))return false;
                b.pending_impact=impact!=0;
            }
            b.previous=b.position;b.previous_heading=b.heading;staged.push_back(b);
        }
        in>>std::ws;if(in.bad()||!in.eof())return false;
        boats_=std::move(staged);next_animal_=next;leave();ready_=true;dirty_=false;return true;
    }
    bool open(const std::filesystem::path& file){
        reset();std::error_code ec;
        if(!std::filesystem::exists(file,ec))return ready_=!ec;
        if(std::filesystem::file_size(file,ec)>65536u||ec)return ready_=false;
        std::ifstream in(file);
        return ready_=bool(in)&&read(in);
    }
private:
    static bool valid(glm::vec3 p){
        return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&
            std::abs(p.x)<=8'000'000&&std::abs(p.z)<=8'000'000&&
            p.y>=float(Config::world_min_y)+.17f&&p.y<float(Config::world_max_y)-2.f;
    }
    bool crowded(glm::vec3 p,size_t ignore)const{
        for(size_t i=0;i<boats_.size();++i)if(i!=ignore){
            const auto d=boats_[i].position-p;
            if(std::abs(d.y)<.8f&&d.x*d.x+d.z*d.z<1.43f*1.43f)return true;
        }return false;
    }
    std::vector<Boat> boats_;
    std::optional<size_t> rider_;
    bool ready_=true,dirty_=false;
    unsigned phase_=0;
    uint64_t next_animal_=1;
};
