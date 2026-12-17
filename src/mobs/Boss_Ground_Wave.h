#pragma once

#include "mobs/Knight_Charge_Contact.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>

namespace Boss_Ground_Wave {
inline constexpr oa::Vec3 tile_min{-.57f,0.f,-.57f};
inline constexpr oa::Vec3 tile_max{ .57f,.45f,.57f};
inline constexpr std::size_t max_tiles=36;
struct Allow_Contact {
    constexpr bool operator()(float) const {return true;}
};

struct Tile {
    oa::Vec3 position;
    oa::Vec3 direction;
    bool visible=false;
};

class Front {
public:
    void start(oa::Vec3 origin,float radius,float speed,std::size_t count,float yaw=0.f) {
        m_left=radius;
        m_speed=speed;
        m_count=std::clamp(count,std::size_t(1),max_tiles);
        m_connected=false;
        for (std::size_t i=0;i<m_count;++i) {
            const float angle=yaw+6.283185307f*static_cast<float>(i)/static_cast<float>(m_count);
            m_tiles[i]={origin,{std::cos(angle),0.f,std::sin(angle)},true};
        }
    }

    void cancel() {
        m_count=0;
        m_left=0.f;
        m_connected=false;
    }

    std::span<const Tile> tiles() const {return {m_tiles.data(),m_count};}
    bool connected() const {return m_connected;}

    // Каждая видимая плитка — ровно тот объём, который может столкнуться с игроком.
    // Преграда останавливает только свою плитку; за стеной она не появится вновь.
    template<class Clear,class Authorize=Allow_Contact>
    bool advance(float dt,const oa::Translating_Box* target,Clear&& clear,Authorize authorize={}) {
        if (m_count==0 || !(dt>0.f)) return false;
        if (!(m_left>0.f && m_speed>0.f)) {
            m_count=0;
            return false;
        }
        const float travel=std::min(m_left,dt*m_speed);
        const int steps=std::max(1,static_cast<int>(std::ceil(travel/.20f)));
        const float step=travel/static_cast<float>(steps);
        const float step_time=step/m_speed;
        bool hit=false;
        bool has_tiles=false;
        for (int k=0;k<steps;++k) {
            for (std::size_t i=0;i<m_count;++i) {
                auto& tile=m_tiles[i];
                if (!tile.visible) continue;
                const oa::Vec3 next=tile.position+tile.direction*step;
                if (!clear(next)) {
                    tile.visible=false;
                    continue;
                }
                if (target&&!m_connected) {
                    auto box=*target;
                    const oa::Vec3 offset=box.translation*(step_time*static_cast<float>(k)/dt);
                    box.min=box.min+offset;
                    box.max=box.max+offset;
                    box.translation=box.translation*(step_time/dt);
                    const auto contact=Knight_Charge_Contact::sweep(tile.position,next,step_time,tile_min,tile_max,box);
                    if (contact.status==oa::Sweep_Status::Hit &&
                        authorize(std::clamp((step_time*static_cast<float>(k)+
                                             static_cast<float>(contact.update_time))/dt,0.f,1.f))) {
                        m_connected=true;
                        hit=true;
                    }
                }
                tile.position=next;
                has_tiles=true;
            }
        }
        m_left-=travel;
        if (!has_tiles) m_count=0;
        return hit;
    }

private:
    std::array<Tile,max_tiles> m_tiles{};
    std::size_t m_count=0;
    float m_left=0.f, m_speed=0.f;
    bool m_connected=false;
};
}
