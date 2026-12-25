#include "rendering/Beacon_Arrow_Outline.h"
#include "utils/text/Localization.h"
#include "OptiCraft_Version.h"
#include "hud/Hud.h"
#include "mobs/Mob_Armor_Texture.h"
#include "hud/Hud_Ui_Clip.h"
#include "hud/Item_Use_Pose.h"
#include "utils/logging/Logger.h"
#include "utils/text/Utf8.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Block_Shapes.h"
#include "world/blocks/Door_Profile.h"
#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {
    int g_gui_scale_setting = 0;

    void build_box_wireframe(std::vector<float>& out, const glm::vec3& lo, const glm::vec3& hi) {
        const float x = lo.x, y = lo.y, z = lo.z;
        const float corners[8][3] = {
            {x,    y,    z},
            {hi.x, y,    z},
            {hi.x, hi.y, z},
            {x,    hi.y, z},
            {x,    y,    hi.z},
            {hi.x, y,    hi.z},
            {hi.x, hi.y, hi.z},
            {x,    hi.y, hi.z}
        };

        const int edges[12][2] = {
            {0, 1}, {1, 2}, {2, 3}, {3, 0},
            {4, 5}, {5, 6}, {6, 7}, {7, 4},
            {0, 4}, {1, 5}, {2, 6}, {3, 7}
        };

        for (const auto& edge : edges) {
            for (int k = 0; k < 2; ++k) {
                out.push_back(corners[edge[k]][0]);
                out.push_back(corners[edge[k]][1]);
                out.push_back(corners[edge[k]][2]);
            }
        }
    }

    constexpr int k_space_advance = 3;   // ширина пробела в пикселях шрифта
    constexpr int k_glyph_height = 9;    // высота ячейки глифа (7 + выносные элементы)
}

// ---------------------------------------------------------------------------
//  Жизненный цикл
// ---------------------------------------------------------------------------
Hud::Hud() = default;

Hud::~Hud() {
    if (m_highlight_vao) glDeleteVertexArrays(1, &m_highlight_vao);
    if (m_highlight_vbo) glDeleteBuffers(1, &m_highlight_vbo);
    if (m_fullscreen_vao) glDeleteVertexArrays(1, &m_fullscreen_vao);
    if (m_fullscreen_vbo) glDeleteBuffers(1, &m_fullscreen_vbo);
    if (m_ui_vao) glDeleteVertexArrays(1, &m_ui_vao);
    if (m_ui_vbo) glDeleteBuffers(1, &m_ui_vbo);
    delete m_line_shader;
    delete m_vignette_shader;
    delete m_ui_shader;
}

bool Hud::initialize() {
    m_ui_atlas = Atlas_Registry::get_instance().get_atlas("ui_main");
    if (!m_ui_atlas) {
        LOG_ERROR("Hud: atlas \"ui_main\" is missing (assets/atlases/ui_main.atlas.json)");
        return false;
    }

    // Глифы шрифта: font_<код Unicode> — печатный ASCII, русские буквы и Ё/ё.
    auto load_glyph = [this](char32_t cp) {
        const std::string name = "font_" + std::to_string(static_cast<unsigned int>(cp));
        glm::vec4 rect;
        if (!m_ui_atlas->get_sprite_pixel_rect(name, rect)) return;
        Sprite glyph;
        glyph.uv = m_ui_atlas->get_uv_coords(name);
        glyph.rect = rect;
        m_glyphs.emplace(cp, glyph);
    };
    for (char32_t cp = 33; cp < 127; ++cp) load_glyph(cp);
    for (char32_t cp = 0x410; cp <= 0x44F; ++cp) load_glyph(cp);
    load_glyph(0x401);
    load_glyph(0x451);

    m_batch.reserve(4096);
    return true;
}

bool Hud::initialize_opengl() {
    m_line_shader = new Shader("assets/shaders/line_vertex.glsl", "assets/shaders/line_fragment.glsl");
    m_vignette_shader = new Shader("assets/shaders/vignette_vertex.glsl", "assets/shaders/vignette_fragment.glsl");
    m_ui_shader = new Shader("assets/shaders/ui_vertex.glsl", "assets/shaders/ui_fragment.glsl");

    if (m_line_shader->get_id() == 0 || m_vignette_shader->get_id() == 0 ||
        m_ui_shader->get_id() == 0) {
        LOG_ERROR("Failed to initialize HUD shaders");
        return false;
    }

    glGenVertexArrays(1, &m_highlight_vao);
    glGenBuffers(1, &m_highlight_vbo);
    glBindVertexArray(m_highlight_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_highlight_vbo);
    glBufferData(GL_ARRAY_BUFFER, Door_Profile::max_line_floats * sizeof(float), nullptr, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    glEnableVertexAttribArray(0);
    glBindVertexArray(0);

    const float fullscreen_quad[] = {
        -1.0f, -1.0f,  1.0f, -1.0f,  1.0f,  1.0f,
        -1.0f, -1.0f,  1.0f,  1.0f, -1.0f,  1.0f
    };
    glGenVertexArrays(1, &m_fullscreen_vao);
    glGenBuffers(1, &m_fullscreen_vbo);
    glBindVertexArray(m_fullscreen_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_fullscreen_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(fullscreen_quad), fullscreen_quad, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    glEnableVertexAttribArray(0);
    glBindVertexArray(0);

    // Пакет UI: pos(2) + uv(2) + color(4).
    glGenVertexArrays(1, &m_ui_vao);
    glGenBuffers(1, &m_ui_vbo);
    glBindVertexArray(m_ui_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_ui_vbo);
    glBufferData(GL_ARRAY_BUFFER, 4096 * sizeof(Ui_Vertex), nullptr, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Ui_Vertex), nullptr);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Ui_Vertex), reinterpret_cast<void*>(2 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Ui_Vertex), reinterpret_cast<void*>(4 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glBindVertexArray(0);

    return true;
}

// ---------------------------------------------------------------------------
//  Масштаб
// ---------------------------------------------------------------------------
void Hud::set_gui_scale_setting(int setting) { g_gui_scale_setting = std::clamp(setting, 0, 4); }
int Hud::get_gui_scale_setting() { return g_gui_scale_setting; }

int Hud::get_gui_scale(int window_width, int window_height) {
    const int automatic = std::clamp(std::min(window_width / 320, window_height / 240), 1, 4);
    if (g_gui_scale_setting <= 0) return automatic;
    return std::min(g_gui_scale_setting, std::max(1, std::min(window_width / 320, window_height / 240)));
}

// ---------------------------------------------------------------------------
//  Пакетный рендер UI
// ---------------------------------------------------------------------------
void Hud::begin_ui(int window_width, int window_height) {
    m_window_width = std::max(1, window_width);
    m_window_height = std::max(1, window_height);
    m_batch.clear();
    m_batch_atlas = nullptr;
    if (m_ui_sink) return;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void Hud::end_ui() {
    flush_ui();
    if (m_ui_sink) return;
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
}

void Hud::flush_ui() {
    if (m_batch.empty()) return;
    if (m_ui_sink) {
        m_ui_sink(m_batch, m_batch_atlas != nullptr);
        m_batch.clear();
        return;
    }
    m_ui_shader->use();
    m_ui_shader->set_int("atlas", 0);
    (m_batch_atlas ? m_batch_atlas : m_ui_atlas)->bind(0);
    glBindVertexArray(m_ui_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_ui_vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(m_batch.size() * sizeof(Ui_Vertex)),
                 m_batch.data(), GL_DYNAMIC_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(m_batch.size()));
    glBindVertexArray(0);
    m_batch.clear();
}

const Hud::Sprite& Hud::sprite(const std::string& name) {
    auto it = m_sprites.find(name);
    if (it != m_sprites.end()) return it->second;
    Sprite s;
    if (m_ui_atlas->get_sprite_pixel_rect(name, s.rect)) {
        s.uv = m_ui_atlas->get_uv_coords(name);
    } else {
        LOG_ERROR("Hud: unknown UI sprite \"" + name + "\"");
    }
    return m_sprites.emplace(name, s).first->second;
}

void Hud::quad(float x, float y, float w, float h, const glm::vec4& source_uv, const glm::vec4& color) {
    if (w <= 0.0f || h <= 0.0f) return;
    glm::vec4 uv=source_uv;
    if (const auto* clip=Hud_Ui_Clip::active; clip && !Hud_Ui_Clip::intersect(*clip,x,y,w,h,uv)) return;
    const float iw = 2.0f / static_cast<float>(m_window_width);
    const float ih = 2.0f / static_cast<float>(m_window_height);
    const float l = x * iw - 1.0f;
    const float r = (x + w) * iw - 1.0f;
    const float t = 1.0f - y * ih;
    const float b = 1.0f - (y + h) * ih;
    // uv = (u0, v_низ, u1, v_верх): верх экранного квада получает v_верх.
    const Ui_Vertex tl{l, t, uv.x, uv.w, color.r, color.g, color.b, color.a};
    const Ui_Vertex tr{r, t, uv.z, uv.w, color.r, color.g, color.b, color.a};
    const Ui_Vertex bl{l, b, uv.x, uv.y, color.r, color.g, color.b, color.a};
    const Ui_Vertex br{r, b, uv.z, uv.y, color.r, color.g, color.b, color.a};
    m_batch.push_back(tl); m_batch.push_back(br); m_batch.push_back(tr);
    m_batch.push_back(tl); m_batch.push_back(bl); m_batch.push_back(br);
    if (m_batch.size() >= 3000) flush_ui();
}

void Hud::draw_sprite(const std::string& name, float x, float y, float w, float h, const glm::vec4& color) {
    quad(x, y, w, h, sprite(name).uv, color);
}

void Hud::draw_sprite_partial(const std::string& name, float x, float y, float w, float h, float fx, float fy) {
    const Sprite& s = sprite(name);
    fx = std::clamp(fx, 0.0f, 1.0f);
    fy = std::clamp(fy, 0.0f, 1.0f);
    if (fx <= 0.0f || fy <= 0.0f) return;
    glm::vec4 uv = s.uv;
    uv.z = uv.x + (uv.z - uv.x) * fx;           // обрезка справа
    const float full_v = uv.w - uv.y;
    uv.w = uv.y + full_v * fy;                   // обрезка сверху (остаётся нижняя часть)
    // Экранный квад: x..x+w*fx, нижняя часть по высоте.
    quad(x, y + h * (1.0f - fy), w * fx, h * fy, uv, glm::vec4(1.0f));
}

void Hud::draw_nine_slice(const std::string& name, float x, float y, float w, float h,
                          float border, float scale, const glm::vec4& color) {
    const Sprite& s = sprite(name);
    const glm::vec2 tex = m_ui_atlas->get_texture_size();
    float bs = border * scale;
    bs = std::min(bs, std::floor(std::min(w, h) * 0.5f));
    const float b = border;

    const float rx = s.rect.x, ry = s.rect.y, sw = s.rect.z, sh = s.rect.w;
    const float us[4] = {rx / tex.x, (rx + b) / tex.x, (rx + sw - b) / tex.x, (rx + sw) / tex.x};
    // v растёт вверх по картинке: верх спрайта — большее v.
    const float vs[4] = {1.0f - ry / tex.y, 1.0f - (ry + b) / tex.y,
                         1.0f - (ry + sh - b) / tex.y, 1.0f - (ry + sh) / tex.y};
    const float xs[4] = {x, x + bs, x + w - bs, x + w};
    const float ys[4] = {y, y + bs, y + h - bs, y + h};

    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            quad(xs[col], ys[row], xs[col + 1] - xs[col], ys[row + 1] - ys[row],
                 glm::vec4(us[col], vs[row + 1], us[col + 1], vs[row]), color);
        }
    }
}

void Hud::draw_rect(float x, float y, float width, float height, const glm::vec4& color) {
    const glm::vec4 uv = sprite("white").uv;
    const float cu = (uv.x + uv.z) * 0.5f;
    const float cv = (uv.y + uv.w) * 0.5f;
    quad(x, y, width, height, glm::vec4(cu, cv, cu, cv), color);
}

void Hud::draw_gradient(float x, float y, float w, float h, const glm::vec4& top, const glm::vec4& bottom) {
    const glm::vec4 uv = sprite("white").uv;
    const float cu = (uv.x + uv.z) * 0.5f;
    const float cv = (uv.y + uv.w) * 0.5f;
    const float iw = 2.0f / static_cast<float>(m_window_width);
    const float ih = 2.0f / static_cast<float>(m_window_height);
    const float l = x * iw - 1.0f, r = (x + w) * iw - 1.0f;
    const float t = 1.0f - y * ih, b = 1.0f - (y + h) * ih;
    const Ui_Vertex tl{l, t, cu, cv, top.r, top.g, top.b, top.a};
    const Ui_Vertex tr{r, t, cu, cv, top.r, top.g, top.b, top.a};
    const Ui_Vertex bl{l, b, cu, cv, bottom.r, bottom.g, bottom.b, bottom.a};
    const Ui_Vertex br{r, b, cu, cv, bottom.r, bottom.g, bottom.b, bottom.a};
    m_batch.push_back(tl); m_batch.push_back(br); m_batch.push_back(tr);
    m_batch.push_back(tl); m_batch.push_back(bl); m_batch.push_back(br);
}

