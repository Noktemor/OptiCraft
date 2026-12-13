#pragma once

#include <array>
#include <bitset>
#include <cstdint>
#include <vector>
#include <glm/glm.hpp>

namespace Rift_Sensor_Sky {

enum class Cell : uint8_t { Closed, Shaded, Sky };

// Локальный обратный поиск: каждый шаг от открытого неба теряет один уровень.
// Открытая колонка не требует очереди, а радиус 14 соответствует минимуму 1.
template<class Read>
int sample(glm::ivec3 origin,Read&& read) {
    const Cell start=read(origin);
    if(start!=Cell::Shaded)return start==Cell::Sky?15:0;
    constexpr int radius=14,side=radius*2+1,plane=side*side;
    const auto encode=[](glm::ivec3 p) {
        return (p.y+radius)*plane+(p.z+radius)*side+(p.x+radius);
    };
    const auto decode=[](int i) {
        return glm::ivec3(i%side-radius,i/plane-radius,i/side%side-radius);
    };
    constexpr std::array<glm::ivec3,6> direction{{
        {-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1}
    }};
    std::bitset<side*plane> visited;
    std::vector<uint16_t> queue;
    queue.reserve(96);
    const int first=encode({0,0,0});
    visited.set(first);
    queue.push_back(static_cast<uint16_t>(first));
    size_t previous_end=1,cursor=0;
    for(int distance=1;distance<=radius&&cursor<previous_end;++distance){
        for(;cursor<previous_end;++cursor){
            const auto p=decode(queue[cursor]);
            for(const auto& d:direction){
                const auto next=p+d;
                const int i=encode(next);
                if(visited.test(i))continue;
                visited.set(i);
                const auto cell=read(origin+next);
                if(cell==Cell::Sky)return 15-distance;
                if(cell==Cell::Shaded&&distance<radius)queue.push_back(static_cast<uint16_t>(i));
            }
        }
        previous_end=queue.size();
    }
    return 0;
}

} // namespace Rift_Sensor_Sky
