#pragma once
#include "mobs/Classic_Hostile_Loot.h"
#include <utility>

namespace Spider_Eye_Loot {
// Java 1.12.2: base count -1..1 and one stochastic bonus from Looting.
template<class Roll>
int count(Roll&& roll,int looting){
    return Classic_Hostile_Loot::count(std::forward<Roll>(roll),looting,-1,1);
}
}
