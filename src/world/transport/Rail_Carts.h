#pragma once
#include "world/blocks/Block_Entity.h"
#include "world/storage/Inventory_Codec.h"
#include "world/logic/Hopper.h"
#include "world/transport/Detector_Rail.h"
#include <algorithm>
#include <functional>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <string>
#include <vector>

#include <span>

class Rail_Carts {
public:
    static constexpr unsigned max_carts=256;
    static constexpr auto freight_item=static_cast<Block_Types>(934);
    static constexpr auto engine_item=static_cast<Block_Types>(935);
    static constexpr auto hopper_item=static_cast<Block_Types>(959);
    static constexpr unsigned hopper_delay=1; // Java: один предмет за игровой тик; стационарная воронка отдельна.
    static constexpr unsigned saved_hopper_cooldown_max=8; // Формат 4/5 сохранял старую задержку.
    static constexpr unsigned fuel_per_coal=3600,max_fuel=32000;
    static constexpr size_t max_cargo_bytes=Block_Entity_Slots::chest*
        (World_Transaction::item_codec_detail::max_coffer_bytes+128u);
    static constexpr auto directions=std::array<glm::ivec3,4>{
        glm::ivec3{0,0,-1},glm::ivec3{1,0,0},glm::ivec3{0,0,1},glm::ivec3{-1,0,0}};
    struct Cart {
        glm::ivec3 a{},b{};
        float t=0.f,speed=0.f;
        unsigned heading=0;
        glm::vec3 previous{};
        std::shared_ptr<Block_Entity> cargo{};
        bool engine=false;
        unsigned fuel_ticks=0;
        bool hopper=false;
        unsigned collect_cooldown=0;
        bool collector_disabled=false;
        bool moving()const{return a!=b;}
        glm::vec3 direction()const{
            if(moving())return glm::normalize(glm::vec3(b-a));
            return glm::vec3(directions[heading]);
        }
        glm::vec3 position()const{
            return glm::mix(glm::vec3(a),glm::vec3(b),t)+glm::vec3(.5f,.08f,.5f);
        }
    };
    struct Input {float forward=0.f,strafe=0.f;glm::vec3 walk{};};
    struct Hit {std::size_t index;float distance;};
    // Read -> block of a resident cell, or nullopt for missing terrain.
    template<class Read>
    static bool track(glm::ivec3 p,Read&& read,bool low=false,bool loading_gate=false) {
        if(!valid(p))return false;
        const auto rail=read(p);
        if(!rail||!Detector_Rail::track(*rail))return false;
        const auto base=read(p-glm::ivec3(0,1,0)),clear=read(p+glm::ivec3(0,1,0));
        return base&&clear&&get_block_props(*base).is_solid&&(low||!get_block_props(*clear).is_solid||(loading_gate&&*clear==Block_Types::Hopper));
    }
    static constexpr float seat_height=.10f;
    struct Rail_Move {
        std::size_t index;
        glm::ivec3 a,b;
        float phase,speed;
        bool ridden;
        glm::vec3 position() const {
            return glm::mix(glm::vec3(a),glm::vec3(b),phase)+glm::vec3(.5f,.08f,.5f);
        }
        glm::vec3 seat() const {return position()+glm::vec3(0,seat_height,0);}
    };
    template<class Read>
    bool prepare_rail_move(std::span<const glm::ivec3> sources,glm::ivec3 motion,
                           Read&& read,std::vector<Rail_Move>& out,
                           const std::function<bool(glm::vec3)>& seat_clear={}) const{
        if(sources.empty())return true;
        std::vector<Rail_Move> staged;
        const auto moved=[&](auto p){return std::find(sources.begin(),sources.end(),p)!=sources.end();};
        for(std::size_t i=0;i<carts_.size();++i){
            const auto& c=carts_[i];
            const auto bearing=c.t<.5f?c.a:c.b;
            if(!moved(bearing))continue;
            const bool occupied=rider_&&*rider_==i;
            const bool both=moved(c.a)&&moved(c.b);
            const auto a=(both?c.a:bearing)+motion,b=(both?c.b:bearing)+motion;
            if(!track(a,read,c.hopper,bool(c.cargo))||!track(b,read,c.hopper,bool(c.cargo)))return false;
            const Rail_Move move{i,a,b,both?c.t:0.f,both?c.speed:0.f,occupied};
            if(occupied&&(!seat_clear||!seat_clear(move.seat())))return false;
            staged.push_back(move);
        }
        for(const auto& m:staged)for(std::size_t j=0;j<carts_.size();++j){
            if(j==m.index)continue;
            const auto it=std::lower_bound(staged.begin(),staged.end(),j,[](const auto& move,auto i){return move.index<i;});
            const auto other=it!=staged.end()&&it->index==j?it->position():carts_[j].position();
            const auto delta=m.position()-other;
            if(glm::dot(delta,delta)<.85f*.85f)return false;
        }
        out.swap(staged);return true;
    }
    void commit_rail_move(std::span<const Rail_Move> moved)noexcept{
        for(const auto& m:moved){
            auto& c=carts_[m.index];
            c.a=m.a;c.b=m.b;c.t=m.phase;c.speed=m.speed;
            dirty_=true;
        }
    }
    struct Dispenser_Track {std::optional<glm::ivec3> cell;bool waiting=false;};
    template<class Read>
    static Dispenser_Track dispenser_track(glm::ivec3 front,Read&& read,bool low=false,bool loading_gate=false){
        if(!valid(front))return {};
        auto rail=read(front);
        if(!rail)return {{},true};
        if(*rail==Block_Types::Air){
            --front.y;
            if(!valid(front))return {};
            rail=read(front);
            if(!rail)return {{},true};
        }
        if(!Detector_Rail::track(*rail))return {};
        const glm::ivec3 dy{0,1,0};
        if(!read(front-dy)||!read(front+dy))return {{},true};
        return track(front,read,low,loading_gate)?Dispenser_Track{front}:Dispenser_Track{};
    }
    template<class Read,class Visit>
    void visit_detectors(Read&& read,Visit&& visit) const {
        for(const auto& cart:carts_){
            // The bearing cell changes midway through a track segment, also
            // on slopes; rounding the interpolated vertical point would not.
            const auto p=cart.t<.5f?cart.a:cart.b;
            const auto t=read(p);
            if(!t||!Detector_Rail::detector(*t)||!track(p,read,cart.hopper,bool(cart.cargo)))continue;
            visit(p,cart);
        }
    }
    template<class Read,class Meta=Powered_Rail::No_Metadata>
    static std::optional<glm::ivec3> next_track(glm::ivec3 p,unsigned heading,Read&& read,bool low=false,const Meta& meta={},bool loading_gate=false){
        const auto start=read(p);
        if(!start||!Powered_Rail::accepts(*start,p,heading,meta))return {};
        for(int dy:{0,1,-1}){
            const auto next=p+directions[heading&3u]+glm::ivec3(0,dy,0);
            if(!track(next,read,low,loading_gate))continue;
            const auto kind=read(next);
            if(!kind||!Powered_Rail::accepts(*kind,next,heading,meta))continue;
            // Above the lower rail must be a clear cell; steep walls are not ramps.
            const auto lower=p.y<next.y?p:next;
            if(dy!=0){
                const auto above=read(lower+glm::ivec3(0,1,0));
                if(!above||get_block_props(*above).is_solid)continue;
            }
            return next;
        }
        return {};
    }

