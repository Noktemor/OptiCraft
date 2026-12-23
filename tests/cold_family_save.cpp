#ifdef NDEBUG
#undef NDEBUG
#endif
#include "mobs/Cold_Family_Save.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

namespace C = Cold_Family_Save;
static C::Member member(glm::vec3 p, float yaw, float hp) {return {p,yaw,hp};}
static const C::Record pair{71,{32.f,-12.f,-64.f},member({33.25f,-11.f,-62.5f},3.25f,23.5f),
                            member({31.5f,-11.25f,-62.625f},-2.5f,9.125f)};
static const C::Record solo{UINT64_MAX,{-C::horizontal_limit,float(Config::world_min_y),C::horizontal_limit},
    member({-C::horizontal_limit,float(Config::world_max_y),C::horizontal_limit},0,1.f),std::nullopt};
static const C::Record orphan{23,{-3.f,20.f,4.f},std::nullopt,member({2.f,22.f,4.f},-.5f,7.f)};

static std::string bytes(std::span<const C::Record> records) {
    std::ostringstream out(std::ios::binary);
    assert(C::write(out,records));
    return out.str();
}
static void put_bits(std::string& b, std::size_t offset, std::uint32_t value) {
    for (std::size_t i=0;i<4;++i) b.at(offset+i)=char(static_cast<unsigned char>(value>>(8*i)));
}
static void reject(const std::string& malformed) {
    std::vector<C::Record> out{solo};
    std::istringstream in(malformed,std::ios::binary);
    assert(!C::read(in,out));
    assert(out.size()==1 && out.front()==solo);
}
static void reject_write(std::span<const C::Record> records) {
    std::ostringstream out;
    assert(!C::write(out,records));
    assert(out.str().empty());
}

int main(int argc,char** argv) {
    (void)argc;
    std::vector<C::Record> mixed{pair,solo,orphan};
    const auto wire=bytes(mixed);
    assert(wire.size()==12+(21+40)+2*(21+20));
    assert(wire.substr(0,8)=="OC_COLD1" && wire[8]==3 && wire[11]==0);
    assert(wire[12]==71 && wire[19]==0 && wire[32]==3);
    assert(wire[93]==1 && wire[134]==2);
    std::vector<C::Record> restored{solo};
    std::istringstream in(wire,std::ios::binary);
    assert(C::read(in,restored) && restored==mixed && bytes(restored)==wire);
    for (std::size_t i=0;i<wire.size();++i) reject(wire.substr(0,i));
    reject(wire+'\0');
    auto bad=wire;
    bad[7]='2'; reject(bad);
    bad=wire; put_bits(bad,8,C::max_records+1); reject(bad);
    bad=wire; put_bits(bad,8,UINT32_MAX); reject(bad);
    bad=wire; put_bits(bad,8,0); reject(bad);
    bad=wire; put_bits(bad,8,2); reject(bad);
    bad=wire; std::memset(bad.data()+12,0,8); reject(bad);
    bad=wire; std::memcpy(bad.data()+73,bad.data()+12,8); reject(bad);
    for (unsigned flag=0;flag<=255;++flag)
        if (flag!=3) {bad=wire; bad[32]=static_cast<char>(flag); reject(bad);}
    for (auto offset:{20u,24u,28u,33u,37u,41u,45u,49u,53u,57u,61u,65u,69u}) {
        for(auto invalid:{0x7fc00001u,0x7f800000u,0xff800000u}) {
            bad=wire; put_bits(bad,offset,invalid); reject(bad);
        }
    }
    const auto float_reject=[&](unsigned offset,float value) {
        bad=wire; put_bits(bad,offset,std::bit_cast<std::uint32_t>(value)); reject(bad);
    };
    float_reject(20,C::horizontal_limit+1);
    float_reject(28,-C::horizontal_limit-1);
    float_reject(24,Config::world_min_y-1);
    float_reject(37,Config::world_max_y+1);
    float_reject(49,0.f);
    float_reject(69,-1.f);
    float_reject(49,C::hp_limit+1);
    std::vector<C::Record> cap;
    for(std::size_t k=0;k<C::max_records;++k) {
        auto r=mixed[k%mixed.size()]; r.id=k+1;
        cap.push_back(r);
    }
    std::istringstream cap_in(bytes(cap),std::ios::binary);
    assert(C::read(cap_in,restored) && restored==cap);
    cap.push_back(pair); reject_write(cap);
    std::array duplicate{pair,pair}; reject_write(duplicate);
    auto invalid=pair; invalid.adult.reset(); invalid.calf.reset(); reject_write(std::span(&invalid,1));

    assert(argc==2);
    const auto directory=std::filesystem::path(argv[1]);
    assert(!std::filesystem::exists(directory));
    const struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path,ec); }
    } cleanup{directory};
    const auto path=directory/C::filename;
    assert(C::load(path,restored) && restored.empty() && !std::filesystem::exists(path));
    assert(C::save(path,mixed));
    assert(C::load(path,restored) && restored==mixed);
    // A failed encode never becomes authoritative.
    assert(!C::save(path,duplicate));
    auto temp=path; temp+=".tmp";
    assert(!std::filesystem::exists(temp));
    std::filesystem::create_directory(temp);
    assert(!C::save(path,std::span(&orphan,1)));
    std::filesystem::remove(temp);
    assert(C::load(path,restored) && restored==mixed);
    assert(C::save(path,std::span(&orphan,1)));
    assert(C::load(path,restored) && restored.size()==1 && restored.front()==orphan);
    assert(C::save(path,{}));
    assert(C::load(path,restored) && restored.empty());
    assert(std::filesystem::file_size(path)==12);
    // A damaged real file is not the same as an old world with no file.
    std::ofstream(path,std::ios::binary|std::ios::trunc).close();
    restored=mixed;
    assert(!C::load(path,restored) && restored==mixed);
    std::filesystem::remove(path);
    std::filesystem::create_directory(path);
    assert(!C::load(path,restored) && restored==mixed);
    std::cout<<"Cold Family codec: exact LE bytes, 4096 mixed rows, malformed total rejection, old absence and atomic survivor/empty states PASS\n";
}
