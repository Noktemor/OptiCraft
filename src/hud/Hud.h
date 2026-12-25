#ifndef OPTICRAFT_HUD_H
#define OPTICRAFT_HUD_H

namespace Beacon_Arrow {struct Body;}

#include "hud/Crypt_Tracker.h"
#include "rendering/Solar_Afterimage.h"
#include "hud/Crypt_Menu.h"
#include <optional>
#include <glm/glm.hpp>
#include "hud/Minimap.h"
#include "hud/Hud_Inventory_Slot.h"
#include "entities/effects/Status_Effects.h"
#include <array>
#include <functional>
#include <span>
#include <utility>
#include "rendering/vulkan/ui/VulkanUiBatch.h"
#include <string>
#include <unordered_map>
#include <vector>
#include "rendering/Shader.h"
#include "rendering/atlas/Texture_Atlas.h"
#include "world/blocks/Block_Types.h"

// ============================================================================
//  Интерфейс OptiCraft
// ----------------------------------------------------------------------------
//  Весь интерфейс рисуется из отдельного атласа "ui_main" (assets/atlases/ui_main.atlas.json,
//  генерируется tools/gen_ui_atlas.py) в «GUI-пикселях», как в Minecraft: вёрстка задаётся в
//  маленьких координатах (хотбар 182x22, слот 18x18), а на экране всё умножается на ЦЕЛЫЙ
//  масштаб (см. Hud::get_gui_scale). Поэтому пиксель-арт остаётся чётким, а вёрстка одинакова
//  на любом разрешении.
//  Все функции get_*/..._at — статические и считают ровно ту же геометрию, что и рисование:
//  Game использует их для попадания курсора, поэтому клики не расходятся с картинкой.
// ============================================================================

struct Hud_Debug_Stats {
    float fps;
    float frame_time_ms;
    glm::vec3 player_position;
    unsigned int seed;
    std::string generation_folder;
    size_t chunks_loaded;
    // Streaming implementation details are intentionally not shown as a
    // second kind of chunk in F3. Keep actionable queue and distance metrics.
    bool vulkan_gpu_world=false;
    size_t gpu_mesh_pending=0;
    int cpu_render_radius=0,visual_render_radius=0;
    float process_rss_mib = -1.0f; // Linux: process resident RAM, sampled once per second
    size_t chunks_rendered;
    size_t triangles_rendered;
    size_t sections_rendered;
    size_t sections_culled;
    size_t sections_occluded;
    bool is_flying; // "призрак" (ghost/noclip-полёт) vs "странник" (ходит по земле)
    bool is_gliding=false;
    float day_night_normalized_time; // [0,1) — см. Day_Night_Cycle::get_normalized_time
    std::string biome_name; // текущий биом под игроком, см. World_Generator::get_biome_name
    std::string effects_line; // активные эффекты игрока (пусто — без строки)

    // --- Расширенный блок (F3 + F4) ---
    bool extended = false;
    float frame_min_ms = 0.0f;   // время кадра за последнюю полную секунду
    float frame_avg_ms = 0.0f;
    float frame_max_ms = 0.0f;
    float update_cpu_ms = 0.0f;  // input + gameplay/state update, без render
    float render_cpu_ms = 0.0f;  // CPU time spent issuing the frame and swapping buffers
    float render_gpu_ms = 0.0f;  // async GL_TIME_ELAPSED result for chunk rendering
    float tps = 0.0f;            // тиков симуляции в секунду
    float tps_target = 20.0f;
    unsigned tick_backlog = 0;
    uint64_t tick_dropped = 0;
    int hostile_count = 0;       // живые враги
    int passive_count = 0;       // живые мирные: свиньи, коровы, овцы, лошади
    size_t chunk_mesh_pending = 0;
    size_t chunk_mesh_requeued = 0;
    size_t chunk_loads_requested = 0;
    size_t chunk_generation_jobs_queued = 0;
    size_t chunk_mesh_jobs_queued = 0;
    size_t chunk_columns_backlogged = 0;
    std::vector<std::string> target_lines; // подробности о цели прицела
};

struct Hud_Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

// Строка чата: текст, ошибка ли это (рисуется красным) и сколько секунд ещё показывать её
// при закрытом чате. При открытом чате видна вся недавняя история независимо от таймера.
struct Hud_Chat_Line {
    std::string text;
    bool is_error = false;
    float time_left = 0.0f;
};