    static unsigned heading_for(glm::vec3 look){
        if(std::abs(look.x)>std::abs(look.z))return look.x>0?1u:3u;
        return look.z>0?2u:0u;
    }
    bool spawn(glm::ivec3 cell,unsigned heading,bool freight=false,bool engine=false,bool hopper=false){
        if(!ready_||!valid(cell)||carts_.size()>=max_carts||(unsigned(freight)+unsigned(engine)+unsigned(hopper)>1))return false;
        const glm::vec3 centre=glm::vec3(cell)+glm::vec3(.5f,.08f,.5f);
        if(crowded(centre,carts_.size(),.83f))return false;
        std::shared_ptr<Block_Entity> cargo;
        if(freight||hopper)cargo=std::make_shared<Block_Entity>(Block_Entity::make(hopper?Block_Entity_Type::Hopper:Block_Entity_Type::Chest));
        carts_.push_back({cell,cell,0.f,0.f,heading&3u,centre,std::move(cargo),engine,0,hopper});
        dirty_=true;return true;
    }
    bool board(std::size_t i,glm::vec3 look){
        if(i>=carts_.size()||rider_||carts_[i].cargo||carts_[i].engine)return false;
        auto& c=carts_[i];
        if(!c.moving()&&c.speed<=.01f){c.heading=heading_for(look);dirty_=true;}
        rider_=i;reverse_=false;return true;
    }
    void dismount()noexcept{rider_.reset();reverse_=false;}
    const Cart* ridden()const{return rider_?&carts_[*rider_]:nullptr;}
    template<class Read>
    bool activator_eject(const Read& read) const {
        const auto* c=ridden();
        if(!c)return false;
        return read(c->t<.5f?c->a:c->b)==Block_Types::Activator_Rail_On;
    }
    bool erase(std::size_t i){
        if(i>=carts_.size()||(rider_&&*rider_==i))return false;
        carts_.erase(carts_.begin()+i);
        if(rider_&&*rider_>i)--*rider_;
        dirty_=true;return true;
    }
    [[nodiscard]] const auto& carts()const{return carts_;}
    bool available()const{return ready_;}
    bool dirty()const{return dirty_;}
    void clean(){dirty_=false;}
    void cargo_changed() noexcept {dirty_=true;}
    bool fuel(std::size_t i,glm::vec3 look){
        if(i>=carts_.size())return false;
        auto& c=carts_[i];
        if(!c.engine||c.fuel_ticks>max_fuel-fuel_per_coal)return false;
        const auto h=heading_for(look);
        if(!c.moving())c.heading=h;
        else if(h==((c.heading+2u)&3u)){
            std::swap(c.a,c.b);c.t=1.f-c.t;c.heading=h;c.speed=0.f;
        }
        c.fuel_ticks+=fuel_per_coal;dirty_=true;return true;
    }
    const Cart* hauling(const std::shared_ptr<Block_Entity>& cargo)const noexcept{
        if(!cargo)return nullptr;
        for(const auto& c:carts_)if(c.cargo==cargo)return &c;
        return nullptr;
    }

