#ifndef OPTICRAFT_SIMULATION_INPUT_INBOX_H
#define OPTICRAFT_SIMULATION_INPUT_INBOX_H

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>

// Frontend -> simulation boundary. Mouse/Q edge batches retain FIFO order,
// while movement and held buttons always reflect the newest sampled frame.
// There are no pointers to GLFW, Game, Player, or world objects in this type.
// The simulation consumes at most one edge batch per tick, matching the
// existing one-click-per-button-per-tick gameplay contract.
#define OPTICRAFT_INPUT_LOOK_BOUNDARY 1
#define OPTICRAFT_INPUT_OWNER_BOUNDARY 1

class Simulation_Input_Inbox final {
public:
    static constexpr std::size_t k_mouse_buttons = 8; // GLFW mouse buttons 0..7
    static constexpr std::size_t k_capacity = 4096;
    using Clock = std::chrono::steady_clock;
    // Permit ordinary low-FPS frames (including 2 FPS), but never apply an
    // indefinitely held button when the frontend has stopped sampling.
    static constexpr auto continuous_input_timeout = std::chrono::seconds(1);

    struct Move {
        float forward = 0.0f;
        float strafe = 0.0f;
        bool jump = false;
        bool crouch = false;
        bool sprint = false;
    };
    // Value-only view basis. The frontend owns Camera; no Camera pointer or
    // GLFW object is ever dereferenced by a simulation input consumer.
    struct Look_Basis {
        std::array<float, 3> front{0.0f, 0.0f, -1.0f};
        std::array<float, 3> right{1.0f, 0.0f, 0.0f};
        std::array<float, 3> up{0.0f, 1.0f, 0.0f};
        float yaw = -90.0f;
        float pitch = 0.0f;
    };
    struct Sample {
        Look_Basis look{};        // latest movement / continuous-look direction
        Look_Basis action_look{}; // orientation at the queued click's frame
        Move move{};
        std::array<bool, k_mouse_buttons> held{};
        std::array<bool, k_mouse_buttons> pressed{};
        unsigned drop_request = 0; // 1 = Q, 2 = Ctrl+Q
    };
    struct Ticket { std::uint64_t generation = 0; };
    enum class Post_Result : std::uint8_t { Accepted, Stale_World, Queue_Full };

    [[nodiscard]] Ticket ticket() const {
        std::lock_guard lock(m_mutex);
        return {m_generation};
    }

    [[nodiscard]] Post_Result publish(Ticket token, const Sample& sample) {
        std::lock_guard lock(m_mutex);
        if (token.generation != m_generation) return Post_Result::Stale_World;
        // Levels must not queue behind old edges or become stale when a burst
        // temporarily fills the discrete-event queue.
        m_last_publication = Clock::now();
        m_live.move = sample.move;
        // A short jump between ticks is coalesced, not queued behind mouse edges.
        m_jump_pending |= sample.move.jump;
        m_live.look = sample.look;
        m_live.action_look = sample.look;
        m_live.held = sample.held;
        const bool has_edges = sample.drop_request != 0 ||
            std::any_of(sample.pressed.begin(), sample.pressed.end(), [](bool v) { return v; });
        if (!has_edges) return Post_Result::Accepted;
        if (m_edges.size() == k_capacity) return Post_Result::Queue_Full;
        // No allocations needed by the consumer after publication. A failed
        // allocation in push_back cannot partially enqueue a click.
        m_edges.push_back(Edge_Batch{sample.pressed, sample.drop_request, sample.look});
        return Post_Result::Accepted;
    }

    // Event-pump heartbeat while a graphics worker owns the backend. It
    // refreshes only continuous levels; never relatches jump pulses, queued
    // clicks, Q or look-at-click. The ordinary frontend frame owns edges.
    [[nodiscard]] Post_Result publish_levels(Ticket token, const Move& move,
            const std::array<bool, k_mouse_buttons>& held) {
        std::lock_guard lock(m_mutex);
        if (token.generation != m_generation) return Post_Result::Stale_World;
        m_last_publication = Clock::now();
        m_live.move = move;
        m_live.held = held;
        return Post_Result::Accepted;
    }

    [[nodiscard]] Sample take_tick() {
        std::lock_guard lock(m_mutex);
        Sample result = m_live;
        if (Clock::now() - m_last_publication >= continuous_input_timeout) {
            // The OS event loop is still frontend-owned. Stop continuous
            // actions when its last observation is stale, not simulation.
            // Keep view direction and already accepted discrete edges.
            result.move = {};
            result.held.fill(false);
        } else {
            result.move.jump |= m_jump_pending;
        }
        m_jump_pending = false;
        if (!m_edges.empty()) {
            const Edge_Batch edge = m_edges.front();
            m_edges.pop_front();
            result.pressed = edge.pressed;
            // Edges use the actual look at the time they were posted. Holding
            // a newer movement level must not redirect an older click.
            result.action_look = edge.look;
            result.drop_request = edge.drop_request;
            // A fast press/release between ticks still needs a down state on
            // the click tick. On the following tick latest held state wins.
            for (std::size_t i=0; i<k_mouse_buttons; ++i)
                if (edge.pressed[i]) result.held[i] = true;
        }
        return result;
    }

    void reset_world() { cancel_pending({}); }

    // Owner-side input gate: invalidate pending edges and levels without
    // changing the already consumed tick snapshot or frontend key maps.
    void cancel_pending(const Look_Basis& look) {
        std::lock_guard lock(m_mutex);
        ++m_generation;
        m_live = {};
        m_last_publication = Clock::now();
        m_live.look = m_live.action_look = look;
        m_jump_pending = false;
        m_edges.clear();
    }

    [[nodiscard]] std::size_t pending_events() const {
        std::lock_guard lock(m_mutex);
        return m_edges.size();
    }

private:
    struct Edge_Batch {
        std::array<bool, k_mouse_buttons> pressed{};
        unsigned drop_request = 0;
        Look_Basis look{};
    };
    mutable std::mutex m_mutex;
    std::uint64_t m_generation = 0;
    Sample m_live{};
    Clock::time_point m_last_publication = Clock::now();
    bool m_jump_pending = false;
    std::deque<Edge_Batch> m_edges;
};

#endif // OPTICRAFT_SIMULATION_INPUT_INBOX_H
