#pragma once
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <optional>
namespace Ice_Mining {
using B=Block_Types;
template<class Read,class Supports> std::optional<B> replacement(glm::ivec3 p,bool silk,bool nether,Read&& read,Supports&& supports){
    if(read(p)!=B::Ice)return {};
    if(silk||nether)return B::Air;
    const auto below=read(p-glm::ivec3(0,1,0));
    if(!below)return {}; // no irreversible change on unknown support
    return supports(*below)?B::Water:B::Air;
}
template<class Read,class Supports,class Commit> bool remove(glm::ivec3 p,bool silk,bool nether,Read&& read,Supports&& supports,Commit&& commit){
    const auto next=replacement(p,silk,nether,read,supports);
    return next&&commit(p,*next,0);
}
}