    std::optional<Hit> aim(glm::vec3 eye,glm::vec3 ray,float reach)const{
        if(!(reach>0.f))return {};
        std::optional<Hit> result;
        for(std::size_t i=0;i<carts_.size();++i){
            const auto centre=carts_[i].position()+glm::vec3(0,.24f,0);
            const auto offset=eye-centre;
            const float p=glm::dot(offset,ray),d=p*p-glm::dot(offset,offset)+.61f*.61f;
            if(d<0.f)continue;
            const float at=std::max(0.f,-p-std::sqrt(d));
            if(p>0.f&&glm::dot(offset,offset)>.61f*.61f)continue;
            if(at<=reach&&(!result||at<result->distance))result=Hit{i,at};
        }
        return result;
    }

    template<class Read,class Meta=Powered_Rail::No_Metadata>
    void tick(glm::vec3 near,Input input,Read&& read,const Meta& meta={}){
        constexpr float speed_max=6.f,dt=.05f;
        for(std::size_t i=0;i<carts_.size();++i){
            auto& c=carts_[i];
            c.previous=c.position();
            const bool ridden=rider_&&*rider_==i;
            if(c.cargo && !ridden){
                const auto d=c.previous-near;
                const auto horizontal=glm::vec3(d.x,0,d.z);
                const auto dist2=glm::dot(horizontal,horizontal);
                if(std::abs(d.y)<.85f && dist2>.04f && dist2<1.0f && glm::dot(horizontal,input.walk)>.12f){
                    const auto h=heading_for(input.walk);
                    if(!c.moving()){
                        if(next_track(c.a,h,read,c.hopper,meta,true)){c.heading=h;c.speed=std::max(c.speed,2.8f);}
                    }else if(glm::dot(c.direction(),input.walk)>.4f)c.speed=std::max(c.speed,2.8f);
                }
            }
            const bool powered=c.engine&&c.fuel_ticks>0;
            if(!ridden&&glm::distance(near,c.previous)>96.f)continue;
            const auto bearing=c.t<.5f?c.a:c.b;
            const auto rail=read(bearing);
            const bool drive=rail==Block_Types::Powered_Rail_On,brake=rail==Block_Types::Powered_Rail;
            if(!ridden&&c.speed<=0.f&&!powered&&!drive)continue;
            if(!track(c.a,read,c.hopper,bool(c.cargo))||!track(c.b,read,c.hopper,bool(c.cargo))){stop(c);continue;}
            if(powered){--c.fuel_ticks;dirty_=true;}
            const float throttle=ridden?std::clamp(input.forward,-1.f,1.f):0.f;
            if(ridden&&std::abs(throttle)>.01f&&(throttle<0.f)!=reverse_){
                if(c.speed>.15f){c.speed=std::max(0.f,c.speed-.55f);dirty_=true;continue;}
                if(c.moving()){std::swap(c.a,c.b);c.t=1.f-c.t;}
                c.heading=(c.heading+2u)&3u;
                reverse_=throttle<0.f;
            }
            const float grade=c.moving()?float(c.b.y-c.a.y):0.f;
            const float old=c.speed;
            if(powered)c.speed+=.30f-.13f*grade;
            else if(std::abs(throttle)>.01f)c.speed+=.32f*std::abs(throttle)-.10f*grade;
            else if(!drive)c.speed-=.10f+.11f*grade;
            if(drive){
                if(c.moving()||c.speed>.01f)c.speed+=.36f-.10f*grade;
                else{
                    const auto tag=meta(bearing);
                    const unsigned axis=tag==255u?(c.heading&1u):Powered_Rail::axis(tag);
                    const auto a=read(bearing+directions[axis]);
                    const auto b=read(bearing+directions[axis+2u]);
                    if(a&&b){
                        const bool wall_a=get_block_props(*a).is_solid,wall_b=get_block_props(*b).is_solid;
                        if(wall_a!=wall_b){c.heading=wall_a?axis+2u:axis;c.speed=.40f;}
                    }
                }
            }else if(brake&&std::abs(throttle)<=.01f){
                c.speed=c.speed<.6f?0.f:c.speed*.5f;
            }
            c.speed=std::clamp(c.speed,0.f,c.engine?3.8f:speed_max);
            if(c.speed!=old)dirty_=true;
            if(c.speed<=0.f)continue;
            float distance=c.speed*dt;
            // A tick is < one cell at max speed. A second iteration may cross
            // the rest of the previous segment; never scan a line of chunks.
            for(unsigned step=0;step<3&&distance>.0001f;++step){
                if(!c.moving()){
                    const unsigned h=c.heading;
                    const unsigned left=(h+3u)&3u,right=(h+1u)&3u;
                    auto order=std::array<unsigned,3>{h,left,right};
                    if(ridden&&input.strafe<-.5f)order={left,h,right};
                    if(ridden&&input.strafe>.5f)order={right,h,left};
                    std::optional<glm::ivec3> next;
                    for(const auto candidate:order)if(auto q=next_track(c.a,candidate,read,c.hopper,meta,bool(c.cargo))){
                        c.heading=candidate;next=q;break;
                    }
                    if(!next){stop(c);break;}
                    c.b=*next;c.t=0.f;
                }
                const float length=glm::length(glm::vec3(c.b-c.a));
                const float fraction=std::min(1.f,c.t+distance/length);
                const auto target=glm::mix(glm::vec3(c.a),glm::vec3(c.b),fraction)+glm::vec3(.5f,.08f,.5f);
                if(auto other=obstruction(target,i,.85f)){
                    auto& load=carts_[*other];
                    const auto forward=c.direction();
                    // The engine may impart motion only to a freight cart in
                    // front, never overlap it or drag a cart backwards.
                    if(powered&&load.cargo&&glm::dot(load.position()-c.position(),forward)>.30f&&
                       (!load.moving()||glm::dot(load.direction(),forward)>.55f)){
                        if(!load.moving())load.heading=c.heading;
                        load.speed=std::max(load.speed,c.speed);
                        dirty_=true;
                    }else stop(c);
                    break;
                }
                distance-=(fraction-c.t)*length;
                c.t=fraction;dirty_=true;
                if(c.t>=1.f){c.a=c.b;c.t=0.f;}
            }
        }
    }