float Hud::get_text_width(const std::string& text, float scale) const {
    if (text.empty()) return 0.0f;
    float width = 0.0f;
    for (size_t i = 0; i < text.size();) {
        const char32_t cp = Utf8::next(text, i);
        if (cp == ' ') {
            width += (k_space_advance + 1) * scale;
        } else if (const auto it = m_glyphs.find(cp); it != m_glyphs.end()) {
            width += (it->second.rect.z + 1.0f) * scale;
        } else {
            width += 4.0f * scale;
        }
    }
    return width - scale;
}

void Hud::draw_text(const std::string& text, float x, float y, float scale,
                    const glm::vec4& color, bool shadow) {
    if (text.empty()) return;
    scale = std::max(1.0f, std::floor(scale));
    x = std::floor(x);
    y = std::floor(y);
    for (int pass = shadow ? 0 : 1; pass < 2; ++pass) {
        const glm::vec4 c = pass == 0 ? glm::vec4(color.r * 0.22f, color.g * 0.22f, color.b * 0.22f, color.a)
                                      : color;
        const float off = pass == 0 ? scale : 0.0f;
        float cx = x + off;
        for (size_t i = 0; i < text.size();) {
            const char32_t cp = Utf8::next(text, i);
            if (cp == ' ') { cx += (k_space_advance + 1) * scale; continue; }
            const auto it = m_glyphs.find(cp);
            if (it == m_glyphs.end()) { cx += 4.0f * scale; continue; }
            const Sprite& g = it->second;
            quad(cx, y + off, g.rect.z * scale, k_glyph_height * scale, g.uv, c);
            cx += (g.rect.z + 1.0f) * scale;
        }
    }
}

void Hud::draw_text_centered(const std::string& text, float center_x, float y, float scale,
                             const glm::vec4& color, bool shadow) {
    draw_text(text, center_x - get_text_width(text, scale) * 0.5f, y, scale, color, shadow);
}

void Hud::draw_tiled_background(float scale) {
    const float tile = 16.0f * scale;
    const glm::vec4 tint(0.42f, 0.42f, 0.45f, 1.0f);
    const int cols = static_cast<int>(std::ceil(m_window_width / tile));
    const int rows = static_cast<int>(std::ceil(m_window_height / tile));
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            draw_sprite("bg_tile", c * tile, r * tile, tile, tile, tint);
        }
    }
    // Лёгкое затемнение к краям, чтобы центр экрана читался лучше.
    const float band = 40.0f * scale;
    draw_gradient(0, 0, static_cast<float>(m_window_width), band, glm::vec4(0, 0, 0, 0.55f), glm::vec4(0, 0, 0, 0.0f));
    draw_gradient(0, m_window_height - band, static_cast<float>(m_window_width), band,
                  glm::vec4(0, 0, 0, 0.0f), glm::vec4(0, 0, 0, 0.55f));
}

void Hud::quad_skewed(const glm::vec2& tl, const glm::vec2& tr, const glm::vec2& br, const glm::vec2& bl,
                      const glm::vec4& uv, const glm::vec4& color) {
    const float iw = 2.0f / static_cast<float>(m_window_width);
    const float ih = 2.0f / static_cast<float>(m_window_height);
    auto vertex = [&](const glm::vec2& p, float u, float v) {
        return Ui_Vertex{p.x * iw - 1.0f, 1.0f - p.y * ih, u, v, color.r, color.g, color.b, color.a};
    };
    // Те же соглашения об UV, что у quad(): верх квада получает uv.w, низ — uv.y.
    const Ui_Vertex vtl = vertex(tl, uv.x, uv.w);
    const Ui_Vertex vtr = vertex(tr, uv.z, uv.w);
    const Ui_Vertex vbr = vertex(br, uv.z, uv.y);
    const Ui_Vertex vbl = vertex(bl, uv.x, uv.y);
    m_batch.push_back(vtl); m_batch.push_back(vbr); m_batch.push_back(vtr);
    m_batch.push_back(vtl); m_batch.push_back(vbl); m_batch.push_back(vbr);
    if (m_batch.size() >= 3000) flush_ui();
}

void Hud::draw_slot_icon(const Hud_Inventory_Slot& slot, float x, float y, float size) {
    // Предметы и растения («крестики») остаются плоскими. Для shaped-блоков
    // ниже рисуется отдельная геометрия, чтобы превью совпадало с силуэтом блока в мире.
    if (slot.icon_shape != Block_Shape::None) {
        // Low-poly isometric preview from the same AABBs as the world mesher. This is
        // used for pressure plates, doors, beds, levers and torches: no flattened top tile.
        // All coordinates are projected into the icon's own square (UI batch; no 3D draw).
        struct Preview_Box { Shape_Box b; int component; };
        // Maximum is two bed halves (5 boxes each); keep it on the stack to avoid
        // per-icon heap allocations in the hotbar and creative inventory.
        std::array<Preview_Box, 32> boxes{};
        int box_count = 0;
        auto append = [&](Block_Shape shape, uint8_t meta, const glm::vec3& shift) {
            Shape_Box temporary[16];
            const int n = shape_boxes(shape, meta, temporary);
            for (int i = 0; i < n; ++i) {
                boxes[box_count++] = {{temporary[i].lo + shift, temporary[i].hi + shift}, i};
            }
        };
        const bool door = slot.icon_shape == Block_Shape::Door;
        const bool bed = slot.icon_shape == Block_Shape::Bed;
        if (door) {
            append(Block_Shape::Door, 0u, glm::vec3(0));
            append(Block_Shape::Door, 8u, glm::vec3(0,1,0)); // full height and an open upper window
        } else if (bed) {
            append(Block_Shape::Bed, 0u, glm::vec3(0));
            append(Block_Shape::Bed, 0u, glm::vec3(0,0,1)); // two-block-long bed
        } else if (slot.icon_shape == Block_Shape::Button) {
            // Wall-mounted button, enlarged around its own center in the item icon.
            // Without this close-up a 6x4px button occupies only a tiny portion of a slot.
            append(Block_Shape::Button, 5u, glm::vec3(0));
            for (int i = 0; i < box_count; ++i) {
                Shape_Box& b = boxes[i].b;
                const glm::vec3 mid = (b.lo + b.hi) * 0.5f;
                const glm::vec3 half_extent = (b.hi - b.lo) * glm::vec3(1.15f, 1.4f, 2.3f);
                b.lo = glm::vec3(0.5f) - half_extent;
                b.hi = glm::vec3(0.5f) + half_extent;
            }
        } else append(slot.icon_shape, 0u, glm::vec3(0));

        const float x_scale = bed ? 0.82f : 1.0f;
        const float z_scale = bed ? 0.58f : 1.0f;
        const float y_scale = door ? 0.5f : 1.0f;
        const float center = x + 0.5f * size;
        auto project = [&](float bx, float by, float bz) {
            const float u = bx * x_scale;
            const float v = bz * z_scale;
            const float h = by * y_scale;
            return glm::vec2(center + (u - v) * size * 0.43f,
                             y + size * (0.13f + (u + v) * 0.19f + (1.0f - h) * 0.47f));
        };
        // Draw rear elements first, followed by nearer segments; no depth buffer in UI.
        std::sort(boxes.begin(), boxes.begin() + box_count, [](const Preview_Box& a, const Preview_Box& b) {
            const glm::vec3 ca = (a.b.lo + a.b.hi) * 0.5f;
            const glm::vec3 cb = (b.b.lo + b.b.hi) * 0.5f;
            return ca.x + ca.z - ca.y * 0.15f < cb.x + cb.z - cb.y * 0.15f;
        });
        const glm::vec4 left_shade(0.82f,0.82f,0.82f,1.0f);
        const glm::vec4 right_shade(0.64f,0.64f,0.64f,1.0f);
        const glm::vec4 top_shade(1.0f);
        for (int box_index = 0; box_index < box_count; ++box_index) {
            const Preview_Box& element = boxes[box_index];
            const auto& b=element.b;
            const auto T=project(b.lo.x,b.hi.y,b.lo.z);
            const auto R=project(b.hi.x,b.hi.y,b.lo.z);
            const auto C=project(b.hi.x,b.hi.y,b.hi.z);
            const auto L=project(b.lo.x,b.hi.y,b.hi.z);
            const auto RL=project(b.hi.x,b.lo.y,b.lo.z);
            const auto B=project(b.hi.x,b.lo.y,b.hi.z);
            const auto LL=project(b.lo.x,b.lo.y,b.hi.z);
            glm::vec4 top_uv=slot.uv_cube_top;
            glm::vec4 side_uv=slot.uv_cube_right;
            if (slot.icon_shape == Block_Shape::LeverPost) {
                const glm::vec4 uv = element.component == 0 ? slot.uv_cube_top :
                                     (element.component == 3 ? slot.uv_cube_bottom : slot.uv_cube_right);
                top_uv=side_uv=uv;
            } else if (slot.icon_shape == Block_Shape::TorchPost) {
                top_uv=side_uv=element.component == 0 ? slot.uv_cube_right : slot.uv_cube_top;
            }
            // Side faces first; top face covers any shared 1/16 seam at component joins.
            quad_skewed(L,C,B,LL,side_uv,left_shade);
            quad_skewed(C,R,RL,B,side_uv,right_shade);
            quad_skewed(T,R,C,L,top_uv,top_shade);
        }
        return;
    }
    if (!slot.as_cube && !slot.as_stairs && !slot.as_slab) {
        quad(x, y, size, size, slot.icon_uv, slot.icon_tint);
        return;
    }

    const float cx = x + size * 0.5f;
    constexpr float k_shade_top = 1.0f;
    constexpr float k_shade_left = 0.82f;
    constexpr float k_shade_right = 0.62f;
    const glm::vec4 top_color(k_shade_top, k_shade_top, k_shade_top, 1.0f);
    const glm::vec4 left_color(k_shade_left, k_shade_left, k_shade_left, 1.0f);
    const glm::vec4 right_color(k_shade_right, k_shade_right, k_shade_right, 1.0f);

    if (slot.as_slab || slot.as_stairs) {
        // Нижняя половина обычного куба: её верхняя грань находится на четверть
        // высоты иконки ниже стандартной верхней точки, а боковые стенки короче.
        const glm::vec2 T0{cx, y + size * 0.25f};
        const glm::vec2 R0{x + size, y + size * 0.50f};
        const glm::vec2 C0{cx, y + size * 0.75f};
        const glm::vec2 L0{x, y + size * 0.50f};
        const glm::vec2 RL{x + size, y + size * 0.75f};
        const glm::vec2 B{cx, y + size};
        const glm::vec2 LL{x, y + size * 0.75f};

        quad_skewed(L0, C0, B, LL, slot.uv_cube_left, left_color);
        quad_skewed(C0, R0, RL, B, slot.uv_cube_right, right_color);

        if (slot.as_slab) {
            // У плиты только ромб верхней поверхности и две половинные боковые грани.
            quad_skewed(T0, R0, C0, L0, slot.uv_cube_top, top_color);
            return;
        }

        // Верхняя часть занимает дальнюю половину блока. В изометрической проекции
        // её прямоугольная площадка выглядит трапецией: дальний левый угол выше,
        // чем ближний левый. Если поставить его на высоту C, площадка схлопнется в треугольник.
        const glm::vec2 T{cx, y};
        const glm::vec2 R{x + size, y + size * 0.25f};
        const glm::vec2 C{cx + size * 0.25f, y + size * 0.375f};
        const glm::vec2 L{cx - size * 0.25f, y + size * 0.125f};
        const glm::vec2 TB{cx, y + size * 0.50f};
        const glm::vec2 RB{x + size, y + size * 0.75f};
        const glm::vec2 CB{cx + size * 0.25f, y + size * 0.875f};
        const glm::vec2 LB{cx - size * 0.25f, y + size * 0.375f};

        // Наружные боковые стенки верхнего яруса и вертикальный подступенок.
        quad_skewed(T, R, RB, TB, slot.uv_cube_left, left_color);
        quad_skewed(R, C, CB, RB, slot.uv_cube_right, right_color);
        quad_skewed(L, C, CB, LB, slot.uv_cube_left,
                    glm::vec4(0.72f, 0.72f, 0.72f, 1.0f));

        // Две горизонтальные площадки ступеньки: верхняя и нижняя.
        quad_skewed(T, R, C, L, slot.uv_cube_top, top_color);
        quad_skewed(LB, CB, C0, L0, slot.uv_cube_top,
                    glm::vec4(0.92f, 0.92f, 0.92f, 1.0f));
        return;
    }

    // Полный куб в квадрате size x size, вид сверху-сбоку (изометрия 2:1):
    //          T
    //      L       R        T, R, C, L — верхняя грань
    //          C            L, C, B, LL — левая грань
    //      LL      RL       C, R, RL, B — правая грань
    //          B
    const glm::vec2 T{cx, y}, R{x + size, y + size * 0.25f}, C{cx, y + size * 0.5f},
                    L{x, y + size * 0.25f}, RL{x + size, y + size * 0.75f},
                    B{cx, y + size}, LL{x, y + size * 0.75f};
    quad_skewed(T, R, C, L, slot.uv_cube_top, top_color);
    quad_skewed(L, C, B, LL, slot.uv_cube_left, left_color);
    quad_skewed(C, R, RL, B, slot.uv_cube_right, right_color);
}

