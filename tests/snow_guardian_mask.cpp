#include "mobs/village/Snow_Guardian_Mask.h"
#include <cassert>
#include <iostream>
#include <new>
int main(){
    using namespace Snow_Guardian_Mask;
    for(unsigned i=0;i<4;++i){const auto c=decode(i);assert(c&&encode(*c)==i);}
    assert(!decode(4)&&!decode(255));
    const auto legacy=decode(2),new_save=decode(3);
    assert(legacy->snow&&legacy->player_built&&!legacy->unmasked);
    assert(new_save->snow&&new_save->player_built&&new_save->unmasked);
    bool unmasked=false;int prepares=0,publishes=0;
    const auto reject=[&]{++prepares;return false;};
    const auto publish=[&]{++publishes;};
    assert(!remove(false,unmasked,reject,publish)&&prepares==0);
    assert(!remove(true,unmasked,reject,publish)&&!unmasked&&prepares==1&&publishes==0);
    try{remove(true,unmasked,[]()->bool{throw std::bad_alloc();},publish);assert(false);}
    catch(const std::bad_alloc&){}
    assert(!unmasked&&publishes==0);
    assert(remove(true,unmasked,[&]{++prepares;return true;},publish));
    assert(unmasked&&publishes==1&&prepares==2);
    assert(!remove(true,unmasked,[&]{++prepares;return true;},publish));
    assert(prepares==2&&publishes==1&&encode({true,true,unmasked})==3);
    std::cout<<"PASS legacy construction codes, non-snow rejection, failed preparation, one-way mask transaction and one drop\n";
}
