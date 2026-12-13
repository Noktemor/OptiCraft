// Pure native index tests, including ASan/UBSan, without graphics dependencies.
#include "world/logic/Copper_Resident_Node_Index.h"
#include <array>
#include <cassert>
#include <iostream>
#include <random>
#include <set>
#include <vector>
using K=std::array<int,3>;
int main(){
    Copper_Resident_Node_Index index;
    std::set<K> oracle;
    std::set<K> loaded;
    std::mt19937 rng(20261207);
    int checks=0;
    for(int i=0;i<5000;++i){
        const K k{int(rng()%1900)-950,int(rng()%220)-110,int(rng()%1500)-750};
        if((rng()%5)==0){
            assert(index.erase(k)==(oracle.erase(k)!=0));
        }else{
            assert(index.insert(k)==oracle.insert(k).second);
        }
        if(i%100==0){
            loaded.insert(Copper_Resident_Node_Index::chunk_of(k));
            std::vector<K> actual,expected;
            index.gather([&](auto&& visitor){
                for(const auto& c:loaded){visitor(c);visitor(c);}
            },[&](const K& position){
                return loaded.count(Copper_Resident_Node_Index::chunk_of(position))>0;
            },actual);
            for(const auto& position:oracle)
                if(loaded.count(Copper_Resident_Node_Index::chunk_of(position)))expected.push_back(position);
            assert(actual==expected);++checks;
        }
    }
    index.rebuild(oracle);
    std::vector<K> actual,expected;
    index.gather([&](auto&& visitor){for(const auto& c:loaded)visitor(c);},
        [&](const K& p){return loaded.count(Copper_Resident_Node_Index::chunk_of(p))>0;},actual);
    for(const auto& p:oracle)if(loaded.count(Copper_Resident_Node_Index::chunk_of(p)))expected.push_back(p);
    assert(actual==expected);++checks;
    assert(Copper_Resident_Node_Index::floor_chunk(-1)==-1);
    assert(Copper_Resident_Node_Index::floor_chunk(-32)==-1);
    assert(Copper_Resident_Node_Index::floor_chunk(-33)==-2);
    assert(Copper_Resident_Node_Index::floor_chunk(32)==1);
    checks+=4;
    std::cout<<"PASS "<<checks<<"/"<<checks<<" index checks\n";
}
