#include "world/chunks/Orgasm_Deferred_Interior.h"
#include <cassert>
#include <iostream>
int main(){
    using namespace Chunk_Residency;
    Deferred_Interior q;
    for(int x=-10;x<=10;++x)for(int y=-8;y<8;++y)assert(q.add(x,y,-3));
    assert(q.size()==336&&q.columns()==21);
    assert(q.add(-10,-8,-3)&&q.size()==336);
    const auto r=q.refresh([](int x,int,int){return x>=-5;},[](int x,int,int){return x<=1;});
    assert(r.canceled==80&&r.urgent==112&&q.size()==144);
    for(int x=2;x<=10;++x)assert(q.erase_column(x,-3)==16);
    assert(!q.size()&&!q.first_pending());
    for(int x=0;x<4096;++x)assert(q.add(x,0,0));
    assert(!q.add(4096,0,0)&&q.size()==4096);
    auto rem=q.refresh_masks([](int x,int){return x<2048?layer(0):Mask(0);},
        [](int x,int,Mask bits){return x<1024?bits:Mask(0);});
    assert(rem.canceled==2048&&rem.urgent==1024&&q.size()==1024);
    auto next=q.first_pending();assert(next&&q.erase(next->x,next->y,next->z)&&q.size()==1023);
    q.clear();assert(!q.size()&&!q.columns());
    std::cout<<"deferred masks: exact coordinates, duplicate, move/urgent, release and cap PASS\n";
}
