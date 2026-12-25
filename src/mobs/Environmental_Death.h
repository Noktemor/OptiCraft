#pragma once
#include <array>
#include <memory>
#include <new>
#include <utility>
#include <vector>

namespace Environmental_Death {
// A transient model failure is not the same as a confirmed blocked spawn.
struct Retry_Split {};
// Stage all children of one parent before publishing any of them. The parent
// remains the owner of the pending split until the caller marks it complete.
// A null child denotes a deliberately skipped spawn under the existing rules.
template<class Mob, class Factory>
bool publish_split(std::vector<std::unique_ptr<Mob>>& mobs, unsigned count, Factory&& factory) {
    std::array<std::unique_ptr<Mob>, 4> staged;
    if (count > staged.size()) return false;
    try {
        unsigned ready=0;
        for(unsigned i=0;i<count;++i) {
            auto child=factory(i);
            if(child) staged[ready++]=std::move(child);
        }
        if(ready>mobs.max_size()-mobs.size()) return false;
        mobs.reserve(mobs.size()+ready);
        for(unsigned i=0;i<ready;++i) mobs.push_back(std::move(staged[i]));
        return true;
    } catch(const std::bad_alloc&) { return false; } catch(const Retry_Split&) { return false; }
}

// Missing world data neither advances nor resets the dry-death timer.
enum class Water_Space { Wet, Dry, Unknown };
inline bool dry_tick(float& elapsed, float dt, Water_Space space) noexcept {
    if(space==Water_Space::Wet) elapsed=0.f;
    if(space!=Water_Space::Dry) return false;
    elapsed+=dt;
    return elapsed>=3.f;
}
}
