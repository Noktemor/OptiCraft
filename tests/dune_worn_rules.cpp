#include "entities/hostile/Dune_Worn.h"
#include <cassert>
#include <iostream>
#include <limits>

int main(){
    using namespace Dune_Worn;
    unsigned habitats=0,passing_habitats=0;
    for(unsigned flags=0;flags<16;++flags)
      for(int offset=-8;offset<=8;++offset){
        const bool pass=habitat(flags&1,flags&2,flags&4,flags&8,120+offset,120);
        assert(pass==(flags==15&&offset>=-1&&offset<=1));++habitats;passing_habitats+=pass;
      }
    assert(passing_habitats==3);
    assert(!habitat(true,true,true,true,std::numeric_limits<int>::max(),std::numeric_limits<int>::min()));
    assert(!habitat(true,true,true,true,std::numeric_limits<int>::min(),std::numeric_limits<int>::max()));
    for(unsigned existing=0;existing<=8;++existing)
      for(int roll=-2;roll<=3;++roll)
        for(bool ready:{false,true})
          assert(replacement(existing,roll,ready)==(ready&&existing<2&&roll==0));

    unsigned hit_cases=0;
    for(unsigned flags=0;flags<4;++flags)
      for(int before=0;before<=20;++before)
        for(int after=0;after<=20;++after)
          for(unsigned shield=0;shield<=4;++shield)
            for(unsigned remaining=0;remaining<=4;++remaining){
                const bool tagged=flags&1,alive=flags&2;
                const bool expected=tagged&&alive&&(after<before||remaining<shield);
                assert(hunger_landed(tagged,alive,before,after,shield,remaining)==expected);++hit_cases;
            }
    assert(hunger_seconds==12.f);
    std::cout<<"DuneWorn habitat "<<habitats<<" checks; quotas and hit qualification "<<hit_cases<<" checks PASS\n";
}
