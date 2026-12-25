#include "core/game/World_Ambience.h"

#include "core/game/World_Audio_Cues.h"
#include "mobs/Mobs_Update.h"
#include "utils/configs/Config_World.h"
#include "world/blocks/Record_Player.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/decoration/Precipitation_Climate.h"

#include <algorithm>
#include <cmath>

Audio::Sound audio_material(Block_Types type) {
    using S=Audio::Sound;using B=Block_Types;
    switch(type){case B::Grass:case B::Dirt:case B::Moss:case B::Oak_Leaf:case B::Farmland:case B::Farmland_Wet: return S::Grass;
    case B::Sand:case B::Red_Sand:return S::Sand;
    case B::Gravel:return S::Gravel;
    case B::Snow_Block:return S::Snow;
    case B::White_Wool:return S::Cloth;
    case B::Water:return S::Splash;
    case B::Lava:return S::Lava;
    case B::Mud:return S::Mud;
    case B::Slime_Block:return S::Slime;
    case B::Cave_Crystal:return S::Crystal;
    default:break;}
    // Registry names also cover data-defined blocks without changing block IDs.
    const auto& n=get_block_props(type).name;
    auto has=[&](const char* text){return n.find(text)!=std::string::npos;};
    if(has("Log")||has("Plank")||has("Wood")||has("Chest")||has("Door"))return S::Wood;
    if(has("Leaves")||has("Grass")||has("Flower")||has("Sapling"))return S::Grass;
    if(has("Iron")||has("Gold Block")||has("Copper"))return S::Metal;
    if(has("Glass"))return S::Glass;
    if(has("Ice"))return S::Ice;
    if(has("Wool")||has("Carpet"))return S::Cloth;
    if(has("Snow"))return S::Snow;
    return S::Stone;
}
// Читаем только резидентные чанки; звуковая проба не запускает генерацию.
// Audio probes only published CPU grids; no generator invocation or chunk pinning.
const Chunk* audio_chunk(const Chunk_Manager& chunks,glm::ivec3 p,glm::ivec3& local){
    if(p.y<Config::world_min_y||p.y>Config::world_max_y)return nullptr;
    const auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
    local=p-c*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
    return chunks.get_chunk(c.x,c.y,c.z);
}

void World_Ambience::reset(Audio::WorldAudio& audio) {
    m_active_record.reset();
    audio.reset();
    audio.setWorldProbe(nullptr, nullptr);
    m_audio_enclosure = 0.f;
    m_audio_selected = -1;
    m_audio_active = false;
    m_audio_pose_valid = false;
    m_audio_step = 0.f;
    m_audio_ambient_timer = 0.f;
    m_audio_mob_timer = 0.f;
    m_audio_sequence = 0;
    m_audio_mob_sequence = 0;
    m_audio_surf_timer = 0.f;
    m_audio_surf = 0.f;
    m_audio_precip.reset();
}

void World_Ambience::set_listener(Audio::WorldAudio& audio, Chunk_Manager& chunks,
                                  glm::vec3 eye, glm::vec3 front, glm::vec3 up) {
    m_audio_active = true;
    // Этот заимствованный указатель сбрасывается до уничтожения мира.
    audio.setWorldProbe(&chunks, [](void* context, glm::ivec3 cell) -> int {
        const auto& world = *static_cast<Chunk_Manager*>(context);
        glm::ivec3 local;
        const auto* chunk = audio_chunk(world, cell, local);
        if (!chunk) return -1;
        return get_block_props(chunk->get_block(local.x, local.y, local.z)).is_solid ? 1 : 0;
    });
    audio.listener(eye, front, up);
}
bool World_Ambience::play_record(Audio::WorldAudio& audio, glm::ivec3 cell, unsigned track,
                                 glm::vec3 position) {
    if (!audio.playRecord(track, position)) return false;
    m_active_record = cell;
    return true;
}
void World_Ambience::stop_record_at(Audio::WorldAudio& audio, glm::ivec3 cell) {
    if (!record_at(cell)) return;
    audio.stopRecord();
    m_active_record.reset();
}

