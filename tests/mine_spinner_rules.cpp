#include "entities/hostile/Mine_Spinner.h"
#include <cassert>
#include <iostream>

int main(){
    using namespace Mine_Spinner;
    for(unsigned x=0;x<=255;++x)
        assert(dark_enough(x)==((x&15u)<=7u&&(x>>4)<=7u));
    for(int z=0;z<=30;++z)for(int y=-10;y<=10;++y){
        assert(near_observer(float(z*z),float(y))==(z>=6&&z<=26&&y>=-7&&y<=7));
    }
    assert(!near_observer(35.999f,0.f));
    assert(near_observer(36.f,-7.f)&&near_observer(676.f,7.f));
    assert(!near_observer(676.001f,0.f));
    unsigned hits=0;
    for(unsigned flags=0;flags<4;++flags)for(int a=0;a<=20;++a)for(int b=0;b<=20;++b)
        for(unsigned c=0;c<=4;++c)for(unsigned d=0;d<=4;++d){
            assert(poison_landed(flags&1,flags&2,a,b,c,d)==(flags==3&&(b<a||d<c)));
            ++hits;
        }
    assert(poison_seconds(Difficulty_Rules::peaceful)==0.f&&poison_seconds(Difficulty_Rules::easy)==0.f&&
           poison_seconds(Difficulty_Rules::normal)==7.f&&poison_seconds(Difficulty_Rules::hard)==15.f&&visual_scale==.60f);
    std::cout<<"Mine Spinner spawn distance/light and "<<hits<<" source/damage cases PASS\n";
}