// ---------------------------------------------------------------------------
//  Экраны с кнопками (главное меню, пауза, настройки, выбор/создание мира)
// ---------------------------------------------------------------------------
enum class Hud_Widget_Kind { Button, Slider, Field };

struct Hud_Widget {
    Hud_Widget_Kind kind = Hud_Widget_Kind::Button;
    std::string label;        // Button/Slider: надпись; Field: подпись НАД полем
    std::string text;         // Field: введённый текст
    std::string placeholder;  // Field: серая подсказка, пока поле пустое
    std::string value_text;   // Slider: что написано после ":" ("8 chunks")
    float value = 0.0f;       // Slider: 0..1
    bool enabled = true;
    bool focused = false;     // Field: рамка-подсветка и мигающий курсор

    static Hud_Widget button(std::string label, bool enabled = true) {
        Hud_Widget w; w.label = std::move(label); w.enabled = enabled; return w;
    }
    static Hud_Widget slider(std::string label, std::string value_text, float value) {
        Hud_Widget w; w.kind = Hud_Widget_Kind::Slider; w.label = std::move(label);
        w.value_text = std::move(value_text); w.value = value; return w;
    }
    static Hud_Widget field(std::string caption, std::string text, std::string placeholder, bool focused) {
        Hud_Widget w; w.kind = Hud_Widget_Kind::Field; w.label = std::move(caption);
        w.text = std::move(text); w.placeholder = std::move(placeholder); w.focused = focused; return w;
    }
};

enum class Hud_Screen_Layout {
    Centered,     // колонка виджетов по центру экрана (меню, настройки, создание мира)
    Bottom_Grid   // виджеты внизу, между заголовком и ними — список (выбор мира)
};

struct Hud_Screen {
    std::string title;
    std::string subtitle;
    std::vector<Hud_Widget> widgets;
    int columns = 1;
    bool last_full_width = false;   // последний виджет («Готово») на всю ширину под сеткой
    bool show_logo = false;         // логотип вместо текстового заголовка
    bool dirt_background = true;    // true — земляные плитки (вне игры); false — затемнённый мир за экраном
    Hud_Screen_Layout layout = Hud_Screen_Layout::Centered;
    std::string footer;             // мелкий текст внизу слева (версия)
};

// Запись в списке миров.
struct Hud_World_Entry {
    std::string name;
    std::string detail;   // "my_world (2026-10-03 15:10)"
    std::string detail2;  // "Survival Mode, Classic, seed 1327"
};

// ---------------------------------------------------------------------------
//  Универсальная панель слотов (инвентарь, сундук, верстак, печь)
// ---------------------------------------------------------------------------
struct Hud_Panel_Slot {
    glm::vec2 pos;     // левый верхний угол РАМКИ слота (18x18), GUI-пиксели от угла панели
    int id = 0;        // что вернуть вызывающему коду при клике/наведении
    bool output = false; // слот-результат (крупнее, без подложки-углубления)
    bool disabled = false; // выключенная пустая ячейка сборщика
};

struct Hud_Panel_Label {
    std::string text;
    glm::vec2 pos;
    std::optional<glm::vec4> color;
};

namespace Merchant_Layout {
inline constexpr float width=402.f,height=252.f,row_y=58.f,row_pitch=24.f;
inline constexpr unsigned visible_rows=7;
inline constexpr float list_x=12.f,list_width=176.f,scroll_x=190.f,scroll_width=8.f;
inline constexpr float inventory_y=height-102.f,hotbar_y=height-36.f;
}
struct Hud_Merchant_Row {
    float y=0;
    int result_id=0;
    bool selected=false, sold=false;
};

struct Hud_Panel_Progress {
    glm::vec2 pos;
    float fraction = 0.0f;
    bool flame = false;   // true — огонь печи (заполняется снизу вверх), false — стрелка (слева направо)
};

