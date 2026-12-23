#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/decoration/Item_Frame_Mesh.h"
#include "world/decoration/Wall_Map_Visual.h"
#include "world/decoration/Wall_Map_Drop.h"
#include "world/survey/Survey_Map.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <sstream>
#include <tuple>
#include <vector>

using B=Block_Types;
using Store=Survey_Map::Store;
using Tile_Ptr=Wall_Map_Visual::Tile_Ptr;
constexpr auto S=Survey_Map::side;
constexpr size_t tile_bytes=sizeof(uint32_t)*S*S;
constexpr uint32_t paper=0xc5a16a;

Block_Registry::Block_Registry(){
    m_properties.resize(1300);
    m_properties[unsigned(B::Item_Frame)].name="Item Frame";
    m_properties[unsigned(B::Item_Frame)].uv_icon={.12f,.18f,.25f,.29f};
    m_properties[unsigned(k_filled_survey_map)].name="Filled Survey Map";
    m_properties[unsigned(k_filled_survey_map)].uv_icon={.30f,.40f,.60f,.70f};
    m_properties[unsigned(B::Wall_Art)].name="Wall Art";
    m_properties[unsigned(B::Solar_Clock)].name="Clock";
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types b)const{return m_properties.at(unsigned(b));}
const Block_Properties& Block_Registry::get_properties(Block_ID b)const{return m_properties.at(unsigned(b));}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

std::string save(const Store& maps){
    std::ostringstream out;
    assert(maps.save(out));
    return out.str();
}
std::string save(const Item_Frames& frames){
    std::ostringstream out;
    frames.write(out);
    assert(out);
    return out.str();
}
bool nearly(float a,float b){return std::abs(a-b)<.0001f;}
glm::vec3 pos(const Chunk_Vertex& v){return {v.x,v.y,v.z};}
bool equal(glm::vec3 a,glm::vec3 b){return glm::distance(a,b)<.0001f;}

