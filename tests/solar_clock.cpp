#include "world/navigation/Solar_Clock.h"

#include <cassert>
#include <limits>

int main() {
    using Solar_Clock::frame;
    for (int i=0; i<8; ++i) {
        const double phase=i/8.0;
        assert(frame(true,phase)==i);
        assert(frame(true,phase+3)==i);
        assert(frame(true,phase-2)==i);
        assert(frame(false,phase)==8);
    }
    assert(frame(true,0.99999)==0);
    assert(frame(true,0.06249)==0);
    assert(frame(true,0.06250)==1);
    assert(frame(true,std::numeric_limits<double>::infinity())==8);
    assert(frame(true,std::numeric_limits<double>::quiet_NaN())==8);
}
