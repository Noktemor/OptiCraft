#pragma once
#include "world/blocks/Block_Entity.h"

namespace Record_Player {
constexpr uint8_t playing_bit=Block_Meta::active_bit,filled_bit=16u;
constexpr uint16_t max_ticks=372;
inline uint16_t duration_ticks(unsigned track) noexcept {
    // Длины оригинальных треков синтезатора, округлённые вверх до тика.
    constexpr std::array<uint16_t,3> value{308,372,263};
    return track<value.size()?value[track]:0;
}

inline int track(Block_Types item) noexcept {
    switch(item){
        case Block_Types::Dawn_Disc:return 0;
        case Block_Types::Rift_Disc:return 1;
        case Block_Types::Cinder_Disc:return 2;
        default:return -1;
    }
}
inline bool valid_disc(const Item_Stack& stack) noexcept {
    return track(stack.type)>=0&&stack.count==1;
}
// Сигнал зависит от пластинки в слоте, а не от наличия аудиоустройства,
// расстояния до игрока или окончания звуковой дорожки.
inline int comparator_output(const Block_Entity& player) noexcept {
    if(player.type!=Block_Entity_Type::Record_Player||player.slots.size()!=1||
       !valid_disc(player.slots[0]))return 0;
    return track(player.slots[0].type)+1;
}
inline bool playing(const Block_Entity& player) noexcept {
    return player.record_ticks_left!=0&&comparator_output(player)!=0;
}
inline bool tick(Block_Entity& player) noexcept {
    if(playing(player))--player.record_ticks_left;
    else player.record_ticks_left=0;
    return playing(player);
}
inline bool playlist_chest(const Block_Entity& chest) noexcept {
    return shared_chest_entity(chest.type)&&!chest.has_pair()&&
           chest.slots.size()==Block_Entity_Slots::chest;
}
struct Playlist_Advance {bool started=false,swapped=false;};
// Swap entire stacks so the playing disc always remains recoverable. The
// previous record goes in the precise slot being played next, not a free slot.
inline Playlist_Advance advance(Block_Entity& player,Block_Entity* chest,bool replay) {
    if(!chest||!playlist_chest(*chest)||player.type!=Block_Entity_Type::Record_Player||
       player.slots.size()!=1)return {};
    auto& current=player.slots[0];
    if(!current.is_empty()&&!valid_disc(current))return {};
    const int size=int(chest->slots.size());
    const int last=player.record_playlist_slot>=0&&player.record_playlist_slot<size?player.record_playlist_slot:-1;
    for(int i=1;i<=size;++i){
        const int next=(last+i)%size;
        auto& slot=chest->slots[size_t(next)];
        if(!valid_disc(slot))continue;
        std::swap(current,slot);
        player.record_playlist_slot=static_cast<int8_t>(next);
        player.record_ticks_left=duration_ticks(unsigned(track(current.type)));
        return {true,true};
    }
    player.record_playlist_slot=-1;
    if(!replay||!valid_disc(current))return {};
    player.record_ticks_left=duration_ticks(unsigned(track(current.type)));
    return {true,false};
}

inline Playlist_Advance tick_playlist(Block_Entity& player,Block_Entity* chest) {
    if(tick(player))return {};
    return advance(player,chest,true);
}

inline bool insert_from_inventory(Item_Stack& source,Block_Entity& player) {
    if(player.type!=Block_Entity_Type::Record_Player||player.slots.size()!=1||
       !player.slots[0].is_empty()||!valid_disc(source))return false;
    player.slots[0]=std::move(source);
    source={};
    player.record_ticks_left=duration_ticks(unsigned(track(player.slots[0].type)));
    return true;
}
// Store before consuming; return before clearing. The injected callbacks
// are synchronous inventory commits under the simulation owner.
template<class Store, class Return>
bool interact(Block_Entity& player,Item_Stack selected,Store&& store,Return&& give) {
    if(player.type!=Block_Entity_Type::Record_Player||player.slots.size()!=1)return false;
    auto& bay=player.slots[0];
    if(!bay.is_empty()) {
        if(!valid_disc(bay)||!give(bay))return false;
        bay={};
        player.record_ticks_left=0;
        return true;
    }
    if(selected.is_empty())return false;
    selected.count=1;
    if(!valid_disc(selected))return false;
    return store(selected.type,[&] {
        player.record_ticks_left=duration_ticks(unsigned(track(selected.type)));
        bay=std::move(selected);
        return true;
    });
}
}
