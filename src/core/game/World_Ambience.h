#ifndef OPTICRAFT_WORLD_AMBIENCE_H
#define OPTICRAFT_WORLD_AMBIENCE_H

#include <glm/vec3.hpp>
#include <optional>
#include "audio/Precipitation_Audio.h"

namespace Audio { class WorldAudio; }
class Chunk_Manager;
class Mobs_Update;

// Состояние фонового звука принадлежит тикам симуляции. Game передаёт снимок
// игрока и доступ к уже загруженному миру, а не открывает внутренности класса.
class World_Ambience {
public:
    struct Frame {
        glm::vec3 position, eye;
        bool wet, grounded, flying, riding, crouching, quiet_footsteps;
        bool on_boat, on_slime, overworld, underwater, rain;
        int selected_slot;
        float sky_brightness;
    };

    bool active() const noexcept { return m_audio_active; }
    void invalidate_pose() noexcept { m_audio_pose_valid = false;m_audio_precip.reset(); }
    bool record_at(glm::ivec3 cell) const noexcept { return m_active_record && *m_active_record == cell; }
    bool play_record(Audio::WorldAudio& audio, glm::ivec3 cell, unsigned track, glm::vec3 position);
    void stop_record_at(Audio::WorldAudio& audio, glm::ivec3 cell);
    void reset(Audio::WorldAudio& audio);
    void set_listener(Audio::WorldAudio& audio, Chunk_Manager& chunks,
                      glm::vec3 eye, glm::vec3 front, glm::vec3 up);
    void tick(float dt, Audio::WorldAudio& audio, const Frame& frame,
              const Chunk_Manager& chunks, Mobs_Update& mobs);

private:
    Precipitation_Audio::Cache m_audio_precip;
    float m_audio_step = 0.f, m_audio_ambient_timer = 0.f, m_audio_mob_timer = 0.f;
    float m_audio_surf_timer = 0.f, m_audio_surf = 0.f, m_audio_enclosure = 0.f;
    unsigned m_audio_sequence = 0, m_audio_mob_sequence = 0;
    int m_audio_selected = -1;
    std::optional<glm::ivec3> m_active_record;
    bool m_audio_active = false, m_audio_wet = false, m_audio_ground = false, m_audio_pose_valid = false;
    glm::vec3 m_audio_position{0};
};
#endif
