#pragma once
#include "Opti_Anim_Sweep.hpp"
#include <set>
#include <tuple>

namespace oa {
struct Combat_Probe {
    std::string_view window_label; // Пустая метка разрешает проверку любого окна.
    std::span<const Probe_Sample> trajectory;
    float radius=0;
};
struct Combat_Target { uint64_t id=0; Translating_Box volume; };
struct Combat_Contact {
    uint64_t target=0;
    Animation_Window_Span window;
    std::size_t probe=0;
    Sweep_Contact contact;
};
enum class Combat_Status { Ok,Inactive,Invalid,Overflow };
struct Combat_Frame { Combat_Status status=Combat_Status::Inactive; std::vector<Combat_Contact> hits; };

// Один канал действия одного аниматора; не начисляет урон и не меняет позу.
class Combat_Contact_Tracker {
public:
    bool begin(uint64_t playback); // Допустим новый номер запуска либо текущий действующий номер.
    void cancel();
    Combat_Frame resolve(const Animator& animator,float dt,std::span<const Combat_Probe> probes,
                        std::span<const Combat_Target> targets);
    static constexpr std::size_t max_sweeps_per_update=16384,max_remembered_hits=4096;
private:
    // Одна и та же метка в том же цикле и редакции — один взмах,
    // даже если участвовали разные траектории или окна. Другая метка — другой взмах.
    using Key=std::tuple<uint64_t,int64_t,std::string,uint64_t>;
    uint64_t m_latest=0;
    bool m_active=false;
    std::set<Key> m_seen;
};
}
