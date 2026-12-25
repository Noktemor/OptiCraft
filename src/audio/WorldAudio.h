#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <vector>
#include <glm/glm.hpp>

namespace Audio {
enum class Sound : unsigned { Grass, Stone, Sand, Wood, Snow, Metal, Splash, Hit, Sting, Boom, Bird, Cricket, Pig, Cow, Sheep, Horse, Hostile, Dolphin, Click, Pickup, Glass, Gravel, Cloth, Ice, Door, Chest, Eat, Swallow, Throw, Potion, Ignite, Fire, Portal, Enchant, Trade, Craft, Hurt, Death, Skeleton, Spider, Colossus, Stalker, Moon, Sun, Fish, Jelly, Squid, Turtle, Hoof, Switch, Experience, LevelUp, Furnace, Piston, Drop, Trash, InventoryOpen, InventoryClose, Equip, ToolBreak, BlockCrack, Jump, Lava, Mud, Slime, Crystal, Axolotl, Cat, Dog, Rabbit, GiantJelly, SlimeJelly, Chicken, SporeCrawler, RiftScarab, Witch, Resonator_Harp, Resonator_Bass, Resonator_Drum, Resonator_Snare, Resonator_Tick, Resonator_Bell, Resonator_Flute, Resonator_Chime, Resonator_Guitar, Resonator_Xylophone, Wind, Rain, Underwater, Surf, Music, Thunder, Bat, Count };
constexpr unsigned sampleRate=22050, variants=4, voices=24, loops=5;
std::vector<int16_t> synthesize(Sound sound,unsigned variant);
constexpr unsigned recordTracks=3;
std::vector<int16_t> synthesizeRecord(unsigned track);
// Bounded traversal of resident cells; endpoints and missing pages are not walls.
float traceObstruction(glm::vec3 eye,glm::vec3 pos,void* world,int (*probe)(void*,glm::ivec3));
class WorldAudio {
    struct Backend;
    std::unique_ptr<Backend> b;
    float volume_=0.65f;
    glm::vec3 eye_{0};
    std::array<float,loops> gains_{};
    unsigned ordinary_=0,critical_=0,probeBudget_=0,refresh_=0;
    bool underwater_=false;
    float room_=0.f;
    void* world_=nullptr;
    int (*probe_)(void*,glm::ivec3)=nullptr;
    float obstruction(glm::vec3 pos);
    void applyAcoustics(unsigned slot);
    uint64_t played_=0,dropped_=0;
    uint32_t random_=0x9382a7u;
public:
    WorldAudio();
    ~WorldAudio();
    bool initialize();
    bool available() const noexcept;
    void shutdown();
    void reset();
    void beginTick(){ordinary_=critical_=0;probeBudget_=8;}
    // Callback: -1 missing, 0 open, 1 solid. Called only on simulation thread.
    void setWorldProbe(void* world,int (*probe)(void*,glm::ivec3)){world_=world;probe_=probe;}
    void acoustics(bool underwater,float enclosure,float dt);
    bool effectsAvailable() const noexcept;
    uint64_t played() const {return played_;}
    uint64_t dropped() const {return dropped_;}
    void setVolume(float v);
    float volume() const {return volume_;}
    void listener(glm::vec3 eye,glm::vec3 front,glm::vec3 up);
    void play(Sound sound,glm::vec3 position,float gain=1.f,unsigned priority=1,bool relative=false,float precise_pitch=0.f);
    bool playRecord(unsigned track,glm::vec3 position) noexcept;
    void stopRecord() noexcept;
    bool recordPlaying() const noexcept;
    void ambience(float dt,float wind,float rain,float underwater,float surf,float music=0.f);
};
}
