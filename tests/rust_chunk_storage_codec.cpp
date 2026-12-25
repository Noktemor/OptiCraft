#include "world/storage/Rust_Chunk_Storage.h"
#include "world/storage/Packed_Block_Rle.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstring>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <random>
#include <span>
#include <string_view>
#include <vector>

static uint32_t crc_reference(std::span<const uint8_t> data,uint32_t previous=0){
    static constexpr auto table=[]{
        std::array<uint32_t,256> t{};
        for(uint32_t i=0;i<t.size();++i){
            uint32_t c=i;for(int j=0;j<8;++j)c=(c>>1)^((c&1)?0xedb88320u:0u);t[i]=c;
        }return t;
    }();
    uint32_t c=~previous;
    for(auto b:data)c=(c>>8)^table[(c^b)&255u];
    return ~c;
}
static uint32_t crc_rust(std::span<const uint8_t> s,uint32_t previous=0){
    uint32_t out=0;assert(oc_chunk_storage_crc32(s.data(),s.size(),previous,&out));return out;
}
static std::vector<uint8_t> old_flat(const std::vector<uint16_t>& src){
    std::vector<uint8_t> out;
    for(size_t i=0;i<src.size();){
        size_t n=1;while(i+n<src.size()&&src[i+n]==src[i]&&n<65535)++n;
        uint8_t b[2];std::memcpy(b,&src[i],2);
        out.push_back(b[0]);out.push_back(b[1]);out.push_back(uint8_t(n));out.push_back(uint8_t(n>>8));i+=n;
    }return out;
}
struct Set {unsigned bits;std::vector<uint16_t> palette,flat;std::vector<uint64_t> words;};
static Set make(std::mt19937_64& r,unsigned bits,int pattern,size_t count){
    Set s{bits,{},std::vector<uint16_t>(count),{}};
    const size_t n=bits?std::min<size_t>(size_t(1)<<bits,97):1;
    s.palette.resize(n);for(auto& v:s.palette)v=uint16_t(r());
    if(n>3)s.palette[2]=s.palette[1]; // duplicate logical block IDs
    s.words.resize(bits?(count+64/bits-1)/(64/bits):0);
    size_t index=0;
    for(size_t i=0;i<count;++i){
        if(pattern==0)index=0;
        else if(pattern==1)index=i%n;
        else if(pattern==2)index=r()%n;
        else if(pattern==3&&i%257==0)index=r()%n;
        else if(pattern==4&&(i%31==0||i%64==0))index=r()%n;
        else if(pattern==5&&i%65536==0)index=r()%n;
        if(bits)s.words[i/(64/bits)]|=uint64_t(index)<<(i%(64/bits)*bits);
        s.flat[i]=s.palette[index];
    }
    return s;
}
static Oc_Chunk_Storage_Encoded packed(const Set& s){
    return oc_chunk_storage_encode_packed(s.bits,s.palette.data(),s.palette.size(),s.words.data(),s.words.size(),s.flat.size());
}
static void exact(const Oc_Chunk_Storage_Encoded& e,const std::vector<uint8_t>& old,size_t n){
    if(old.size()<n*2){
        assert(e.status==0&&e.data&&e.len==old.size()&&std::equal(old.begin(),old.end(),e.data));
    }else assert(e.status==1&&e.len==0&&e.data==nullptr);
}
static void parity(){
    std::mt19937_64 rng(0xfef199a2);size_t count=0,fields=0,rle=0,raw=0;
    for(unsigned bits:{0u,1u,2u,4u,8u,16u})
        for(int pat=0;pat<6;++pat)for(int rep=0;rep<24;++rep){
            const size_t n=rep%4==0?1+rng()%70000:32768;
            auto s=make(rng,bits,pat,n);auto old=old_flat(s.flat);
            std::vector<uint8_t> cpp;
            auto c=Packed_Block_Rle::encode(bits,s.palette,s.words,n,cpp);
            auto e=packed(s);exact(e,old,n);
            if(e.status==0){assert(c==Packed_Block_Rle::Result::Rle&&cpp==old);++rle;}
            else{assert(c==Packed_Block_Rle::Result::Raw);++raw;}
            // Rust also reads the canonical C++ payload and native raw IDs.
            std::vector<uint16_t> got(n);
            assert(oc_chunk_storage_decode_blocks(old.data(),old.size(),1,1,got.data(),n)&&got==s.flat);
            assert(oc_chunk_storage_decode_blocks(reinterpret_cast<const uint8_t*>(s.flat.data()),n*2,0,1,got.data(),n)&&got==s.flat);
            exact(oc_chunk_storage_encode_flat(s.flat.data(),n),old,n);
            count+=n;++fields;
        }
    std::vector<uint8_t> bytes(70000);
    for(auto& b:bytes)b=uint8_t(rng());
    for(size_t off=0;off<8;++off)for(size_t len:{0u,1u,2u,7u,8u,9u,15u,16u,31u,32u,32768u,65536u}){
        auto span=std::span<const uint8_t>(bytes).subspan(off,len);
        const auto previous=uint32_t(rng());assert(crc_rust(span,previous)==crc_reference(span,previous));
        const auto cut=len/3;assert(crc_rust(span.subspan(cut),crc_rust(span.first(cut),previous))==crc_reference(span,previous));
    }
    for(size_t n:{1u,256u,32768u,65535u,65536u}){
        std::vector<uint8_t> narrow(n);for(auto& v:narrow)v=uint8_t(rng());
        std::vector<uint16_t> got(n);
        assert(oc_chunk_storage_decode_blocks(narrow.data(),n,0,0,got.data(),n));
        assert(std::equal(got.begin(),got.end(),narrow.begin()));
        std::vector<uint8_t> encoded;
        for(size_t i=0;i<n;){size_t run=1;while(i+run<n&&narrow[i+run]==narrow[i]&&run<65535)++run;
            encoded.push_back(narrow[i]);encoded.push_back(uint8_t(run));encoded.push_back(uint8_t(run>>8));i+=run;}
        assert(oc_chunk_storage_decode_blocks(encoded.data(),encoded.size(),1,0,got.data(),n)&&
               std::equal(got.begin(),got.end(),narrow.begin()));
    }
    std::array<uint16_t,8> dst{};
    const std::array<uint8_t,4> malformed_zero{1,0,0,0},malformed_large{1,0,9,0},malformed_short{1,0,7,0};
    assert(!oc_chunk_storage_decode_blocks(malformed_zero.data(),4,1,1,dst.data(),8));
    assert(!oc_chunk_storage_decode_blocks(malformed_large.data(),4,1,1,dst.data(),8));
    assert(!oc_chunk_storage_decode_blocks(malformed_short.data(),4,1,1,dst.data(),8));
    assert(!oc_chunk_storage_decode_blocks(malformed_short.data(),3,1,1,dst.data(),8));
    assert(!oc_chunk_storage_decode_blocks(nullptr,4,1,1,dst.data(),8));
    const uint16_t pal=1;const uint64_t invalid=~uint64_t{};
    assert(oc_chunk_storage_encode_packed(1,&pal,1,&invalid,1,8).status==2);
    assert(oc_chunk_storage_encode_packed(3,&pal,1,&invalid,1,8).status==2);
    assert(oc_chunk_storage_encode_packed(1,&pal,1,nullptr,0,8).status==2);
    std::cout<<"PASS "<<fields<<" fields / "<<count<<" decoded IDs, RLE "<<rle<<" raw "<<raw<<", raw/RLE 8/16, malformed inputs, incremental CRC\n";
}
static void metadata_parity(){
    const std::array<uint16_t,1> palette{37};
    const auto packed=oc_chunk_storage_encode_packed(0,palette.data(),1,nullptr,0,32768);
    assert(packed.status==0&&packed.len==4);
    const std::vector<uint8_t> blocks(packed.data,packed.data+packed.len);
    const std::array<uint32_t,4> entries{0x09000002u,8u,0x11000007u,0x0a007fffu};
    const std::array<uint8_t,3> sky{1,2,3};
    const std::array<uint8_t,4> block{4,5,6,7};
    const std::array<uint8_t,2> final{8,9};
    constexpr std::array<uint8_t,16> recovery{'O','P','C','R','-','G','P','U','-','R','E','C',1,0xa7,0x5c,0xd2};
    for(uint32_t flags:{0u,1u,2u,4u,6u,8u,10u,12u,14u}){
        std::vector<uint8_t> expected{1};
        auto append32=[&](uint32_t v){uint8_t b[4];std::memcpy(b,&v,4);expected.insert(expected.end(),b,b+4);};
        append32(uint32_t(blocks.size()));expected.insert(expected.end(),blocks.begin(),blocks.end());append32(3);
        for(auto word:entries){if(!(word>>24))continue;uint16_t index=uint16_t(word&0xfffffu);uint8_t b[2];std::memcpy(b,&index,2);
            expected.insert(expected.end(),b,b+2);expected.push_back(uint8_t(word>>24));}
        if(flags&1)expected.insert(expected.end(),recovery.begin(),recovery.end());
        if(flags&12)append32(flags&2?sky.size():0);
        if(flags&8)append32(flags&4?block.size():0);
        if(flags&2)expected.insert(expected.end(),sky.begin(),sky.end());
        if(flags&4)expected.insert(expected.end(),block.begin(),block.end());
        if(flags&8)expected.insert(expected.end(),final.begin(),final.end());
        auto r=oc_chunk_storage_wrap_meta(1,packed.data,packed.len,entries.data(),entries.size(),
           flags&2?sky.data():nullptr,flags&2?sky.size():0,
           flags&4?block.data():nullptr,flags&4?block.size():0,
           flags&8?final.data():nullptr,flags&8?final.size():0,flags);
        assert(r.status==0&&r.len==expected.size()&&std::equal(expected.begin(),expected.end(),r.data));
        assert(std::equal(blocks.begin(),blocks.end(),packed.data)); // two separate Rust scratch buffers.
        Oc_Chunk_Storage_Meta_Layout layout{};
        assert(oc_chunk_storage_parse_meta(r.data,r.len,32768,flags&1,&layout)&&layout.encoding==1&&layout.blocks_len==4
                &&layout.meta_offset==13&&layout.meta_count==3&&layout.end==22&&layout.ordered==1);
        if(flags&1){
            assert(!oc_chunk_storage_parse_meta(r.data,r.len-1,32768,1,&layout));
            assert(!oc_chunk_storage_parse_meta(r.data,r.len,32767,1,&layout));
        }
    }
    const std::array<uint32_t,2> unordered{0x11000007u,0x09000002u};
    auto old=oc_chunk_storage_wrap_meta(1,packed.data,packed.len,unordered.data(),unordered.size(),nullptr,0,nullptr,0,nullptr,0,0);
    Oc_Chunk_Storage_Meta_Layout layout{};assert(old.status==0&&oc_chunk_storage_parse_meta(old.data,old.len,32768,0,&layout)&&!layout.ordered);
    std::vector<uint8_t> malformed(old.data,old.data+old.len);
    malformed[0]=2;assert(!oc_chunk_storage_parse_meta(malformed.data(),malformed.size(),32768,0,&layout));
    malformed[0]=1;malformed[1]=255;assert(!oc_chunk_storage_parse_meta(malformed.data(),malformed.size(),32768,0,&layout));
    std::cout<<"PASS 9 container flag combinations exact, legacy unordered, recovery bounds and marker, separate scratch\n";
}
static void index_parity(){
    auto u32=[](uint8_t* p,uint32_t v){std::memcpy(p,&v,4);};
    auto u64=[](uint8_t* p,uint64_t v){std::memcpy(p,&v,8);};
    std::mt19937_64 rng(91832);
    for(unsigned i=0;i<256;++i){
        const Oc_Chunk_Storage_Header h{4096u*(rng()%100000+1),rng()|1u,uint32_t(rng()),uint32_t(rng()),5};
        std::array<uint8_t,64> cpp{},rust{};
        std::memcpy(cpp.data(),"OPCR",4);u32(cpp.data()+4,5);u32(cpp.data()+8,4096);
        u64(cpp.data()+12,h.index_offset);u32(cpp.data()+20,h.index_count);u32(cpp.data()+24,32);
        u32(cpp.data()+28,32);u32(cpp.data()+32,32);u64(cpp.data()+36,h.generation);
        u32(cpp.data()+44,h.index_crc);u32(cpp.data()+48,crc_reference(std::span(cpp).first(48)));
        assert(oc_chunk_storage_write_header(&h,4096,32,32,rust.data(),rust.size())&&rust==cpp);
        for(uint32_t v=1;v<=5;++v){
            u32(cpp.data()+4,v);u32(cpp.data()+48,crc_reference(std::span(cpp).first(48)));
            Oc_Chunk_Storage_Header got{};
            assert(oc_chunk_storage_parse_header(cpp.data(),64,0,4096,32,32,&got));
            assert(got.version==v&&got.generation==(v==1?0:h.generation)&&got.index_offset==h.index_offset&&
              got.index_count==h.index_count&&got.index_crc==h.index_crc);
            assert(oc_chunk_storage_parse_header(cpp.data(),64,1,4096,32,32,&got)==(v!=1));
            auto corrupt=cpp;corrupt[20]^=1;
            assert(oc_chunk_storage_parse_header(corrupt.data(),64,0,4096,32,32,&got)==(v==1));
        }
    }
    std::vector<Oc_Chunk_Storage_Directory_Row> rows(1024),got(rows.size());
    std::vector<uint8_t> cpp(rows.size()*24),rust(cpp.size());
    for(size_t i=0;i<rows.size();++i){
        auto& r=rows[i];r={int32_t(rng()),int32_t(rng()),int32_t(rng()),uint32_t(rng()),uint32_t(rng()%512+1),uint32_t(rng())};
        auto p=cpp.data()+i*24;u32(p,uint32_t(r.x));u32(p+4,uint32_t(r.y));u32(p+8,uint32_t(r.z));
        u32(p+12,r.first);u32(p+16,r.count);u32(p+20,r.crc);
    }
    assert(oc_chunk_storage_write_directory(rows.data(),rows.size(),rust.data(),rust.size())&&rust==cpp);
    assert(oc_chunk_storage_parse_directory(rust.data(),rust.size(),got.data(),got.size()));
    for(size_t i=0;i<rows.size();++i){
        auto &a=rows[i],&b=got[i];assert(a.x==b.x&&a.y==b.y&&a.z==b.z&&a.first==b.first&&a.count==b.count&&a.crc==b.crc);
    }
    assert(!oc_chunk_storage_parse_directory(rust.data(),rust.size()-1,got.data(),got.size()));
    u32(rust.data()+16,513);assert(!oc_chunk_storage_parse_directory(rust.data(),rust.size(),got.data(),got.size()));
    Oc_Chunk_Storage_Table_Range range{};
    for(unsigned i=0;i<10000;++i){
        const uint64_t file=rng()%10000000,offset=i%2?4096*(rng()%3000):rng()%10000000;
        const uint32_t count=rng()%600,stride=i%3?24:56;
        const uint64_t bytes=uint64_t(count)*stride;
        const bool valid=!count||(offset>=4096&&offset%4096==0&&offset<=file&&bytes<=file-offset);
        assert(oc_chunk_storage_table_range(offset,count,stride,4096,file,INT64_MAX,&range)==valid);
        if(valid&&count)assert(range.bytes==bytes&&range.first==offset/4096&&range.count==(bytes+4095)/4096);
    }
    std::cout<<"PASS OPCR headers 256 x 5 versions, 1024 directory rows, 10000 checked extents\n";
}
static void entry_parity(){
    auto u32=[](uint8_t* p,uint32_t v){std::memcpy(p,&v,4);};
    auto u64=[](uint8_t* p,uint64_t v){std::memcpy(p,&v,8);};
    std::mt19937_64 rng(86211);
    const std::array<uint64_t,9> limits{65536,65536,65536,65536,65536,65536,80000,95000,110000};
    const std::array<int32_t,3> group{-3,2,-1};
    std::array<Oc_Chunk_Storage_Entry_Row,512> rows{},got{};
    std::vector<uint8_t> cpp(rows.size()*56),rust(cpp.size());
    for(size_t i=0;i<rows.size();++i){
        uint32_t format=i%9,payload=1+rng()%limits[format];
        rows[i]={-24+int32_t(i%8),16+int32_t(i/8%8),-8+int32_t(i/64),
                 uint32_t(1+100*i),(payload+4095)/4096,payload,format,uint32_t(rng()),uint32_t(1+2*(i%2)),
                 rng(),rng(),rng()};
        auto& r=rows[i];auto p=cpp.data()+i*56;
        u32(p,r.x);u32(p+4,r.y);u32(p+8,r.z);u32(p+12,r.first);u32(p+16,r.sectors);u32(p+20,r.payload);
        u32(p+24,r.format|0x80000000u|(r.flags&2?0x40000000u:0u));u32(p+28,r.checksum);
        u64(p+32,r.optical_low);u64(p+40,r.optical_high);u64(p+48,r.optical_tag);
    }
    assert(oc_chunk_storage_write_entries(rows.data(),rows.size(),rust.data(),rust.size())&&rust==cpp);
    assert(oc_chunk_storage_parse_entries(rust.data(),rust.size(),5,4096,1ull<<40,limits.data(),group.data(),got.data(),got.size()));
    for(size_t i=0;i<rows.size();++i){
        auto&a=rows[i];auto&b=got[i];
        assert(a.x==b.x&&a.y==b.y&&a.z==b.z&&a.first==b.first&&a.sectors==b.sectors&&a.payload==b.payload&&
          a.format==b.format&&a.checksum==b.checksum&&a.flags==b.flags&&a.optical_low==b.optical_low&&
          a.optical_high==b.optical_high&&a.optical_tag==b.optical_tag);
    }
    for(int version=1;version<=4;++version){
        const size_t stride=version<4?32:56;
        std::vector<uint8_t> legacy(rows.size()*stride);
        for(size_t i=0;i<rows.size();++i){
            auto p=legacy.data()+i*stride;std::memcpy(p,cpp.data()+i*56,stride);
            // v1 legacy records have no checksum bit; cache formats did not exist.
            u32(p+24,uint32_t(i%6)|(version>=2?0x80000000u:0));
            uint32_t len=uint32_t(std::min<uint64_t>(rows[i].payload,limits[i%6]));
            u32(p+20,len);u32(p+16,(len+4095)/4096);
        }
        assert(oc_chunk_storage_parse_entries(legacy.data(),legacy.size(),version,4096,1ull<<40,limits.data(),nullptr,got.data(),got.size()));
        for(size_t i=0;i<rows.size();++i){
            assert(got[i].format==i%6&&got[i].flags==uint32_t(version>=2));
            assert(got[i].checksum==(version>=2?rows[i].checksum:0));
            assert(got[i].optical_tag==(version==4?rows[i].optical_tag:0));
        }
    }
    auto bad=rust;u32(bad.data()+12,0);
    assert(!oc_chunk_storage_parse_entries(bad.data(),bad.size(),5,4096,1ull<<40,limits.data(),nullptr,got.data(),got.size()));
    bad=rust;u32(bad.data()+20,0);
    assert(!oc_chunk_storage_parse_entries(bad.data(),bad.size(),5,4096,1ull<<40,limits.data(),nullptr,got.data(),got.size()));
    bad=rust;u32(bad.data()+24,6);
    assert(!oc_chunk_storage_parse_entries(bad.data(),bad.size(),5,4096,1ull<<40,limits.data(),nullptr,got.data(),got.size()));
    bad=rust;u32(bad.data()+0,0);
    assert(!oc_chunk_storage_parse_entries(bad.data(),bad.size(),5,4096,1ull<<40,limits.data(),group.data(),got.data(),got.size()));
    assert(!oc_chunk_storage_parse_entries(rust.data(),rust.size(),5,4096,4096,limits.data(),nullptr,got.data(),got.size()));
    assert(!oc_chunk_storage_parse_entries(rust.data(),rust.size()-1,5,4096,1ull<<40,limits.data(),nullptr,got.data(),got.size()));
    std::cout<<"PASS 512 entry rows x 5 versions, exact v5 bytes and rejected invalid ranges/flags/group\n";
}
static void allocator_parity(){
    struct R { uint32_t first,count; bool operator==(const R&)const=default; };
    static_assert(sizeof(R)==8&&offsetof(R,count)==4);
    auto less=[](R a,R b){return a.first<b.first;};
    std::mt19937_64 rng(75768);
    for(unsigned trial=0;trial<128;++trial){
        std::vector<R> used,expected,actual;
        uint32_t cursor=1;
        for(unsigned i=0;i<64;++i){
            uint32_t gap=rng()%11,n=1+rng()%32;
            if(gap)expected.push_back({cursor,gap});
            cursor+=gap;used.push_back({cursor,n});cursor+=n;
        }
        std::shuffle(used.begin(),used.end(),rng);
        actual.resize(used.size());
        Oc_Chunk_Storage_Free_Built result{};
        assert(oc_chunk_storage_build_free(used.data(),used.size(),actual.data(),actual.size(),&result));
        actual.resize(result.len);assert(actual==expected&&result.next==cursor);
        auto rn=cursor,cn=cursor;
        std::vector<R> held;
        auto release_cpp=[&](R r){
            expected.push_back(r);std::sort(expected.begin(),expected.end(),less);
            size_t n=0;
            for(auto q:expected){
                if(n&&expected[n-1].first+expected[n-1].count==q.first)expected[n-1].count+=q.count;
                else expected[n++]=q;
            }
            expected.resize(n);
        };
        auto release_rust=[&](R r){
            actual.push_back(r);size_t n=0;assert(oc_chunk_storage_merge_free(actual.data(),actual.size(),&n));actual.resize(n);
        };
        for(unsigned op=0;op<200;++op){
            if(!held.empty()&&rng()%3==0){
                const size_t i=rng()%held.size();const auto r=held[i];held.erase(held.begin()+i);
                release_cpp(r);release_rust(r);
            }else{
                const uint32_t count=1+rng()%21,min=rng()%4?0:cn+uint32_t(rng()%23);
                uint32_t first=0;
                for(size_t i=0;i<expected.size();++i){
                    auto &r=expected[i];
                    if(r.first<min||r.count<count)continue;
                    first=r.first;
                    if(r.count==count)expected.erase(expected.begin()+i);
                    else {r.first+=count;r.count-=count;}
                    break;
                }
                if(!first){first=std::max(cn,min);if(first>cn)release_cpp({cn,first-cn});cn=first+count;}
                Oc_Chunk_Storage_Allocation got{};
                assert(oc_chunk_storage_allocate(actual.data(),actual.size(),count,min,rn,&got));
                actual.resize(got.len);if(got.gap_count)release_rust({got.gap_first,got.gap_count});rn=got.next;
                assert(got.first==first);held.push_back({first,count});
            }
            assert(actual==expected&&rn==cn);
        }
    }
    std::array<R,2> bad{{{1,4},{3,4}}},free{};
    Oc_Chunk_Storage_Free_Built built{};
    assert(!oc_chunk_storage_build_free(bad.data(),2,free.data(),2,&built));
    bad={{{UINT32_MAX,1},{1,1}}};
    assert(!oc_chunk_storage_build_free(bad.data(),2,free.data(),2,&built));
    Oc_Chunk_Storage_Allocation got{};
    assert(!oc_chunk_storage_allocate(nullptr,0,1,UINT32_MAX,10,&got));
    std::cout<<"PASS 128 sector layouts and 25600 allocate/release operations, exact free list & next sector\n";
}
static void io_parity(){
    namespace fs=std::filesystem;
    auto dir=fs::temp_directory_path()/("oc-rust-io-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(dir));
    auto rustp=dir/"rust.region",cppp=dir/"cpp.region";
    auto path=rustp.u8string();auto bytes=reinterpret_cast<const uint8_t*>(path.data());
    assert(!oc_chunk_storage_open_file(bytes,path.size()));
    {std::ofstream f(rustp,std::ios::binary);assert(f);}
    {std::ofstream f(cppp,std::ios::binary);assert(f);}
    auto* file=oc_chunk_storage_open_file(bytes,path.size());assert(file);
    std::fstream cpp(cppp,std::ios::binary|std::ios::in|std::ios::out);assert(cpp);
    std::mt19937_64 rng(8343);std::vector<uint8_t> data(65536),read(65536),reference(65536);
    for(unsigned i=0;i<512;++i){
        const uint64_t offset=rng()%(1<<20);
        const size_t n=1+rng()%data.size();
        for(size_t k=0;k<n;++k)data[k]=uint8_t(rng());
        assert(oc_chunk_storage_write_at(file,offset,data.data(),n));
        cpp.seekp(offset);cpp.write(reinterpret_cast<const char*>(data.data()),n);assert(cpp);
        const uint64_t pos=rng()%(offset+1);
        const size_t len=std::min<uint64_t>(1+rng()%read.size(),offset+n-pos);
        assert(oc_chunk_storage_read_at(file,pos,read.data(),len));
        cpp.seekg(pos);cpp.read(reinterpret_cast<char*>(reference.data()),len);assert(cpp);
        assert(std::equal(read.begin(),read.begin()+len,reference.begin()));
    }
    cpp.flush();assert(cpp);cpp.close();
    oc_chunk_storage_close_file(file);
    assert(fs::file_size(rustp)==fs::file_size(cppp));
    auto get=[](const fs::path&p){std::ifstream f(p,std::ios::binary);return std::vector<char>(std::istreambuf_iterator<char>(f),{});};
    assert(get(rustp)==get(cppp));
    file=oc_chunk_storage_open_file(bytes,path.size());assert(file);
    assert(!oc_chunk_storage_read_at(file,fs::file_size(rustp),read.data(),4));
    assert(!oc_chunk_storage_write_at(file,UINT64_MAX,data.data(),1));
    oc_chunk_storage_close_file(file);fs::remove_all(dir);
    std::cout<<"PASS 512 positional sparse/overlap IO pairs, exact bytes and reopen/EOF\n";
}
static void bench(){
    std::mt19937_64 rng(123456);
    std::vector<Set> sets;
    for(int i=0;i<192;++i)sets.push_back(make(rng,1u<<unsigned(i%5),i%6,32768));
    using Clock=std::chrono::steady_clock;
    std::vector<uint8_t> cpp;uint64_t sink=0;
    auto run=[&](bool rust,bool crc){
        const auto begin=Clock::now();uint64_t acc=0;
        for(int rep=0;rep<12;++rep)for(const auto& s:sets){
            if(crc){
                const std::span<const uint8_t> data(reinterpret_cast<const uint8_t*>(s.flat.data()),s.flat.size()*2);
                acc+=rust?crc_rust(data):crc_reference(data);
            }else if(rust){
                auto e=packed(s);acc+=e.status==0?e.len+e.data[0]:e.status;
            }else{
                auto e=Packed_Block_Rle::encode(s.bits,s.palette,s.words,s.flat.size(),cpp);
                acc+=e==Packed_Block_Rle::Result::Rle?cpp.size()+cpp[0]:unsigned(e);
            }
        }
        sink^=acc;
        return std::pair{std::chrono::duration<double,std::milli>(Clock::now()-begin).count(),acc};
    };
    for(bool crc:{false,true})for(int rep=0;rep<2;++rep){
        auto a=run(false,crc),b=run(true,crc),c=run(true,crc),d=run(false,crc);
        assert(a.second==b.second&&a.second==c.second&&a.second==d.second);
        std::cout<<(crc?"CRC":"RLE")<<" ABBA "<<rep<<" C++ "<<a.first<<" Rust "<<b.first<<" Rust "<<c.first<<" C++ "<<d.first
                 <<" ms / "<<sets.size()*12<<" fields\n";
    }
    std::cout<<"bench checksum "<<sink<<"\n";
}
int main(int argc,char** argv){
    parity();
    metadata_parity();
    index_parity();
    entry_parity();
    allocator_parity();
    io_parity();
    if(argc>1&&std::string_view(argv[1])=="--bench")bench();
}
