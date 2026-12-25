#include "hud/Hud.h"
#include "hud/layouts/Panel_Layouts.h"
#include "entities/player/Inventory.h"
#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>

static void require(bool pass,const char* message){if(!pass)throw std::runtime_error(message);}
int main(){
    size_t checks=0;
    for(int gui:{0,1,2,3,4}){
        Hud::set_gui_scale_setting(gui);
        for(const auto& wh:std::array<std::array<int,2>,5>{{{640,480},{800,600},{1280,720},{1920,1080},{2560,1440}}}){
            for(unsigned total:{2,4,6,9,10}){
                for(unsigned offset=0;offset<=std::max(0,int(total)-int(Merchant_Layout::visible_rows));++offset){
                    Hud_Panel_Layout l;l.merchant=true;l.size={Merchant_Layout::width,Merchant_Layout::height};
                    l.merchant_scroll_total=total;l.merchant_scroll_offset=offset;
                    const unsigned rows=std::min(Merchant_Layout::visible_rows,total-offset);
                    for(unsigned i=0;i<rows;++i){
                        float y=Merchant_Layout::row_y+Merchant_Layout::row_pitch*i;
                        l.merchant_rows.push_back({y,int(700+i+offset),i==0,false});
                        l.slots.push_back({{22.f,y+3},int(600+i+offset),false});
                        l.slots.push_back({{108.f,y+3},int(700+i+offset),false});
                    }
                    l.slots.push_back({{224.f,82.f},780,false});
                    l.slots.push_back({{260.f,82.f},781,false});
                    l.slots.push_back({{358.f,82.f},782,true});
                    Panel_Layouts::append_player_slots(l,220.f,Merchant_Layout::inventory_y,Merchant_Layout::hotbar_y,true,1000,int(Inventory::k_panel_hotbar_start));
                    auto rect=Hud::get_panel_rect(wh[0],wh[1],l);float scale=Hud::get_panel_scale(wh[0],wh[1],l);
                    require(rect.x>=0&&rect.y>=0&&rect.x+rect.w<=wh[0]&&rect.y+rect.h<=wh[1],"merchant clipping");
                    auto at=[&](float x,float y){int index=Hud::get_panel_slot_at(wh[0],wh[1],l,rect.x+x*scale,rect.y+y*scale);return index<0?-1:l.slots[size_t(index)].id;};
                    for(unsigned i=0;i<rows;++i){
                        const float y=70+24*i;
                        require(at(180,y)==int(700+i+offset),"blank row should select scrolled offer");
                        require(at(117,y)==int(700+i+offset),"result icon should select scrolled offer");
                        require(at(31,y)==int(600+i+offset),"payment icon should select scrolled offer");
                        checks+=3;
                    }
                    require(at(233,91)==780&&at(269,91)==781&&at(367,91)==782,"input or output geometry mismatch");
                    require(at(204,55)==-1&&at(4,4)==-1&&at(194,70)==-1,"outside controls must not activate offers");
                    for(int y=0;y<3;++y)for(int x=0;x<9;++x){
                        require(at(229+18*x,Merchant_Layout::inventory_y+9+18*y)==1000+y*9+x,"inventory moved on scroll");
                        ++checks;
                    }
                    for(int x=0;x<9;++x){
                        require(at(229+18*x,Merchant_Layout::hotbar_y+9)==1000+int(Inventory::k_panel_hotbar_start)+x,"hotbar moved on scroll");
                        ++checks;
                    }
                    require(Merchant_Layout::hotbar_y+18==l.size.y-18,"hotbar bottom margin must be stable");
                    checks+=7;
                }
            }
        }
    }
    std::cout<<"PASS "<<checks<<" merchant geometry checks across scroll positions, display sizes, GUI scales and career ranks\n";
}