struct Hud_Panel_Layout {
    glm::vec2 size{176.0f, 166.0f};
    std::vector<Hud_Panel_Slot> slots;
    std::vector<Hud_Panel_Label> labels;
    std::vector<Hud_Panel_Progress> progress;
    bool enchant_choices = false;
    int enchant_table_tier = 1;
    int enchant_player_level = 0;
    float enchant_xp_progress = 0.0f;
    std::array<std::string,3> enchant_names{};
    std::array<std::string,3> enchant_costs{};
    std::array<bool,3> enchant_enabled{};
    bool player_preview = false;
    Hud_Rect preview_rect;           // в GUI-пикселях панели
    // true — модель игрока рисуется 3D поверх рамки (Game), плоский силуэт не нужен.
    bool preview_model = false;
    std::array<Block_Types,4> preview_armor{}; // copied worn items; no Inventory access on renderer
    std::array<uint32_t,4> preview_armor_color{};
    std::optional<glm::vec4> preview_headwear_uv; // immutable face for the 2D mannequin only
    // Листание страниц Creative: две кнопки и подпись между ними.
    bool book_paper = false, book_sealed = false;
    bool category_tabs = false;
    int selected_category = 0;
    std::array<Hud_Inventory_Slot,7> category_icons{};
    // Tabs are 26x16 GUI px with 1px gap, starting at (8,18).
    bool page_controls = false;
    glm::vec2 page_prev_pos{0, 0};
    glm::vec2 page_next_pos{0, 0};
    std::string page_text;
    glm::vec2 page_text_pos{0, 0};
    // Immutable merchant theme and complete hit regions, shared by both renderers.
    bool merchant=false, merchant_ready=false;
    float merchant_rank_progress=0;
    unsigned merchant_rank=1;
    unsigned merchant_scroll_offset=0,merchant_scroll_total=0;
    Hud_Inventory_Slot merchant_badge{};
    std::vector<Hud_Merchant_Row> merchant_rows;
};

class Hud {
public:
    Hud();
    ~Hud();

    bool initialize();
    bool initialize_opengl();
    using Ui_Vertex = OptiCraft::Vulkan::UiVertex;
    using Ui_Sink = std::function<void(std::span<const Ui_Vertex>, bool)>;
    void set_ui_sink(Ui_Sink sink) { m_ui_sink = std::move(sink); }


    // --- масштаб и вёрстка --------------------------------------------------
    // 0 = авто (по размеру окна), иначе фиксированный масштаб 1..4 из настроек.
    static void set_gui_scale_setting(int setting);
    static int get_gui_scale_setting();
    static int get_gui_scale(int window_width, int window_height);

    static std::vector<Hud_Rect> get_widget_rects(int window_width, int window_height, const Hud_Screen& screen);
    // Индекс виджета под курсором (-1 — нет). Выключенные виджеты не считаются.
    static int get_widget_at(int window_width, int window_height, const Hud_Screen& screen, float mx, float my);
    // Для слайдера: значение 0..1 по X курсора.
    static float get_slider_value_at(const Hud_Rect& rect, float mx);
    // Область списка миров на экране Bottom_Grid и геометрия строки.
    static Hud_Rect get_world_list_rect(int window_width, int window_height, const Hud_Screen& screen);
    static float get_world_row_height(int window_width, int window_height);
    static int get_world_row_at(int window_width, int window_height, const Hud_Screen& screen,
                                size_t entry_count, float scroll_px, float mx, float my);
    static float get_world_list_max_scroll(int window_width, int window_height, const Hud_Screen& screen, size_t entry_count);

    static float get_panel_scale(int window_width, int window_height, const Hud_Panel_Layout& layout);
    static Hud_Rect get_panel_rect(int window_width, int window_height, const Hud_Panel_Layout& layout);
    // Индекс слота панели (в layout.slots) под курсором или -1.
    static int get_panel_slot_at(int window_width, int window_height, const Hud_Panel_Layout& layout, float mx, float my);
    // 0 — «назад», 1 — «вперёд», -1 — мимо.
    static int get_panel_page_button_at(int window_width, int window_height, const Hud_Panel_Layout& layout, float mx, float my);
    static int get_panel_enchant_button_at(int window_width, int window_height, const Hud_Panel_Layout& layout, float mx, float my);
    static int get_panel_category_button_at(int window_width, int window_height, const Hud_Panel_Layout& layout, float mx, float my);

    // --- экраны -------------------------------------------------------------
    void draw_menu_screen(int window_width, int window_height, const Hud_Screen& screen,
                          int hovered_widget,
                          const std::vector<Hud_World_Entry>* worlds = nullptr,
                          int selected_world = -1, float scroll_px = 0.0f,
                          bool caret_visible = true);
    void draw_loading_screen(int window_width, int window_height, const std::string& title,
                             const std::string& status, float progress);
    void draw_panel_screen(int window_width, int window_height,
                           const Texture_Atlas& block_atlas,
                           const Hud_Panel_Layout& layout,
                           const std::vector<Hud_Inventory_Slot>& slots,
                           int hovered_slot,
                           const Hud_Inventory_Slot* carried_slot,
                           float cursor_x, float cursor_y,
                           const std::string& title,bool merchant_srgb=false);

