#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// POD packet of the actual shown row identities. No mutable world pointers or
// owning strings cross the command queue. Names are exact, not hash matches.
struct Minimap_Panel_Input {
    enum Key : std::uint32_t { Close=1u<<0, Up=1u<<1, Down=1u<<2, Left=1u<<3,
        Right=1u<<4, Enter=1u<<5, Group=1u<<6, Sort=1u<<7, Add=1u<<8,
        Visible=1u<<9, Global=1u<<10, Color=1u<<11, Remove=1u<<12,
        Rename=1u<<13, Move=1u<<14, EditGroup=1u<<15, Symbol=1u<<16 };
    struct Name {
        std::array<char,40> data{};
        std::uint8_t size=0;
        bool assign(std::string_view name) noexcept {
            if(name.size()>data.size())return false;
            size=static_cast<std::uint8_t>(name.size());std::copy(name.begin(),name.end(),data.begin());return true;
        }
        bool equals(std::string_view name)const noexcept {return size<=data.size()&&name==std::string_view(data.data(),size);}
    };
    struct Display {
        bool settings=false;
        int selection=0, rows=0;
        std::vector<std::string> names;
        int mouse_row(int w,int h,float x,float y) const noexcept {
            if(rows<=0||w<=24||h<=0)return -1;
            const int count=std::max(1,std::min(18,(h-105)/19));
            const float width=std::min(540.f,w-24.f),left=(w-width)/2.f;
            if(!(x>=left&&x<=left+width&&y>=52&&y<52+count*19))return -1;
            const int start=std::max(0,std::min(selection-count/2,std::max(0,rows-count)));
            const int index=start+int((y-52)/19);
            return index<rows?index:-1;
        }
    };
    std::uint32_t keys=0;
    float scroll=0;
    bool click=false,settings=false,clicked_same=false,valid=false;
    int expected_selection=0,rows=0,mouse_selection=0,target=0;
    Name initial_name,target_name;
    [[nodiscard]] bool pressed(Key k)const noexcept{return (keys&k)!=0;}
    [[nodiscard]] bool empty()const noexcept{return !keys&&!click&&scroll==0;}
    bool capture(const Display& shown,int w,int h,float x,float y) noexcept {
        settings=shown.settings;expected_selection=shown.selection;rows=shown.rows;valid=false;clicked_same=false;
        if(rows<0||(!settings&&shown.names.size()!=static_cast<std::size_t>(rows)))return false;
        if(pressed(Close)||(!settings&&(pressed(Group)||pressed(Sort)||pressed(Add))))return valid=true;
        if(!rows){mouse_selection=target=0;return valid=true;}
        mouse_selection=std::clamp(expected_selection,0,rows-1);
        if(!settings&&!initial_name.assign(shown.names[mouse_selection]))return false;
        if(scroll!=0)mouse_selection=std::clamp(mouse_selection+(scroll>0?-1:1)*3,0,rows-1);
        const int index=click?shown.mouse_row(w,h,x,y):-1;
        if(index>=0){clicked_same=index==mouse_selection;mouse_selection=index;}
        target=mouse_selection;
        if(pressed(Up))target=(target+rows-1)%rows;
        if(pressed(Down))target=(target+1)%rows;
        if(!settings&&!target_name.assign(shown.names[target]))return false;
        return valid=true;
    }
    template<class Ordered> bool matches(bool is_settings,int selected,const Ordered& ordered) const {
        if(!valid||settings!=is_settings)return false;
        if(pressed(Close)||(!settings&&(pressed(Group)||pressed(Sort)||pressed(Add))))return true;
        if(expected_selection!=selected)return false;
        if(settings)return true;
        if(rows!=static_cast<int>(ordered.size()))return false;
        if(!rows)return true;
        const int initial=std::clamp(expected_selection,0,rows-1);
        return target>=0&&target<rows&&initial_name.equals(ordered[initial]->name)&&target_name.equals(ordered[target]->name);
    }
};
