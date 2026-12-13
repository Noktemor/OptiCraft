#pragma once
#include "world/blocks/Block_Types.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <vector>

class Row_Boats {
public:
    struct Cell {Block_Types type;uint8_t meta=0;bool solid=false;};
    struct Boat {
        glm::vec3 position{},previous{},velocity{};
        float heading=0,previous_heading=0;
        glm::vec3 forward()const{return {std::sin(heading),0,-std::cos(heading)};}
    };
    struct Hit {size_t index;float distance;};
    enum class Launch { Spawned, No_Water, Blocked, Waiting };
    static constexpr size_t capacity=256;
    static constexpr float radius=.78f, seat_height=.12f;
    static constexpr float dt=.05f;

    // Source water nearly fills the voxel; a flowing voxel has one eighth per level.
    static float water_height(uint8_t meta){
        if(meta&Block_Meta::fluid_falling_bit)return 1.f;
        return float(8u-(meta&Block_Meta::fluid_level_mask))*.125f-.015625f;
    }
    template<class Read>
    static std::optional<float> surface(glm::ivec3 q,Read&& read,bool under_nozzle=false) {
        const auto cell=read(q),above=read(q+glm::ivec3(0,1,0));
        if(!cell||!above||cell->type!=Block_Types::Water||above->type==Block_Types::Water||
           (cell->meta&Block_Meta::fluid_falling_bit))return {};
        const float height=water_height(cell->meta);
        if(above->solid){
            if(!under_nozzle||above->type!=Block_Types::Copper_Dispenser)return {};
            return float(q.y)+std::min(height,.55f); // зазор для борта под раздатчиком
        }
        return float(q.y)+height;
    }
    template<class Read>
    static bool clear_hull(glm::vec3 p,Read&& read){
        const auto lo=glm::ivec3(glm::floor(p-glm::vec3(radius,.16f,radius)));
        const auto hi=glm::ivec3(glm::floor(p+glm::vec3(radius,.43f,radius)));
        for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
            const float dx=p.x-std::clamp(p.x,float(x),float(x+1));
            const float dz=p.z-std::clamp(p.z,float(z),float(z+1));
            if(dx*dx+dz*dz>=radius*radius)continue;
            for(int y=lo.y;y<=hi.y;++y){
                const auto c=read(glm::ivec3(x,y,z));
                if(!c||c->solid||c->type==Block_Types::Lava)return false;
            }
        }
        return true;
    }
    template<class Read>
    bool spawn(glm::ivec3 water,glm::vec3 direction,Read&& read,float forward_offset=0.f,bool under_nozzle=false){
        if(!ready_||boats_.size()>=capacity)return false;
        const auto y=surface(water,read,under_nozzle);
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
        if(cell->type!=Block_Types::Water){
            if(cell->type!=Block_Types::Air)return Launch::No_Water;
            --wet.y;
            if(wet.y<Config::world_min_y)return Launch::No_Water;
            cell=read(wet);
            if(!cell)return Launch::Waiting;
            if(cell->type!=Block_Types::Water)return Launch::No_Water;
        }
        const auto head=wet+glm::ivec3(0,1,0);
        if(head.y>Config::world_max_y)return Launch::Blocked;
        if(!read(head))return Launch::Waiting;
        // Борт должен миновать корпус раздатчика. Вертикальный выход
        // оставляет лодку по центру воды и выбирает курс по умолчанию.
        const bool horizontal=direction.y==0;
        const auto heading=horizontal?glm::vec3(direction):glm::vec3(0,0,-1);
        return spawn(wet,heading,read,horizontal?.375f:0.f,head==nozzle)
            ? Launch::Spawned:Launch::Blocked;
    }
    bool board(size_t i){if(i>=boats_.size()||rider_)return false;rider_=i;return true;}
    void leave(){rider_.reset();}
    const Boat* ridden()const{return rider_?&boats_[*rider_]:nullptr;}
    bool erase(size_t i){
        if(i>=boats_.size()||(rider_&&*rider_==i))return false;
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
    template<class Read,class RiderFits>
    void tick(glm::vec3 near,float forward,float strafe,Read&& read,RiderFits&& rider_fits){
        ++phase_;
        for(size_t i=0;i<boats_.size();++i){
            auto& b=boats_[i];b.previous=b.position;b.previous_heading=b.heading;
            const bool steering=rider_&&*rider_==i;
            if(!steering&&(glm::distance(b.position,near)>72.f||
                            (glm::dot(b.velocity,b.velocity)<.0001f&&((phase_+i)%20)!=0)))continue;
            const auto centre=glm::ivec3(glm::floor(b.position-glm::vec3(0,.025f,0)));
            const auto cell=read(centre),under=read(centre-glm::ivec3(0,1,0));
            if(!cell||!under){b.velocity={};continue;}
            const bool wet=cell->type==Block_Types::Water||
                           (under->type==Block_Types::Water&&std::floor(b.position.y)-b.position.y>-.26f);
            if(steering){
                const float old=b.heading;
                b.heading=std::remainder(old+std::clamp(strafe,-1.f,1.f)*(wet?2.05f:1.05f)*dt,6.2831853f);
                dirty_|=b.heading!=old;
                b.velocity+=b.forward()*(std::clamp(forward,-.7f,1.f)*(wet?9.1f:1.8f)*dt);
            }
            b.velocity*=wet?(steering&&std::abs(forward)>.01f?.94f:.88f):.74f;
            const float speed=glm::length(b.velocity),limit=wet?6.4f:1.25f;
            if(speed>limit)b.velocity*=limit/speed;
            glm::vec3 next=b.position+b.velocity*dt;
            const auto at=glm::ivec3(glm::floor(next-glm::vec3(0,.08f,0)));
            // Sample three water cells around the current draft; do not climb a water column.
            bool found=false;
            for(int dy:{0,1,-1}){
                const auto y=surface(at+glm::ivec3(0,dy,0),read,true);
                if(y&&std::abs(*y-b.position.y)<.44f){next.y=*y;found=true;break;}
            }
            if(!found){
                const auto support=read(glm::ivec3(glm::floor(next-glm::vec3(0,.20f,0))));
                if(!support){b.velocity={};continue;}
                if(!support->solid)next.y-=.16f;
                else{
                    const float rest=std::floor(next.y-.20f)+1.18f;
                    if(rest-b.position.y>.27f){b.velocity={};continue;}
                    next.y=rest;
                }
            }
            if(!valid(next)||!clear_hull(next,read)||crowded(next,i)||
               (steering&&!rider_fits(next+glm::vec3(0,seat_height,0)))){
                b.velocity={};continue;
            }
            if(glm::distance(next,b.position)>.0002f){b.position=next;dirty_=true;}
        }
    }
    void reset(){*this=Row_Boats{};}
    void write(std::ostream& out)const{
        out<<"OPTICRAFT_ROW_BOATS 1\n"<<boats_.size()<<'\n'<<std::setprecision(9);
        for(const auto& b:boats_)out<<b.position.x<<' '<<b.position.y<<' '<<b.position.z<<' '<<b.heading<<'\n';
    }
    bool read(std::istream& in){
        std::string magic;unsigned version=0,n=0;
        if(!(in>>magic>>version>>n)||magic!="OPTICRAFT_ROW_BOATS"||version!=1||n>capacity)return false;
        std::vector<Boat> staged;staged.reserve(n);
        for(unsigned i=0;i<n;++i){
            Boat b;
            if(!(in>>b.position.x>>b.position.y>>b.position.z>>b.heading)||
                !valid(b.position)||!std::isfinite(b.heading)||std::abs(b.heading)>3.142f)return false;
            b.previous=b.position;b.previous_heading=b.heading;staged.push_back(b);
        }
        in>>std::ws;if(in.bad()||!in.eof())return false;
        boats_=std::move(staged);leave();ready_=true;dirty_=false;return true;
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
};