// Иконки блоков лежат в другой текстуре, чем UI. Всё накопленное из UI-атласа сбрасываем,
// после чего все иконки идут одним пакетом с привязанным атласом блоков.
void Hud::begin_icon_batch(const Texture_Atlas& atlas) {
    flush_ui();
    m_batch_atlas = &atlas;
}

void Hud::end_icon_batch() {
    flush_ui();
    m_batch_atlas = nullptr;
}

void Hud::draw_slot_contents(std::span<const Hud_Inventory_Slot> slots,
                             std::span<const glm::vec2> icon_positions,
                             float icon_size, float scale, const Texture_Atlas& atlas) {
    const size_t n = std::min(slots.size(), icon_positions.size());
    begin_icon_batch(atlas);
    for (size_t i = 0; i < n; ++i) {
        if (slots[i].empty) continue;
        draw_slot_icon(slots[i], icon_positions[i].x, icon_positions[i].y, icon_size);
    }
    end_icon_batch();
    // Subtle purple enchanted outline (both inventory and hotbar).
    for (size_t i=0;i<n;++i) {
        if (slots[i].empty || !slots[i].enchanted) continue;
        const float x=icon_positions[i].x, y=icon_positions[i].y;
        const glm::vec4 glow(.67f,.38f,1.0f,.78f);
        draw_rect(x,y,icon_size,scale,glow);
        draw_rect(x,y,scale,icon_size,glow);
        draw_rect(x,y+icon_size-scale,icon_size,scale,glow);
        draw_rect(x+icon_size-scale,y,scale,icon_size,glow);
    }
    // Полоска прочности под иконкой повреждённого инструмента (зелёная -> красная).
    for (size_t i = 0; i < n; ++i) {
        if (slots[i].empty || slots[i].durability < 0.0f) continue;
        const float f = std::clamp(slots[i].durability, 0.0f, 1.0f);
        const float bar_w = 13.0f * scale;
        const float x = icon_positions[i].x + 1.5f * scale;
        const float y = icon_positions[i].y + 13.0f * scale;
        draw_rect(x, y, bar_w, 2.0f * scale, glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
        draw_rect(x, y, std::max(scale, bar_w * f), scale,
                  glm::vec4(1.0f - f, std::min(1.0f, f * 1.6f), 0.1f, 1.0f));
    }
    for (size_t i = 0; i < n; ++i) {
        if (slots[i].empty || slots[i].count <= 1) continue;
        const std::string text = std::to_string(slots[i].count);
        const float tw = get_text_width(text, scale);
        draw_text(text, icon_positions[i].x + icon_size + scale - tw,
                  icon_positions[i].y + icon_size - 7.0f * scale + scale, scale);
    }
}

// ---------------------------------------------------------------------------
//  Игровой HUD
// ---------------------------------------------------------------------------
void Hud::draw_crosshair(int window_width, int window_height, bool target_hit) {
    begin_ui(window_width, window_height);
    const float s = static_cast<float>(get_gui_scale(window_width, window_height));
    const float size = 15.0f * s;
    // Инверсия цвета фона — прицел виден и на светлом небе, и в тёмной пещере.
    if (!m_ui_sink) glBlendFuncSeparate(GL_ONE_MINUS_DST_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_ONE, GL_ZERO);
    draw_sprite("crosshair", std::floor((window_width - size) * 0.5f), std::floor((window_height - size) * 0.5f),
                size, size, target_hit ? glm::vec4(1.0f, 0.55f, 0.55f, 1.0f) : glm::vec4(1.0f));
    flush_ui();
    if (!m_ui_sink) glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    end_ui();
}

void Hud::draw_player_status(int window_width, int window_height,
                             int health, int max_health, unsigned absorption, int food, int max_food,
                             float air, float max_air) {
    begin_ui(window_width, window_height);
    const float s = static_cast<float>(get_gui_scale(window_width, window_height));
    const double now = glfwGetTime();

    if (m_last_health >= 0 && health < m_last_health) m_heart_flash_until = now + 0.7;
    m_last_health = health;
    const bool flashing = now < m_heart_flash_until && (static_cast<int>(now * 8.0) % 2 == 0);

    const float hotbar_x = std::floor((window_width - 182.0f * s) * 0.5f);
    const float hotbar_y = window_height - 22.0f * s;
    // Hearts and food are ABOVE the experience bar (Minecraft order).
    const float row_y = hotbar_y - 22.0f * s;

    const int heart_units = 10;
    const int hp_per_heart = std::max(1, max_health / heart_units);
    const bool low = health * 4 <= max_health; // <= 25%: сердца дрожат
    for (int i = 0; i < heart_units; ++i) {
        float jitter = 0.0f;
        if (low) jitter = (std::sin(now * 22.0 + i * 1.7) > 0.4) ? s : 0.0f;
        const float x = hotbar_x + i * 8.0f * s;
        const float y = row_y - jitter;
        draw_sprite(flashing ? "heart_flash" : "heart_bg", x, y, 9.0f * s, 9.0f * s);
        const int lo = i * hp_per_heart;
        if (health >= lo + hp_per_heart) {
            draw_sprite("heart_full", x, y, 9.0f * s, 9.0f * s);
        } else if (health > lo + hp_per_heart / 2 - (hp_per_heart % 2 == 0 ? 0 : 0) && health > lo) {
            draw_sprite("heart_half", x, y, 9.0f * s, 9.0f * s);
        }
    }

    for(unsigned i=0;i<(std::min(absorption,16u)+1u)/2u;++i){
        const float x=hotbar_x+float(i)*8.0f*s,y=row_y-10.0f*s;
        draw_sprite(2u*i+2u<=absorption?"absorption_full":"absorption_half",x,y,9.0f*s,9.0f*s);
    }

    // Пузырьки воздуха над сердцами: показываем, только когда голова под водой и воздух не полный.
    if (max_air > 0.0f && air < max_air) {
        const float bubbles_y = row_y - 10.0f * s;
        const float units = max_air / static_cast<float>(heart_units);
        for (int i = 0; i < heart_units; ++i) {
            const float x = hotbar_x + 182.0f * s - 9.0f * s - i * 8.0f * s;
            draw_rect(x, bubbles_y, 9.0f * s, 9.0f * s, glm::vec4(0.05f, 0.12f, 0.25f, 0.85f));
            if (air >= (i + 1) * units) {
                draw_rect(x + 2.0f * s, bubbles_y + 2.0f * s, 5.0f * s, 5.0f * s, glm::vec4(0.55f, 0.82f, 1.0f, 1.0f));
            } else if (air > i * units) {
                draw_rect(x + 2.0f * s, bubbles_y + 2.0f * s, 5.0f * s * (air - i * units) / units,
                          5.0f * s, glm::vec4(0.55f, 0.82f, 1.0f, 1.0f));
            }
        }
    }

    const int food_per_unit = std::max(1, max_food / heart_units);
    for (int i = 0; i < heart_units; ++i) {
        const float x = hotbar_x + 182.0f * s - 9.0f * s - i * 8.0f * s;
        float shake = 0.0f;
        if (food <= 0) shake = (std::sin(now * 25.0 + i * 2.3) > 0.5) ? s : 0.0f;
        const float y = row_y + shake;
        draw_sprite("food_bg", x, y, 9.0f * s, 9.0f * s);
        const int lo = i * food_per_unit;
        if (food >= lo + food_per_unit) {
            draw_sprite("food_full", x, y, 9.0f * s, 9.0f * s);
        } else if (food > lo) {
            draw_sprite("food_half", x, y, 9.0f * s, 9.0f * s);
        }
    }
    end_ui();
}

void Hud::draw_experience(int window_width,int window_height,int level,float fraction) {
    begin_ui(window_width,window_height);
    const float s=static_cast<float>(get_gui_scale(window_width,window_height));
    const float w=182.0f*s;
    const float x=std::floor((window_width-w)*.5f);
    // Experience sits directly above the hotbar, below HP/food.
    const float y=window_height-29.0f*s;
    draw_rect(x,y,w,5.0f*s,glm::vec4(.04f,.13f,.04f,.94f));
    draw_rect(x+s,y+s,std::max(0.0f,(w-2.0f*s)*std::clamp(fraction,0.0f,1.0f)),3.0f*s,
              glm::vec4(.29f,.88f,.19f,1.0f));
    draw_text_centered(std::to_string(level),window_width*.5f,y-11.0f*s,s,glm::vec4(.55f,1.0f,.32f,1.0f),false);
    end_ui();
}

void Hud::draw_horse_jump(int window_width,int window_height,float fraction){
    begin_ui(window_width,window_height);
    const float s=float(get_gui_scale(window_width,window_height)),w=182.f*s;
    const float x=std::floor((window_width-w)*.5f),y=window_height-29.f*s;
    const float p=std::clamp(fraction,0.f,1.f);
    draw_rect(x,y,w,5.f*s,glm::vec4(.13f,.095f,.045f,.94f));
    draw_rect(x+s,y+s,(w-2.f*s)*p,3.f*s,glm::vec4(.95f,.64f,.16f,1.f));
    if(p>0.f)draw_rect(x+s,y+s,(w-2.f*s)*p,s,glm::vec4(1.f,.86f,.47f,1.f));
    end_ui();
}

void Hud::draw_boss_bar(int window_width, int window_height, const std::string& name,
                        float health, float max_health, const std::string& state, int row) {
    begin_ui(window_width, window_height);
    const float s = static_cast<float>(get_gui_scale(window_width, window_height));
    const float w = 190.0f * s;
    const float x = std::floor((window_width - w) * .5f);
    const float y = (10.0f + 30.0f * static_cast<float>(row)) * s;
    const float progress = max_health > 0.0f ? std::clamp(health / max_health, 0.0f, 1.0f) : 0.0f;
    draw_text_centered(name, window_width*.5f, y, s, glm::vec4(.98f,.92f,.98f,1),true);
    draw_rect(x-1*s,y+11*s,w+2*s,10*s,glm::vec4(.05f,.03f,.08f,.92f));
    draw_rect(x,y+12*s,w,8*s,glm::vec4(.23f,.13f,.24f,1));
    const float red = state.find("Shields") != std::string::npos ? .50f : .77f;
    draw_rect(x,y+12*s,w*progress,8*s,glm::vec4(red,.22f,.59f,1));
    draw_rect(x,y+12*s,w*progress,2*s,glm::vec4(.98f,.61f,.85f,1));
    if (!state.empty()) draw_text_centered(state,window_width*.5f,y+21*s,s*.72f,
                                           glm::vec4(.96f,.87f,.78f,1),false);
    end_ui();
}

void Hud::draw_effect_status(int w,int h,std::span<const Effect_Slot> effects,unsigned burn_ticks){
    if(effects.empty()&&!burn_ticks)return;
    begin_ui(w,h);const float s=float(get_gui_scale(w,h));
    const glm::vec3 colors[]={{.9f,.3f,.5f},{.3f,.7f,.95f},{.3f,.8f,.4f},{.65f,.6f,.8f},{.5f,.7f,.25f},{.9f,.65f,.3f},{.25f,.8f,.8f},{.95f,.4f,.2f},{.68f,.73f,.82f},{.52f,.79f,.90f},{.85f,.25f,.22f},{.65f,.66f,.30f},{.66f,.53f,.72f},{.20f,.70f,.74f},{.65f,.88f,.83f},{.85f,.75f,.26f}};
    static_assert(sizeof(colors)/sizeof(*colors)==status_effect_count);
    float y=58.f*s;
    if(burn_ticks){
        const float x=4*s;
        // UI rounded up to seconds; the exact timer is fixed-tick simulation state.
        const auto label=tr("effect.player_burning")+"  0:0"+std::to_string((burn_ticks+19)/20);
        draw_rect(x,y,get_text_width(label,s)+16*s,13*s,glm::vec4(.03f,.04f,.05f,.78f));
        draw_rect(x+2*s,y+3*s,7*s,7*s,glm::vec4(1.f,.42f,.16f,1.f));
        draw_text(label,x+12*s,y+3*s,s,glm::vec4(1.f,.85f,.65f,1.f));
        y+=15*s;
    }
    for(const auto& effect:effects){
        const int sec=int(std::ceil(effect.remaining));
        const auto index=timed_status_effect_index(effect.effect);
        if(index>=status_effect_count)continue;
        const bool hum=effect.effect==Status_Effect::Reef_Pressure;
        const bool updraft=effect.effect==Status_Effect::Updraft;
        const std::string name=hum?tr("effect.depth_hum"):updraft?tr("effect.updraft"):effect.effect==Status_Effect::Haste?tr("effect.haste"):effect_name(effect.effect);
        const auto label=name+((hum||updraft)?"":" "+std::to_string(effect.amplifier+1))+(effect.remaining<0.f?"":("  "+std::to_string(sec/60)+":"+(sec%60<10?"0":"")+std::to_string(sec%60)));
        const float width=get_text_width(label,s)+16*s,x=4*s;
        draw_rect(x,y,width,13*s,glm::vec4(.03f,.04f,.05f,.72f));
        draw_rect(x+2*s,y+3*s,7*s,7*s,glm::vec4(colors[index],1));
        draw_text(label,x+12*s,y+3*s,s);y+=15*s;
    }end_ui();
}

void Hud::draw_fishing(int w,int h,const glm::mat4& view_projection,glm::vec3 bobber,float bite,bool offhand){
    const auto pos=view_projection*glm::vec4(bobber,1);
    if(pos.w<=0.f||std::abs(pos.x)>=pos.w||std::abs(pos.y)>=pos.w)return;
    const float x=(.5f+.5f*pos.x/pos.w)*w,y=(.5f-.5f*pos.y/pos.w)*h;
    const float s=std::clamp(float(get_gui_scale(w,h)),1.f,2.f);
    const float end_x=w*(offhand?.35f:.65f),end_y=h*.83f;
    begin_ui(w,h);
    for(int i=1;i<22;++i){
        const float t=float(i)/22;
        draw_rect(std::lerp(x,end_x,t),std::lerp(y,end_y,t)+12.f*s*t*(1-t),s,s,
                  glm::vec4(.8f,.88f,.87f,.6f));
    }
    draw_rect(x-2*s,y-3*s,4*s,5*s,glm::vec4(.91f,.92f,.87f,1.f));
    draw_rect(x-2*s,y-s,4*s,3*s,glm::vec4(.82f,.23f,.17f,1.f));
    if(bite>0.f){
        draw_rect(x-10*s,y+5*s,20*s,2*s,glm::vec4(.08f,.13f,.15f,.95f));
        draw_rect(x-10*s,y+5*s,20*s*bite,2*s,glm::vec4(1.f,.72f,.24f,1));
    }
    end_ui();
}

void Hud::draw_crypt_menu(int w,int h,const Crypt_Menu& menu,glm::vec2 cursor,const Texture_Atlas& atlas) {
    if(w<=0||h<=0)return;
    const auto l=Crypt_Menu::Layout::fit(w,h);
    const auto s=l.s;
    const glm::vec4 mint(.43f,.9f,.78f,1),bone(.93f,.93f,.87f,1),muted(.66f,.76f,.75f,1);
    const auto text=[&](const std::string& source,float x,float y,float scale,float width,const glm::vec4& color){
        auto str=source.substr(0,source.find('\n'));
        const auto size=scale*s;
        if(get_text_width(str,size)>width*s){
            while(!str.empty()&&get_text_width(str+"...",size)>width*s)Utf8::pop_back(str);
            str+="...";
        }
        draw_text(str,x,y,size,color,false);
    };
    begin_ui(w,h);
    draw_rect(0,0,float(w),float(h),glm::vec4(.019f,.035f,.042f,.73f));
    draw_rect(l.x-2*s,l.y-2*s,356*s,210*s,glm::vec4(.12f,.27f,.27f,1));
    draw_rect(l.x,l.y,352*s,206*s,glm::vec4(.068f,.095f,.107f,1));
    draw_rect(l.x,l.y,352*s,3*s,mint);
    text(menu.title,l.x+12*s,l.y+13*s,1.24f,132,mint);
    draw_rect(l.x+12*s,l.y+34*s,328*s,s,glm::vec4(.16f,.29f,.3f,1));
    for(unsigned i=0;i<menu.text.size();++i)
        text(menu.text[i],l.x+12*s,l.y+(45.f+i*17)*s,i==0?1.12f:.96f,menu.recipes?215.f:328.f,i==0?bone:muted);
    if(menu.recipes){
        draw_rect(l.x+12*s,l.y+40*s,213*s,17*s,glm::vec4(.11,.17,.18,1));
        text(menu.query,l.x+16*s,l.y+45*s,.94f,205,mint);
    }
    if(menu.show_recipe){
        std::array<glm::vec2,9> positions{};
        std::string tooltip;
        for(int i=0;i<9;++i){
            if(menu.show_furnace&&i!=4)continue;
            positions[i]={l.x+(229.f+19.f*(i%3))*s,l.y+(46.f+19.f*(i/3))*s};
            auto q=positions[i];
            draw_rect(q.x-s,q.y-s,18*s,18*s,menu.tags[i]?glm::vec4(.26,.43,.43,1):glm::vec4(.16,.24,.25,1));
            draw_rect(q.x,q.y,16*s,16*s,glm::vec4(.035,.05,.06,1));
            if(cursor.x>=q.x&&cursor.x<q.x+16*s&&cursor.y>=q.y&&cursor.y<q.y+16*s&&!menu.ingredients[i].empty)
                tooltip=menu.ingredients[i].name;
        }
        draw_slot_contents(menu.ingredients,positions,16*s,s,atlas);
        const std::array<glm::vec2,1> product_position{{{l.x+315*s,l.y+67*s}}};
        draw_rect(l.x+313*s,l.y+65*s,20*s,20*s,glm::vec4(.23,.48,.45,1));
        draw_rect(l.x+314*s,l.y+66*s,18*s,18*s,glm::vec4(.05,.085,.09,1));
        draw_slot_contents(std::span<const Hud_Inventory_Slot>(&menu.product,1),product_position,16*s,s,atlas);
        draw_text(">",l.x+296*s,l.y+70*s,1.f*s,mint,false);
        const auto p=product_position[0];
        if(cursor.x>=p.x&&cursor.x<p.x+16*s&&cursor.y>=p.y&&cursor.y<p.y+16*s)tooltip=menu.product.name;
        text(tooltip,l.x+230*s,l.y+113*s,.75f,108,mint);
        for(std::size_t j=0;j<menu.legend.size();++j)
            text(menu.legend[j],l.x+12*s,l.y+(113.f+9*j)*s,.76f,205,muted);
    }
    text(menu.feedback,l.x+12*s,l.y+120*s,.88f,328,menu.error?glm::vec4(1,.62f,.47f,1):mint);
    const int hover=l.hit(cursor.x,cursor.y);
    for(int i=0;i<int(menu.buttons.size());++i){
        const auto& b=menu.buttons[i];
        if(b.action==Crypt_Menu::Action::None)continue;
        const bool current=(b.action==Crypt_Menu::Action::Atlas&&menu.atlas)||
                           (b.action==Crypt_Menu::Action::Contracts&&!menu.atlas&&!menu.recipes&&!menu.achievements)||
                           (b.action==Crypt_Menu::Action::Recipes&&menu.recipes)||
                           (b.action==Crypt_Menu::Action::Achievements&&menu.achievements);
        const glm::vec4 bg=!b.enabled?glm::vec4(.105f,.138f,.145f,1):
            (hover==i||current)?glm::vec4(.18f,.36f,.34f,1):glm::vec4(.12f,.23f,.25f,1);
        draw_rect(l.bx(i),l.by(i),l.bw(i),22*s,bg);
        if(current)draw_rect(l.bx(i),l.by(i)+20*s,l.bw(i),2*s,mint);
        text(b.name,l.bx(i)+5*s,l.by(i)+7*s,.9f,l.bw(i)/s-10,b.enabled?bone:muted*.68f);
    }
    end_ui();
}

void Hud::draw_crypt_tracker(int w,int h,const Crypt_Tracker& tracker) {
    if(w<300||h<220)return;
    const float s=std::clamp(float(get_gui_scale(w,h)),1.f,2.f);
    const float left=10.f*s,y=float(h)*.29f;
    const std::string heading="SIGNAL CRYPTS";
    const float width=std::max({104.f*s,get_text_width(tracker.title,s)+16*s,
        get_text_width(tracker.detail,.84f*s)+16*s});
    begin_ui(w,h);
    draw_rect(left,y,width,49*s,glm::vec4(.055,.078,.094,.91));
    draw_rect(left,y,2*s,49*s,glm::vec4(.23,.83,.71,.98));
    draw_text(heading,left+7*s,y+5*s,.74f*s,glm::vec4(.42,.84,.77,1),false);
    draw_text(tracker.title,left+7*s,y+15*s,s,glm::vec4(.94,.95,.9,1),false);
    draw_text(tracker.detail,left+7*s,y+27*s,.84f*s,glm::vec4(.74,.82,.81,1),false);
    for(unsigned i=0;i<4;++i) {
        const bool done=i<3?(tracker.signals&(1u<<i)):tracker.secured;
        draw_rect(left+(7+11*i)*s,y+40*s,8*s,3*s,
            done?glm::vec4(.28,.9,.68,1):glm::vec4(.28,.35,.38,1));
    }
    end_ui();
}

void Hud::draw_copper_signal(int w,int h,std::optional<int> signal){
    if(w<=0||h<=0)return;
    begin_ui(w,h);
    const float s=static_cast<float>(std::max(1,get_gui_scale(w,h)-1));
    const int level=signal?std::clamp(*signal,0,15):0;
    const std::string label=signal?"Copper signal: "+std::to_string(level)+" / 15":"Copper signal: pending";
    const float width=get_text_width(label,s)+8.f*s;
    const float x=std::max(2.f*s,float(w)-width-4.f*s),y=float(h)*.5f;
    draw_rect(x,y,width,16.f*s,glm::vec4(.035f,.04f,.05f,.84f));
    const glm::vec4 color=signal?glm::mix(glm::vec4(.68f,.68f,.68f,1),glm::vec4(1,.66f,.24f,1),float(level)/15.f):glm::vec4(.68f,.68f,.68f,1);
    draw_text(label,x+4.f*s,y+2.f*s,s,color);
    if(signal){
        draw_rect(x+4.f*s,y+12.f*s,width-8.f*s,2.f*s,glm::vec4(.25f,.25f,.25f,1));
        if(level>0)draw_rect(x+4.f*s,y+12.f*s,(width-8.f*s)*float(level)/15.f,2.f*s,color);
    }
    end_ui();
}

void Hud::draw_raised_shield(int w,int h,const Texture_Atlas& atlas,const glm::vec4& uv,bool offhand,float progress) {
    if(w<=0||h<=0||progress<=0.f)return;
    const float half=.16f*std::min(float(w),float(h));
    const float r=std::clamp(progress,0.f,1.f);
    const float eased=r*r*(3-2*r);
    const float side=offhand?-1.f:1.f;
    const glm::vec2 center{w*(.5f+side*std::lerp(.43f,.20f,eased)),h*std::lerp(1.1f,.81f,eased)};
    const auto at=[&](float x,float y){return center+half*glm::vec2(x-.12f*side*y,y+.14f*side*x);};
    begin_ui(w,h);begin_icon_batch(atlas);
    quad_skewed(at(-1,-1),at(1,-1),at(1,1),at(-1,1),uv,glm::vec4(1));
    end_icon_batch();end_ui();
}

void Hud::draw_item_use(int w,int h,const Texture_Atlas& atlas,const glm::vec4& uv,bool bow,float fraction){
    if(w<=0||h<=0||fraction<=0.f)return;
    const auto pose=Item_Use_Pose::sample(bow,fraction);
    const glm::vec2 center{w*pose.x,h*pose.y};
    const float half=std::min(float(w),float(h))*pose.size*.5f;
    const float c=std::cos(pose.angle),s=std::sin(pose.angle);
    const auto at=[&](float x,float y){return center+half*glm::vec2(c*x-s*y,s*x+c*y);};
    begin_ui(w,h);begin_icon_batch(atlas);
    quad_skewed(at(-1,-1),at(1,-1),at(1,1),at(-1,1),uv,glm::vec4(1));
    end_icon_batch();end_ui();
}

void Hud::draw_action_progress(int window_width, int window_height, float fraction, const glm::vec4& color) {
    begin_ui(window_width, window_height);
    const float s = static_cast<float>(get_gui_scale(window_width, window_height));
    const float width = 40.0f * s;
    const float height = 3.0f * s;
    const float x = std::floor((window_width - width) * 0.5f);
    const float y = std::floor(window_height * 0.5f + 10.0f * s);
    draw_rect(x - s, y - s, width + 2.0f * s, height + 2.0f * s, glm::vec4(0.0f, 0.0f, 0.0f, 0.7f));
    draw_rect(x, y, width * std::clamp(fraction, 0.0f, 1.0f), height, color);
    end_ui();
}

void Hud::draw_hotbar(int window_width, int window_height,
                      const Texture_Atlas& block_atlas,
                      std::span<const Hud_Inventory_Slot> slots,
                      int selected_index, bool survival,const Hud_Inventory_Slot& offhand,float guard) {
    const size_t visible = std::min<size_t>(slots.size(), 9);
    if (visible == 0) return;

    begin_ui(window_width, window_height);
    const float s = static_cast<float>(get_gui_scale(window_width, window_height));
    const float hx = std::floor((window_width - 182.0f * s) * 0.5f);
    const float hy = window_height - 22.0f * s;

    draw_sprite("hotbar", hx, hy, 182.0f * s, 22.0f * s);
    if (selected_index >= 0 && static_cast<size_t>(selected_index) < visible) {
        draw_sprite("hotbar_sel", hx - s + selected_index * 20.0f * s, hy - s, 24.0f * s, 24.0f * s);
    }

    std::array<glm::vec2, 9> positions{};
    for (size_t i = 0; i < visible; ++i) {
        positions[i] = {hx + (3.0f + 20.0f * static_cast<float>(i)) * s, hy + 3.0f * s};
    }
    draw_slot_contents(slots.first(visible), std::span(positions).first(visible), 16.0f * s, s, block_atlas);

    if(!offhand.empty && hx>=25.f*s){
        const auto side=hx-25.f*s;
        draw_rect(side,hy,22*s,22*s,guard>0.f?glm::vec4(.40f,.67f,.78f,.96f):glm::vec4(.22f,.25f,.25f,.95f));
        draw_rect(side+s,hy+s,20*s,20*s,glm::vec4(.04f,.05f,.05f,.94f));
        const std::array<glm::vec2,1> off_position{glm::vec2{side+3*s,hy+3*s}};
        draw_slot_contents(std::span<const Hud_Inventory_Slot>(&offhand,1),off_position,16*s,s,block_atlas);
    }
    // Название выбранного предмета всплывает над хотбаром на пару секунд после смены слота.
    const double now = glfwGetTime();
    if (selected_index != m_last_selected_slot) {
        m_last_selected_slot = selected_index;
        m_selected_name_until = now + 2.0;
    }
    if (selected_index >= 0 && static_cast<size_t>(selected_index) < slots.size() &&
        !slots[static_cast<size_t>(selected_index)].name.empty() && now < m_selected_name_until) {
        const float alpha = static_cast<float>(std::clamp(m_selected_name_until - now, 0.0, 0.5) / 0.5);
        const std::string& name = slots[static_cast<size_t>(selected_index)].name;
        const float ny = hy - (survival ? 28.0f : 18.0f) * s;
        draw_text_centered(name, window_width * 0.5f, ny, s, glm::vec4(1.0f, 1.0f, 1.0f, alpha));
    }
    end_ui();
}

void Hud::draw_vignette(int window_width, int window_height) {
    if (window_width <= 0 || window_height <= 0) return;
    m_window_width = window_width;
    m_window_height = window_height;
    if (m_ui_sink || m_vignette_strength <= 0.0f) return;

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    m_vignette_shader->use();
    m_vignette_shader->set_float("aspect", static_cast<float>(window_width) / static_cast<float>(window_height));
    m_vignette_shader->set_float("radius", 0.45f);
    m_vignette_shader->set_float("softness", 0.55f);
    m_vignette_shader->set_float("strength", m_vignette_strength);

    glBindVertexArray(m_fullscreen_vao);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);

    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
}