    // Immediate placement is visible to a later dropper pulse in the same tick.
    template<class Read>
    Block_Entity* cargo_at(glm::ivec3 p,Read&& read) {
        for(auto& cart:carts_)if(cart.cargo&&(cart.t<.5f?cart.a:cart.b)==p&&
                                track(p,read,cart.hopper,true))
            return cart.cargo.get();
        return nullptr;
    }

    // Loading hardware can read both cargo types. Only hopper carts can
    // collect autonomously, and an activator cannot lock a hopper below them.
    template<class Read,class Visit>
    void visit_cargo(Read&& read,Visit&& visit) {
        for(auto& c:carts_)if(c.cargo){
            const auto cell=c.t<.5f?c.a:c.b;
            if(track(cell,read,c.hopper,true))visit(cell,c);
        }
    }
    template<class Read,class Visit>
    void visit_collectors(Read&& read,Visit&& visit) {
        for(auto& c:carts_)if(c.hopper){
            const auto cell=c.t<.5f?c.a:c.b;
            if(track(cell,read,true))visit(cell,c);
        }
    }
    template<class Read,class Collect>
    void collect(Read&& read,Collect&& transfer){
        visit_collectors(read,[&](glm::ivec3 cell,Cart& c){
            const auto rail=read(cell);
            if(rail&&Activator_Rail::is(*rail)){
                const bool disabled=*rail==Block_Types::Activator_Rail_On;
                if(disabled!=c.collector_disabled){c.collector_disabled=disabled;dirty_=true;}
            }
            if(c.collector_disabled)return;
            if(c.collect_cooldown){
                --c.collect_cooldown;dirty_=true;
                if(c.collect_cooldown)return;
            }
            if(transfer(cell,*c.cargo)){c.collect_cooldown=hopper_delay;dirty_=true;}
        });
    }

