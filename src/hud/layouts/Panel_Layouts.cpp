#include "hud/layouts/Panel_Layouts.h"

#include <string>

#include "utils/text/Localization.h"

namespace Panel_Layouts {

    namespace {
        // --- инвентарь: Survival ---
        constexpr float k_survival_height = 166.0f;
        constexpr glm::vec4 k_player_preview{32.0f, 8.0f, 44.0f, 70.0f};  // x, y, w, h (правее столбца брони)
        constexpr glm::vec2 k_armor_column{8.0f, 8.0f};                   // столбец слотов брони, шаг k_slot_pitch
        constexpr glm::vec2 k_craft_label{104.0f, 6.0f};
        constexpr glm::vec2 k_craft_grid_origin{104.0f, 18.0f};            // сетка 2x2, шаг k_slot_pitch
        constexpr glm::vec2 k_craft_arrow{139.0f, 28.0f};
        constexpr glm::vec2 k_craft_output{156.0f, 27.0f};
        constexpr float k_survival_storage_y = 84.0f;
        constexpr float k_survival_hotbar_y = 142.0f;

        // --- контейнеры ---
        constexpr float k_container_first_row_y = 18.0f;
        constexpr float k_container_storage_label_gap = 11.0f;   // «Inventory» над хранилищем
        constexpr float k_container_hotbar_offset = 58.0f;       // хранилище (54) + зазор
        constexpr float k_container_bottom_pad = 26.0f;
        constexpr float k_container_default_storage_y = 84.0f;
        constexpr float k_chest_storage_extra = 30.0f;           // первый ряд (18) + заголовок «Inventory» и зазор

        constexpr glm::vec2 k_table_grid_origin{30.0f, 17.0f};   // сетка 3x3
        constexpr glm::vec2 k_table_arrow{90.0f, 34.0f};
        constexpr glm::vec2 k_table_output{124.0f, 35.0f};

        constexpr glm::vec2 k_furnace_input{56.0f, 17.0f};
        constexpr glm::vec2 k_furnace_fuel{56.0f, 53.0f};
        constexpr glm::vec2 k_furnace_output{116.0f, 35.0f};
        constexpr glm::vec2 k_furnace_flame{57.0f, 36.0f};
        constexpr glm::vec2 k_furnace_arrow{80.0f, 35.0f};
        constexpr size_t k_furnace_slot_count = 3;
        constexpr size_t k_furnace_output_index = 2;

        // Общий хвост контейнера: подпись «Inventory», слоты игрока, высота панели.
        void finish_container(Hud_Panel_Layout& layout, float y_storage, bool show_player_storage,
                              int player_id_offset, int hotbar_start) {
            const float y_hotbar = show_player_storage ? y_storage + k_container_hotbar_offset : y_storage;
            layout.size = {k_panel_width, y_hotbar + k_container_bottom_pad};
            if (show_player_storage) {
                layout.labels.push_back({tr("panel.inventory"),
                                         {k_panel_margin, y_storage - k_container_storage_label_gap}});
            }
            append_player_slots(layout, k_panel_margin, y_storage, y_hotbar, show_player_storage,
                                player_id_offset, hotbar_start);
        }
    }

