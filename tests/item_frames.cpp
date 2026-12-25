#include "world/decoration/Item_Frames.h"
#include "world/decoration/Item_Frame_Mesh.h"
#include <cassert>
#include <sstream>

Block_Registry::Block_Registry(){
    m_properties.resize(1200);
    for(auto b:{Block_Types::Stone,Block_Types::Iron_Helmet,Block_Types::Rift_Coffer,Block_Types::Item_Frame,Block_Types::Wall_Art,Block_Types::Solar_Clock})
        m_properties[unsigned(b)].name="Known";
    m_properties[unsigned(Block_Types::Iron_Helmet)].max_durability=165;
    m_properties[unsigned(Block_Types::Solar_Clock)].uv_icon={.1f,.2f,.3f,.4f};
    m_properties[unsigned(Block_Types::Leather_Helmet)].uv_icon={.41f,.42f,.43f,.44f};
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types t)const{return m_properties.at(unsigned(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

int main(){
    using B=Block_Types;
    {
        Item_Frame_Visual colored;colored.item=B::Leather_Helmet;colored.pigment=0x01123456u;
        colored.item_uv=glm::vec4(.1f,.2f,.3f,.4f);
        std::vector<Chunk_Vertex> mesh,ordinary;std::vector<Item_Tint_Range> ranges;
        Item_Frame_Mesh::append(mesh,colored,&ranges);Item_Frame_Mesh::append(ordinary,colored);
        assert(mesh.size()==12&&ordinary.size()==12&&ranges.size()==1&&ranges[0].first==6&&ranges[0].count==6&&ranges[0].pigment==colored.pigment);
        assert(mesh[6].u==.1f&&ordinary[6].u==.41f);
        for(size_t i=0;i<6;++i)assert(mesh[i].u==ordinary[i].u&&mesh[i].v==ordinary[i].v);
    }
    Item_Frames frames;
    assert(frames.place({0,81,0},2)&&!frames.place({0,81,0},2));
    assert(!Item_Frames::face({0,1,0}));
    assert(Item_Frames::face({0,0,1})==2);
    assert(frames.frames()[0].cell()==glm::ivec3(0,81,1));
    assert(frames.comparator_signal({0,81,0},{0,0,1})==0);
    assert(!frames.comparator_signal({0,81,0},{0,0,-1}));
    assert(!frames.comparator_signal({0,81,1},{0,0,1}));
    const glm::vec3 eye{.5f,81.5f,3.0f};
    const auto hit=frames.aim(eye,{0,0,-1},3);
    assert(hit&&hit->index==0&&hit->distance<2.f);
    assert(!frames.aim({.95f,81.5f,3},{0,0,-1},3));
    assert(!frames.aim({.5f,81.5f,-1},{0,0,1},3)); // wall side can never aim
    Item_Stack original{B::Iron_Helmet,1,53};
    original.custom_name="Steel";original.enchant_protection=3;
    assert(frames.display(0,original)&&!frames.display(0,original));
    for(int i=0;i<11;++i){
        assert(frames.comparator_signal({0,81,0},{0,0,1})==(i%8)+1);
        assert(frames.rotate(0));
    }
    assert(frames.frames()[0].angle==3);
    assert(!frames.take(0,[](const auto&){return false;}));
    auto blocked=frames.audit({0,81,0},[](const auto&){return true;},[](const auto&){return false;});
    assert(!blocked&&frames.frames().size()==1&&frames.frames()[0].item.damage==53);
    std::array<Item_Stack,Coffer_Payload::slots> contents{};contents[19]={B::Stone,37};Item_Stack coffer;
    assert(Coffer_Payload::pack(contents,coffer));
    assert(frames.place({2,81,0},1)&&frames.display(1,coffer));
    std::stringstream saved;frames.write(saved);
    assert(saved.str().starts_with("OPTICRAFT_ITEM_FRAMES 1\n"));
    Item_Frames restored;assert(saved&&restored.read(saved)&&restored.frames().size()==2);
    const auto& item=restored.frames()[0].item;
    assert(item.damage==53&&item.custom_name=="Steel"&&item.enchant_protection==3&&restored.frames()[0].angle==3);
    assert(Coffer_Payload::equal(restored.frames()[1].item,coffer));
    assert(restored.comparator_signal({0,81,0},{0,0,1})==4);
    assert(restored.comparator_signal({2,81,0},{1,0,0})==1);
    Item_Frames alternate=restored;
    assert(alternate.erase(0)&&alternate.comparator_signal({2,81,0},{1,0,0})==1);
    assert(!alternate.comparator_signal({0,81,0},{0,0,1}));
    assert(alternate.place({-8,81,-2},3)); // index reorder on out-of-order placement
    assert(alternate.comparator_signal({-8,81,-2},{-1,0,0})==0);
    assert(alternate.comparator_signal({2,81,0},{1,0,0})==1);
    assert(restored.take(0,[](const auto& x){return x.type==B::Iron_Helmet;}));
    assert(restored.frames()[0].angle==0&&restored.frames()[0].item.is_empty());
    std::stringstream bad("OPTICRAFT_ITEM_FRAMES 1\n1\n0 81 0 2 8 -\n");
    assert(!restored.read(bad)&&restored.frames().size()==2);
    unsigned published=0;
    const auto count=restored.audit({0,81,0},[](const auto&){return true;},[&](const auto&){++published;return true;});
    assert(published==2&&count==2&&restored.frames().empty());
    const glm::ivec3 wall(0,81,0);
    assert(!restored.place(wall,2,22));
    assert(restored.place(wall,2,1)&&!restored.place(wall,2));
    assert(restored.frames()[0].drop()==B::Wall_Art);
    assert(!restored.display(0,original)&&!restored.rotate(0));
    assert(!restored.comparator_signal(wall,{0,0,1}));
    assert(restored.aim({.95f,81.5f,3},{0,0,-1},3));
    assert(restored.next_art(0)&&restored.next_art(0));
    assert(restored.frames()[0].art==3);
    assert(restored.next_art(0)&&restored.frames()[0].art==1);
    assert(restored.place({2,81,0},1)&&restored.display(1,coffer));
    std::stringstream mixed;restored.write(mixed);
    assert(mixed.str().starts_with("OPTICRAFT_ITEM_FRAMES 2\n"));
    Item_Frames gallery;
    assert(gallery.read(mixed)&&gallery.frames().size()==2);
    assert(gallery.frames()[0].art==1&&!gallery.frames()[1].art);
    assert(Coffer_Payload::equal(gallery.frames()[1].item,coffer));
    for(auto invalid:{"0 81 0 2 0 22 -", "0 81 0 2 3 1 -", "0 81 0 2 0 1 0100"}){
        std::stringstream bad_art(std::string("OPTICRAFT_ITEM_FRAMES 2\n1\n")+invalid+"\n");
        assert(!gallery.read(bad_art)&&gallery.frames().size()==2);
    }
    assert(gallery.erase(0));
    std::stringstream plain;gallery.write(plain);
    assert(plain.str().starts_with("OPTICRAFT_ITEM_FRAMES 1\n"));

    Item_Frames wide;
    assert(wide.place(wall,2,7));
    assert(Item_Frames::art_width(wide.frames()[0].art)==2&&Item_Frames::art_height(wide.frames()[0].art)==2);
    assert(wide.frames()[0].center()==glm::vec3(1,82,0.543f+.5f));
    assert(wide.frames()[0].covers({1,82,0})&&!wide.frames()[0].covers({2,82,0}));
    assert(!wide.place({1,82,0},2)&&!wide.place({1,80,0},2,7));
    assert(wide.aim({1.5f,82.5f,3},{0,0,-1},3));
    assert(!wide.aim({2.1f,82.5f,3},{0,0,-1},3));
    for(int i=0;i<3;++i)assert(wide.next_art(0));
    assert(wide.frames()[0].art==7);
    std::stringstream large_save;wide.write(large_save);Item_Frames wide_copy;assert(wide_copy.read(large_save)&&wide_copy.frames()[0].covers({1,82,0}));
    std::stringstream overlapping("OPTICRAFT_ITEM_FRAMES 2\n2\n0 81 0 2 0 7 -\n1 82 0 2 0 0 -\n");
    assert(!wide_copy.read(overlapping)&&wide_copy.frames().size()==1);
    Item_Frame_Visual wall_art{{0,0,0},{0,0,1},B::Air,0,15,7};std::vector<Chunk_Vertex> large_mesh;
    Item_Frame_Mesh::append(large_mesh,wall_art);
    assert(large_mesh.size()==6);
    for(const auto& vertex:large_mesh)assert(std::abs(vertex.x-.96f)<.0001f||std::abs(vertex.x+.96f)<.0001f);
    assert(wide.erase(0)&&wide.place(wall,2,4)&&wide.frames()[0].covers({1,81,0})&&!wide.frames()[0].covers({1,82,0}));

    // Every new aspect, side, center click and full-footprint lifecycle.
    for(uint8_t art:{uint8_t(10),uint8_t(13),uint8_t(16),uint8_t(19)})for(uint8_t side=0;side<4;++side){
        Item_Frames f;
        Item_Frames::Frame shape{wall,side,0,{},art};
        const auto clicked=wall+shape.tangent()*int(Item_Frames::art_width(art)-1)+glm::ivec3(0,int(Item_Frames::art_height(art)-1),0);
        const auto choice=f.find_art(clicked,side,false,[&](glm::ivec3 p){return shape.covers(p);});
        assert(choice&&choice->anchor==wall&&choice->art==art);
        const auto small=f.find_art(clicked,side,true,[&](glm::ivec3 p){return shape.covers(p);});
        assert(small&&small->anchor==clicked&&small->art==1);
        assert(f.place(choice->anchor,side,art)&&!f.can_place(clicked,side));
        unsigned covered=0;assert(f.frames()[0].each_support([&](auto p){++covered;return f.frames()[0].covers(p);}));
        assert(covered==Item_Frames::art_width(art)*Item_Frames::art_height(art));
        for(int n=0;n<3;++n)assert(f.next_art(0));assert(f.frames()[0].art==art);
        std::stringstream out;f.write(out);Item_Frames reload;
        assert(reload.read(out)&&reload.frames()[0].covers(clicked)&&reload.frames()[0].art==art);
    }
    Item_Frames clocks;
    assert(clocks.place(wall,2) && clocks.display(0,{B::Solar_Clock,1}) && clocks.rotate(0));
    std::stringstream stored;
    clocks.write(stored);
    const auto record=stored.str();
    Item_Frame_Visual visual{clocks.frames()[0].center(),{0,0,1},B::Solar_Clock,1,240.f,0};
    std::vector<Chunk_Vertex> resting, day, night;
    Item_Frame_Mesh::append(resting,visual);
    visual.item_uv=glm::vec4(.4f,.5f,.6f,.7f);
    Item_Frame_Mesh::append(day,visual);
    visual.item_uv=glm::vec4(.7f,.8f,.9f,1.f);
    Item_Frame_Mesh::append(night,visual);
    assert(resting.size()==12 && day.size()==12 && night.size()==12);
    for (size_t i=0;i<resting.size();++i) {
        const auto [x,y,z,u,v,nx,ny,nz,light]=resting[i];
        const auto [xx,yy,zz,uu,vv,nnx,nny,nnz,ll]=day[i];
        assert(x==xx && y==yy && z==zz && nx==nnx && ny==nny && nz==nnz && light==ll);
        const auto& n=night[i];
        assert(n.x==x && n.y==y && n.z==z);
        if(i<6) assert(u==uu && v==vv && n.u==u && n.v==v);
        else assert(uu!=u && vv!=v && n.u!=uu && n.v!=vv);
    }
    assert(clocks.comparator_signal(wall,{0,0,1})==2);
    std::stringstream new_record; clocks.write(new_record);
    assert(record==new_record.str());
    Item_Frames reload; assert(reload.read(stored));
    assert(reload.frames()[0].item.type==B::Solar_Clock && reload.frames()[0].angle==1);
    assert(reload.take(0,[](const auto& stack){return stack.type==B::Solar_Clock;}));

}
