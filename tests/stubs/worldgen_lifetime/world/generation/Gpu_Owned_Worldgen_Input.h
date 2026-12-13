#pragma once
struct Gpu_Owned_Worldgen_Input {
    int cx=0,cy=0,cz=0;bool hybrid=true;
    int x()const{return cx;}int y()const{return cy;}int z()const{return cz;}
    bool cpuPreparedRegion()const{return hybrid;}int identity()const{return 1;}
};
