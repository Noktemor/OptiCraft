#pragma once
#include "world/storage/Coffer_Payload.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <vector>

class Item_Frames {
public:
    static constexpr unsigned limit=512;
    static constexpr uint8_t motifs=3,art_count=21;
    // IDs 1..9 retain their old 1x1, 2x1, 2x2 meaning.
    static constexpr std::array<unsigned,7> widths{1,2,2,1,4,4,4},heights{1,1,2,2,2,3,4};
    static constexpr unsigned art_width(uint8_t art){return art&&art<=art_count?widths[(art-1)/motifs]:1;}
    static constexpr unsigned art_height(uint8_t art){return art&&art<=art_count?heights[(art-1)/motifs]:1;}
    static constexpr uint8_t art_motif(uint8_t art){return art?uint8_t((art-1)%motifs+1):0;}
    static constexpr float frame_radius=.352f,art_radius=.46f;
    static constexpr std::array<glm::ivec3,4> normals{{{0,0,-1},{1,0,0},{0,0,1},{-1,0,0}}};
    struct Frame {
        glm::ivec3 support{};
        uint8_t side=0,angle=0;
        Item_Stack item{};
        uint8_t art=0; // zero is a normal frame, 1..art_count a painting
        Block_Types drop()const{return art?Block_Types::Wall_Art:Block_Types::Item_Frame;}
        float radius_x()const{return art?art_radius+.5f*float(art_width(art)-1):frame_radius;}
        float radius_y()const{return art?art_radius+.5f*float(art_height(art)-1):frame_radius;}
        glm::ivec3 tangent() const {const auto n=normals[side];return {n.z,0,-n.x};}
        template<class Check> bool each_support(Check&& check)const{
            const auto r=tangent();
            for(unsigned y=0;y<art_height(art);++y)for(unsigned x=0;x<art_width(art);++x)
                if(!check(support+r*int(x)+glm::ivec3(0,int(y),0)))return false;
            return true;
        }
        bool covers(glm::ivec3 p)const{
            const auto d=p-support,n=normals[side],r=tangent();
            const int right=d.x*r.x+d.z*r.z;
            return d.x*n.x+d.z*n.z==0&&right>=0&&right<int(art_width(art))&&d.y>=0&&d.y<int(art_height(art));
        }
        glm::ivec3 cell()const{return support+normals[side];}
        glm::vec3 center()const{return glm::vec3(support)+glm::vec3(.5f)+glm::vec3(normals[side])*.543f+glm::vec3(tangent())*(.5f*float(art_width(art)-1))+glm::vec3(0,.5f*float(art_height(art)-1),0);}
    };
    struct Hit {size_t index;float distance;};
    static std::optional<uint8_t> face(glm::ivec3 normal){
        for(uint8_t i=0;i<4;++i)if(normals[i]==normal)return i;
        return {};
    }
    bool can_place(glm::ivec3 support,uint8_t side,uint8_t art=0)const{
        if(!ready_||!valid(support)||side>=4||art>art_count||frames_.size()>=limit)return false;
        const Frame f{support,side,0,{},art};
        return f.each_support([&](auto p){return valid(p)&&valid(p+normals[side])&&!occupied(frames_,p,side);});
    }
    struct Art_Placement {glm::ivec3 anchor{};uint8_t art=0;};
    // The clicked support may be anywhere inside the selected painting.
    // Try larger sizes first, using only already resident free support cells.
    template<class Check>
    std::optional<Art_Placement> find_art(glm::ivec3 clicked,uint8_t side,bool small_only,Check&& support_ok)const{
        if(side>=4||!valid(clicked))return {};
        const Frame sample{clicked,side};
        const auto right=sample.tangent();
        for(const uint8_t art:{uint8_t(19),uint8_t(16),uint8_t(13),uint8_t(7),uint8_t(4),uint8_t(10),uint8_t(1)}){
            if(small_only&&art!=1)continue;
            for(unsigned dy=0;dy<art_height(art);++dy)for(unsigned dx=0;dx<art_width(art);++dx){
                const auto anchor=clicked-right*int(dx)-glm::ivec3(0,int(dy),0);
                const Frame f{anchor,side,0,{},art};
                if(can_place(anchor,side,art)&&f.each_support(support_ok))return Art_Placement{anchor,art};
            }
        }
        return {};
    }
    bool place(glm::ivec3 support,uint8_t side,uint8_t art=0){
        if(!can_place(support,side,art))return false;
        frames_.push_back({support,side,0,{},art});reindex();dirty_=true;return true;
    }
    bool next_art(size_t index){
        if(index>=frames_.size()||!frames_[index].art)return false;
        auto& f=frames_[index];f.art=uint8_t(((f.art-1)/motifs)*motifs+f.art%motifs+1);dirty_=true;return true;
    }
    bool display(size_t index,Item_Stack v){
        if(index>=frames_.size()||frames_[index].art||!frames_[index].item.is_empty()||v.is_empty()||
           v.count!=1||v.type==Block_Types::Item_Frame||!World_Transaction::item_codec_detail::valid(v))return false;
        auto& f=frames_[index];f.item=std::move(v);f.angle=0;dirty_=true;return true;
    }
    bool rotate(size_t index){
        if(index>=frames_.size()||frames_[index].item.is_empty())return false;
        auto& f=frames_[index];f.angle=(f.angle+1)&7u;dirty_=true;return true;
    }
    template<class Give>
    bool take(size_t index,Give&& give){
        if(index>=frames_.size()||frames_[index].item.is_empty()||!give(frames_[index].item))return false;
        auto& f=frames_[index];f.item={};f.angle=0;dirty_=true;return true;
    }
    bool erase(size_t index){
        if(index>=frames_.size())return false;
        frames_.erase(frames_.begin()+index);reindex();dirty_=true;return true;
    }
    std::optional<Hit> aim(glm::vec3 eye,glm::vec3 ray,float reach)const{
        std::optional<Hit> hit;
        for(size_t i=0;i<frames_.size();++i){
            const auto& f=frames_[i];const glm::vec3 normal(normals[f.side]);
            const auto denom=glm::dot(normal,ray);
            if(denom>=-1e-5f)continue; // one exposed side
            const auto center=f.center();
            const float at=glm::dot(center-eye,normal)/denom;
            if(at<0||at>reach||(hit&&at>=hit->distance))continue;
            const auto p=eye+at*ray-center;
            if(std::abs(p.y)<=f.radius_y()&&std::abs(glm::dot(p,glm::cross(glm::vec3(0,1,0),normal)))<=f.radius_x())
                hit=Hit{i,at};
        }
        return hit;
    }
    // From the support's far side: empty frame outputs zero, filled 1..8.
    std::optional<int> comparator_signal(glm::ivec3 support,glm::ivec3 outward) const {
        const auto side=face(outward);
        if(!ready_||!side)return {};
        const Frame* frame=find(support,*side);
        if(!frame||frame->art)return {};
        return frame->item.is_empty()?0:int(frame->angle)+1;
    }
    const auto& frames()const{return frames_;}
    bool available()const{return ready_;}
    bool dirty()const{return dirty_;}
    void clean(){dirty_=false;}
    void reset(){*this=Item_Frames{};}
    // Bounded rotation through nearby candidates; caller owns checking support and item publication.
    template<class Invalid,class Drop>
    unsigned audit(glm::vec3 player,Invalid&& invalid,Drop&& drop){
        unsigned removed=0;
        for(size_t checks=std::min<size_t>(24,frames_.size());checks&&!frames_.empty();--checks){
            cursor_%=frames_.size();
            const auto& f=frames_[cursor_];
            const auto d=f.center()-player;
            if(glm::dot(d,d)<=144.f&&invalid(f)&&drop(f)){erase(cursor_);++removed;continue;}
            ++cursor_;
        }
        return removed;
    }
    bool open(const std::filesystem::path& path){
        reset();std::error_code ec;
        if(!std::filesystem::exists(path,ec))return ready_=!ec;
        if(std::filesystem::file_size(path,ec)>4u*1024*1024||ec)return ready_=false;
        std::ifstream in(path);return ready_=bool(in)&&read(in);
    }
    void write(std::ostream& out)const{
        static constexpr char digits[]="0123456789abcdef";
        const bool art=std::ranges::any_of(frames_,[](const Frame& f){return f.art!=0;});
        out<<"OPTICRAFT_ITEM_FRAMES "<<(art?2:1)<<'\n'<<frames_.size()<<'\n';
        for(const auto& f:frames_){
            out<<f.support.x<<' '<<f.support.y<<' '<<f.support.z<<' '<<unsigned(f.side)<<' '<<unsigned(f.angle)<<' ';
            if(art)out<<unsigned(f.art)<<' ';
            if(f.item.is_empty()){out<<"-\n";continue;}
            const auto data=World_Transaction::item_bytes(f.item);
            if(!data){out.setstate(std::ios::failbit);return;}
            for(unsigned char c:*data){out.put(digits[c>>4]);out.put(digits[c&15]);}
            out<<'\n';
        }
    }
    bool read(std::istream& in){
        std::string magic;unsigned version,n;
        if(!(in>>std::setw(32)>>magic>>version>>n)||magic!="OPTICRAFT_ITEM_FRAMES"||(version!=1&&version!=2)||n>limit)return false;
        std::vector<Frame> staged;staged.reserve(n);
        constexpr size_t max_hex=Coffer_Payload::hex_limit+256;
        const auto nib=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};
        for(unsigned i=0;i<n;++i){
            Frame f;unsigned side,angle,art=0;std::string encoded;
            if(!(in>>f.support.x>>f.support.y>>f.support.z>>side>>angle)||(version==2&&!(in>>art))||
               !(in>>std::setw(max_hex+1)>>encoded)||art>art_count||
               !valid(f.support)||side>=4||angle>7)return false;
            f.side=uint8_t(side);f.angle=uint8_t(angle);f.art=uint8_t(art);
            if(!f.each_support([&](auto p){return valid(p)&&valid(p+normals[f.side])&&!occupied(staged,p,f.side);}))return false;
            if(encoded=="-"){if(angle)return false;}
            else{
                if(art||encoded.empty()||encoded.size()>max_hex||(encoded.size()&1u))return false;
                std::string raw;raw.reserve(encoded.size()/2);
                for(size_t j=0;j<encoded.size();j+=2){
                    const int a=nib(encoded[j]),b=nib(encoded[j+1]);if(a<0||b<0)return false;
                    raw.push_back(char(16*a+b));
                }
                auto item=World_Transaction::item_state(raw);
                if(!item||item->is_empty()||item->count!=1||item->type==Block_Types::Item_Frame)return false;
                f.item=std::move(*item);
            }
            staged.push_back(std::move(f));
        }
        in>>std::ws;if(in.bad()||!in.eof())return false;
        frames_=std::move(staged);reindex();cursor_=0;dirty_=false;ready_=true;return true;
    }
