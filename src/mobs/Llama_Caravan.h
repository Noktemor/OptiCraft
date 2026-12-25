#pragma once
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>
#include <limits>

namespace Llama_Caravan {
// A real lead owns the head, while followers own neither items nor persistent
// pointer edges. The tick batch is rebuilt from resident fauna positions.
inline constexpr unsigned max_chain=10, max_candidates=64;
inline constexpr float join_radius=8.f, follow_gap=2.1f;
inline constexpr size_t absent=std::numeric_limits<size_t>::max();
template<class Root,class Follower,class Nearby,class Clear>
void build(const std::vector<glm::vec3>& positions,std::vector<size_t>& parents,
           Root&& root,Follower&& follower,Nearby&& nearby,Clear&& clear){
    parents.assign(positions.size(),absent);
    for(size_t i=0;i<positions.size();++i)if(root(i)){
        parents[i]=i;
    }
    for(size_t i=0;i<positions.size();++i)if(parents[i]==i){
        size_t tail=i;
        for(unsigned depth=1;depth<max_chain;++depth){
            size_t chosen=absent;float nearest=join_radius*join_radius;unsigned admitted=0;
            const auto p=positions[tail];
            nearby(p,join_radius,[&](size_t j){
                if(j>=positions.size()||parents[j]!=absent||!follower(j))return false;
                const auto d=positions[j]-p;const float d2=glm::dot(d,d);
                if(d2<=.04f||d2>nearest||std::abs(d.y)>2.5f)return false;
                if(++admitted>max_candidates)return true;
                if(!clear(p,positions[j]))return false;
                if(d2<nearest||(d2==nearest&&j<chosen)){nearest=d2;chosen=j;}
                return false;
            });
            if(chosen==absent)break;
            parents[chosen]=tail;tail=chosen;
        }
    }
}
inline glm::vec3 velocity(glm::vec3 from,glm::vec3 parent,float speed){
    auto d=parent-from;d.y=0;
    const float d2=glm::dot(d,d);
    if(d2<=follow_gap*follow_gap)return {};
    const float distance=std::sqrt(d2);
    return d*(std::min(speed*(distance>5.f?1.8f:1.5f),(distance-follow_gap)*4.f)/distance);
}
}