void immutable_map_and_upload(){
    Store maps;
    auto* a=maps.try_create(0,0,0); auto* b=maps.try_create(0,192,0);
    assert(a&&b&&a->id==1&&b->id==2&&S==48);
    a->colors[0]=0x123456; a->colors[S*S-1]=0xabcdef; a->colors[5]=0xff000000u;
    b->colors[4]=0x006040;
    const auto canonical=save(maps);
    const auto visual_a=maps.wall_pixels(1),visual_b=maps.wall_pixels(2);
    assert(visual_a&&visual_b&&visual_a!=visual_b&&visual_a->slot!=visual_b->slot);
    assert(visual_a->pixels.size()==S*S&&visual_a->pixels[0]==0x123456&&visual_a->pixels[S*S-1]==0xabcdef);
    assert(visual_a->pixels[1]==paper&&visual_b->pixels[0]==paper&&visual_b->pixels[4]==0x006040);
    assert((visual_a->pixels[5]&0x00ffffffu)==0u); // explored true black is not parchment
    assert(!maps.wall_pixels(0)&&!maps.wall_pixels(3)&&maps.wall_pixels(1)==visual_a);
    assert(save(maps)==canonical);

    Wall_Map_Visual::Upload_Slots residency;
    std::vector<size_t> uploaded;
    const auto activate=[&](std::initializer_list<Tile_Ptr> v){
        const std::vector<Tile_Ptr> current(v);
        return residency.refresh(std::span<const Tile_Ptr>(current),[&](size_t offset,const auto& pixels){
            assert(offset%tile_bytes==0&&offset<256*tile_bytes&&pixels.size()==S*S);
            uploaded.push_back(offset);
        });
    };
    assert(activate({visual_a,visual_b})==2);
    assert(uploaded.size()==2);
    assert(std::ranges::find(uploaded,size_t(visual_a->slot)*tile_bytes)!=uploaded.end());
    assert(std::ranges::find(uploaded,size_t(visual_b->slot)*tile_bytes)!=uploaded.end());
    assert(activate({visual_b,visual_a,visual_a})==0&&uploaded.size()==2);
    assert(!Store::survey(*a,1,32,32,169,[](int,int){return 0x135704u;}));
    assert(maps.wall_pixels(1)==visual_a&&save(maps)==canonical);
    assert(Store::survey(*a,0,32,32,169,[](int x,int z){return x==2&&z==3?0x734234u:0u;}));
    const auto replacement=maps.wall_pixels(1);
    assert(replacement&&replacement!=visual_a&&replacement->slot==visual_a->slot);
    assert(replacement->pixels[3*S+2]==0x734234&&visual_a->pixels[3*S+2]==paper);
    assert(maps.wall_pixels(2)==visual_b);
    assert(activate({replacement,visual_b})==1&&uploaded.back()==size_t(replacement->slot)*tile_bytes);
    assert(!Store::survey(*a,0,32,32,169,[](int x,int z){return x==2&&z==3?0x734234u:0u;}));
    assert(maps.wall_pixels(1)==replacement&&activate({replacement,visual_b})==0);

    const auto changed=save(maps);
    std::istringstream truncated(changed.substr(0,changed.size()-1));
    assert(!maps.open(truncated)&&save(maps)==changed&&maps.wall_pixels(1)==replacement);
    std::istringstream valid(changed);
    assert(maps.open(valid)&&save(maps)==changed);
    const auto reopened=maps.wall_pixels(1);
    assert(reopened&&reopened!=replacement&&reopened->slot==replacement->slot&&reopened->pixels==replacement->pixels);
    assert(activate({reopened})==1);
    Store distinct;
    assert(distinct.try_create(0,0,0));
    const auto second_world=distinct.wall_pixels(1);
    assert(second_world&&second_world->slot==reopened->slot&&second_world->pixels[0]==paper&&reopened->pixels[0]==0x123456);
    assert(activate({second_world})==1&&activate({second_world})==0);
    residency.clear();
    assert(activate({second_world,{},second_world})==1&&activate({second_world})==0);
    static_assert(Wall_Map_Visual::max_slots==256&&Wall_Map_Visual::gl_tiles_per_axis==16);
    static_assert(Wall_Map_Visual::buffer_bytes==2359296u&&Wall_Map_Visual::tile_bytes==9216u);
    constexpr unsigned last=255, side=Wall_Map_Visual::side, row=Wall_Map_Visual::gl_tiles_per_axis;
    static_assert((last%row)*side+side-1==767&&(last/row)*side+side-1==767);
    static_assert(last*side*side+(side-1)*side+side-1==Wall_Map_Visual::buffer_bytes/sizeof(uint32_t)-1);
    maps.clear();
    assert(!maps.wall_pixels(1)&&reopened->pixels[3*S+2]==0x734234);

    Store enlarged;
    assert(enlarged.try_create(0,0,0));
    assert(enlarged.try_enlarge(2,1,0,[]{return true;}));
    assert(enlarged.try_create_landmark(3,15,17,Survey_Map::Landmark_Kind::Heathwatch));
    const auto map4=save(enlarged);
    assert(map4.starts_with("MAP4"));
    const auto scaled_tile=enlarged.wall_pixels(2),landmark_tile=enlarged.wall_pixels(3);
    assert(scaled_tile&&landmark_tile&&scaled_tile->slot!=landmark_tile->slot);
    assert(enlarged.find(2)->span()==384&&enlarged.find(3)->landmark_world()==std::pair(15,17));
    assert(landmark_tile->pixels[4*S+3]==0xc77834&&landmark_tile->pixels[4*S+5]==0x392c23);
    assert(landmark_tile->pixels[5*S+4]==paper&&scaled_tile->pixels[4*S+3]==paper);
    assert(!enlarged.find(3)->colors[4*S+3]&&save(enlarged)==map4);
    Store full;std::array<bool,256> appeared{};
    for(unsigned i=1;i<=256;++i){
        auto* q=full.try_create(0,int(i)*192,0);
        assert(q&&q->id==i);
        const auto tile=full.wall_pixels(i);
        assert(tile&&unsigned(tile->slot)<appeared.size()&&!appeared[tile->slot]);
        appeared[tile->slot]=true;
    }
    assert(std::ranges::all_of(appeared,[](bool v){return v;})&&!full.try_create(0,0,0));
    assert(!full.wall_pixels(257));
    std::cout<<"Wall-map immutable tiles, unchanged MAP bytes, 256 distinct slots, cache generations and refresh upload bounds passed.\n";
}

