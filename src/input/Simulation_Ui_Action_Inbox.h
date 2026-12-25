#ifndef OPTICRAFT_SIMULATION_UI_ACTION_INBOX_H
#define OPTICRAFT_SIMULATION_UI_ACTION_INBOX_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <memory>
#include <optional>
#include <vector>
#include <string>
#include "input/Minimap_Panel_Input.h"
#include "hud/Crypt_Menu.h"

// Frontend -> game-state owner boundary for inventory and container actions.
// An action owns its click coordinates, modifier state and viewport dimensions.
// No GLFW, Game, inventory, or world pointers cross the boundary.
// Unlike Tick::Input actions, UI actions must also be drained when gameplay is
// paused (the inventory and container interfaces remain interactive).
class Simulation_Ui_Action_Inbox final {
public:
    enum class Kind : std::uint8_t {
        Inventory_Click,
        Inventory_Release,
        Inventory_Page,
        Container_Click, Container_Scroll,
        Anvil_Begin, Anvil_Character, Anvil_Backspace, Anvil_Commit, Anvil_Cancel,
        Inventory_Open, Inventory_Close, Container_Close, Minimap_Panel, Expedition_Open, Workbench_Recipes_Open, Expedition_Action, Recipe_Character, Recipe_Backspace,
        Sign_Character, Sign_Backspace, Sign_Up, Sign_Down, Sign_Save, Sign_Cancel,
        Book_Character, Book_Paste, Book_Backspace, Book_Prev, Book_Next, Book_Up, Book_Down,
        Book_Enter, Book_Save, Book_Sign, Book_Escape, Inventory_Hotbar_Swap, Container_Hotbar_Swap, Inventory_Drag_Move, Inventory_Drag_End, Container_Drag_Move, Container_Drag_End
    };
    struct Action {
        Kind kind = Kind::Inventory_Click;
        float cursor_x = 0.0f;
        float cursor_y = 0.0f;
        int width = 0;
        int height = 0;
        int page_direction = 0;
        int hotbar_slot = -1;
        bool right = false;
        bool shift = false;
        bool left_held = false;
        std::uint64_t generation = 0;
        std::uint64_t click_ms = 0; // monotonic frontend timestamp; never simulation latency
        // Снимок отображённого предложения зачарования, без владения игровыми объектами.
        std::uint32_t enchant_seed = 0, enchant_shelf_mask = 0;
        int enchant_index = -1;
        int enchant_tier = 0;
        int enchant_kind = 0;
        int enchant_level = 0;
        int enchant_required_level = 0;
        int enchant_xp_cost = 0;
        int enchant_lapis_cost = 0;
        bool enchant_available = false;
        std::uint64_t anvil_display_token = 0, survey_enlarge_token = 0;
        char32_t codepoint = 0;
        std::shared_ptr<const std::string> book_text;
        Minimap_Panel_Input minimap;
        Crypt_Menu::Action expedition=Crypt_Menu::Action::None;
        std::uint64_t expedition_revision=0;
        std::uint64_t trade_token=0,beacon_token=0;
    };
    [[nodiscard]] static constexpr bool is_anvil_text(Kind kind) noexcept {
        return kind >= Kind::Anvil_Begin && kind <= Kind::Anvil_Cancel;
    }
    struct Frontend_Effect {
        bool save_options=false;
        std::optional<std::string> chat_draft;
        std::string minimap_options;
    };
    struct Ticket { std::uint64_t generation = 0; };
    enum class Post_Result : std::uint8_t { Accepted, Stale_Session, Queue_Full };
    static constexpr std::size_t k_capacity = 512;
    static constexpr std::size_t k_frame_budget = 64;

    [[nodiscard]] Ticket ticket() const {
        std::lock_guard lock(m_mutex);
        return {m_generation};
    }
    [[nodiscard]] Post_Result post(Ticket token, Action action) {
        std::lock_guard lock(m_mutex);
        if (token.generation != m_generation) return Post_Result::Stale_Session;
        if (m_actions.size() >= k_capacity) return Post_Result::Queue_Full;
        action.generation = m_generation;
        m_actions.push_back(action);
        return Post_Result::Accepted;
    }
    [[nodiscard]] std::vector<Action> take(std::size_t limit = k_frame_budget) {
        std::lock_guard lock(m_mutex);
        const std::size_t count = std::min(limit, m_actions.size());
        std::vector<Action> out;
        out.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            out.push_back(m_actions.front());
            m_actions.pop_front();
        }
        return out;
    }
    // Single-action delivery also prevents losing the rest of a drained batch
    // if a gameplay/UI handler throws before processing later actions.
    [[nodiscard]] std::optional<Action> take_one() {
        std::lock_guard lock(m_mutex);
        if (m_actions.empty()) return std::nullopt;
        Action next = m_actions.front();
        m_actions.pop_front();
        return next;
    }
    [[nodiscard]] bool current(std::uint64_t generation) const {
        std::lock_guard lock(m_mutex);
        return generation == m_generation;
    }
    void reset_session() {
        std::lock_guard lock(m_mutex);
        ++m_generation;
        m_actions.clear();
        m_effect.reset();
    }
    void publish_effect(Frontend_Effect effect) {
        std::lock_guard lock(m_mutex);
        m_effect=std::move(effect);
    }
    [[nodiscard]] std::optional<Frontend_Effect> take_effect() {
        std::lock_guard lock(m_mutex);
        auto effect=std::move(m_effect); m_effect.reset(); return effect;
    }
    [[nodiscard]] std::size_t pending() const {
        std::lock_guard lock(m_mutex);
        return m_actions.size();
    }

private:
    mutable std::mutex m_mutex;
    std::deque<Action> m_actions;
    std::optional<Frontend_Effect> m_effect;
    std::uint64_t m_generation = 0;
};

#endif
