#pragma once
#include "utils/text/Utf8.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <string>
#include <glm/glm.hpp>

namespace Sign_Text {
using Lines=std::array<std::string,4>;
using Key=std::array<int,3>;
inline constexpr size_t line_limit=15,record_limit=16384,visible_limit=128;
inline Key key(glm::ivec3 p){return {p.x,p.y,p.z};}
inline bool valid_line(const std::string& text){
    if(text.size()>4*line_limit)return false;
    size_t n=0;
    for(size_t i=0;i<text.size();){
        const size_t start=i;
        const auto cp=Utf8::next(text,i);
        if(!Utf8::is_supported_by_font(cp)||++n>line_limit)return false;
        std::string canonical;Utf8::append(canonical,cp);
        if(text.compare(start,i-start,canonical)!=0)return false;
    }
    return true;
}
inline bool filled(const Lines& lines){
    return std::any_of(lines.begin(),lines.end(),[](const auto& line){return !line.empty();});
}
struct Visual {
    glm::ivec3 p{};
    Lines lines{};
    uint8_t facing=0;
    bool hanging=false;
    float packedLight=0.f;
};
class Store {
public:
    void reset(){records_.clear();ready_=true;dirty_=false;}
    const Lines* get(glm::ivec3 p) const{
        const auto it=records_.find(key(p));return it==records_.end()?nullptr:&it->second;
    }
    bool set(glm::ivec3 p,const Lines& lines){
        if(!ready_||!bounded(key(p))||!std::all_of(lines.begin(),lines.end(),valid_line))return false;
        if(!filled(lines)){erase(p);return true;}
        const auto pos=key(p);
        if(auto it=records_.find(pos);it!=records_.end()){
            if(it->second==lines)return true;
            Lines safe=lines;it->second=std::move(safe);
        }else if(records_.size()<record_limit) records_.emplace(pos,lines);
        else return false;
        dirty_=true;return true;
    }
    void erase(glm::ivec3 p){if(records_.erase(key(p)))dirty_=true;}
    bool available() const noexcept{return ready_;}
    bool dirty() const noexcept{return dirty_;}
    void clean() noexcept{dirty_=false;}
    template<class Visit> void nearby(glm::ivec3 c,int r,Visit&& visit)const{
        std::size_t shown=0;
        for(auto it=records_.lower_bound({c.x-r,-10000,-16000001});it!=records_.end()&&it->first[0]<=c.x+r;++it){
            const auto& k=it->first;
            if(std::abs(k[1]-c.y)>r||std::abs(k[2]-c.z)>r)continue;
            if(visit(glm::ivec3(k[0],k[1],k[2]),it->second)&&++shown>=visible_limit)break;
        }
    }
    bool open(const std::filesystem::path& file){
        reset();std::error_code ec;
        if(!std::filesystem::exists(file,ec))return ready_=!ec;
        if(std::filesystem::file_size(file,ec)>record_limit*320u+64u||ec)return ready_=false;
        std::ifstream in(file,std::ios::binary);
        return ready_=in&&read(in);
    }
    void write(std::ostream& out)const{
        out<<"OC_SIGN_TEXT 1\n"<<records_.size()<<'\n';
        for(const auto& [p,lines]:records_){
            out<<p[0]<<' '<<p[1]<<' '<<p[2];
            for(const auto& l:lines)out<<' '<<std::quoted(l);
            out<<'\n';
        }
    }
    bool read(std::istream& in){
        std::string magic;size_t count=0;unsigned ver=0;
        if(!(in>>magic>>ver>>count)||magic!="OC_SIGN_TEXT"||ver!=1||count>record_limit)return false;
        std::map<Key,Lines> next;
        for(size_t i=0;i<count;++i){
            Key pos;Lines lines;
            if(!(in>>pos[0]>>pos[1]>>pos[2])||!bounded(pos))return false;
            for(auto& line:lines){
                in>>std::ws;if(in.peek()!='"'||!(in>>std::quoted(line))||!valid_line(line))return false;
            }
            if(!filled(lines)||!next.emplace(pos,std::move(lines)).second)return false;
        }
        in>>std::ws;if(!in.eof()||in.bad())return false;
        records_.swap(next);dirty_=false;ready_=true;return true;
    }
private:
    static bool bounded(Key p){
        return p[0]>=-16000000&&p[0]<=16000000&&p[2]>=-16000000&&p[2]<=16000000&&p[1]>=-8192&&p[1]<=8192;
    }
    bool ready_=true,dirty_=false;
    std::map<Key,Lines> records_;
};
struct Draft {
    glm::ivec3 p{};
    Lines lines{};
    int row=0;
    void step(int delta){row=std::clamp(row+delta,0,3);}
    void add(char32_t c){
        if(Utf8::is_supported_by_font(c)&&Utf8::length(lines[row])<line_limit)Utf8::append(lines[row],c);
    }
    void backspace(){Utf8::pop_back(lines[row]);}
};
}
