#include "world/storage/World_Transaction.h"
#include <iostream>
#include <random>
#include <chrono>
#include <stdexcept>
namespace T=World_Transaction;
namespace fs=std::filesystem;
using D=T::Domain;
using R=World_Wal::Result;
static int tests=0,passed=0;
static void check(bool v,const char* name){++tests;if(v)++passed;else std::cerr<<"FAIL "<<name<<'\n';}
static T::Change cell(int x,int y,int z,std::string d="overworld") {
    return {{D::Block,std::move(d),x,y,z,0},1,T::block_bytes({65535,255}),T::block_bytes({0,0})};
}
static T::Change inv(){return {{D::Player_Inventory,"",0,0,0,0},1,std::string("a\0b",3),std::string("a\0c",3)};}
static T::Change entity(D domain,uint64_t id,std::string d="nether") {return {{domain,std::move(d),0,0,0,id},1,std::nullopt,std::string("entity\0data",11)};}
static T::Batch sorted(T::Batch b){std::sort(b.begin(),b.end(),[](const auto& a,const auto& c){return a.key<c.key;});return b;}
static void write(std::string& s,size_t off,uint64_t val,size_t len){for(size_t i=0;i<len;++i)s.at(off+i)=static_cast<char>(val>>(8*i));}
int main(){
    using namespace T;
    Batch sample={inv(),cell(INT32_MIN,0,INT32_MAX),entity(D::Entity,UINT64_MAX),entity(D::Physical_Item,UINT64_MAX),
        {{D::Block_Entity,"overworld",-1,64,-2,0},1,"chest",std::nullopt},
        {{D::Player_State,"",0,0,0,0},1,"p0","p1"},{{D::Dimension_State,"custom-dim",0,0,0,0},1,"d0","d1"},
        {{D::Global_State,"",0,0,0,0},1,"g0","g1"}};
    const auto blob=encode(sample); if(!blob){std::cerr<<"fixture failure\n";return 1;}
    check(decode(*blob)==sorted(sample),"all domains binary round trip");
    std::reverse(sample.begin(),sample.end());check(encode(sample)==blob,"canonical capture order");
    check(blob->substr(0,8)=="OCWALTX1","wire magic");
    check(block_bytes({0x1234,0x56})==std::string("\x34\x12\x56",3),"little endian block");
    check(block_state(block_bytes({65535,255}))==Block_State{65535,255},"block range");
    check(!block_state("xx")&&!block_state("xxxx"),"block invalid lengths");
    check(!encode({}),"empty batch");
    check(!encode({cell(0,0,0),cell(0,0,0)}),"duplicate key");
    check(encode({cell(0,0,0,"overworld"),cell(0,0,0,"nether")}).has_value(),"dimension separation");
    check(encode({entity(D::Entity,1),entity(D::Physical_Item,1)}).has_value(),"domain separation");
    auto bad=cell(0,0,0);bad.schema=2;check(!encode({bad}),"unsupported schema");
    bad=cell(0,0,0);bad.before.reset();check(!encode({bad}),"missing old block state");
    bad=cell(0,0,0);bad.after="air";bad.before="air";check(!encode({bad}),"no-op");
    bad=cell(0,0,0);bad.after="xx";check(!encode({bad}),"bad block bytes");
    bad=cell(0,0,0);bad.key.id=1;check(!encode({bad}),"bad block id");
    for(auto d:{"","..",".","a/b","a\\b","a b","a\n"})check(!encode({cell(1,2,3,d)}),"invalid dimension");
    check(!encode({cell(0,0,0,std::string(129,'x'))}),"dimension too long");
    check(encode({cell(0,0,0,std::string(128,'x'))}).has_value(),"dimension max");
    bad=inv();bad.key.dimension="nether";check(!encode({bad}),"global not dimension local");
    bad=inv();bad.key.x=1;check(!encode({bad}),"global not coordinate");
    bad=inv();bad.key.id=1;check(!encode({bad}),"single player identity");
    bad=inv();bad.after.reset();check(!encode({bad}),"inventory cannot disappear");
    bad=entity(D::Entity,0);check(!encode({bad}),"zero entity id");
    bad=entity(D::Entity,1);bad.key.x=1;check(!encode({bad}),"entity key is not position");
    bad=entity(D::Entity,1);bad.after.reset();check(!encode({bad}),"both absent");
    bad=entity(D::Entity,1);bad.after="";auto empty=encode({bad});check(empty&&decode(*empty)==Batch{bad},"present empty distinct from absent");
    std::swap(bad.before,bad.after);auto del=encode({bad});check(del&&decode(*del)==Batch{bad},"delete empty state");
    bad=inv();bad.key.domain=static_cast<D>(255);check(!encode({bad}),"unknown domain");
    // All prefix truncations of a valid composite must fail atomically.
    for(size_t i=0;i<blob->size();++i)check(!decode(std::string_view(*blob).substr(0,i)),"truncated prefix");
    check(!decode(*blob+"x"),"trailing bytes");
    auto one=*encode({cell(1,2,3)});
    for(auto [off,val,len]:std::vector<std::tuple<size_t,uint64_t,size_t>>{{0,0,8},{8,0,4},{8,UINT32_MAX,4},{12,1,4},{16,255,1},{17,1,1},{18,129,2},{36,1,8},{36,0,8}}){
        // id starts at offset 32, schema at 40; mutations at 36 cover id and schema.
        auto s=one;write(s,off,val,len);check(!decode(s),"invalid header field");
    }
    for(auto [off,val,len]:std::vector<std::tuple<size_t,uint64_t,size_t>>{{40,2,2},{42,4,2},{42,1,2},{44,UINT32_MAX,4},{48,UINT32_MAX,4},{44,0,4}}){auto s=one;write(s,off,val,len);check(!decode(s),"invalid field lengths or flags");}
    auto a=*encode({cell(1,0,0)}),b=*encode({cell(2,0,0)});auto both=a+b.substr(header_size);write(both,8,2,4);check(decode(both).has_value(),"ordered wire keys");
    auto wrong=b+a.substr(header_size);write(wrong,8,2,4);check(!decode(wrong),"noncanonical order");
    wrong=a+a.substr(header_size);write(wrong,8,2,4);check(!decode(wrong),"duplicate wire key");
    Batch max;max.reserve(max_changes+1);for(size_t i=0;i<max_changes;++i)max.push_back(cell(static_cast<int>(i),0,0));
    auto many=encode(max);check(many&&decode(*many)==max,"maximum change count");max.push_back(cell(static_cast<int>(max_changes),0,0));check(!encode(max),"count overflow");
    bad=inv();bad.before="x";bad.after=std::string(World_Wal::max_payload-header_size-change_header_size-1,'y');
    auto big=encode({bad});check(big&&big->size()==World_Wal::max_payload&&decode(*big)==Batch{bad},"exact payload cap");bad.after->push_back('z');check(!encode({bad}),"payload cap exceeded");big.reset();
    std::mt19937_64 rng(0x20261210);
    for(int i=0;i<1000;++i){
        Batch batch={inv()};int n=1+rng()%20;
        for(int j=0;j<n;++j){auto c=cell(j,std::bit_cast<int32_t>(static_cast<uint32_t>(rng())),std::bit_cast<int32_t>(static_cast<uint32_t>(rng())),j%2?"nether":"overworld");c.before=block_bytes({static_cast<uint16_t>(rng()),static_cast<uint8_t>(rng())});if(c.before==c.after)c.after=block_bytes({1,0});batch.push_back(std::move(c));}
        auto expect=sorted(batch);std::shuffle(batch.begin(),batch.end(),rng);auto wire=encode(batch);check(wire&&decode(*wire)==expect&&encode(expect)==wire,"random canonical roundtrip");
    }
    for(int i=0;i<1000;++i){std::string s(rng()%256,'\0');for(char& c:s)c=static_cast<char>(rng());auto out=decode(s);check(!out||(encode(*out)==s),"random malformed input");}
    for(int i=0;i<1000;++i){
        auto s=*blob;const auto pos=static_cast<size_t>(rng()%s.size());s[pos]=static_cast<char>(static_cast<unsigned char>(s[pos])^(1u<<(rng()%8)));
        auto out=decode(s);check(!out||encode(*out)==s,"mutated valid envelope canonical or rejected");
    }
    const auto root=fs::temp_directory_path()/ ("oc-txn-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directory(root);
    struct Cleanup{fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
    World_Wal w;World_Wal::Digest digest{123,456};check(w.create(root/"wal",digest),"create real WAL");
    check(read_all(w)==std::vector<Batch>{},"empty real WAL");check(append(w,sample)==R::Committed,"commit composite");
    check(append(w,{inv(),inv()})==R::Rejected&&w.count()==1,"reject malformed without publishing");
    check(append(w,{cell(9,8,7)})==R::Committed,"second batch");w.close();check(w.open(root/"wal",digest),"reopen real WAL");
    check(read_all(w)==std::vector<Batch>{sorted(sample),{cell(9,8,7)}},"published prefix roundtrip");
    check(w.append("not-an-envelope")==R::Committed,"inject valid low-level but invalid logical record");
    check(!read_all(w),"reject whole logical prefix");w.close();check(w.open(root/"wal",digest)&&!read_all(w),"reject malformed prefix after reopen");
    std::cout<<"WORLD TRANSACTION "<<passed<<"/"<<tests<<"\n";return passed==tests?0:1;
}
