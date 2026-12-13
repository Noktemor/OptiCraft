#pragma once
#include "world/storage/Inventory_Codec.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <iomanip>
#include <vector>

class Armor_Stands {
public:
    struct Stand {
        glm::ivec3 cell{};
        uint8_t facing=0;
        std::array<Item_Stack,4> gear{};
        glm::vec3 base()const{return glm::vec3(cell)+glm::vec3(.5f,0,.5f);}
    };
    struct Hit {size_t index;float distance;unsigned region;};
    static constexpr unsigned limit=384;
    static constexpr std::array<glm::vec3,4> directions{{{0,0,-1},{1,0,0},{0,0,1},{-1,0,0}}};

    static uint8_t facing_for(glm::vec3 look){
        const auto x=-look.x,z=-look.z;
        return std::abs(x)>std::abs(z)?(x>0?1:3):(z>0?2:0);
    }
    static std::optional<unsigned> gear_slot(Block_Types type){
        if(type==Block_Types::Air)return {};
        const auto slot=unsigned(get_block_props(type).armor_slot);
        return slot>=1&&slot<=4?std::optional<unsigned>(slot-1):std::nullopt;
    }
    static unsigned region(float height){return height>=1.40f?0:height>=.87f?1:height>=.34f?2:3;}
    const auto& stands()const{return stands_;}
    bool available()const{return ready_;}
    bool dirty()const{return dirty_;}
    void clean(){dirty_=false;}
    bool occupied(glm::ivec3 p)const{
        for(const auto& s:stands_)if(s.cell.x==p.x&&s.cell.z==p.z&&std::abs(s.cell.y-p.y)<2)return true;
        return false;
    }
    enum class Placement { Ready, Blocked, Waiting };
    template<class Read,class Body>
    Placement check_placement(glm::ivec3 p,Read&& read,Body&& body_intersects)const{
        if(!ready_||!valid(p)||stands_.size()>=limit||occupied(p))return Placement::Blocked;
        const glm::ivec3 up{0,1,0};
        const auto feet=read(p),head=read(p+up),floor=read(p-up);
        if(!feet||!head||!floor)return Placement::Waiting;
        const auto& support=get_block_props(*floor);
        if(*feet!=Block_Types::Air||*head!=Block_Types::Air||!support.is_solid||
           support.shape!=Block_Shape::None||body_intersects(p)||body_intersects(p+up))
            return Placement::Blocked;
        return Placement::Ready;
    }
    static uint8_t outlet_facing(uint8_t meta){
        const auto dir=meta&7u;
        return static_cast<uint8_t>(dir<4u?dir:0u);
    }
    bool place(glm::ivec3 p,uint8_t facing){
        if(!ready_||!valid(p)||facing>3||stands_.size()>=limit||occupied(p))return false;
        stands_.push_back({p,facing,{}});dirty_=true;return true;
    }
    bool equip(size_t i,unsigned part,Item_Stack prepared){
        if(i>=stands_.size()||part>=4||prepared.count!=1||gear_slot(prepared.type)!=part||
           prepared.coffer||!World_Transaction::item_codec_detail::valid(prepared)||!stands_[i].gear[part].is_empty())return false;
        stands_[i].gear[part]=std::move(prepared);dirty_=true;return true;
    }
    bool equip_in_cell(glm::ivec3 cell,Item_Stack& source){
        if(!ready_||source.is_empty())return false;
        const auto part=gear_slot(source.type);
        if(!part)return false;
        for(size_t i=0;i<stands_.size();++i){
            const auto& stand=stands_[i];
            // Горизонтальный хитбокс внутри одной клетки, высота 1.79.
            if(stand.cell.x!=cell.x||stand.cell.z!=cell.z||
               (cell.y!=stand.cell.y&&cell.y!=stand.cell.y+1)||!stand.gear[*part].is_empty())continue;
            auto piece=source;piece.count=1;
            if(!equip(i,*part,std::move(piece)))return false;
            if(--source.count<=0)source={};
            return true;
        }
        return false;
    }
    template<class Publish>
    bool take(size_t i,unsigned part,Publish&& give){
        if(i>=stands_.size()||part>=4)return false;
        auto& item=stands_[i].gear[part];
        if(item.is_empty()||!give(item))return false;
        item={};dirty_=true;return true;
    }
    bool erase(size_t i){if(i>=stands_.size())return false;stands_.erase(stands_.begin()+i);dirty_=true;return true;}
    std::optional<Hit> aim(glm::vec3 eye,glm::vec3 dir,float reach)const{
        std::optional<Hit> hit;
        for(size_t n=0;n<stands_.size();++n){
            const auto p=stands_[n].base();
            const auto lo=p-glm::vec3(.35f,0,.33f),hi=p+glm::vec3(.35f,1.79f,.33f);
            float near=0,far=hit?hit->distance:reach;
            for(int i=0;i<3&&near<=far;++i){
                if(std::abs(dir[i])<1e-6f){if(eye[i]<lo[i]||eye[i]>hi[i])far=-1;continue;}
                const float a=(lo[i]-eye[i])/dir[i],b=(hi[i]-eye[i])/dir[i];
                near=std::max(near,std::min(a,b));far=std::min(far,std::max(a,b));
            }
            if(near<=far)hit=Hit{n,near,region(eye.y+near*dir.y-p.y)};
        }
        return hit;
    }
    void reset(){*this=Armor_Stands{};}
    bool open(const std::filesystem::path& path){
        reset();std::error_code ec;
        if(!std::filesystem::exists(path,ec))return ready_=!ec;
        if(std::filesystem::file_size(path,ec)>400*1024u||ec)return ready_=false;
        std::ifstream in(path);return ready_=bool(in)&&read(in);
    }
    void write(std::ostream& out)const{
        static constexpr char digits[]="0123456789abcdef";
        out<<"OPTICRAFT_ARMOR_STANDS 1\n"<<stands_.size()<<'\n';
        for(const auto& s:stands_){
            out<<s.cell.x<<' '<<s.cell.y<<' '<<s.cell.z<<' '<<unsigned(s.facing);
            for(const auto& gear:s.gear){
                out<<' ';
                if(gear.is_empty()){out<<'-';continue;}
                const auto encoded=World_Transaction::item_bytes(gear);
                if(!encoded){out.setstate(std::ios::failbit);return;}
                for(unsigned char b:*encoded){out.put(digits[b>>4]);out.put(digits[b&15]);}
            }
            out<<'\n';
        }
    }
    bool read(std::istream& in){
        std::string header;unsigned version=0,n=0;
        if(!(in>>std::setw(32)>>header>>version>>n)||header!="OPTICRAFT_ARMOR_STANDS"||version!=1||n>limit)return false;
        std::vector<Stand> staged;staged.reserve(n);
        const auto nibble=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};
        for(unsigned i=0;i<n;++i){
            Stand s;unsigned facing;
            if(!(in>>s.cell.x>>s.cell.y>>s.cell.z>>facing)||!valid(s.cell)||facing>3)return false;
            if(std::ranges::any_of(staged,[&](const auto& prior){
                return prior.cell.x==s.cell.x&&prior.cell.z==s.cell.z&&std::abs(prior.cell.y-s.cell.y)<2;
            }))return false;
            s.facing=uint8_t(facing);
            for(unsigned part=0;part<4;++part){
                std::string input;if(!(in>>std::setw(225)>>input))return false;
                if(input=="-")continue;
                if(input.empty()||input.size()>224||(input.size()&1u))return false;
                std::string bytes;bytes.reserve(input.size()/2);
                for(size_t y=0;y<input.size();y+=2){
                    const int a=nibble(input[y]),b=nibble(input[y+1]);if(a<0||b<0)return false;
                    bytes.push_back(char(16*a+b));
                }
                auto v=World_Transaction::item_state(bytes);
                if(!v||v->count!=1||gear_slot(v->type)!=part||v->coffer)return false;
                s.gear[part]=std::move(*v);
            }
            staged.push_back(std::move(s));
        }
        in>>std::ws;if(in.bad()||!in.eof())return false;
        stands_=std::move(staged);dirty_=false;ready_=true;return true;
    }
private:
    static bool valid(glm::ivec3 p){
        return p.x>=-8'000'000&&p.x<=8'000'000&&p.z>=-8'000'000&&p.z<=8'000'000&&
               p.y>Config::world_min_y&&p.y<Config::world_max_y;
    }
    std::vector<Stand> stands_;
    bool dirty_=false,ready_=true;
};