    // --- игровой HUD ---------------------------------------------------------
    void draw_waypoint_labels(int w,int h,const glm::mat4& vp,glm::vec3 player,const std::vector<Minimap::Marker>& marks);
    void draw_minimap_panel(int w,int h,const Minimap::Panel_View& map);
    void draw_minimap(int window_width,int window_height,const Minimap::View& map);
    void draw_crosshair(int window_width, int window_height, bool target_hit);
    // Сердца и куриные ножки над хотбаром (только Survival).
    // air/max_air — воздух под водой: ряд пузырьков рисуется, только если air < max_air.
    void draw_experience(int window_width,int window_height,int level,float fraction);
    void draw_horse_jump(int window_width,int window_height,float fraction);
    // Top-of-screen boss bars; multiple nearby bosses can stack by row.
    void draw_boss_bar(int window_width, int window_height, const std::string& name,
                       float health, float max_health, const std::string& state, int row);
    void draw_player_status(int window_width, int window_height,
                            int health, int max_health, unsigned absorption,
                            int food, int max_food,
                            float air = 0.0f, float max_air = 0.0f);
    // Тонкая полоска под прицелом: прогресс ломания блока / поедания еды (fraction 0..1).
    void draw_effect_status(int w,int h,std::span<const Effect_Slot> effects,unsigned burn_ticks=0);
    void draw_crypt_menu(int w,int h,const Crypt_Menu& menu,glm::vec2 cursor,const Texture_Atlas& atlas);
    void draw_fishing(int w,int h,const glm::mat4& view_projection,glm::vec3 bobber,float bite,bool offhand);
    void draw_crypt_tracker(int w,int h,const Crypt_Tracker& tracker);
    void draw_mob_name(int w,int h,const glm::mat4& vp,glm::vec3 anchor,const std::string& name);
    bool draw_beacon_outline(int w,int h,const glm::mat4& vp,const Beacon_Arrow::Body& body,glm::vec3 offset);
    void draw_copper_signal(int w,int h,std::optional<int> signal);
    void draw_raised_shield(int w,int h,const Texture_Atlas& atlas,const glm::vec4& uv,bool offhand,float progress);
    void draw_item_use(int width,int height,const Texture_Atlas& atlas,const glm::vec4& uv,bool bow,float fraction);
    void draw_action_progress(int window_width, int window_height, float fraction, const glm::vec4& color);
    void draw_hotbar(int window_width, int window_height,
                     const Texture_Atlas& block_atlas,
                     std::span<const Hud_Inventory_Slot> slots,
                     int selected_index, bool survival,const Hud_Inventory_Slot& offhand={},float guard=0.f);
    void draw_block_highlight(const glm::ivec3& block_pos,
                              const glm::mat4& view,
                              const glm::mat4& projection);
    // Подсветка произвольного бокса (мировые координаты): блоки с точным хитбоксом (кнопка, провод).
    void draw_box_highlight(const glm::vec3& lo, const glm::vec3& hi,
                            const glm::mat4& view,
                            const glm::mat4& projection);
    void draw_door_highlight(glm::ivec3 clicked,uint8_t meta,bool joined,
                             const glm::mat4& view,const glm::mat4& projection);
    void draw_vignette(int window_width, int window_height);
    // Сила виньетки 0..1 (0 — выключена). Задаётся уровнем из настроек.
    void set_vignette_strength(float strength) { m_vignette_strength = strength < 0.0f ? 0.0f : (strength > 1.0f ? 1.0f : strength); }
    float get_vignette_strength() const { return m_vignette_strength; }
    void draw_underwater_overlay(int window_width, int window_height, float opacity=.45f);
    void draw_solar_afterimage(int w, int h, const Solar_Afterimage::Visual& effect);
    void draw_pumpkin_mask(int w,int h);
    void draw_debug_overlay(int window_width, int window_height, const Hud_Debug_Stats& stats);
    void draw_chat_overlay(int window_width, int window_height,
                           const std::vector<Hud_Chat_Line>& log_lines,
                           const std::string& input_line,
                           bool chat_open,
                           bool caret_visible, bool reserve_absorption_row=false);

