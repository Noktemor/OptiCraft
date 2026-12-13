#pragma once
#include "utils/configs/Config_World.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <cstddef>
#include <istream>
#include <limits>
#include <map>
#include <optional>
#include <ostream>
#include <string>
#include <utility>

// World-owner journal. Missing chunks are not failures of the primary edit.
// Store coordinates, not pointers or procedural fallback values. The journal
// is part of the dimension checkpoint alongside chunks and physical drops.
class Deferred_Break_Effects {
public:
    using Key=std::array<int,4>; // changed support x/y/z, neighbour index (6 = gravity)
    static constexpr size_t checks_per_tick=64;
    enum class Result { Done, Waiting, Retry };

    bool admit(glm::ivec3 p,int index,bool drops) noexcept {
        const Key key{p.x,p.y,p.z,index};
        if(!valid(key))return false;
        try { m_pending.insert_or_assign(key,drops);return true; }
        catch (...) { return false; }
    }
    template<class Apply>
    size_t retry(Apply&& apply,size_t budget=checks_per_tick) noexcept {
        const size_t visits=std::min(budget,m_pending.size());
        for(size_t i=0;i<visits;++i){
            auto it=m_cursor?m_pending.upper_bound(*m_cursor):m_pending.begin();
            if(it==m_pending.end())it=m_pending.begin();
            if(it==m_pending.end())break;
            m_cursor=it->first;
            try {
                const auto& k=it->first;
                if(apply(glm::ivec3(k[0],k[1],k[2]),k[3],it->second)==Result::Done)
                    m_pending.erase(it);
            } catch (...) {} // keep the entry; unrelated keys still receive service
        }
        if(m_pending.empty())m_cursor.reset();
        return visits;
    }
    size_t size() const noexcept{return m_pending.size();}
    void clear() noexcept {m_pending.clear();m_cursor.reset();}
    void save(std::ostream& out) const {
        out<<"OC_DEFERRED_BREAK 1 "<<m_pending.size()<<'\n';
        for(const auto& [k,drops]:m_pending)
            out<<k[0]<<' '<<k[1]<<' '<<k[2]<<' '<<k[3]<<' '<<int(drops)<<'\n';
    }
    bool load(std::istream& in) noexcept {
        try {
            std::string magic;int version=0;size_t n=0;
            if(!(in>>magic>>version>>n)||magic!="OC_DEFERRED_BREAK"||version!=1)return false;
            Deferred_Break_Effects staged;
            for(size_t i=0;i<n;++i){
                Key k{};int drops=-1;
                if(!(in>>k[0]>>k[1]>>k[2]>>k[3]>>drops)||!valid(k)||(drops!=0&&drops!=1))return false;
                if(!staged.m_pending.emplace(k,drops!=0).second)return false;
            }
            in>>std::ws;
            if(in.bad()||!in.eof())return false;
            m_pending.swap(staged.m_pending);m_cursor.reset();return true;
        } catch (...) {return false;}
    }
private:
    static bool valid(const Key& k) noexcept {
        // Leave room for neighbour and support coordinate arithmetic.
        constexpr int lo=std::numeric_limits<int>::min()+2,hi=std::numeric_limits<int>::max()-2;
        return k[0]>=lo&&k[0]<=hi&&k[2]>=lo&&k[2]<=hi&&
            k[1]>=Config::world_min_y&&k[1]<=Config::world_max_y&&k[3]>=0&&k[3]<=6;
    }
    std::map<Key,bool> m_pending;
    std::optional<Key> m_cursor;
};
