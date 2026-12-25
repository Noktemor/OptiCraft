#pragma once
#include "world/logic/Piston_Motion.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

// Independent collision approximation for an instantaneous one-cell piston move.
// Coordinates refer to physical AABBs, not animated model bounds. All body moves
// are staged and applied only after the entire block move has been accepted.
namespace Piston_Entities {
struct Box { glm::vec3 lo,hi; };
inline Box feet_box(glm::vec3 p,float radius,float height){
    return {p-glm::vec3(radius,0,radius),p+glm::vec3(radius,height,radius)};
}
inline bool overlaps(const Box& a,const Box& b){
    constexpr float eps=.0001f;
    for(int i=0;i<3;++i)if(a.hi[i]<=b.lo[i]+eps||a.lo[i]>=b.hi[i]-eps)return false;
    return true;
}
struct Push { glm::vec3 delta{0}; bool slime=false; };
class Sweep {
public:
    Sweep(const std::vector<Moving_Cell>& cells,glm::ivec3 motion):m_motion(motion){
        if(cells.empty())return;
        const glm::vec3 d(motion);
        for(const auto& cell:cells){
            const glm::vec3 p(cell.source),q=p+d;
            const Box b{glm::min(p,q),glm::max(p,q)+glm::vec3(1)};
            if(m_cells.empty())m_bounds=b;
            else {m_bounds.lo=glm::min(m_bounds.lo,b.lo);m_bounds.hi=glm::max(m_bounds.hi,b.hi);}
            m_cells.push_back({b,cell.slime});
            if(cell.carries_top&&motion.y==0){
                m_top_supports.push_back(p);
                m_bounds.hi.y=std::max(m_bounds.hi.y,p.y+1.f+2*k_support_tolerance);
            }
        }
    }
    Push displacement(const Box& body) const {
        if(m_cells.empty()||!overlaps(body,m_bounds))return {};
        int axis=0;while(axis<2&&m_motion[axis]==0)++axis;
        const int sign=m_motion[axis];if(sign!=1&&sign!=-1)return {};
        float distance=0;bool slime=false;
        for(const auto& cell:m_cells){
            if(!overlaps(body,cell.box))continue;
            const float n=sign>0?cell.box.hi[axis]-body.lo[axis]:body.hi[axis]-cell.box.lo[axis];
            // Valid bodies cannot already occupy a moving solid cell. Cap at
            // one cell; a pre-existing overlap is rejected by final clearance.
            distance=std::max(distance,std::min(n,1.f));slime|=cell.slime;
        }
        // Carry bodies supported by the source's top, not by the destination
        // or the whole swept rectangle. Slime retains its collision impulse
        // only when a side actually intersects the body.
        for(const auto& p:m_top_supports){
            const float gap=body.lo.y-(p.y+1.f);
            const float x=(body.lo.x+body.hi.x)*.5f,z=(body.lo.z+body.hi.z)*.5f;
            if(std::abs(gap)<=k_support_tolerance&&x>=p.x&&x<p.x+1.f&&z>=p.z&&z<p.z+1.f){
                Push result{};result.delta[axis]=float(sign)*(slime?1.001f:1.f);result.slime=slime;
                return result;
            }
        }
        Push result{};if(distance>0){result.delta[axis]=float(sign)*(distance+.001f);result.slime=slime;}
        return result;
    }
private:
    static constexpr float k_support_tolerance=.004f;
    struct Cell {Box box;bool slime;};
    glm::ivec3 m_motion;Box m_bounds{};std::vector<Cell> m_cells;
    std::vector<glm::vec3> m_top_supports;
};
// Validate the entire destination AABB; exact face contacts do not intersect.
// Missing cells are treated as obstructed.
// Conservative full-cell geometry, matching the existing piston clearance.
inline bool clear_box(Box body,const std::function<bool(glm::ivec3)>& obstructed){
    const auto lo=glm::ivec3(glm::floor(body.lo+glm::vec3(.0001f)));
    const auto hi=glm::ivec3(glm::floor(body.hi-glm::vec3(.0001f)));
    for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x)
        if(obstructed({x,y,z}))return false;
    return true;
}
class Transaction {
public:
    Transaction(const std::vector<Moving_Cell>& cells,glm::ivec3 motion,
                std::function<bool(glm::ivec3)> obstructed):m_sweep(cells,motion),m_obstructed(std::move(obstructed)){}
    template<class Apply> bool consider(Box body,Apply apply,bool movable=true){
        if(!m_valid)return false;
        const Push push=m_sweep.displacement(body);
        if(push.delta==glm::vec3(0))return true;
        if(!movable||!clear_box({body.lo+push.delta,body.hi+push.delta},m_obstructed))return m_valid=false;
        m_moves.emplace_back([apply=std::move(apply),push]{apply(push);});return true;
    }
    // Rider and mount share a translation, but empty space between their boxes
    // must not count as a collision. Validate both final volumes independently.
    template<class Apply> bool consider_pair(Box a,Box b,Apply apply){
        if(!m_valid)return false;
        const auto pa=m_sweep.displacement(a),pb=m_sweep.displacement(b);
        Push push=glm::dot(pa.delta,pa.delta)>=glm::dot(pb.delta,pb.delta)?pa:pb;
        push.slime=pa.slime||pb.slime;
        if(push.delta==glm::vec3(0))return true;
        for(const auto& body:{a,b})if(!clear_box({body.lo+push.delta,body.hi+push.delta},m_obstructed))return m_valid=false;
        m_moves.emplace_back([apply=std::move(apply),push]{apply(push);});return true;
    }
    Push preview(Box body)const{return m_sweep.displacement(body);}
    void reject()noexcept{m_valid=false;}
    bool valid() const{return m_valid;}
    void commit(){if(m_valid)for(auto& move:m_moves)move();m_moves.clear();}
private:
    Sweep m_sweep;std::function<bool(glm::ivec3)> m_obstructed;
    std::vector<std::function<void()>> m_moves;bool m_valid=true;
};
}