void geometry_and_existing_item_owner(){
    for(const auto& wall_n:Item_Frames::normals){
        const glm::vec3 n(wall_n),up{0,1,0},right=glm::cross(up,n);
        const glm::vec3 center{1.5f,14.5f,-7.5f};
        std::array<glm::vec3,8> north_west{};
        for(unsigned angle=0;angle<8;++angle){
            Item_Frame_Visual face{center,n,k_filled_survey_map,uint8_t(angle),129.f,0};
            face.map_slot=uint8_t(255);
            std::vector<Chunk_Vertex> mesh;
            Item_Frame_Mesh::append(mesh,face);
            assert(mesh.size()==6);  // one full chart quad, no CPU per-pixel mesh or backing overlap
            assert(glm::dot(glm::cross(pos(mesh[1])-pos(mesh[0]),pos(mesh[2])-pos(mesh[0])),n)>.99f);
            unsigned top_left=0,unique=0;
            std::array<bool,4> corners{};
            for(const auto& v:mesh){
                auto p=pos(v)-center;
                const float x=glm::dot(p,right),y=glm::dot(p,up);
                assert(nearly(std::abs(x),.5f)&&nearly(std::abs(y),.5f)&&nearly(glm::dot(p,n),.009f));
                assert(equal({v.nx,v.ny,v.nz},n)&&v.light==4096.f+255.f*256.f+129.f);
                assert((v.u==0.f||v.u==1.f)&&(v.v==0.f||v.v==1.f));
                const unsigned k=(v.u==1.f?1u:0u)+(v.v==1.f?2u:0u);
                if(!corners[k]){corners[k]=true;++unique;}
                if(angle==0)assert(nearly(x,v.u-.5f)&&nearly(y,.5f-v.v)); // neither axis mirrored
                if(v.u==0.f&&v.v==0.f){north_west[angle]={x,y,0};++top_left;}
            }
            assert(unique==4&&top_left);
        }
        assert(equal(north_west[0],{-.5f,.5f,0.f}));
        assert(equal(north_west[1],{-.5f,-.5f,0.f}));
        for(unsigned i=0;i<4;++i){
            assert(equal(north_west[i],north_west[i+4]));
            for(unsigned j=0;j<i;++j)assert(!equal(north_west[i],north_west[j]));
            const auto a=north_west[i],b=north_west[(i+1)&3u];
            assert(nearly(glm::dot(a,b),0.f)); // each real phase moves one quarter-turn
        }
        Item_Frame_Visual left{center,n,k_filled_survey_map,1,128.f,0};
        left.map_slot=0;auto right_frame=left;right_frame.center+=right;
        std::vector<Chunk_Vertex> a,b;
        Item_Frame_Mesh::append(a,left);Item_Frame_Mesh::append(b,right_frame);
        size_t matching_seam=0;
        for(const auto& p:a)for(const auto& q:b)if(equal(pos(p),pos(q)))++matching_seam;
        assert(matching_seam>=2);
    }
    Item_Frames frames;
    const glm::ivec3 wall(0,80,0);
    Item_Stack map{k_filled_survey_map,1};map.survey_id=2;map.custom_name="Chart QA";
    assert(frames.place(wall,2)&&frames.display(0,map));
    const auto& frame=frames.frames().front();
    for(unsigned phase=0;phase<8;++phase){
        assert(frame.angle==phase&&frames.comparator_signal(wall,{0,0,1})==phase+1);
        auto before=save(frames);
        Item_Frame_Visual f{frame.center(),{0,0,1},frame.item.type,frame.angle,68.f,0};
        std::vector<Chunk_Vertex> old_icon,chart;
        Item_Frame_Mesh::append(old_icon,f);
        assert(old_icon.size()==12&&std::ranges::all_of(old_icon,[](const auto& v){return v.light==68.f;}));
        f.map_slot=0;Item_Frame_Mesh::append(chart,f);
        assert(chart.size()==6&&chart.front().light==4164.f);
        assert(save(frames)==before && frames.rotate(0));
    }
    assert(frame.angle==0&&!frames.aim({.97f,80.5f,3},{0,0,-1},3)); // enlarged visual does not grow input hitbox
    std::istringstream prior(save(frames));
    Item_Frames reopened;
    assert(reopened.read(prior)&&reopened.frames()[0].item.survey_id==2&&reopened.frames()[0].item.custom_name=="Chart QA");
    assert(reopened.take(0,[](const Item_Stack& item){return item.survey_id==2&&item.custom_name=="Chart QA";}));
    std::cout<<"Four wall normals x 8 old phases, 6-vertex chart, corner UV, full-face seam, icon fallback and untouched frame bytes/comparator passed.\n";
}


void physical_chart_drop(){
    constexpr float half=Config::dropped_item_size*.5f;
    for(uint8_t side=0;side<4;++side)for(uint8_t angle=0;angle<8;++angle){
        Item_Frames frames;
        const glm::ivec3 support(224,67,502);
        Item_Stack chart{k_filled_survey_map,1};chart.survey_id=2;
        assert(frames.place(support,side)&&frames.display(0,chart));
        for(uint8_t i=0;i<angle;++i)assert(frames.rotate(0));
        const auto& f=frames.frames().front();
        const auto lo=glm::vec3(f.cell());
        const auto normal=glm::vec3(Item_Frames::normals[side]);
        const auto drop=Wall_Map_Drop::in_front(f,B::Air);
        assert(drop);
        const auto lower=drop->position-glm::vec3(half,0,half);
        const auto upper=drop->position+glm::vec3(half,2*half,half);
        assert(glm::all(glm::greaterThan(lower,lo))&&glm::all(glm::lessThan(upper,lo+glm::vec3(1))));
        assert(glm::dot(drop->velocity,normal)>.5f&&upper.y<lo.y+.7f);
        const auto prior=save(frames);
        for(const auto occupied:{std::optional<B>(B::Stone),std::optional<B>(B::Emerald),std::optional<B>{}}){
            assert(!Wall_Map_Drop::in_front(f,occupied));
            assert(!frames.take(0,[&](const auto&){return bool(Wall_Map_Drop::in_front(f,occupied));}));
            assert(save(frames)==prior);
        }
        size_t committed=0;
        assert(frames.take(0,[&](const auto& item){
            assert(Wall_Map_Drop::in_front(f,B::Air)&&item.survey_id==2);
            ++committed;return true;
        }));
        assert(!frames.take(0,[&](const auto&){++committed;return true;})&&committed==1);
    }
    std::cout<<"Chart drops leave original support, clear overhead/side boundaries, reject blocked or unloaded space and commit once.\n";
}
int main(){immutable_map_and_upload();geometry_and_existing_item_owner();physical_chart_drop();}