void World_Ambience::tick(float dt, Audio::WorldAudio& audio, const Frame& frame,
                           const Chunk_Manager& chunks, Mobs_Update& mobs) {
    if(!audio.available()||audio.volume()<=0.f)return;
    m_audio_active=true;
    using S=Audio::Sound;
    auto p=frame.position;auto eye=frame.eye;
    bool wet=frame.wet,ground=frame.grounded;
    glm::vec3 d=p-m_audio_position;float distance=glm::length(glm::vec2(d.x,d.z));
    bool continuity=m_audio_pose_valid&&glm::dot(d,d)<16.f;
    const float footstep_gain=frame.quiet_footsteps?.32f:1.f;
    if(continuity && wet!=m_audio_wet)audio.play(S::Splash,p,.85f,3);
    if(continuity && m_audio_ground && !ground && !wet && !frame.flying && d.y>.04f)audio.play(S::Jump,p,.35f,1);
    if(continuity && ground&&!m_audio_ground&&!wet&&!frame.flying){
        glm::ivec3 local,cell=glm::ivec3(glm::floor(p-glm::vec3(0,.12f,0)));
        if(auto* c=audio_chunk(chunks,cell,local))audio.play(audio_material(c->get_block(local.x,local.y,local.z)),p,.65f*footstep_gain,2);
    }
    if(continuity && (ground||wet||frame.riding)&&!frame.flying&&distance>.01f){
        m_audio_step+=distance;
        const float stride=frame.riding?1.8f:wet?1.4f:frame.crouching?1.15f:1.65f;
        if(m_audio_step>=stride){m_audio_step=std::fmod(m_audio_step,stride);glm::ivec3 local,cell=glm::ivec3(glm::floor(p-glm::vec3(0,.12f,0)));
            if(frame.riding)audio.play(frame.on_boat?S::Splash:frame.on_slime?S::SlimeJelly:S::Hoof,p-glm::vec3(0,1,0),.40f,1);
            else if(wet)audio.play(S::Splash,p,.40f,1);
            else if(auto* c=audio_chunk(chunks,cell,local)){auto type=c->get_block(local.x,local.y,local.z);if(type!=Block_Types::Air)audio.play(audio_material(type),p,(frame.crouching?.23f:.53f)*footstep_gain,1);}}
    }else m_audio_step=0.f;
    m_audio_position=p;m_audio_ground=ground;m_audio_wet=wet;m_audio_pose_valid=true;
    // A single resident sky probe controls outdoor ambience, independent of frame rate.
    glm::ivec3 local,cell=glm::ivec3(glm::floor(eye));
    auto* c=audio_chunk(chunks,cell,local);
    float open=c?float(c->get_sky_light(local.x,local.y,local.z))/15.f:0.f;
    bool overworld=frame.overworld;
    bool underwater=frame.underwater&&c&&c->get_block(local.x,local.y,local.z)==Block_Types::Water;
    const auto climate=m_audio_precip.update(dt,overworld&&frame.rain&&c!=nullptr,
        [&]{return Precipitation_Climate::at(chunks.world_generator(),cell);});
    const auto weather=Precipitation_Audio::mix(climate,open);
    const float rain=weather.rain;
    // At most 12 extra resident reads every 20 ticks. No terrain generation.
    m_audio_surf_timer-=dt;
    if(m_audio_surf_timer<=0.f){m_audio_surf_timer=1.f;unsigned water=0;
        if(overworld&&open>.4f&&!underwater){
            const glm::ivec3 feet=glm::ivec3(glm::floor(p));
            constexpr int offsets[4][2]={{5,0},{-5,0},{0,5},{0,-5}};
            for(auto& off:offsets)for(int y=0;y>=-2;--y){glm::ivec3 q=feet+glm::ivec3(off[0],y,off[1]),l;
                if(auto* ch=audio_chunk(chunks,q,l);ch&&ch->get_block(l.x,l.y,l.z)==Block_Types::Water){++water;break;}}
        }
        m_audio_surf=std::min(1.f,float(water)*.35f);
        // Six short, bounded resident probes estimate enclosure. Missing pages
        // do not count as walls. No spatial search or chunk creation.
        constexpr glm::ivec3 dirs[]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
        float walls=0.f;
        for(auto dir:dirs)for(int n=1;n<=12;++n){glm::ivec3 q=cell+dir*n,l;auto* ch=audio_chunk(chunks,q,l);if(!ch)break;
            if(get_block_props(ch->get_block(l.x,l.y,l.z)).is_solid){walls+=.5f+.5f*float(n)/12.f;break;}}
        m_audio_enclosure=std::clamp(walls/6.f*(1.f-open),0.f,1.f);

    }
    if(m_active_record){
        const auto pos=*m_active_record;
        auto d=glm::vec3(pos)+glm::vec3(.5f)-eye;
        const auto* record=chunks.get_block_entity(pos.x,pos.y,pos.z);
        if(!audio.recordPlaying()||glm::dot(d,d)>32.f*32.f||!record||record->type!=Block_Entity_Type::Record_Player||
           !Record_Player::playing(*record)||
           chunks.get_block_world(pos.x,pos.y,pos.z)!=Block_Types::Record_Player){
            audio.stopRecord();m_active_record.reset();
        }
    }
    audio.acoustics(underwater,m_audio_enclosure,dt);
    audio.ambience(dt,overworld?open:.12f,rain,underwater?1.f:0.f,m_audio_surf,overworld?(.35f+.65f*open)*(1.f-.65f*weather.storm):0.f);
    int selected=frame.selected_slot;if(m_audio_selected>=0&&selected!=m_audio_selected)audio.play(S::Switch,glm::vec3(0),.30f,1,true);m_audio_selected=selected;
    m_audio_ambient_timer-=dt;m_audio_mob_timer-=dt;
    if(m_audio_ambient_timer<=0.f){m_audio_ambient_timer=3.5f+float(m_audio_sequence%5)*.6f;
        if(overworld&&open>.75f&&!underwater&&weather.storm<.5f){float a=float(++m_audio_sequence)*2.399963f;glm::vec3 pos=p+glm::vec3(std::cos(a)*13.f,3.f,std::sin(a)*13.f);
            audio.play(frame.sky_brightness>.35f?S::Bird:S::Cricket,pos,.42f,0);}}
    if(m_audio_mob_timer<=0.f){m_audio_mob_timer=1.25f;mobs.ambient_sound(audio,eye,m_audio_mob_sequence++);}
}