void Hud::draw_pumpkin_mask(int w,int h){
    // A wide sightline and a clear centre keep the crosshair/normal HUD usable.
    begin_ui(w,h);
    const glm::vec4 rind(.12f,.047f,.021f,.87f),edge(.40f,.16f,.045f,.52f);
    const float x=float(w),y=float(h);
    draw_rect(0,0,x,y*.13f,rind);
    draw_rect(0,y*.88f,x,y*.12f,rind);
    draw_rect(0,y*.13f,x*.084f,y*.75f,rind);
    draw_rect(x*.916f,y*.13f,x*.084f,y*.75f,rind);
    draw_rect(x*.084f,y*.13f,x*.832f,y*.012f,edge);
    draw_rect(x*.084f,y*.868f,x*.832f,y*.012f,edge);
    draw_rect(x*.084f,y*.142f,x*.012f,y*.15f,edge);
    draw_rect(x*.904f,y*.142f,x*.012f,y*.15f,edge);
    end_ui();
}

void Hud::draw_solar_afterimage(int w, int h, const Solar_Afterimage::Visual& effect) {
    if (w <= 0 || h <= 0 || (effect.strength <= 0.f && effect.flash <= 0.f)) return;
    begin_ui(w, h);
    // Brief washed-out vision, followed by a violet blind spot and a cyan/gold halo.
    // Vertex gradients use the same UI batch on OpenGL and Vulkan.
    const float strength = std::clamp(effect.strength, 0.f, 1.f);
    draw_rect(0, 0, float(w), float(h), glm::vec4(1.f, .96f, .84f, .16f * strength));
    const auto uv = sprite("white").uv;
    const float u = (uv.x + uv.z) * .5f, v = (uv.y + uv.w) * .5f;
    const float radius = effect.radius * float(h);
    constexpr float rings[] = {0.f, .48f, .82f, 1.15f, 1.8f};
    const glm::vec4 colors[] = {{.18f,.04f,.32f,.73f*strength},
                               {.34f,.10f,.52f,.60f*strength},
                               {.10f,.75f,.68f,.32f*strength},
                               {1.f,.68f,.22f,.19f*strength},
                               {1.f,.76f,.40f,0.f}};
    const auto vertex = [&](float r, float angle, const glm::vec4& color) {
        const float x = effect.center.x * float(w) + std::cos(angle) * radius * r;
        const float y = effect.center.y * float(h) + std::sin(angle) * radius * r;
        return Ui_Vertex{2.f*x/float(w)-1.f, 1.f-2.f*y/float(h), u, v,
                         color.r, color.g, color.b, color.a};
    };
    constexpr int segments = 64;
    for (int ring = 0; ring < 4; ++ring) {
        for (int i = 0; i < segments; ++i) {
            const float a = float(i) * 6.2831853f / float(segments);
            const float b = float(i+1) * 6.2831853f / float(segments);
            const auto inner_a = vertex(rings[ring], a, colors[ring]);
            const auto inner_b = vertex(rings[ring], b, colors[ring]);
            const auto outer_a = vertex(rings[ring+1], a, colors[ring+1]);
            const auto outer_b = vertex(rings[ring+1], b, colors[ring+1]);
            m_batch.insert(m_batch.end(), {inner_a, outer_a, outer_b, inner_a, outer_b, inner_b});
        }
    }
    // Last, above all HUD elements: the hold interval is exactly opaque white.
    draw_rect(0, 0, float(w), float(h), glm::vec4(1.f, 1.f, 1.f, effect.flash));
    end_ui();
}

