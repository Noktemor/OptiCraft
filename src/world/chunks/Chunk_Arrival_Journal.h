#pragma once
#include <cstddef>
#include <cassert>

// One owner, one in-flight registration. The table reserves authority; the
// pending position stays hidden until every stage succeeds. Journal bookkeeping
// does not allocate; secondary work retries from the first unfinished stage.
// A failed stage must be safe to repeat; completed stages are never repeated.
template<class Position, std::size_t Stages>
class Chunk_Arrival_Journal {
    Position position_{};
    std::size_t next_=Stages;
public:
    bool pending() const noexcept { return next_!=Stages; }
    bool contains(const Position& p) const noexcept { return pending() && position_==p; }
    bool visible(const Position& p) const noexcept { return !contains(p); }
    const Position& position() const noexcept { return position_; }
    std::size_t next() const noexcept {return next_;}
    void begin(Position p) noexcept {assert(!pending());position_=p;next_=0;}
    void clear() noexcept {next_=Stages;}
    template<class Apply> bool resume(Apply&& apply) noexcept {
        while(pending()) {
            try { apply(position_,next_); }
            catch(...) {return false;}
            ++next_;
        }
        return true;
    }
};
