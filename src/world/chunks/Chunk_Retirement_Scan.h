#pragma once

#include <array>
#include <cstddef>

// World-owner cursor over stable residency indices. Appending does not move
// older keys. An eviction swap-removes the last key into the current slot.
class Chunk_Retirement_Scan final {
public:
    struct Window {
        std::array<int,7> bounds{};
        const void* producer=nullptr; // equality only, never dereferenced
        bool operator==(const Window&) const = default;
    };
    enum class Visit { Keep, Removed, Deferred };
    struct Result {
        std::size_t visited=0, removed=0;
        bool more=false;
    };

    template<class Size,class Examine>
    Result run(const Window& window,std::size_t scan_budget,std::size_t retire_budget,
               Size size,Examine examine) {
        if (!m_active) {
            m_active=true;
            m_window=window;
        } else if (m_window!=window) {
            // Use the newest window immediately, but never restart a partial
            // pass on movement. Already visited keys get a second pass.
            m_window=window;
            m_repeat=true;
        }
        Result out;
        while (m_cursor<size() && out.visited<scan_budget && out.removed<retire_budget) {
            const auto answer=examine(m_cursor);
            ++out.visited;
            if (answer==Visit::Removed) ++out.removed; // examine the swapped-in key next
            else {
                ++m_cursor;
                if (answer==Visit::Deferred)m_repeat=true;
            }
        }
        if (m_cursor<size()) out.more=true;
        else {
            out.more=m_repeat;
            reset();
        }
        return out;
    }

    void reset() noexcept {m_cursor=0;m_active=false;m_repeat=false;m_window={};}
private:
    Window m_window{};
    std::size_t m_cursor=0;
    bool m_active=false,m_repeat=false;
};
