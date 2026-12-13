#ifndef OPTICRAFT_CRYPT_EXPEDITIONS_H
#define OPTICRAFT_CRYPT_EXPEDITIONS_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Crypt_Expeditions {
using Point=std::array<int,3>;
using Site=std::array<int,2>;
inline constexpr int coordinate_limit=8'000'000;
inline constexpr std::size_t max_completed=256;
inline constexpr auto station_names=std::array{"Vestibule","Gallery","Archive"};

struct Route {
    Site site{};
    Point camp{};
    std::array<Point,3> stations{};
    Point spawner{};
    bool operator==(const Route&) const=default;
};
struct Run {
    Route route;
    unsigned lit=0;
    bool sealed=false;
    bool survival=true;
};

inline bool valid_position(const Point& point) {
    return std::ranges::all_of(point,[](int v){return v>=-coordinate_limit&&v<=coordinate_limit;});
}
inline bool near(const Point& p,const Point& centre,int horizontal,int vertical) {
    const int64_t dx=int64_t(p[0])-centre[0],dz=int64_t(p[2])-centre[2],dy=int64_t(p[1])-centre[1];
    return std::abs(dx)<=horizontal&&std::abs(dz)<=horizontal&&std::abs(dy)<=vertical&&
        dx*dx+dz*dz<=int64_t(horizontal)*horizontal;
}
inline bool valid(const Route& route) {
    if(!valid_position(route.camp)||!valid_position(route.spawner))return false;
    for(int i=0;i<3;++i){
        const auto& p=route.stations[i];
        if(!valid_position(p)||p[1]!=route.spawner[1]||p[1]<13||p[1]>121||!near(p,route.spawner,56,0)||
            int64_t(p[0])-int64_t(route.site[0])*256<0||int64_t(p[0])-int64_t(route.site[0])*256>=256||
            int64_t(p[2])-int64_t(route.site[1])*256<0||int64_t(p[2])-int64_t(route.site[1])*256>=256)return false;
        for(int j=0;j<i;++j)if(near(p,route.stations[j],8,0))return false;
    }
    return true;
}

class Ledger {
public:
    void reset() {*this=Ledger{};}
    bool open(const std::filesystem::path& file) {
        reset();
        std::error_code ec;
        const auto exists=std::filesystem::exists(file,ec);
        if(ec)return m_available=false;
        if(!exists)return true;
        auto bytes=std::filesystem::file_size(file,ec);
        if(ec||bytes>32*1024)return m_available=false;
        std::ifstream input(file);
        if(!input||!read(input))return m_available=false;
        return true;
    }
    bool available() const {return m_available;}
    bool dirty() const {return m_dirty;}
    void snapshot_written() {m_dirty=false;}
    const std::optional<Run>& active() const {return m_active;}
    std::size_t completed() const {return m_completed.size();}
    bool exhausted() const {return m_completed.size()==max_completed;}
    bool surveyed(Site site) const {
        return std::find(m_completed.begin(),m_completed.end(),site)!=m_completed.end();
    }
    bool start(Route route,bool survival) {
        if(!m_available||m_active||exhausted()||!valid(route)||surveyed(route.site))return false;
        m_active=Run{route,0,false,survival};
        m_dirty=true;
        return true;
    }
    bool abandon() {
        if(!m_active)return false;
        m_active.reset();m_dirty=true;
        return true;
    }
    void use_creative() {
        if(m_active&&m_active->survival){m_active->survival=false;m_dirty=true;}
    }
    bool light(unsigned i,Point player,bool torch) {
        if(!m_active||!torch||i>=3||(m_active->lit&(1u<<i))||
           !near(player,m_active->route.stations[i],3,1))return false;
        m_active->lit|=1u<<i;m_dirty=true;
        return true;
    }
    bool seal(Point player,bool cleared) {
        if(!m_active||!cleared||m_active->lit!=7u||m_active->sealed||
           !near(player,m_active->route.spawner,4,1))return false;
        m_active->sealed=true;m_dirty=true;
        return true;
    }
    std::optional<int> report(Point player) {
        if(!m_active||!m_active->sealed||!near(player,m_active->route.camp,10,3))return std::nullopt;
        const int xp=m_active->survival?24+int(std::min<std::size_t>(m_completed.size(),12))*2:0;
        m_completed.push_back(m_active->route.site);
        m_active.reset();m_dirty=true;
        return xp;
    }

    void write(std::ostream& out) const {
        out<<"OPTICRAFT_CRYPTS 1\n"<<m_completed.size()<<' '<<bool(m_active)<<'\n';
        for(const auto& s:m_completed)out<<s[0]<<' '<<s[1]<<'\n';
        if(const auto& a=m_active) {
            out<<a->route.site[0]<<' '<<a->route.site[1]<<' '<<a->lit<<' '<<a->sealed<<' '<<a->survival<<'\n';
            auto point=[&](const Point& p){out<<p[0]<<' '<<p[1]<<' '<<p[2]<<'\n';};
            point(a->route.camp);
            for(const auto& p:a->route.stations)point(p);
            point(a->route.spawner);
        }
    }
    bool read(std::istream& in) {
        Ledger candidate;
        std::string magic;
        unsigned version=0,has=0;
        std::size_t count=0;
        if(!(in>>magic>>version>>count>>has)||magic!="OPTICRAFT_CRYPTS"||version!=1||count>max_completed||has>1)return false;
        constexpr int site_limit=coordinate_limit/256+1;
        for(std::size_t i=0;i<count;++i){
            Site s{};
            if(!(in>>s[0]>>s[1])||s[0]<-site_limit||s[0]>site_limit||s[1]<-site_limit||s[1]>site_limit||
               candidate.surveyed(s))return false;
            candidate.m_completed.push_back(s);
        }
        if(has){
            Run a;
            unsigned sealed=0,survival=0;
            if(count==max_completed||!(in>>a.route.site[0]>>a.route.site[1]>>a.lit>>sealed>>survival)||
               a.lit>7u||sealed>1u||survival>1u||(sealed&&a.lit!=7u)||candidate.surveyed(a.route.site))return false;
            auto point=[&](Point& p){return bool(in>>p[0]>>p[1]>>p[2]);};
            if(!point(a.route.camp))return false;
            for(auto& p:a.route.stations)if(!point(p))return false;
            if(!point(a.route.spawner)||!valid(a.route))return false;
            a.sealed=sealed!=0;a.survival=survival!=0;
            candidate.m_active=a;
        }
        in>>std::ws;
        if(!in.eof()||in.bad())return false;
        *this=std::move(candidate);
        return true;
    }

private:
    std::optional<Run> m_active;
    std::vector<Site> m_completed;
    bool m_dirty=false,m_available=true;
};
} // namespace Crypt_Expeditions
#endif