    void reset(){*this=Rail_Carts{};}
    bool open(const std::filesystem::path& file){
        reset();std::error_code ec;
        if(!std::filesystem::exists(file,ec))return ready_=!ec;
        const auto n=std::filesystem::file_size(file,ec);
        if(ec||n>max_carts*(max_cargo_bytes+256u)+4096u)return ready_=false;
        std::ifstream in(file,std::ios::binary);
        if(!in||!read(in))return ready_=false;
        return true;
    }
    void write(std::ostream& out)const{
        out<<"OPTICRAFT_RAIL_CARTS 5\n"<<carts_.size()<<'\n'<<std::setprecision(9);
        for(const auto& c:carts_){
            std::string payload;
            if(c.cargo){
                if(c.cargo->slots.size()!=(c.hopper?5u:Block_Entity_Slots::chest)){out.setstate(std::ios::failbit);return;}
                for(const auto& stack:c.cargo->slots)
                    if(!World_Transaction::item_codec_detail::put_stack(payload,stack)){out.setstate(std::ios::failbit);return;}
                if(payload.size()>max_cargo_bytes){out.setstate(std::ios::failbit);return;}
            }
            out<<c.a.x<<' '<<c.a.y<<' '<<c.a.z<<' '<<c.b.x<<' '<<c.b.y<<' '<<c.b.z<<' '<<c.t<<' '<<c.heading<<' '<<payload.size()<<' '<<int(c.engine)<<' '<<c.fuel_ticks<<' '<<int(c.hopper)<<' '<<c.collect_cooldown<<' '<<int(c.collector_disabled)<<'\n';
            if(!payload.empty()){out.write(payload.data(),static_cast<std::streamsize>(payload.size()));out.put('\n');}
        }
    }
    bool read(std::istream& in){
        std::string magic;unsigned version=0,n=0;
        if(!(in>>magic>>version>>n)||magic!="OPTICRAFT_RAIL_CARTS"||(version<1||version>5)||n>max_carts)return false;
        std::vector<Cart> out;out.reserve(n);
        for(unsigned i=0;i<n;++i){
            Cart c;
            if(!(in>>c.a.x>>c.a.y>>c.a.z>>c.b.x>>c.b.y>>c.b.z>>c.t>>c.heading)||
               !valid(c.a)||!valid(c.b)||!std::isfinite(c.t)||c.t<0.f||c.t>1.f||c.heading>3)return false;
            const auto d=c.b-c.a;
            if(c.moving()){
                if(d.x!=directions[c.heading].x||d.z!=directions[c.heading].z||std::abs(d.y)>1)return false;
            }else if(c.t!=0.f)return false;
            if(version>=2){
                size_t bytes=0;unsigned engine=0;
                if(!(in>>bytes)||bytes>max_cargo_bytes)return false;
                if(version>=3 && (!(in>>engine>>c.fuel_ticks)||engine>1||
                    c.fuel_ticks>max_fuel||(!engine&&c.fuel_ticks)||(engine&&bytes)))return false;
                c.engine=engine!=0;
                unsigned hopper=0;
                if(version>=4&&(!(in>>hopper>>c.collect_cooldown)||hopper>1||
                    c.collect_cooldown>saved_hopper_cooldown_max||(!hopper&&c.collect_cooldown)||(hopper&&(!bytes||engine))))return false;
                c.hopper=hopper!=0;
                c.collect_cooldown=std::min(c.collect_cooldown,hopper_delay);
                unsigned disabled=0;
                if(version>=5&&(!(in>>disabled)||disabled>1||(disabled&&!c.hopper)))return false;
                c.collector_disabled=disabled!=0;
                if(in.get()!='\n')return false;
                if(bytes){
                    std::string payload(bytes,'\0');
                    if(!in.read(payload.data(),static_cast<std::streamsize>(bytes))||in.get()!='\n')return false;
                    c.cargo=std::make_shared<Block_Entity>(Block_Entity::make(c.hopper?Block_Entity_Type::Hopper:Block_Entity_Type::Chest));
                    World_Transaction::detail::Reader reader{payload};
                    for(auto& stack:c.cargo->slots)
                        if(!World_Transaction::item_codec_detail::get_stack(reader,stack))return false;
                    if(!reader.remaining.empty())return false;
                }
            }
            c.previous=c.position();out.push_back(std::move(c));
        }
        in>>std::ws;if(in.bad()||!in.eof())return false;
        carts_=std::move(out);dirty_=false;ready_=true;dismount();return true;
    }
private:
    static bool valid(glm::ivec3 p){
        return p.x>=-8'000'000&&p.x<=8'000'000&&p.z>=-8'000'000&&p.z<=8'000'000&&
            p.y>Config::world_min_y&&p.y<Config::world_max_y;
    }
    std::optional<std::size_t> obstruction(glm::vec3 p,std::size_t ignore,float radius)const{
        std::optional<std::size_t> best;float best2=radius*radius;
        for(std::size_t i=0;i<carts_.size();++i)if(i!=ignore){
            auto d=p-carts_[i].position();
            const auto dist2=glm::dot(d,d);
            if(dist2<best2){best2=dist2;best=i;}
        }
        return best;
    }
    bool crowded(glm::vec3 p,std::size_t ignore,float radius)const{return obstruction(p,ignore,radius).has_value();}
    void stop(Cart& c){if(c.speed!=0.f){c.speed=0.f;dirty_=true;}}
    std::vector<Cart> carts_;
    std::optional<std::size_t> rider_;
    bool reverse_=false,ready_=true,dirty_=false;
};
