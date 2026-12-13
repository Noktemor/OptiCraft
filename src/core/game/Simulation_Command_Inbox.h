#ifndef OPTICRAFT_SIMULATION_COMMAND_INBOX_H
#define OPTICRAFT_SIMULATION_COMMAND_INBOX_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Thread-safe ingress for text commands. Producers never touch Tick_Event_Bus or
// mutable world state. Exactly one simulation owner drains and executes commands
// at the start of Tick_Phase::Input. Each command is tied to a world generation.
// This does NOT, by itself, make other Game or Renderer accesses thread-safe.
class Simulation_Command_Inbox final {
public:
    static constexpr std::size_t k_capacity = 4096;
    static constexpr std::size_t k_control_capacity = 64; // reserved even when gameplay queue is full
    static constexpr std::size_t k_max_line_bytes = 1024;
    static constexpr std::size_t k_tick_budget = 64;

    struct Ticket { std::uint64_t generation = 0; };
    enum class Post_Result : unsigned char { Accepted, Stale_World, Queue_Full, Too_Long };
    struct Command {
        std::uint64_t sequence = 0;
        std::uint64_t generation = 0;
        std::string line;
    };

    [[nodiscard]] Ticket ticket() const {
        std::lock_guard lock(m_mutex);
        return {m_generation};
    }

    [[nodiscard]] Post_Result post(Ticket ticket, std::string_view line, bool control = false) {
        // Check size before allocating. The exact input is either queued or
        // rejected; never silently truncate or discard gameplay commands.
        if (line.size() > k_max_line_bytes) return Post_Result::Too_Long;
        std::lock_guard lock(m_mutex);
        if (ticket.generation != m_generation) return Post_Result::Stale_World;
        if (control ? m_controls.size() >= k_control_capacity : m_pending.size() >= k_capacity)
            return Post_Result::Queue_Full;
        // Construct before incrementing sequence: failed allocation does not
        // leave a gap in the sequence and cannot partly enqueue a command.
        (control ? m_controls : m_pending).push_back(Command{m_next_sequence, m_generation, std::string(line)});
        ++m_next_sequence;
        return Post_Result::Accepted;
    }

    // The simulation thread calls take() once per tick, outside the mailbox
    // lock while it executes commands. Commands posted during execution will
    // execute in a later tick, never recursively in the current batch.
    [[nodiscard]] std::vector<Command> take(std::size_t limit = k_tick_budget) {
        std::lock_guard lock(m_mutex);
        return take_from(m_pending,limit);
    }

    // Scheduler controls bypass tick debt, not ownership. The frame owner
    // drains these before advancing the clock, even when the world is paused.
    [[nodiscard]] std::vector<Command> take_controls(std::size_t limit = k_tick_budget) {
        std::lock_guard lock(m_mutex);
        return take_from(m_controls,limit);
    }

    // Reset on world close, load and dimension switch; an in-flight batch from
    // the previous generation is discarded by the consumer's is_current().
    void reset_world() {
        std::lock_guard lock(m_mutex);
        ++m_generation;
        m_pending.clear();
        m_controls.clear();
    }

    [[nodiscard]] bool is_current(std::uint64_t generation) const {
        std::lock_guard lock(m_mutex);
        return generation == m_generation;
    }

    [[nodiscard]] std::size_t pending() const {
        std::lock_guard lock(m_mutex);
        return m_pending.size() + m_controls.size();
    }

private:
    static std::vector<Command> take_from(std::deque<Command>& pending,std::size_t limit) {
        const auto n=std::min(limit,pending.size());
        std::vector<Command> result;
        result.reserve(n); // allocate before removing anything
        for(std::size_t i=0;i<n;++i){result.push_back(std::move(pending.front()));pending.pop_front();}
        return result;
    }
    mutable std::mutex m_mutex;
    std::uint64_t m_generation = 1;
    std::uint64_t m_next_sequence = 1;
    std::deque<Command> m_pending, m_controls;
};

#endif // OPTICRAFT_SIMULATION_COMMAND_INBOX_H
