#pragma once
// Minimal item registry for header-only pet persistence fixtures; game-level
// cargo tests use the actual asset registry and codec.
#include "world/blocks/Block_Types.h"
inline Block_Registry::Block_Registry(){
    m_properties.resize(2048);
    for(size_t i=1;i<m_properties.size();++i)m_properties[i].name="Known "+std::to_string(i);
}
inline Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
inline const Block_Properties& Block_Registry::get_properties(Block_Types t)const{return m_properties.at(static_cast<Block_ID>(t));}
inline const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
inline bool Block_Registry::is_reserved(Block_ID)const{return false;}
