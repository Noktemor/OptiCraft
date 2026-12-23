#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/blocks/Block_Entity_Store.h"
#include "world/logic/Lectern.h"
#include <cassert>
#include <iostream>
#include <chrono>
using B=Block_Types;
Block_Registry::Block_Registry(){
    m_properties.resize(1400);
    for(unsigned i=1;i<m_properties.size();++i)m_properties[i].name="Item "+std::to_string(i);
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry registry;return registry;}
const Block_Properties& Block_Registry::get_properties(B type) const{return get_properties(static_cast<Block_ID>(type));}
const Block_Properties& Block_Registry::get_properties(Block_ID id) const{return m_properties.at(id<m_properties.size()?id:0);}
Block_ID Block_Registry::get_block_id(const std::string& name) const {
    for(unsigned i=1;i<m_properties.size();++i)if(m_properties[i].name==name)return static_cast<Block_ID>(i);
    return 0;
}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
int main(){
    const auto path=std::filesystem::temp_directory_path()/("oc_books_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".json");
    Block_Entity_Map src,out;
    const glm::ivec3 stand{31,4,0},shelf{32,4,0};
    src[stand]=Block_Entity::make(block_entity_type_for(B::Lectern));
    src[shelf]=Block_Entity::make(block_entity_type_for(B::Scribe_Shelf));
    auto& pages=src.at(stand).slots.at(0);
    pages={k_signed_book,1};
    pages.book=std::make_shared<const std::string>(Player_Book::encode({"Книга",{"Привет","","Мир"}}).value());
    auto& books=src.at(shelf).slots;
    books.at(0)={B::Book,1};books.at(3)={k_draft_book,1};books.at(5)=pages;
    assert(Block_Entity_Store::save(path,src)&&Block_Entity_Store::load(path,out));
    assert(out.at(stand).type==Block_Entity_Type::Lectern&&out.at(shelf).type==Block_Entity_Type::Scribe_Shelf);
    assert(*out.at(stand).slots.at(0).book==*pages.book);
    assert(*out.at(shelf).slots.at(5).book==*pages.book);
    assert(out.at(shelf).slots.at(3).type==k_draft_book&&out.at(shelf).slots.at(1).is_empty());
    std::filesystem::remove(path);
    std::cout<<"PASS book persistence, blank page and sparse shelf slots\n";
}
