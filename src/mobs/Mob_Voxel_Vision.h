#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <limits>

namespace Mob_Vision {
// Amanatides-Woo traversal, each crossed voxel once. Endpoints excluded
// (the observer and target occupy their own cells); touching an edge is not entry.
// The callback returns true for a blocked or unavailable cell.
template<class Blocked> bool clear(std::array<float,3> from,std::array<float,3> to,Blocked&& blocked) {
    std::array<int,3> pos{},end{},step{};
    std::array<double,3> next{},delta{};
    for(int k=0;k<3;++k) {
        pos[k]=static_cast<int>(std::floor(from[k])); end[k]=static_cast<int>(std::floor(to[k]));
        const double d=static_cast<double>(to[k])-from[k];
        step[k]=(d>0)-(d<0);
        if(!step[k]) {next[k]=delta[k]=std::numeric_limits<double>::infinity();continue;}
        delta[k]=1./std::abs(d);
        next[k]=(static_cast<double>(pos[k])+(step[k]>0?1:0)-from[k])/d;
    }
    while(pos!=end) {
        double t=std::numeric_limits<double>::infinity();
        for(int k=0;k<3;++k) if(pos[k]!=end[k]) t=std::min(t,next[k]);
        for(int k=0;k<3;++k) if(pos[k]!=end[k] && next[k]<=t) {pos[k]+=step[k];next[k]+=delta[k];}
        if(pos==end) return true;
        if(blocked(pos[0],pos[1],pos[2])) return false;
    }
    return true;
}
}
