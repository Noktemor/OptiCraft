#pragma once
#include "world/generation/Ice_Spire.h"
#include "world/chunks/Orgasm_Far_Tree.h"
namespace Chunk_Residency {
inline const std::vector<Far_Tree_Face>& far_ice_spire_faces(uint8_t variant){
    static const auto variants=[]{
        std::array<std::vector<Far_Tree_Face>,16> out{};
        for(unsigned i=0;i<out.size();++i){
            std::vector<std::array<int,3>> points;
            for(auto p:Ice_Spire::shape({0,0,0},uint8_t(i)))points.push_back({p.x,p.y,p.z});
            out[i]=far_tree_crown_shell(points,1,256);
        }
        return out;
    }();
    return variants[variant&15u];
}
}
