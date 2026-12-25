#pragma once
#include "hud/Hud.h"
#include "world/enchanting/Enchanting.h"
#include <algorithm>
#include <optional>
#include <cstdint>
// Только значения для отрисовки, без указателей на живой контейнер.
struct Game_Panel_Frame {
    enum class Kind { Inventory, Container, Trade, Sign, Book };
    Kind kind = Kind::Inventory;
    Hud_Panel_Layout layout;
    std::vector<Hud_Inventory_Slot> slots;
    std::string title;
    std::optional<Hud_Inventory_Slot> carried;
    std::uint64_t generation = 0, anvil_token = 0, survey_enlarge_token = 0;
    bool anvil_can_edit=false, anvil_editing=false, inventory_dragging=false, workbench_recipes=false;
    std::uint32_t enchant_seed = 0, enchant_shelf_mask = 0;
    std::array<Enchanting::Offer,3> enchant_offers{};
    std::uint64_t trade_token=0,beacon_token=0;
};
// Графический владелец запоминает только действительно показанную панель.
struct Game_Panel_Display {
    std::optional<Game_Panel_Frame::Kind> kind;
    std::uint64_t generation=0, survey_enlarge_token=0;
    int width=0,height=0;
    std::uint64_t trade_token=0,beacon_token=0;
    bool anvil_can_edit=false, anvil_editing=false, inventory_dragging=false, workbench_recipes=false;
    void clear() noexcept {kind.reset();survey_enlarge_token=0;trade_token=0;beacon_token=0;anvil_can_edit=anvil_editing=inventory_dragging=workbench_recipes=false;}
    void presented(const Game_Panel_Frame& panel,int w,int h) noexcept {
        kind=panel.kind;generation=panel.generation;survey_enlarge_token=panel.survey_enlarge_token;trade_token=panel.trade_token;beacon_token=panel.beacon_token;width=w;height=h;
        anvil_can_edit=panel.anvil_can_edit;anvil_editing=panel.anvil_editing;inventory_dragging=panel.inventory_dragging;workbench_recipes=panel.workbench_recipes;
    }
    [[nodiscard]] bool accepts(bool inventory,std::uint64_t current,int w,int h) const noexcept {
        return kind && (*kind==Game_Panel_Frame::Kind::Inventory)==inventory &&
            generation==current && width==w && height==h;
    }
};
struct Game_Chat_Frame {
    std::vector<Hud_Chat_Line> lines;
    std::string input;
    bool open = false;
    void capture(const std::vector<Hud_Chat_Line>& source, const std::string& draft, bool active) {
        open=active; input=active?draft:std::string{}; lines.clear();
        const std::size_t limit=active?14:8;
        for(auto it=source.rbegin();it!=source.rend() && lines.size()<limit;++it)
            if(active || it->time_left>0.f) lines.push_back(*it);
        std::reverse(lines.begin(),lines.end());
    }
};
struct Game_Ui_Frame {
    std::optional<Game_Panel_Frame> panel;
    Game_Chat_Frame chat;
    std::optional<Hud_Debug_Stats> debug;
};
