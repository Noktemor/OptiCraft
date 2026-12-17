#include "rendering/Solar_Afterimage.h"
#include <cassert>
#include <cmath>

int main() {
    using namespace Solar_Afterimage;
    State state;
    assert(state.visual().flash == 0.f && state.visual().strength == 0.f);
    state.blast({.7f, .4f});
    assert(state.visual().flash == 1.f && state.visual().strength == 1.f);
    state.advance(flash_hold);
    assert(std::abs(state.visual().flash - 1.f) < .00001f);
    state.advance(flash_fade * .5f);
    assert(std::abs(state.visual().flash - .5f) < .00001f);
    state.advance(flash_fade * .5f);
    assert(state.visual().flash < .00001f);
    assert(state.visual().strength > .999f);
    state.advance(5.f);
    assert(std::abs(state.visual().strength - .5f) < .00001f);
    const auto center = state.visual().center;
    state.look(.05f, 0.f, {.1f,.1f}); // Turning away keeps the retinal position.
    assert(state.visual().center == center);
    state.advance(5.01f);
    assert(state.visual().strength == 0.f);

    state = {};
    state.look(.05f, 1.f, {.5f,.5f});
    assert(state.visual().strength == 0.f); // One tick is too short.
    for (int i=0; i<30; ++i) {
        state.advance(.05f);
        state.look(.05f, 1.f, {.52f,.48f});
    }
    assert(state.visual().strength > .99f && state.visual().flash == 0.f);
    assert(state.visual().radius < .1f);
    state.look(.05f, 0.f, {.8f,.8f}); // Occlusion/night/rain supplies zero exposure.
    assert(state.visual().center == glm::vec2(.52f,.48f));
    state.advance(9.9f);
    assert(state.visual().strength > 0.f);
    state.advance(.11f);
    assert(state.visual().strength == 0.f);

    state.blast({-1.f,2.f});
    assert(state.visual().center == glm::vec2(.15f,.85f));
    state.advance(.1f);
    state.blast({.3f,.3f}); // Another explosion restarts the full flash.
    assert(state.visual().flash == 1.f);
    state.look(.1f, 1.f, {.5f,.5f});
    assert(state.visual().center == glm::vec2(.3f,.3f));
    state = {}; // World reset.
    assert(state.visual().strength == 0.f && state.visual().flash == 0.f);
}
