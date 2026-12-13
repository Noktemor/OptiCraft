#pragma once

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <optional>

namespace Amber_Slide {
inline constexpr float fall_threshold=-1.6f; // м/с
inline constexpr float slide_speed=-1.f;
inline constexpr float reach=.055f;

template<class Read>
std::optional<float> face_contact(float x,float z,float radius,float height,float from,float to,Read&& read){
    if(to>=from)return {};
    constexpr float eps=.001f;
    std::optional<float> first;
    // Сначала — дешёвая проверка прижатия к целой границе клетки.
    // Затем проверяем только пересекаемые полосы на этой грани.
    for(bool x_axis:{true,false}){
        const float center=x_axis?x:z,across=x_axis?z:x;
        for(int side:{-1,1}){
            const float edge=center+float(side)*radius;
            const auto plane=static_cast<int>(std::round(edge));
            const float gap=(float(plane)-edge)*float(side);
            if(gap<-.002f||gap>reach)continue;
            const int normal=side<0?plane-1:plane;
            const int c0=static_cast<int>(std::floor(across-radius+eps));
            const int c1=static_cast<int>(std::floor(across+radius-eps));
            const int y0=static_cast<int>(std::floor(to+eps));
            const int y1=static_cast<int>(std::floor(from+height-eps));
            for(int y=y1;y>=y0;--y){
                const float touch=std::min(from,float(y+1)-eps);
                if(touch<to||touch+height<=float(y)+eps||(first&&touch<=*first))continue;
                for(int c=c0;c<=c1;++c)if(x_axis?read(normal,y,c):read(c,y,normal)){
                    first=touch;break;
                }
            }
        }
    }
    return first;
}

struct Descent {float y,velocity;};
inline Descent descend(float start,float contact,float speed,float dt){
    const float full=std::max(0.f,dt);
    const float before=std::clamp((start-contact)/std::max(.001f,-speed),0.f,full);
    return {contact+(full-before)*slide_speed,slide_speed};
}
} // namespace Amber_Slide