void Hud::draw_underwater_overlay(int window_width, int window_height, float opacity) {
    if (window_width <= 0 || window_height <= 0) return;
    begin_ui(window_width, window_height);
    draw_rect(0.0f, 0.0f, static_cast<float>(window_width), static_cast<float>(window_height),
              glm::vec4(0.06f, 0.24f, 0.48f, opacity));
    end_ui();
}

void Hud::draw_block_highlight(const glm::ivec3& block_pos,
                               const glm::mat4& view,
                               const glm::mat4& projection) {
    const glm::vec3 lo(static_cast<float>(block_pos.x), static_cast<float>(block_pos.y),
                       static_cast<float>(block_pos.z));
    draw_box_highlight(lo, lo + glm::vec3(1.0f), view, projection);
}

void Hud::draw_box_highlight(const glm::vec3& lo, const glm::vec3& hi,
                             const glm::mat4& view,
                             const glm::mat4& projection) {
    std::vector<float> vertices;
    build_box_wireframe(vertices, lo - glm::vec3(0.002f), hi + glm::vec3(0.002f));
    draw_highlight_lines(vertices,view,projection);
}

void Hud::draw_door_highlight(glm::ivec3 clicked,uint8_t meta,bool joined,
                             const glm::mat4& view,const glm::mat4& projection) {
    const auto edges=Door_Profile::outline(clicked,meta,joined);
    draw_highlight_lines({edges.coords.data(),edges.count},view,projection);
}

void Hud::draw_highlight_lines(std::span<const float> vertices,const glm::mat4& view,const glm::mat4& projection) {

    if (m_ui_sink) {
        // Project existing selection edges into screen space, omitting edges with endpoints behind the camera.
        const glm::mat4 vp = projection * view;
        begin_ui(m_window_width, m_window_height);
        const auto white = sprite("white").uv;
        // draw_rect uses the atlas's known white sprite; use its UV for each edge.
        for (size_t i=0;i+5<vertices.size();i+=6) {
            glm::vec4 a=vp*glm::vec4(vertices[i],vertices[i+1],vertices[i+2],1.f);
            glm::vec4 b=vp*glm::vec4(vertices[i+3],vertices[i+4],vertices[i+5],1.f);
            if(a.w<=0.001f || b.w<=0.001f) continue;
            glm::vec2 p(a.x/a.w,a.y/a.w),q(b.x/b.w,b.y/b.w);
            p=(glm::vec2(p.x,-p.y)+1.f)*0.5f*glm::vec2(m_window_width,m_window_height);
            q=(glm::vec2(q.x,-q.y)+1.f)*0.5f*glm::vec2(m_window_width,m_window_height);
            glm::vec2 d=q-p; float len=glm::length(d); if(len<0.01f)continue;
            glm::vec2 n(-d.y/len,d.x/len);
            quad_skewed(p+n,q+n,q-n,p-n,white,glm::vec4(0,0,0,1));
        }
        end_ui(); return;
    }
    glLineWidth(2.0f);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    m_line_shader->use();
    m_line_shader->set_mat4("model", glm::mat4(1.0f));
    m_line_shader->set_mat4("view", view);
    m_line_shader->set_mat4("projection", projection);
    m_line_shader->set_vec3("color", glm::vec3(0.0f, 0.0f, 0.0f));

    glBindVertexArray(m_highlight_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_highlight_vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, vertices.size() * sizeof(float), vertices.data());
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(vertices.size() / 3));
    glBindVertexArray(0);

    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
}

void Hud::draw_debug_overlay(int window_width, int window_height, const Hud_Debug_Stats& stats) {
    begin_ui(window_width, window_height);
    const float s = static_cast<float>(std::max(1, get_gui_scale(window_width, window_height) - 1));

    char buffer[128];
    std::vector<std::string> lines;
    lines.emplace_back("OptiCraft " OPTICRAFT_VERSION_TEXT);
    std::snprintf(buffer, sizeof(buffer), stats.vulkan_gpu_world?"%.0f fps, %.2f ms/present":"%.0f fps, %.2f ms", stats.fps, stats.frame_time_ms);
    lines.emplace_back(buffer);
    std::snprintf(buffer, sizeof(buffer), "Seed: %u  Gen: %s", stats.seed, stats.generation_folder.c_str());
    lines.emplace_back(buffer);
    // GPU cull counters report triangles submitted in draw commands, NOT triangles
    // visible as pixels after the hardware depth test. Both values can differ greatly
    // when the player looks at a nearby solid wall.
    if(stats.vulkan_gpu_world){
        std::snprintf(buffer,sizeof(buffer),"Chunks loaded: %zu | mesh pending: %zu",
                      stats.chunks_loaded,stats.gpu_mesh_pending);
        lines.emplace_back(buffer);
        std::snprintf(buffer,sizeof(buffer),"Render distance: %d | CPU interaction radius: %d (automatic)",
                      stats.visual_render_radius,stats.cpu_render_radius);
        lines.emplace_back(buffer);
    }else{
        std::snprintf(buffer, sizeof(buffer), "Chunks: %zu / %zu  Submitted tris: %zu",
                      stats.chunks_rendered, stats.chunks_loaded, stats.triangles_rendered);
        lines.emplace_back(buffer);
    }
    if (stats.process_rss_mib >= 0.0f) {
        std::snprintf(buffer, sizeof(buffer), "Process RAM: %.0f MiB", stats.process_rss_mib);
        lines.emplace_back(buffer);
    }
    if (!stats.vulkan_gpu_world) {
        std::snprintf(buffer, sizeof(buffer), "OpenGL sections: %zu drawn, %zu frustum, %zu Hi-Z",
                      stats.sections_rendered, stats.sections_culled, stats.sections_occluded);
        lines.emplace_back(buffer);
    }
    lines.emplace_back("");
    std::snprintf(buffer, sizeof(buffer), "XYZ: %.3f / %.3f / %.3f",
                  stats.player_position.x, stats.player_position.y, stats.player_position.z);
    lines.emplace_back(buffer);
    lines.emplace_back(stats.is_gliding ? "State: gliding" : stats.is_flying ? "State: ghost (flying)" : "State: walker");
    lines.emplace_back("Biome: " + stats.biome_name);
    if (!stats.effects_line.empty()) lines.emplace_back(stats.effects_line);

    const float hours_float = std::fmod(stats.day_night_normalized_time * 24.0f + 6.0f, 24.0f);
    const int hh = static_cast<int>(hours_float);
    const int mm = static_cast<int>((hours_float - static_cast<float>(hh)) * 60.0f);
    std::snprintf(buffer, sizeof(buffer), "Time: %02d:%02d", hh, mm);
    lines.emplace_back(buffer);

    if (stats.extended) {
        lines.emplace_back("");
        std::snprintf(buffer, sizeof(buffer), stats.vulkan_gpu_world?"CPU loop (last s): min %.2f / avg %.2f / max %.2f ms":"Frame (last s): min %.2f / avg %.2f / max %.2f ms",
                      stats.frame_min_ms, stats.frame_avg_ms, stats.frame_max_ms);
        lines.emplace_back(buffer);
        std::snprintf(buffer, sizeof(buffer), "CPU update %.2f / render %.2f ms",
                      stats.update_cpu_ms, stats.render_cpu_ms);
        lines.emplace_back(buffer);
        std::snprintf(buffer, sizeof(buffer), stats.vulkan_gpu_world?"GPU frame work: %.2f ms (async)":"GPU chunk pass: %.2f ms (async)", stats.render_gpu_ms);
        lines.emplace_back(buffer);
        std::snprintf(buffer, sizeof(buffer), "TPS: %.1f (target %.1f) | debt %u | dropped %llu", stats.tps, stats.tps_target,
                      stats.tick_backlog, static_cast<unsigned long long>(stats.tick_dropped));
        lines.emplace_back(buffer);
        std::snprintf(buffer, sizeof(buffer), "Mobs alive: hostile %d / passive %d",
                      stats.hostile_count, stats.passive_count);
        lines.emplace_back(buffer);
        std::snprintf(buffer, sizeof(buffer), "Chunks: mesh %d (queued %d / requeued %d), load %d (jobs %d / cols %d)",
                      static_cast<int>(stats.chunk_mesh_pending),
                      static_cast<int>(stats.chunk_mesh_jobs_queued),
                      static_cast<int>(stats.chunk_mesh_requeued),
                      static_cast<int>(stats.chunk_loads_requested),
                      static_cast<int>(stats.chunk_generation_jobs_queued),
                      static_cast<int>(stats.chunk_columns_backlogged));
        lines.emplace_back(buffer);
        lines.emplace_back("");
        for (const auto& target_line : stats.target_lines) {
            lines.push_back(target_line);
        }
    }

    const float line_h = 10.0f * s;
    float y = 2.0f * s;
    for (const auto& line : lines) {
        if (!line.empty()) {
            const float w = get_text_width(line, s);
            draw_rect(1.0f * s, y - s, w + 3.0f * s, line_h, glm::vec4(0.0f, 0.0f, 0.0f, 0.45f));
            draw_text(line, 2.0f * s, y, s, glm::vec4(0.88f, 0.88f, 0.88f, 1.0f));
        }
        y += line_h;
    }
    end_ui();
}

