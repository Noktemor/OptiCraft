#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include "hud/Hud_Inventory_Slot.h"

struct Crypt_Menu {
    enum class Action : std::uint8_t { None, Close, Contracts, Atlas, Start, Mark, Report,
        Abandon, Confirm, Cancel, Prev, Next, Atlas_Mark, Recipes, Achievements, Notebook_Prev, Notebook_Next, Clear_Query, Arrange };
    struct Button { Action action=Action::None; std::string name; bool enabled=false; };
    std::array<Button,8> buttons{};
    std::array<std::string,4> text{};
    std::string title, feedback, close_hint;
    std::uint64_t revision=0;
    bool error=false, atlas=false, recipes=false, achievements=false;
    bool show_recipe=false, show_furnace=false;
    std::array<Hud_Inventory_Slot,9> ingredients{};
    Hud_Inventory_Slot product{};
    std::array<bool,9> tags{};
    std::string query;
    std::array<std::string,3> legend{};

    // Geometry shared by mouse hit testing and both render backends.
    struct Layout {
        float x,y,s;
        static Layout fit(int w,int h) {
            const float scale=std::min({2.f,float(w)/368.f,float(h)/222.f});
            return {(w-352.f*scale)*.5f,(h-206.f*scale)*.5f,scale};
        }
        float bx(int i) const {return x+(i>=6?150.f+94.f*(i-6):12.f+112.f*(i%3))*s;}
        float by(int i) const {return y+(i>=6?8.f:146.f+26.f*(i/3))*s;}
        float bw(int i) const {return (i>=6?88.f:104.f)*s;}
        int hit(float px,float py) const {
            for(int i=0;i<8;++i)
                if(px>=bx(i)&&px<bx(i)+bw(i)&&py>=by(i)&&py<by(i)+22*s)return i;
            return -1;
        }
    };
};
