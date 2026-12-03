#pragma once
#include <cstdint>
namespace Mob_Combat {
// Tick-owned windup. Identity is an opaque token, never dereferenced.
struct Windup {
    unsigned remaining=0;
    std::uintptr_t target=0;
    enum class Step { Waiting, Started, Hit };
    void cancel() {remaining=0;target=0;}
    Step advance(std::uintptr_t current, bool valid, unsigned cooldown, unsigned duration) {
        if(!valid || !current) {cancel();return Step::Waiting;}
        if(remaining) {
            if(target!=current) {cancel();return Step::Waiting;}
            if(--remaining==0) {cancel();return Step::Hit;}
            return Step::Waiting;
        }
        if(cooldown) return Step::Waiting;
        target=current;remaining=duration?duration:1;
        return Step::Started;
    }
};
}