    void append_player_slots(Hud_Panel_Layout& layout, float x, float y_storage, float y_hotbar,
                             bool storage_visible, int id_offset, int hotbar_start) {
        if (storage_visible) {
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < k_slots_per_row; ++c) {
                    const int index = r * k_slots_per_row + c;
                    layout.slots.push_back({{x + k_slot_pitch * static_cast<float>(c),
                                             y_storage + k_slot_pitch * static_cast<float>(r)},
                                            id_offset + index, false});
                }
            }
        }
        for (int c = 0; c < k_slots_per_row; ++c) {
            layout.slots.push_back({{x + k_slot_pitch * static_cast<float>(c), y_hotbar},
                                    id_offset + hotbar_start + c, false});
        }
    }

    Hud_Panel_Layout inventory_creative(size_t page_count, size_t current_page, int hotbar_start,
                                       int category, const std::string& category_name) {
        Hud_Panel_Layout layout;
        constexpr int personal = 6;
        if (category == personal) {
            layout = inventory_survival(hotbar_start);
            for (auto& slot : layout.slots) {
                if (slot.id >= 300 && slot.id < 304) {
                    int k=slot.id-300;
                    slot.pos = {k<2?8.f:72.f, 12.f+float(k%2)*25.f};
                }
                if (slot.id >= 100 && slot.id < 104) slot.pos.x += 16.f;
                if (slot.id == 200) slot.pos.x += 16.f;
                slot.pos.y += 24.f;
            }
            for(auto& label:layout.labels){if(label.pos.y<20.f)label.pos.x+=16.f;label.pos.y+=24.f;}
            for(auto& progress:layout.progress){progress.pos.x+=16.f;progress.pos.y+=24.f;}
            layout.preview_rect = {30.f,34.f,40.f,60.f};
            for (auto& slot : layout.slots) {
                if (slot.id >= Panel_Slot_Ids::k_inventory_amulet_base &&
                    slot.id < Panel_Slot_Ids::k_inventory_amulet_base + Panel_Slot_Ids::k_inventory_amulet_count)
                    slot.pos.x = 97.f;
            }
            layout.slots.push_back({{176.f,166.f},Panel_Slot_Ids::k_creative_trash,false});
        } else {
            layout.labels.push_back({category_name,{8.f,29.f}});
            for (int i=0;i<Panel_Slot_Ids::k_creative_palette_count;++i)
                layout.slots.push_back({{8.f+18.f*float(i%9),43.f+18.f*float(i/9)},Panel_Slot_Ids::k_creative_palette_base+i,false});
            layout.page_controls=page_count>1;
            layout.page_prev_pos={8.f,136.f};layout.page_next_pos={152.f,136.f};
            layout.page_text_pos={88.f,140.f};
            layout.page_text=std::to_string(current_page+1)+" / "+std::to_string(page_count);
            append_player_slots(layout,8.f,0.f,166.f,false,0,hotbar_start);
        }
        layout.size={198.f,214.f};layout.category_tabs=true;layout.selected_category=category;
        return layout;
    }

    Hud_Panel_Layout inventory_survival(int hotbar_start) {
        Hud_Panel_Layout layout;
        layout.size = {k_panel_width, k_survival_height};
        layout.player_preview = true;
        layout.preview_rect = {k_player_preview.x, k_player_preview.y, k_player_preview.z, k_player_preview.w};
        layout.labels.push_back({tr("panel.crafting"), k_craft_label});
        for (int i = 0; i < Panel_Slot_Ids::k_inventory_craft_count; ++i) {
            layout.slots.push_back({{k_craft_grid_origin.x + k_slot_pitch * static_cast<float>(i % 2),
                                     k_craft_grid_origin.y + k_slot_pitch * static_cast<float>(i / 2)},
                                    Panel_Slot_Ids::k_inventory_craft_base + i, false});
        }
        layout.progress.push_back({k_craft_arrow, 0.0f, false});
        layout.slots.push_back({k_craft_output, Panel_Slot_Ids::k_inventory_craft_output, true});
        for (int i = 0; i < Panel_Slot_Ids::k_inventory_armor_count; ++i) {
            layout.slots.push_back({{k_armor_column.x, k_armor_column.y + k_slot_pitch * static_cast<float>(i)},
                                    Panel_Slot_Ids::k_inventory_armor_base + i, false});
        }
        for (int i = 0; i < Panel_Slot_Ids::k_inventory_amulet_count; ++i) {
            layout.slots.push_back({{82.f,26.f+k_slot_pitch*static_cast<float>(i)},
                                    Panel_Slot_Ids::k_inventory_amulet_base+i,false});
        }
        layout.labels.push_back({tr("panel.amulets"),{79.f,65.f}});
        layout.labels.push_back({tr("shield.offhand"),{120.f,63.f}});
        layout.slots.push_back({{150.f,59.f},Panel_Slot_Ids::k_inventory_offhand,false});
        append_player_slots(layout, k_panel_margin, k_survival_storage_y, k_survival_hotbar_y, true, 0, hotbar_start);
        return layout;
    }

    Hud_Panel_Layout chest(size_t slot_count, bool show_player_storage, int player_id_offset, int hotbar_start,size_t columns) {
        Hud_Panel_Layout layout;
        columns=std::clamp(columns,size_t(1),size_t(k_slots_per_row));
        const float first_x=k_panel_margin+k_slot_pitch*float(k_slots_per_row-columns)*.5f;
        const size_t rows=(slot_count+columns-1)/columns;
        for(size_t k=0;k<slot_count;++k){
            layout.slots.push_back({{first_x+k_slot_pitch*static_cast<float>(k%columns),
                                     k_container_first_row_y+k_slot_pitch*static_cast<float>(k/columns)},
                                    static_cast<int>(k), false});
        }
        const float y_storage = static_cast<float>(rows) * k_slot_pitch + k_chest_storage_extra;
        finish_container(layout, y_storage, show_player_storage, player_id_offset, hotbar_start);
        return layout;
    }

    Hud_Panel_Layout crafting_table(size_t slot_count, bool show_player_storage, int player_id_offset, int hotbar_start,bool show_output) {
        Hud_Panel_Layout layout;
        for (size_t k = 0; k < slot_count; ++k) {
            layout.slots.push_back({{k_table_grid_origin.x + k_slot_pitch * static_cast<float>(k % 3),
                                     k_table_grid_origin.y + k_slot_pitch * static_cast<float>(k / 3)},
                                    static_cast<int>(k), false});
        }
        if(show_output){
            layout.progress.push_back({k_table_arrow, 0.0f, false});
            layout.slots.push_back({k_table_output, Panel_Slot_Ids::k_container_output, true});
        }
        finish_container(layout, k_container_default_storage_y, show_player_storage, player_id_offset, hotbar_start);
        return layout;
    }

    Hud_Panel_Layout anvil(int player_offset,int hotbar_start) {
        Hud_Panel_Layout layout;
        layout.slots.push_back({{20.f,34.f},0,false});
        layout.slots.push_back({{62.f,34.f},1,false});
        layout.slots.push_back({{136.f,34.f},Panel_Slot_Ids::k_container_output,true});
        layout.labels.push_back({"Item",{20.f,22.f}});
        layout.labels.push_back({"Donor",{54.f,22.f}});
        layout.labels.push_back({"+",{46.f,38.f}});
        layout.labels.push_back({"=>",{104.f,38.f}});
        finish_container(layout,84.f,true,player_offset,hotbar_start);
        return layout;
    }
    Hud_Panel_Layout enchanting_table(int player_offset, int hotbar_start) {
        Hud_Panel_Layout layout;
        layout.enchant_choices = true;
        layout.slots.push_back({{19.0f,37.0f},0,false}); // item
        layout.slots.push_back({{46.0f,37.0f},1,false}); // lapis
        layout.labels.push_back({"Item",{15.0f,26.0f}});
        layout.labels.push_back({"Lapis",{43.0f,26.0f}});
        finish_container(layout, 114.0f, true, player_offset, hotbar_start);
        return layout;
    }

    Hud_Panel_Layout infusion(float batch,float legacy,unsigned charges,unsigned bottles,int hotbar_start) {
        Hud_Panel_Layout v;
        v.slots.push_back({{8,59},0,false});
        v.slots.push_back({{78,17},1,false});
        v.slots.push_back({{150,59},2,true});
        v.slots.push_back({{54,67},3,false});
        v.slots.push_back({{78,67},4,false});
        v.slots.push_back({{102,67},5,false});
        v.slots.push_back({{146,17},6,false});
        v.labels.push_back({tr("brew.reagent"),{39,20}});
        v.labels.push_back({tr("brew.fuel"),{106,20}});
        v.labels.push_back({tr("brew.old"),{8,47}});
        v.labels.push_back({tr("brew.old_output"),{133,47}});
        v.labels.push_back({tr("brew.ready",{std::to_string(bottles)}),{51,57}});
        v.labels.push_back({tr("brew.charges",{std::to_string(charges)}),{117,39}});
        v.progress.push_back({{64,36},batch,false});
        if(legacy>0.f)v.progress.push_back({{8,81},legacy,false});
        finish_container(v,105.f,true,7,hotbar_start);
        return v;
    }

    Hud_Panel_Layout furnace(size_t slot_count, float flame, float arrow, bool show_player_storage,
                             int player_id_offset, int hotbar_start) {
        Hud_Panel_Layout layout;
        const glm::vec2 positions[k_furnace_slot_count] = {k_furnace_input, k_furnace_fuel, k_furnace_output};
        for (size_t k = 0; k < slot_count && k < k_furnace_slot_count; ++k) {
            layout.slots.push_back({positions[k], static_cast<int>(k), k == k_furnace_output_index});
        }
        layout.progress.push_back({k_furnace_flame, flame, true});
        layout.progress.push_back({k_furnace_arrow, arrow, false});
        finish_container(layout, k_container_default_storage_y, show_player_storage, player_id_offset, hotbar_start);
        return layout;
    }

} // namespace Panel_Layouts


Hud_Panel_Layout Panel_Layouts::beacon(int hotbar_start){
    Hud_Panel_Layout layout;layout.size={280.f,222.f};
    for(unsigned i=0;i<5;++i)layout.slots.push_back({{14.f+52.f*float(i),49.f},Panel_Slot_Ids::k_beacon_primary+int(i)});
    layout.slots.push_back({{18.f,96.f},Panel_Slot_Ids::k_beacon_none});
    layout.slots.push_back({{81.f,96.f},Panel_Slot_Ids::k_beacon_regeneration});
    layout.slots.push_back({{145.f,96.f},Panel_Slot_Ids::k_beacon_upgrade});
    layout.slots.push_back({{205.f,96.f},Panel_Slot_Ids::k_beacon_payment});
    layout.slots.push_back({{246.f,96.f},Panel_Slot_Ids::k_beacon_confirm,true});
    append_player_slots(layout,59.f,143.f,201.f,true,0,hotbar_start);
    return layout;
}