private:
    static bool valid(glm::ivec3 p){
        return p.x>=-8'000'000&&p.x<=8'000'000&&p.z>=-8'000'000&&p.z<=8'000'000&&
               p.y>=Config::world_min_y&&p.y<=Config::world_max_y;
    }
    static bool occupied(const std::vector<Frame>& v,glm::ivec3 p,uint8_t side){
        return std::ranges::any_of(v,[&](const auto& f){return f.side==side&&f.covers(p);});
    }
    using Lookup_Key=std::array<int,4>;
    static Lookup_Key identity(glm::ivec3 p,uint8_t face) {return {p.x,p.y,p.z,face};}
    static Lookup_Key identity(const Frame& f){return identity(f.support,f.side);}
    const Frame* find(glm::ivec3 support,uint8_t face) const {
        const auto key=identity(support,face);
        const auto end=ordered_.begin()+frames_.size();
        const auto it=std::lower_bound(ordered_.begin(),end,key,
            [&](uint16_t i,const auto& k){return identity(frames_[i])<k;});
        return it!=end&&identity(frames_[*it])==key?&frames_[*it]:nullptr;
    }
    void reindex() {
        const auto end=ordered_.begin()+frames_.size();
        for(uint16_t i=0;i<frames_.size();++i)ordered_[i]=i;
        std::sort(ordered_.begin(),end,[&](uint16_t a,uint16_t b){
            return identity(frames_[a])<identity(frames_[b]);
        });
    }
    std::vector<Frame> frames_;
    // Mutated only on place/erase/load. Inserting an item or changing its
    // angle keeps its index; each meter needs one bounded binary lookup.
    std::array<uint16_t,limit> ordered_{};
    size_t cursor_=0;
    bool dirty_=false,ready_=true;
};
