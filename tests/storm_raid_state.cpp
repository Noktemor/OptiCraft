#include "mobs/Storm_Raid_State.h"
#include <cassert>
#include <iostream>
using namespace Storm_Raid_State;
int main(){
    State s=decode(std::nullopt);
    assert(s.phase==Phase::None&&encode(s).empty());
    assert(!offer(s,0,0,0,0)&&!offer(s,-8000001,0,0,1));
    assert(offer(s,-8000000,Config::world_max_y,8000000,UINT64_MAX));
    assert(!offer(s,0,0,0,1));
    assert(decode(encode(s))==s);
    assert(!advance(s)&&!consume(s)&&!begin(s,0)&&!begin(s,max_warning_ticks+1));
    assert(begin(s,max_warning_ticks)&&!consume(s)&&!begin(s,1));
    assert(decode(encode(s))==s);
    while(advance(s)) assert(decode(encode(s))==s);
    assert(s.ticks==1&&consume(s)&&s==spent);
    assert(!offer(s,0,0,0,5)&&!consume(s)&&!forfeit(s)&&decode(encode(s))==spent);
    State r;
    assert(offer(r,0,32,5,7)&&begin(r,5)&&forfeit(r)&&!offer(r,0,32,5,8));
    for(const std::string_view malformed:{
       "", "S2 S", "S1 N", "S1 P 0 1 0 0", "S1 P 0 1 0 0 0", "S1 P 0 1 0 1 1",
       "S1 W 0 0 0 0 1","S1 W 0 0 0 25 1","S1 W 0 -257 0 2 1","S1 W 0 1025 0 2 1",
       "S1 W 0 0 -8000001 2 3","S1 W 0 0 0 01 3","S1 W -0 0 0 2 3","S1 W 0 0 0 2 +3",
       "S1 W 0 0 0 2 18446744073709551616","S1 W 0 0 0  2 3","S1 W 0 0 0 2 3 ","S1 W 0 0 0 2 3;"}){
       State bad=decode(malformed);
       assert(bad==spent&&!offer(bad,0,0,0,1)&&!consume(bad));
    }
    std::cout<<"PASS: strict Storm Raid phases before/mid/last/after restart, corrupt state fails closed; day/entity owner stays outside codec\n";
}
