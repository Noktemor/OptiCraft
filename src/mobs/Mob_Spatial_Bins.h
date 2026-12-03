#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

// Flat reusable spatial index. Stable order inside a cell (original entity order).
// Build/read on simulation owner, no entity pointers or lifetime across batches.
class Mob_Spatial_Bins {
    static constexpr float cell=12.f;
    static constexpr std::size_t direct_limit=192;
    struct Entry { int x,z; std::size_t index; };
    std::vector<Entry> entries;
    static int coord(float p) { return static_cast<int>(std::floor(p/cell)); }
    static bool less(const Entry& a,const Entry& b) {
        if(a.x!=b.x) return a.x<b.x;
        if(a.z!=b.z) return a.z<b.z;
        return a.index<b.index;
    }
public:
    void clear() { entries.clear(); }
    void reserve(std::size_t n) { entries.reserve(n); }
    void add(float x,float z,std::size_t index) { entries.push_back({coord(x),coord(z),index}); }
    void finish() { if(entries.size()>direct_limit) std::sort(entries.begin(),entries.end(),less); }
    // Callback returns true to stop traversal. Exact geometry belongs to caller.
    template<class F> bool visit(float x,float z,float radius,F&& fn) const {
        if(entries.size()<=direct_limit) {
            for(const auto& e:entries) if(fn(e.index)) return true;
            return false;
        }
        const int xmin=coord(x-radius),xmax=coord(x+radius),zmin=coord(z-radius),zmax=coord(z+radius);
        for(int cx=xmin;cx<=xmax;++cx) {
            auto it=std::lower_bound(entries.begin(),entries.end(),Entry{cx,zmin,0},less);
            for(;it!=entries.end() && it->x==cx && it->z<=zmax;++it)
                if(fn(it->index)) return true;
        }
        return false;
    }
};
