#include "world/generation/Cave_Network.h"
#include "world/generation/Cave_Stamps_FP32.h"
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>

namespace {
int h(int x,int z){
    const double xx=double(x),zz=double(z);
    return 62+int(31.*std::sin(xx*.011)+19.*std::cos(zz*.015)+12.*std::cos((xx-zz)*.021));
}
}
int main(){
    using N=Cave_Network;
    using Row=N::Material_Row;
    using Rows=std::array<Row,32*32>;
    unsigned slices=0, columns=0, points=0, stamp_sites=0, dryChecks=0;
    uint64_t stamps=0;
    uint64_t carved=0,wet=0;
    for(auto seed:{1u,12345u,31337u,0xfedcba98u,777777u}){
        N bulk(seed,h,63),narrow(seed,h,63),point(seed,h,63);
        bulk.use_fp32_contract(true,true,9);narrow.use_fp32_contract(true,true,9);point.use_fp32_contract(true,true,9);
        for(auto site:{std::array{0,0},std::array{-1,0},std::array{-8,-7},std::array{8,7},std::array{15,-16},
                        std::array{128,-127},std::array{-127,128},std::array{1023,-1024},std::array{-1024,1023},
                        std::array{25401,-19232},std::array{-17022,17021}}){
            const int tx=site[0],tz=site[1];
            // Independent ordinary producer: compare full stamp byte sequence
            // before combining with addressable network stamps.
            Gpu_Noise_Tables tables;
            assert(bulk.export_gpu_noise_tables(tables));
            auto region=[](int t){return (t/8-(t<0&&t%8!=0))*256;};
            Worldgen_FP32::CaveStamps original(tables,h,region(tx),region(tz),256);
            original.useRidgeNoise(true);
            Worldgen_FP32::CaveStamps lean(Worldgen_FP32::CaveStamps::SealedOnly{},region(tx),region(tz),256);
            original.clipDemandTile(tx*32,tz*32,32);
            lean.clipDemandTile(tx*32,tz*32,32);
            original.appendSealed(seed);lean.appendSealed(seed);
            assert(original.stamps.size()==lean.stamps.size());
            if(!lean.stamps.empty())assert(!std::memcmp(original.stamps.data(),lean.stamps.data(),
                                lean.stamps.size()*sizeof(Gpu_Cave_Dispatch::Stamp)));
            stamps+=lean.stamps.size();++stamp_sites;
            for(int y:{-192,-151,-150,-143,-129,-96,-82,-65,-64,-63,-62,-61,-32,-1,0,21,32,61,62,63,64,93,112,127,129,130,131}){
                Rows exact{},actual{};
                bulk.stamp_material_rows(tx,tz,y,exact.data());
                narrow.stamp_material_rows_slice(tx,tz,y,actual.data());
                assert(!std::memcmp(exact.data(),actual.data(),sizeof(exact)));
                ++slices;
                for(const auto r:actual){carved+=std::popcount(r.carved);wet+=std::popcount(r.wet);}
            }
            // Independent point producer has no full bitmap or prior column.
            // First 255 calls exercise the exact cold query; the remainder
            // exercise the adaptive transition to complete tile.
            for(int z=0;z<32;z+=3)for(int x=0;x<32;x+=3)
                for(int y:{-150,-145,-120,-111,-63,-62,-45,-1,0,62,63,64,129,130}){
                    assert(point.kind_at(tx*32+x,y,tz*32+z)==bulk.kind_at(tx*32+x,y,tz*32+z));
                    ++points;
                }
            std::array<std::array<uint32_t,32>,3> dryMasks{};
            constexpr std::array<int,3> dryStarts{-32,32,64};
            for(size_t band=0;band<dryStarts.size();++band){
                Rows rows{};narrow.stamp_material_rows_slice(tx,tz,dryStarts[band],rows.data());
                for(int y=0;y<32;++y)for(int z=0;z<32;++z){const auto r=rows[y*32+z];dryMasks[band][z]|=r.carved&~r.wet;}
            }
            for(int z=0;z<32;z+=3)for(int x=0;x<32;x+=3){
                const int wx=tx*32+x,wz=tz*32+z;
                std::array<Cave_Kind,320*2> expected,actual;
                expected.fill(Cave_Kind(254));actual.fill(Cave_Kind(254));
                bulk.fill_column_kinds(wx,wz,-176,320,expected.data(),2);
                narrow.fill_column_kinds(wx,wz,-176,320,actual.data(),2);
                assert(expected==actual);
                for(size_t band=0;band<dryStarts.size();++band){
                    bool dry=false;
                    for(int y=dryStarts[band];y<dryStarts[band]+32;++y){
                        const auto k=actual[size_t(y+176)*2];dry|=k==Cave_Kind::Air||k==Cave_Kind::Sealed_Dry;
                    }
                    assert(dry==bool(dryMasks[band][z]&(uint32_t{1}<<x)));++dryChecks;
                }
                assert(narrow.kind_at_terrain_top(wx,h(wx,wz),wz)==bulk.kind_at(wx,h(wx,wz),wz));
                for(int y:{-145,-111,-63,-62,-45,0,62,63,64,129})
                    assert(narrow.kind_at(wx,y,wz)==bulk.kind_at(wx,y,wz));
                ++columns;
            }
        }
    }
    assert(carved>100000 && wet>500 && stamps>0);
    std::cout<<stamp_sites<<" exact sealed stamp sites; "<<stamps<<" byte-identical stamps\n";
    std::cout<<slices<<" exact Y slices; "<<columns<<" exact columns/tops, carved="<<carved<<" wet="<<wet<<" exact dry-mask column checks="<<dryChecks<<" exact independent point comparisons="<<points<<'\n';
}
