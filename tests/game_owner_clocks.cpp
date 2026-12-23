#include "core/app/Frame_Clock.h"
#include "world/storage/World_Autosave.h"

#include <cassert>
#include <chrono>
#include <cmath>
#include <iostream>

using namespace std::chrono_literals;
int main() {
    Frame_Clock frame;
    frame.rebase(5.);
    auto first = frame.begin(5.25, .125);
    assert(first.elapsed_for_simulation == .125 && first.delta == .1f);
    assert(frame.stats().raw_ms == 250.f && !frame.report_ready());
    auto paused = frame.begin(5.5, .5);
    assert(paused.elapsed_for_simulation == 0 && paused.delta == 0.f);
    frame.begin(6., 0.);
    assert(frame.report_ready());
    frame.finish_window();
    assert(frame.stats().fps == 3.f);
    assert(frame.stats().min_ms == 250.f && frame.stats().max_ms == 500.f);
    assert(std::abs(frame.stats().avg_ms - 1000.f / 3.f) < .01f);
    frame.begin(7., 0.);
    frame.finish_window(8);
    assert(frame.stats().fps == 8.f);
    frame.begin(8., 0.);
    frame.finish_window(10);
    assert(frame.stats().fps == 2.f);
    frame.rebase(100.);
    assert(frame.begin(100., 0.).elapsed_for_simulation == 0.);
    std::cout << "PASS: raw wall time, simulation debt, actual Vulkan presents and epoch rebase\n";

    World_Autosave autosave(120s);
    const auto t = World_Autosave::Clock::time_point{};
    assert(!autosave.preparation_due(t,1,true,false));
    assert(!autosave.ready(t, 1, true, false));
    assert(!autosave.preparation_due(t+117s,1,true,false));
    assert(autosave.preparation_due(t+118s,1,true,false));
    assert(!autosave.preparation_due(t+119s,1,true,true));
    assert(!autosave.preparation_due(t+119s,2,true,false));
    assert(!autosave.preparation_due(t+119s,1,false,false));
    assert(!autosave.ready(t+119s, 1, true, false));
    assert(!autosave.ready(t+120s, 1, true, true)); // ждём публикацию
    assert(autosave.ready(t+121s, 1, true, false));
    assert(!autosave.preparation_due(t+121s,1,true,false));
    assert(autosave.preparation_due(t+129s,1,true,false));
    assert(!autosave.ready(t+130s, 1, true, false)); // парковка/снимок отклонены
    assert(autosave.ready(t+131s, 1, true, false));
    autosave.capture_finished(t+132s, true, .25);
    assert(autosave.take_pause_seconds() == .25 && autosave.take_pause_seconds() == 0.);
    assert(!autosave.ready(t+251s, 1, true, false));
    assert(autosave.ready(t+252s, 1, true, false));
    autosave.publication_failed(t+255s);
    assert(!autosave.ready(t+264s, 1, true, false));
    assert(autosave.ready(t+265s, 1, true, false));
    assert(!autosave.ready(t+266s, 2, true, false));
    assert(!autosave.ready(t+500s, 2, false, false));
    assert(!autosave.ready(t+501s, 2, true, false));
    assert(autosave.ready(t+621s, 2, true, false));
    std::cout << "PASS: autosave cadence, pending publication, retry, world switch and WAL gate\n";
    World_Autosave bounded(5s);
    assert(!bounded.ready(t,1,true,false));
    auto now=t+5s;
    for(unsigned i=0;i<8;++i){
        assert(bounded.ready(now,1,true,false)&&bounded.opportunistic_checkpoint());
        bounded.note_checkpoint_busy();bounded.capture_finished(now,false,0.001);
        assert(bounded.capture_deferred());
        assert(!bounded.ready(now+199ms,1,true,false));
        now+=200ms;
    }
    assert(bounded.ready(now,1,true,false)&&!bounded.opportunistic_checkpoint()&&!bounded.capture_deferred());
    bounded.capture_finished(now,true,0.002);
    assert(bounded.opportunistic_checkpoint()&&!bounded.capture_deferred());
    assert(!bounded.ready(now+4999ms,1,true,false)&&bounded.ready(now+5s,1,true,false));
    std::cout<<"PASS: bounded busy retry 200ms, force after eight deferrals, normal cadence restored\n";

}
