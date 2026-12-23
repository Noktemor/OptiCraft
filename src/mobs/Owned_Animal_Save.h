#pragma once
#include "mobs/Pet_Save.h"
#include "mobs/Horse_Save.h"
#include <sstream>
namespace Owned_Animal_Save {
// Preserve the V1 header and legacy cat/dog rows. Horse rows are tagged and written last.
// No ownership quota: iterate to EOF. A malformed row cannot truncate later animals.
template<class Pet, class Horse> bool read_all(std::istream& in, Pet&& pet, Horse&& horse){
    std::string magic,line;if(!(in>>magic)||magic!=Pet_Save::magic)return false;
    std::getline(in,line);
    bool oversized=false;
    while(Horse_Save::read_line(in,line,oversized)){
        if(oversized)continue;
        if(!line.empty()&&line.front()=='H'){Horse_Save::Record h;if(Horse_Save::read_row(line,in.getloc(),h))horse(h);}
        else {std::istringstream row(line);Pet_Save::Record p;if(Pet_Save::read(row,p))pet(p);}
    }
    return !in.bad();
}
}
