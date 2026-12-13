#include "audio/WorldAudio.h"
#include "world/blocks/Record_Player.h"
#include "world/structures/Dungeon_Loot.h"
#include <cassert>
#include <iostream>

int main(){
    using B=Block_Types;
    auto player=Block_Entity::make(Block_Entity_Type::Record_Player);
    int committed=0,given=0;
    auto store=[&](B type,auto commit){assert(type==B::Rift_Disc);if(!commit())return false;++committed;return true;};
    auto reject=[](auto&&...){return false;};
    assert(!Record_Player::interact(player,{B::Torch,7},store,reject));
    assert(!Record_Player::interact(player,{B::Rift_Disc,1},reject,reject));
    assert(player.slots[0].is_empty());
    assert(Record_Player::interact(player,{B::Rift_Disc,3},store,reject)&&committed==1);
    assert(player.slots[0].type==B::Rift_Disc&&player.slots[0].count==1);
    assert(!Record_Player::interact(player,{B::Dawn_Disc,1},store,reject)&&committed==1);
    assert(player.slots[0].type==B::Rift_Disc);
    auto take=[&](const Item_Stack& s){assert(Record_Player::valid_disc(s)&&s.type==B::Rift_Disc);++given;return true;};
    assert(Record_Player::interact(player,{},store,take)&&given==1);
    assert(player.slots[0].is_empty()&&!Record_Player::interact(player,{},store,take));

    std::array<unsigned,3> found{};
    unsigned occupied=0;
    for(unsigned seed=0;seed<4096;++seed){
        const int x=int(seed)*41-9000,z=23160-int(seed)*17,y=12+int(seed%90);
        auto chest=Block_Entity::make(Block_Entity_Type::Chest),repeat=chest;
        Dungeon_Loot::fill(chest,seed,x,y,z);
        Dungeon_Loot::fill(repeat,seed,x,y,z);
        unsigned defaults=0,discs=0,tags=0;
        for(size_t j=0;j<chest.slots.size();++j) {
            const auto& item=chest.slots[j];
            assert(item.type==repeat.slots[j].type&&item.count==repeat.slots[j].count);
            const int track=Record_Player::track(item.type);
            if(track>=0){assert(item.count==1);++found[track];++discs;}
            else if(item.type==B::Mob_Name_Tag){assert(item.count==1);++tags;}
            else if(!item.is_empty())++defaults;
        }
        assert(defaults>=3&&defaults<=7&&discs<=1&&tags<=1);occupied+=discs;
    }
    assert(occupied>900&&occupied<1150);
    for(unsigned n:found)assert(n>250&&n<450);

    {
        auto player=Block_Entity::make(Block_Entity_Type::Record_Player);
        assert(Record_Player::comparator_output(player)==0);
        player.slots[0]={B::Dawn_Disc,1};assert(Record_Player::comparator_output(player)==1);
        player.slots[0]={B::Rift_Disc,1};assert(Record_Player::comparator_output(player)==2);
        player.slots[0]={B::Cinder_Disc,1};assert(Record_Player::comparator_output(player)==3);
        player.slots[0]={B::Cinder_Disc,2};assert(Record_Player::comparator_output(player)==0);
        player.slots[0]={B::Stone,1};assert(Record_Player::comparator_output(player)==0);
    }
    std::array<std::vector<int16_t>,Audio::recordTracks> pcm;
    for(unsigned i=0;i<pcm.size();++i){
        pcm[i]=Audio::synthesizeRecord(i);
        assert(pcm[i].size()>Audio::sampleRate*12&&pcm[i].size()<Audio::sampleRate*20);
        const auto exact_ticks=(pcm[i].size()*20+Audio::sampleRate-1)/Audio::sampleRate;
        assert(Record_Player::duration_ticks(i)==exact_ticks);
        assert(pcm[i].front()==0&&pcm[i].back()==0);
        uint64_t energy=0;for(int16_t n:pcm[i])energy+=uint64_t(int64_t(n)*int64_t(n));
        assert(energy/pcm[i].size()>1000000);
        for(unsigned j=0;j<i;++j)assert(pcm[i]!=pcm[j]);
    }
    const auto harp=Audio::synthesize(Audio::Sound::Resonator_Harp,0);
    const auto bass=Audio::synthesize(Audio::Sound::Resonator_Bass,0);
    assert(harp==Audio::synthesize(Audio::Sound::Resonator_Harp,3)&&!harp.empty()&&harp!=bass);
    auto rms=[](const auto& samples){
        uint64_t energy=0;for(int16_t v:samples)energy+=uint64_t(int64_t(v)*v);
        return energy/samples.size();
    };
    for(const auto sound:{Audio::Sound::Resonator_Harp,Audio::Sound::Resonator_Bass,
            Audio::Sound::Resonator_Drum,Audio::Sound::Resonator_Snare,Audio::Sound::Resonator_Tick}){
        const auto voice=Audio::synthesize(sound,0);
        assert(!voice.empty()&&rms(voice)>10000&&voice.front()==0);
    }
    assert(Audio::synthesizeRecord(Audio::recordTracks).empty());
    std::cout<<"PASS: three distinct tracks, atomic record insert and eject, full inventory keeps the disc\n";
}