void Hud::draw_chat_overlay(int window_width, int window_height,
                            const std::vector<Hud_Chat_Line>& log_lines,
                            const std::string& input_line,
                            bool chat_open,
                            bool caret_visible, bool reserve_absorption_row) {
    const size_t max_lines = chat_open ? 14 : 8;
    std::vector<const Hud_Chat_Line*> visible;
    for (auto it = log_lines.rbegin(); it != log_lines.rend() && visible.size() < max_lines; ++it) {
        if (chat_open || it->time_left > 0.0f) visible.push_back(&*it);
    }
    if (visible.empty() && !chat_open) return;

    begin_ui(window_width, window_height);
    const float gs = static_cast<float>(get_gui_scale(window_width, window_height));
    const float s = static_cast<float>(std::max(1, get_gui_scale(window_width, window_height) - 1));
    const float line_h = 10.0f * s;
    const float x = 2.0f * gs;
    const float max_w = std::min(static_cast<float>(window_width) * 0.7f, 320.0f * gs);
    const size_t max_chars = static_cast<size_t>(std::max(10.0f, max_w / (6.0f * s)));

    const float input_h = 12.0f * gs;
    const float input_y = window_height - input_h - 2.0f * gs;
    const float log_bottom = chat_open ? input_y - 4.0f * gs : window_height - (reserve_absorption_row?56.0f:46.0f) * gs;

    float y = log_bottom - line_h;
    for (const Hud_Chat_Line* line : visible) {
        std::string text = line->text;
        if (Utf8::length(text) > max_chars) text = Utf8::prefix(text, max_chars - 2) + "..";
        float alpha = 1.0f;
        if (!chat_open) alpha = std::clamp(line->time_left, 0.0f, 1.0f);
        draw_rect(x, y - s, std::max(max_w * 0.5f, get_text_width(text, s) + 4.0f * s), line_h,
                  glm::vec4(0.0f, 0.0f, 0.0f, 0.42f * alpha));
        const glm::vec4 color = line->is_error ? glm::vec4(1.0f, 0.45f, 0.45f, alpha)
                                               : glm::vec4(1.0f, 1.0f, 1.0f, alpha);
        draw_text(text, x + 2.0f * s, y, s, color);
        y -= line_h;
    }

    if (chat_open) {
        draw_rect(2.0f * gs, input_y, window_width - 4.0f * gs, input_h, glm::vec4(0.0f, 0.0f, 0.0f, 0.55f));
        std::string shown = input_line;
        const size_t input_max = static_cast<size_t>(std::max(10.0f, (window_width - 24.0f * gs) / (6.0f * gs)));
        shown = Utf8::suffix(shown, input_max);
        const float ty = input_y + (input_h - 7.0f * gs) * 0.5f;
        draw_text(shown, 5.0f * gs, ty, gs);
        if (caret_visible) {
            const float cx = 5.0f * gs + (shown.empty() ? 0.0f : get_text_width(shown, gs) + gs);
            draw_rect(cx, ty, gs, 8.0f * gs, glm::vec4(1.0f));
        }
    }
    end_ui();
}

// ---------------------------------------------------------------------------
//  Панель слотов: инвентарь, сундук, верстак, печь
// ---------------------------------------------------------------------------
float Hud::get_panel_scale(int window_width, int window_height, const Hud_Panel_Layout& layout) {
    const int gui = layout.merchant?std::max(2,get_gui_scale(window_width,window_height)):get_gui_scale(window_width, window_height);
    const int fit_h = static_cast<int>((window_height - 8) / layout.size.y);
    const int fit_w = static_cast<int>((window_width - 8) / layout.size.x);
    return static_cast<float>(std::max(1, std::min({gui, fit_h, fit_w})));
}

Hud_Rect Hud::get_panel_rect(int window_width, int window_height, const Hud_Panel_Layout& layout) {
    const float s = get_panel_scale(window_width, window_height, layout);
    const float w = layout.size.x * s;
    const float h = layout.size.y * s;
    return {std::floor((window_width - w) * 0.5f), std::floor((window_height - h) * 0.5f), w, h};
}

int Hud::get_panel_slot_at(int window_width, int window_height, const Hud_Panel_Layout& layout, float mx, float my) {
    const Hud_Rect panel = get_panel_rect(window_width, window_height, layout);
    const float s = get_panel_scale(window_width, window_height, layout);
    for (size_t i = 0; i < layout.slots.size(); ++i) {
        const Hud_Panel_Slot& slot = layout.slots[i];
        const float pad = slot.output ? 4.0f : 0.0f;
        const Hud_Rect r{panel.x + (slot.pos.x - pad) * s, panel.y + (slot.pos.y - pad) * s,
                         (18.0f + 2.0f * pad) * s, (18.0f + 2.0f * pad) * s};
        if (r.contains(mx, my)) return static_cast<int>(i);
    }
    if(layout.merchant){
        for(const auto& row:layout.merchant_rows){
            Hud_Rect r{panel.x+Merchant_Layout::list_x*s,panel.y+row.y*s,Merchant_Layout::list_width*s,Merchant_Layout::row_pitch*s};
            if(r.contains(mx,my)){
                for(size_t i=0;i<layout.slots.size();++i)
                    if(layout.slots[i].id==row.result_id)return int(i);
            }
        }
    }
    return -1;
}

int Hud::get_panel_enchant_button_at(int window_width, int window_height,
                                      const Hud_Panel_Layout& layout, float mx, float my) {
    if (!layout.enchant_choices) return -1;
    const Hud_Rect panel=get_panel_rect(window_width,window_height,layout);
    const float s=get_panel_scale(window_width,window_height,layout);
    for (int i=0;i<3;++i) {
        const Hud_Rect button{panel.x+76.0f*s,panel.y+(19.0f+24.0f*i)*s,94.0f*s,22.0f*s};
        if (button.contains(mx,my)) return i;
    }
    return -1;
}

namespace {
Hud_Rect creative_tab(Hud_Rect panel,float s,int i) {
    return {panel.x+(i==6?166.f:8.f+30.f*float(i))*s,
            panel.y+(i==6?190.f:0.f)*s,28.f*s,24.f*s};
}
}
int Hud::get_panel_category_button_at(int window_width, int window_height,
                                      const Hud_Panel_Layout& layout, float mx, float my) {
    if (!layout.category_tabs) return -1;
    const Hud_Rect panel = get_panel_rect(window_width, window_height, layout);
    const float s = get_panel_scale(window_width, window_height, layout);
    for (int i=0;i<7;++i) if(creative_tab(panel,s,i).contains(mx,my))return i;
    return -1;
}

int Hud::get_panel_page_button_at(int window_width, int window_height, const Hud_Panel_Layout& layout, float mx, float my) {
    if (!layout.page_controls) return -1;
    const Hud_Rect panel = get_panel_rect(window_width, window_height, layout);
    const float s = get_panel_scale(window_width, window_height, layout);
    const Hud_Rect prev{panel.x + layout.page_prev_pos.x * s, panel.y + layout.page_prev_pos.y * s, 16.0f * s, 16.0f * s};
    const Hud_Rect next{panel.x + layout.page_next_pos.x * s, panel.y + layout.page_next_pos.y * s, 16.0f * s, 16.0f * s};
    if (prev.contains(mx, my)) return 0;
    if (next.contains(mx, my)) return 1;
    return -1;
}

