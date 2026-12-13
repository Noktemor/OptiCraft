#pragma once

#include <utility>

// Both slots belong to the frontend. Render preparation writes the next hit
// map; input must use the last frame accepted by the presentation backend.
// Vulkan fences/resize can skip a draft, or the driver can still own it.
template<class Snapshot>
class Presented_Frame_Input final {
public:
    const Snapshot& shown() const noexcept { return shown_; }
    Snapshot& draft() noexcept { return draft_; }
    void begin() { draft_ = {}; }
    void finish(bool presented) {
        if (presented) shown_ = std::move(draft_);
        draft_ = {};
    }
    void invalidate() { shown_ = {}; draft_ = {}; }

private:
    Snapshot shown_{};
    Snapshot draft_{};
};