    // Ширина строки в экранных пикселях при данном целом масштабе шрифта.
    float get_text_width(const std::string& text, float scale) const;

private:
    struct Sprite {
        glm::vec4 uv{0.0f};     // (u0, v0, u1, v1)
        glm::vec4 rect{0.0f};   // пиксельный (x, y, w, h) в PNG
    };
    Ui_Sink m_ui_sink;

    // --- пакетный рендер квадов из UI-атласа ---
    void begin_ui(int window_width, int window_height);
    void end_ui();
    void flush_ui();
    const Sprite& sprite(const std::string& name);
    void quad(float x, float y, float w, float h, const glm::vec4& uv, const glm::vec4& color);
    void draw_sprite(const std::string& name, float x, float y, float w, float h,
                     const glm::vec4& color = glm::vec4(1.0f));
    // 9-slice: border — ширина угла в пикселях СПРАЙТА (на экране умножается на scale).
    void draw_nine_slice(const std::string& name, float x, float y, float w, float h,
                         float border, float scale, const glm::vec4& color = glm::vec4(1.0f));
    void draw_rect(float x, float y, float width, float height, const glm::vec4& color);
    void draw_gradient(float x, float y, float w, float h, const glm::vec4& top, const glm::vec4& bottom);
    // Часть спрайта: fx — доля ширины слева, fy — доля высоты СНИЗУ (для стрелки и огня печи).
    void draw_sprite_partial(const std::string& name, float x, float y, float w, float h, float fx, float fy);
    void draw_text(const std::string& text, float x, float y, float scale,
                   const glm::vec4& color = glm::vec4(1.0f), bool shadow = true);
    void draw_text_centered(const std::string& text, float center_x, float y, float scale,
                            const glm::vec4& color = glm::vec4(1.0f), bool shadow = true);
    void draw_tiled_background(float scale);
    // Иконка слота: изометрический куб или плоский спрайт. Вызывать между begin/end_icon_batch.
    void draw_slot_icon(const Hud_Inventory_Slot& slot, float x, float y, float size);
    // Произвольный четырёхугольник (параллелограмм) с текстурой: углы по часовой от левого верхнего.
    void quad_skewed(const glm::vec2& tl, const glm::vec2& tr, const glm::vec2& br, const glm::vec2& bl,
                     const glm::vec4& uv, const glm::vec4& color);
    void begin_icon_batch(const Texture_Atlas& atlas);
    void end_icon_batch();
    void draw_slot_contents(std::span<const Hud_Inventory_Slot> slots,
                            std::span<const glm::vec2> icon_positions,
                            float icon_size, float scale, const Texture_Atlas& atlas);
    void draw_widget(const Hud_Widget& widget, const Hud_Rect& rect, bool hovered,
                     float scale, bool caret_visible);

    void draw_highlight_lines(std::span<const float> vertices,const glm::mat4& view,const glm::mat4& projection);

    Shader* m_line_shader = nullptr;
    Shader* m_vignette_shader = nullptr;
    float m_vignette_strength = 0.3f;
    Shader* m_ui_shader = nullptr;
    const Texture_Atlas* m_ui_atlas = nullptr;
    unsigned int m_highlight_vao = 0;
    unsigned int m_highlight_vbo = 0;
    unsigned int m_fullscreen_vao = 0;
    unsigned int m_fullscreen_vbo = 0;
    unsigned int m_ui_vao = 0;
    unsigned int m_ui_vbo = 0;
    int m_window_width = 1;
    int m_window_height = 1;

    std::unordered_map<std::string, Sprite> m_sprites;
    std::unordered_map<char32_t, Sprite> m_glyphs;   // ключ — кодовая точка Unicode
    std::vector<Ui_Vertex> m_batch;
    // Какой атлас привязывать при flush_ui(); nullptr — UI-атлас. Нужен для пакета иконок блоков.
    const Texture_Atlas* m_batch_atlas = nullptr;

    // Для анимаций HUD: вспышка сердец при уроне и подпись выбранного предмета.
    int m_last_health = -1;
    double m_heart_flash_until = 0.0;
    int m_last_selected_slot = -1;
    double m_selected_name_until = 0.0;
};

#endif