void Hud::draw_panel_screen(int window_width, int window_height,
                            const Texture_Atlas& block_atlas,
                            const Hud_Panel_Layout& layout,
                            const std::vector<Hud_Inventory_Slot>& slots,
                            int hovered_slot,
                            const Hud_Inventory_Slot* carried_slot,
                            float cursor_x, float cursor_y,
                            const std::string& title,bool merchant_srgb) {
    begin_ui(window_width, window_height);
    const float s = get_panel_scale(window_width, window_height, layout);
    const Hud_Rect panel = get_panel_rect(window_width, window_height, layout);

    const bool merchant=layout.merchant;
    // Theme values are authored in display RGB. An sRGB attachment
    // expects linear input; do not re-encode the atlas or item icons.
    auto theme=[&](glm::vec4 c){
        if(merchant&&merchant_srgb){
            auto linear=[](float x){return x<=.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);};
            c.r=linear(c.r);c.g=linear(c.g);c.b=linear(c.b);
        }
        return c;
    };
    draw_gradient(0,0,float(window_width),float(window_height),
        theme(glm::vec4(.025f,.027f,.035f,merchant?(merchant_srgb?.93f:.78f):.62f)),theme(glm::vec4(.025f,.027f,.035f,merchant?(merchant_srgb?.96f:.87f):.74f)));
    if(merchant){
        // Ledger materials are original, nearest-neighbour pixel tiles.
        // Tile at native resolution; crop the final tile instead of stretching.
        auto box=[&](float x,float y,float w,float h,glm::vec4 color){
            draw_rect(panel.x+x*s,panel.y+y*s,w*s,h*s,theme(color));
        };
        auto tiled=[&](const char* name,float x,float y,float w,float h){
            const auto uv=sprite(name).uv;
            for(float dy=0;dy<h;dy+=32.f)for(float dx=0;dx<w;dx+=32.f){
                const float tw=std::min(32.f,w-dx),th=std::min(32.f,h-dy);
                quad(panel.x+(x+dx)*s,panel.y+(y+dy)*s,tw*s,th*s,
                     {uv.x,uv.w-(uv.w-uv.y)*th/32.f,uv.x+(uv.z-uv.x)*tw/32.f,uv.w},glm::vec4(1));
            }
        };
        constexpr glm::vec4 dark{.13f,.09f,.065f,1},frame{.43f,.29f,.17f,1},
            paper_rim{.68f,.50f,.30f,1},brass{.80f,.60f,.31f,1},jade{.36f,.70f,.46f,1};
        box(4,5,layout.size.x,layout.size.y,glm::vec4(0,0,0,.70f));
        draw_nine_slice("merchant_frame",panel.x,panel.y,panel.w,panel.h,8.f,s);
        tiled("merchant_wood",8,8,layout.size.x-16,layout.size.y-16);
        // Profession signet and header.
        draw_sprite("merchant_seal",panel.x+15*s,panel.y+10*s,24*s,24*s);
        box(12,39,layout.size.x-24,2,brass);
        box(10,42,192,layout.size.y-58,dark);
        box(12,43,188,layout.size.y-60,paper_rim);
        tiled("merchant_paper",14,44,184,layout.size.y-62);
        box(207,42,185,layout.size.y-58,dark);
        box(209,43,181,layout.size.y-60,paper_rim);
        tiled("merchant_paper",211,44,177,layout.size.y-62);
        // Standalone exchange card inset, horizontal bands on the ledger.
        box(215,59,169,75,frame);
        tiled("merchant_paper",216,60,167,73);
        box(216,60,167,1,brass);
        box(216,132,167,1,paper_rim);
        box(217,116,166,1,paper_rim);
        box(222,25,165,6,dark);
        box(223,26,163,4,glm::vec4(.31f,.22f,.14f,1));
        box(223,26,163*std::clamp(layout.merchant_rank_progress,0.f,1.f),4,jade);
        for(unsigned k=0;k<5;++k){
            const float x=222+float(k)*40;
            box(x,33,5,4,k<layout.merchant_rank?brass:frame);
            box(x+1,34,3,2,k<layout.merchant_rank?jade:dark);
        }
        for(const auto& row:layout.merchant_rows){
            const Hud_Rect rect{panel.x+Merchant_Layout::list_x*s,panel.y+row.y*s,Merchant_Layout::list_width*s,Merchant_Layout::row_pitch*s};
            const bool hover=rect.contains(cursor_x,cursor_y);
            box(14,row.y,174,23,frame);
            box(15,row.y+1,172,21,row.selected?jade:hover?brass:paper_rim);
            tiled(row.selected?"merchant_fabric":"merchant_paper",16,row.y+2,170,19);
            if(!row.selected){
                box(16,row.y+2,170,19,glm::vec4(.39f,.24f,.11f,row.sold?.28f:.10f));
                box(16,row.y+2,170,1,glm::vec4(.91f,.77f,.54f,1));
            }else box(16,row.y+2,3,19,jade);
        }
        if(layout.merchant_scroll_total>Merchant_Layout::visible_rows){
            const float h=Merchant_Layout::row_pitch*Merchant_Layout::visible_rows;
            const float thumb=h*float(Merchant_Layout::visible_rows)/float(layout.merchant_scroll_total);
            const float top=Merchant_Layout::row_y+(h-thumb)*float(layout.merchant_scroll_offset)/
                float(layout.merchant_scroll_total-Merchant_Layout::visible_rows);
            box(Merchant_Layout::scroll_x,Merchant_Layout::row_y,Merchant_Layout::scroll_width,h,frame);
            box(Merchant_Layout::scroll_x+1,Merchant_Layout::row_y+1,Merchant_Layout::scroll_width-2,h-2,dark);
            box(Merchant_Layout::scroll_x+1,top+1,Merchant_Layout::scroll_width-2,thumb-2,brass);
            box(Merchant_Layout::scroll_x+2,top+2,Merchant_Layout::scroll_width-4,thumb-4,paper_rim);
        }
        // Recessed trade arrow with brass edge and jade live center.
        const glm::vec4 arrow=layout.merchant_ready?glm::vec4(.25f,.57f,.34f,1):glm::vec4(.49f,.40f,.29f,1);
        box(301,88,34,7,frame);box(332,84,5,15,frame);
        box(337,86,5,11,frame);box(342,89,4,5,frame);
        box(302,89,33,5,arrow);box(333,86,4,11,arrow);
        box(337,88,4,7,arrow);box(341,90,3,3,arrow);
        // Footer carved on the wooden frame, outside the paper.
        box(210,layout.size.y-15.f,182,1,brass);
    }else if(layout.category_tabs)draw_nine_slice("panel",panel.x,panel.y+24.f*s,panel.w,panel.h-48.f*s,4.f,s);
    else draw_nine_slice("panel",panel.x,panel.y,panel.w,panel.h,4.f,s);

    if(layout.book_paper){
        const float x=panel.x,y=panel.y;
        const auto border=layout.book_sealed?glm::vec4(.50f,.31f,.17f,1.f):glm::vec4(.19f,.39f,.38f,1.f);
        draw_rect(x+4*s,y+18*s,panel.w-8*s,panel.h-23*s,border);
        draw_rect(x+7*s,y+21*s,panel.w-14*s,panel.h-29*s,glm::vec4(.91f,.86f,.72f,1.f));
        for(int row=0;row<8;++row)
            draw_rect(x+12*s,y+(52+12*row)*s,panel.w-24*s,s,glm::vec4(.78f,.72f,.58f,1.f));
    }
    const glm::vec4 label_color=merchant?glm::vec4(.97f,.87f,.68f,1):glm::vec4(.22f,.22f,.21f,1);
    if (!title.empty()) {
        const float title_scale=merchant&&get_text_width(title,2*s)<=156*s?2*s:s;
        draw_text(title,panel.x+(merchant?45.f:8.f)*s,panel.y+(merchant?19.f:6.f)*s,title_scale,theme(label_color),false);
    }
    for (const Hud_Panel_Label& label : layout.labels) {
        draw_text(label.text, panel.x + label.pos.x * s, panel.y + label.pos.y * s,s,theme(label.color.value_or(label_color)),false);
    }

    if (layout.player_preview) {
        const Hud_Rect& r = layout.preview_rect;
        draw_nine_slice("field", panel.x + r.x * s, panel.y + r.y * s, r.w * s, r.h * s, 2.0f, s,
                        glm::vec4(0.55f, 0.58f, 0.62f, 1.0f));
        // Без 3D-модели — плоский силуэт (фолбэк); с моделью её рисует Game поверх этой рамки.
        if (!layout.preview_model) {
            const float fig = 2.0f * s;
            const float fx=std::floor(panel.x+(r.x+(r.w-16.0f*2.0f)*0.5f)*s);
            const float fy=std::floor(panel.y+(r.y+(r.h-32.0f*2.0f)*0.5f)*s);
            draw_sprite("player",fx,fy,16.0f*fig,32.0f*fig);
            for(size_t i=0;i<layout.preview_armor.size();++i){
                const auto type=layout.preview_armor[i];if(type==Block_Types::Air)continue;
                const auto color=layout.preview_armor_color[i];
                const auto material=Mob_Armor_Texture::material_index(type,color);
                std::string sprite_name="pa_00";sprite_name[3]=char('0'+material);sprite_name[4]=char('0'+i);
                draw_sprite(sprite_name,fx,fy,16.0f*fig,32.0f*fig,glm::vec4(Mob_Armor_Texture::tint(type,color),1.f));
            }

            if(layout.preview_headwear_uv){
                // The fallback sprite has an eight-pixel head at x=4,y=0.
                // Use the same block face as the item, rather than leaving
                // a misleading bare head in the inventory while equipped.
                Hud_Inventory_Slot face;
                face.icon_uv=*layout.preview_headwear_uv;
                begin_icon_batch(block_atlas);draw_slot_icon(face,fx+4.f*fig,fy,8.f*fig);end_icon_batch();
            }
        }
    }

    // Minecraft-like category tabs, with the active section raised and highlighted.
    if (layout.category_tabs) {
        for(int i=0;i<7;++i){
            auto r=creative_tab(panel,s,i);
            bool active=layout.selected_category==i, hover=r.contains(cursor_x,cursor_y);
            draw_nine_slice("panel",r.x,r.y,r.w,r.h,3.f,s,active?glm::vec4(1):hover?glm::vec4(.92f,.92f,.92f,1):glm::vec4(.77f,.77f,.77f,1));
        }
        begin_icon_batch(block_atlas);
        for(int i=0;i<7;++i){auto r=creative_tab(panel,s,i);if(!layout.category_icons[i].empty)draw_slot_icon(layout.category_icons[i],r.x+6*s,r.y+4*s,16*s);}
        end_icon_batch();
    }

    if (layout.enchant_choices) {
        const int hovered=get_panel_enchant_button_at(window_width,window_height,layout,cursor_x,cursor_y);
        const std::string status="Tier "+std::to_string(layout.enchant_table_tier)+" | LV "+std::to_string(layout.enchant_player_level);
        draw_text(status,panel.x+75.0f*s,panel.y+8.0f*s,s,glm::vec4(.23f,.14f,.44f,1.0f),false);
        for (int i=0;i<3;++i) {
            const float x=panel.x+76.0f*s;
            const float y=panel.y+(19.0f+24.0f*i)*s;
            const bool active=layout.enchant_enabled[static_cast<size_t>(i)];
            draw_rect(x,y,94.0f*s,22.0f*s,glm::vec4(.11f,.08f,.14f,1.0f));
            draw_rect(x+s,y+s,92.0f*s,20.0f*s,
                      active ? (hovered==i ? glm::vec4(.56f,.38f,.68f,1.0f) : glm::vec4(.38f,.28f,.48f,1.0f))
                             : glm::vec4(.32f,.29f,.33f,1.0f));
            const glm::vec4 color=active ? glm::vec4(.97f,.90f,.64f,1.0f) : glm::vec4(.66f,.63f,.65f,1.0f);
            draw_text(layout.enchant_names[static_cast<size_t>(i)],x+4.0f*s,y+2.0f*s,s,color,false);
            draw_text(layout.enchant_costs[static_cast<size_t>(i)],x+4.0f*s,y+12.0f*s,s,color,false);
        }
    }

    // Фоны слотов и прогресс.
    for (size_t i = 0; i < layout.slots.size(); ++i) {
        const Hud_Panel_Slot& slot = layout.slots[i];
        const float x = panel.x + slot.pos.x * s;
        const float y = panel.y + slot.pos.y * s;
        if(merchant){
            const bool preview=slot.pos.x<202.f;
            if(!preview){
                const float pad=slot.output?4.f:0.f;
                const float e=18.f+2*pad;
                draw_sprite(slot.output&&layout.merchant_ready?"merchant_result":"merchant_slot",x-pad*s,y-pad*s,e*s,e*s);
            }else{
                draw_sprite("merchant_slot",x,y,18*s,18*s);
            }
        }else if(slot.output){
            draw_nine_slice("slot",x-4*s,y-4*s,26*s,26*s,1,s);
        }else draw_sprite("slot",x,y,18*s,18*s);
        if(slot.disabled && !merchant){
            draw_rect(x+s,y+s,16*s,16*s,glm::vec4(.20f,.18f,.19f,.82f));
            draw_text_centered("X",x+9*s,y+5*s,s,glm::vec4(.92f,.69f,.55f,1),false);
        }
        if(layout.category_tabs && slot.id==500){
            draw_rect(x+s,y+s,16*s,16*s,glm::vec4(.73f,.38f,.37f,1));
            draw_text_centered("X",x+9*s,y+5*s,s,glm::vec4(.22f,.06f,.06f,1),false);
        }
        if (static_cast<int>(i) == hovered_slot && (!merchant||slot.pos.x>=202.f)) {
            draw_rect(x + s, y + s, 16.0f * s, 16.0f * s, glm::vec4(1.0f, 1.0f, 1.0f, 0.5f));
        }
    }
    for (const Hud_Panel_Progress& p : layout.progress) {
        const float x = panel.x + p.pos.x * s;
        const float y = panel.y + p.pos.y * s;
        if (p.flame) {
            draw_sprite("flame_empty", x, y, 14.0f * s, 14.0f * s);
            draw_sprite_partial("flame_full", x, y, 14.0f * s, 14.0f * s, 1.0f, p.fraction);
        } else {
            draw_sprite("arrow_empty", x, y, 22.0f * s, 15.0f * s);
            draw_sprite_partial("arrow_full", x, y, 22.0f * s, 15.0f * s, p.fraction, 1.0f);
        }
    }

    if (layout.page_controls) {
        // Геометрия кнопок соответствует hit-test: компактные квадратные кнопки
        // с чёткой пиксельной окантовкой вместо растянутого девятисрезного спрайта.
        const Hud_Rect prev{panel.x + layout.page_prev_pos.x * s, panel.y + layout.page_prev_pos.y * s, 16.0f * s, 16.0f * s};
        const Hud_Rect next{panel.x + layout.page_next_pos.x * s, panel.y + layout.page_next_pos.y * s, 16.0f * s, 16.0f * s};
        auto draw_page_button = [&](const Hud_Rect& r, bool hovered, const char* glyph) {
            const glm::vec4 shadow(0.025f, 0.023f, 0.020f, 1.0f);
            const glm::vec4 border = hovered ? glm::vec4(0.22f, 0.21f, 0.18f, 1.0f)
                                             : glm::vec4(0.13f, 0.125f, 0.11f, 1.0f);
            const glm::vec4 face = hovered ? glm::vec4(0.48f, 0.46f, 0.40f, 1.0f)
                                           : glm::vec4(0.36f, 0.35f, 0.31f, 1.0f);
            const glm::vec4 highlight = hovered ? glm::vec4(0.78f, 0.74f, 0.64f, 1.0f)
                                                : glm::vec4(0.61f, 0.58f, 0.50f, 1.0f);
            draw_rect(r.x, r.y + s, r.w, r.h - s, shadow);
            draw_rect(r.x, r.y, r.w, r.h - s, border);
            draw_rect(r.x + s, r.y + s, r.w - 2.0f * s, r.h - 3.0f * s, face);
            // Верхняя/левая грань светлее, нижняя/правая темнее: кнопка выглядит нажимаемой,
            // но не перетягивает внимание с самих блоков в палитре.
            draw_rect(r.x + s, r.y + s, r.w - 2.0f * s, s, highlight);
            draw_rect(r.x + s, r.y + s, s, r.h - 3.0f * s, highlight);
            draw_rect(r.x + s, r.y + r.h - 2.0f * s, r.w - 2.0f * s, s,
                      glm::vec4(0.09f, 0.085f, 0.075f, 1.0f));
            draw_rect(r.x + r.w - 2.0f * s, r.y + s, s, r.h - 3.0f * s,
                      glm::vec4(0.09f, 0.085f, 0.075f, 1.0f));
            draw_text_centered(glyph, r.x + r.w * 0.5f, r.y + 4.0f * s, s,
                               hovered ? glm::vec4(1.0f) : glm::vec4(0.93f, 0.91f, 0.84f, 1.0f), false);
        };
        draw_page_button(prev, prev.contains(cursor_x, cursor_y), "<");
        draw_page_button(next, next.contains(cursor_x, cursor_y), ">");
        draw_text_centered(layout.page_text, panel.x + layout.page_text_pos.x * s,
                           panel.y + layout.page_text_pos.y * s, s, label_color, false);
    }

    // Предметы и количества.
    std::vector<glm::vec2> icon_positions;
    icon_positions.reserve(layout.slots.size());
    for (const Hud_Panel_Slot& slot : layout.slots) {
        icon_positions.emplace_back(panel.x + (slot.pos.x + 1.0f) * s, panel.y + (slot.pos.y + 1.0f) * s);
    }
    draw_slot_contents(slots, icon_positions, 16.0f * s, s, block_atlas);
    if(merchant&&!layout.merchant_badge.empty){
        begin_icon_batch(block_atlas);
        draw_slot_icon(layout.merchant_badge,panel.x+19*s,panel.y+14*s,16*s);
        end_icon_batch();
    }


    // Подсказка под курсором.
    if (hovered_slot >= 0 && static_cast<size_t>(hovered_slot) < slots.size() &&
        !slots[static_cast<size_t>(hovered_slot)].empty && !slots[static_cast<size_t>(hovered_slot)].name.empty() &&
        (!carried_slot || carried_slot->empty)) {
        const std::string& name = slots[static_cast<size_t>(hovered_slot)].name;
        const float tw = get_text_width(name, s);
        const float bw = tw + 8.0f * s;
        const float bh = 14.0f * s;
        float tx = cursor_x + 12.0f * s;
        float ty = cursor_y - 14.0f * s;
        tx = std::min(tx, static_cast<float>(window_width) - bw - 2.0f);
        ty = std::max(ty, 2.0f);
        draw_nine_slice("tooltip", tx, ty, bw, bh, 3.0f, s);
        draw_text(name, tx + 4.0f * s, ty + 3.0f * s, s);
    }

    if(layout.category_tabs && (!carried_slot || carried_slot->empty)){
        int tab=get_panel_category_button_at(window_width,window_height,layout,cursor_x,cursor_y);
        if(tab>=0){const auto& name=layout.category_icons[size_t(tab)].name;float width=get_text_width(name,s)+8*s;
            float x=std::max(0.f,std::min(cursor_x+12*s,float(window_width)-width));float y=std::max(0.f,cursor_y-16*s);
            draw_nine_slice("tooltip",x,y,width,14*s,3,s);draw_text(name,x+4*s,y+3*s,s);}
    }

    // Стак «в руке».
    if (carried_slot && !carried_slot->empty) {
        const float size = 16.0f * s;
        const float ix = cursor_x - size * 0.5f;
        const float iy = cursor_y - size * 0.5f;
        begin_icon_batch(block_atlas);
        draw_slot_icon(*carried_slot, ix, iy, size);
        end_icon_batch();
        if (carried_slot->count > 1) {
            const std::string text = std::to_string(carried_slot->count);
            draw_text(text, ix + size + s - get_text_width(text, s), iy + size - 6.0f * s, s);
        }
    }
    end_ui();
}

