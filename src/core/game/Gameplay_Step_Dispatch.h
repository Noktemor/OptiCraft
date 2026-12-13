#pragma once

// The world owner drains commands before physics, including on paused steps.
// A panel opening during this step consumes the gameplay input even if another
// command closes it again. Only the next frontend sample may re-enable play.
template<class Blocked, class Gameplay, class Cancel, class Ui>
bool dispatch_gameplay_step(bool active, bool player_actions, Blocked&& blocked,
                            Gameplay&& gameplay, Cancel&& cancel, Ui&& ui) {
    const bool admitted = active && player_actions && !blocked();
    bool opened = false;
    if (admitted) opened = gameplay();
    else cancel();
    ui();
    return admitted && !opened && !blocked();
}
