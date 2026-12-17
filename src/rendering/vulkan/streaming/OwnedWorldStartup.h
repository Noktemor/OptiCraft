#pragma once
namespace OptiCraft::Vulkan {
// The old independent world producer is no longer a gameplay mode.
// Kept for policy/regression tests and callers of the retired flag.
constexpr bool ownedWorldRequested(const char*,const char*) noexcept { return false; }
}