void Hud::draw_minimap(int w,int h,const Minimap::View& map) {
    const float desired=map.enlarged?360.f:map.size_setting==0?144.f:map.size_setting==2?256.f:map.size_setting==3?float(h)*.27f:192.f;
    const float size=std::max(48.f,std::min({desired,float(w)*0.48f,float(h)*0.60f}));
    const float px=size/Minimap::cells,footer=14.f+11.f*float(map.info_lines.size()+!map.coordinates.empty());
    const float x=std::clamp((map.enlarged&&map.center_large?(w-size)/2.f:(map.anchor%2?w-size-12.f:12.f))+map.offset_x,3.f,std::max(3.f,w-size-3.f));
    const float y=std::clamp((map.enlarged&&map.center_large?(h-size-footer)/2.f:(map.anchor>=2?h-size-footer-12.f:12.f))+map.offset_y,3.f,std::max(3.f,h-size-footer-3.f));
    auto col=[](uint32_t c){return glm::vec4(float((c>>16)&255)/255.f,float((c>>8)&255)/255.f,float(c&255)/255.f,1.f);};
    begin_ui(w,h);
    if(!map.circle)draw_rect(x-3,y-3,size+6,size+6,glm::vec4(.10f,.12f,.14f,.93f));
    for(int z=0;z<Minimap::cells;++z){for(int i=0;i<Minimap::cells;){int end=i+1;auto c=map.pixels[z*Minimap::cells+i];
        while(end<Minimap::cells&&map.pixels[z*Minimap::cells+end]==c)++end;
        if(c)draw_rect(x+i*px,y+z*px,(end-i)*px,px,col(c));i=end;}}
    for(const auto& m:map.markers){const float a=x+m.pos.x*px,b=y+m.pos.z*px;const float r=m.kind==Minimap::Kind::Point?3.5f:2.f;
        draw_rect(a-r-1,b-r-1,2*r+2,2*r+2,glm::vec4(0,0,0,.8f));draw_rect(a-r,b-r,2*r,2*r,col(m.color));
        if(m.kind==Minimap::Kind::Point||map.icons){std::string sym=m.symbol.empty()?(m.kind==Minimap::Kind::Point?(m.name.empty()?"?":m.name.substr(0,1)):m.kind==Minimap::Kind::Boss?"!":m.kind==Minimap::Kind::Hostile?"H":m.kind==Minimap::Kind::Item?"I":"+"):m.symbol;draw_text_centered(sym,a,b-4,1.f);}
        if(map.names&&!m.name.empty())draw_text_centered(m.name,a,b+5,1.f);
    }
    const glm::vec2 center(x+size/2,y+size/2);
    if(map.cursor_delta){
        const glm::vec2 cursor=center+*map.cursor_delta*(size/Minimap::cells);
        for(int i=0;i<=4;++i){glm::vec2 a=cursor+map.direction*float(i*2);draw_rect(a.x-2,a.y-2,4,4,glm::vec4(.08f,.08f,.08f,1));}
        for(int i=0;i<=4;++i){glm::vec2 a=cursor+map.direction*float(i*2);draw_rect(a.x-1,a.y-1,2,2,glm::vec4(1));}
    }
    auto compass=[&](const char* label,glm::vec2 d){float k=(size/2-9.f)/std::max(std::abs(d.x),std::abs(d.y));auto a=center+d*k;draw_text_centered(label,a.x,a.y-4,1.f);};
    compass("N",map.north);compass("S",-map.north);compass("E",{-map.north.y,map.north.x});compass("W",{map.north.y,-map.north.x});
    draw_rect(x-3,y+size+3,size+6,footer,glm::vec4(.08f,.1f,.12f,.84f));
    float iy=y+size+5;draw_text_centered(map.caption,x+size/2,iy,1.f);iy+=11;
    if(!map.coordinates.empty()){draw_text_centered(map.coordinates,x+size/2,iy,1.f);iy+=11;}for(auto& line:map.info_lines){draw_text_centered(line,x+size/2,iy,1.f);iy+=11;}
    if(map.list){const float top=y+size+footer+7;const int limit=std::max(0,std::min(12,int((h-top-12)/11)));
        const int n=std::min(limit,int(map.waypoint_lines.size()));draw_rect(x-3,top,size+6,float(14+n*11),glm::vec4(.08f,.1f,.12f,.9f));
        draw_text("Waypoints (B/J/U)",x+3,top+3,1.f);
        for(int i=0;i<n;++i)draw_text(map.waypoint_lines[i],x+3,top+14+i*11,1.f);
    }
    end_ui();
}

bool Hud::draw_beacon_outline(int w,int h,const glm::mat4& vp,const Beacon_Arrow::Body& body,glm::vec3 offset){
    bool began=false;
    const float alpha=.88f*std::clamp(body.remaining/.55f,0.f,1.f);
    const auto runs=Beacon_Arrow::raster(body,vp,offset,w,h,[&](int x,int y,int width,int height){
        if(!began){begin_ui(w,h);began=true;}
        draw_rect(float(x),float(y),float(width),float(height),glm::vec4(.98f,.76f,.32f,alpha));
    });
    if(began)end_ui();
    return runs!=0;
}

void Hud::draw_mob_name(int w,int h,const glm::mat4& vp,glm::vec3 anchor,const std::string& name){
    const auto clip=vp*glm::vec4(anchor,1.f);
    if(clip.w<=.01f)return;
    const auto ndc=glm::vec3(clip)/clip.w;
    const float y=(.5f-ndc.y*.5f)*h-12.f,x=(ndc.x*.5f+.5f)*w;
    const float width=get_text_width(name,1.f);
    if(y<3.f||y>h-13.f||x<width*.5f+4.f||x>w-width*.5f-4.f)return;
    begin_ui(w,h);
    draw_rect(x-width*.5f-4,y-2,width+8,13,glm::vec4(.025f,.027f,.033f,.76f));
    draw_text_centered(name,x,y,1.f,glm::vec4(1.f,.94f,.78f,1.f));
    end_ui();
}

void Hud::draw_waypoint_labels(int w,int h,const glm::mat4& vp,glm::vec3 player,const std::vector<Minimap::Marker>& marks){
    begin_ui(w,h);size_t shown=0;
    for(const auto& m:marks){if(shown>=32)break;const glm::vec3 delta=m.pos-player;const float distance=glm::length(delta);if(distance<3.f||distance>2048.f)continue;
        glm::vec4 clip=vp*glm::vec4(m.pos+glm::vec3(0,1.5f,0),1);if(clip.w<=0.01f)continue;glm::vec3 ndc=glm::vec3(clip)/clip.w;if(std::abs(ndc.x)>.94f||std::abs(ndc.y)>.88f)continue;
        float x=(ndc.x*.5f+.5f)*w,y=(.5f-ndc.y*.5f)*h;std::string label=m.name+" ["+std::to_string(int(distance))+"m]";
        const float width=get_text_width(label,1.f);draw_rect(x-width*.5f-3,y-3,width+6,13,glm::vec4(.04f,.05f,.08f,.8f));
        draw_text_centered(label,x,y,1.f,glm::vec4(float((m.color>>16)&255)/255.f,float((m.color>>8)&255)/255.f,float(m.color&255)/255.f,1));++shown;
    }end_ui();
}

void Hud::draw_minimap_panel(int w,int h,const Minimap::Panel_View& map){
    begin_ui(w,h);float width=std::min(540.f,w-24.f),x=(w-width)/2.f,y=24.f;
    int count=std::max(1,std::min(18,(h-105)/19));
    const auto& lines=map.lines;
    const bool settings=map.settings;
    draw_rect(x,y,width,60+count*19,glm::vec4(.045f,.06f,.085f,.96f));draw_text_centered(map.title,x+width/2,y+8,1.4f);
    const int start=std::max(0,std::min(map.selection-count/2,std::max(0,int(lines.size())-count)));
    for(int i=start;i<int(lines.size())&&i<start+count;++i){float yy=y+28+(i-start)*19;if(i==map.selection)draw_rect(x+6,yy-2,width-12,18,glm::vec4(.20f,.32f,.44f,1));draw_text(lines[i],x+12,yy,1.f);}
    if(lines.empty())draw_text("No waypoints. B: add",x+12,y+30,1.f);
    float foot=y+30+count*19;draw_text(settings?"Up/Down: select  Left/Right: change  Esc: close":"Up/Down: select  Space: hide  G: local/global  C: color",x+10,foot,1.f);
    if(!settings)draw_text("B:add F2:name F3:pos F4:group F5:symbol Del:remove Tab:set S:sort Enter:TP",x+10,foot+12,.85f);end_ui();
}
