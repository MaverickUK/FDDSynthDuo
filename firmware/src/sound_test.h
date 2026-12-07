// Console `v`: the synth's sounds with no host on the cable. A line of moves
// becomes drive events, on time, for core 0's tracker, as core 1's would
// be: so the tracker's seek and stop timing and the mixer are the board's
// own. Pure C++, host-tested. Only the sound moves: the drive's head, the
// panel's head trace and the image stay where they are.
//
// The line, words separated by spaces:
//   m1, m0        the motor on, off
//   w<ms>         wait
//   c<cyl>        put the simulated head at a cylinder (silent)
//   i<n>[/<us>]   n steps in (towards higher cylinders), <us> apart (3000)
//   o<n>[/<us>]   n steps out; a step out at cylinder 0 knocks the stop
// e.g. "m1 w800 c0 i79/3000 w500 o79/3000 w500 o4/3000 w1000 m0".
#pragma once

#include <cstddef>
#include <cstdint>

#include "activity.h"
#include "head.h"

namespace sound_test {

// SynthWifi's Preview (FDC,1,PREVIEW): the pack's sounds in a few seconds.
// The spin-up, then while it spins three clicks, a short seek in, a long one
// out and a knock at the stop, then the spin-down: the motor goes off at
// about 2.7 s, so with the longest spin-down (Recorded's 1.55 s) it's over
// by 4.3 s, inside 5.
constexpr const char* PREVIEW = "m1 w900 c30 i1 w200 i1 w200 o1 w300 i12/3000 w300 o40/3000 w300 o4/4000 w300 m0";

class Sequencer {
public:
    static constexpr size_t MAX_OPS = 48;
    static constexpr uint32_t DEFAULT_STEP_US = 3000;

    // Parses a line and starts it at now_us. Returns nullptr, or why not
    // (the line is then ignored).
    const char* start(const char* line, size_t len, uint32_t now_us);
    void stop() { op_ = count_; }

    // The next event due by now_us, if one is. Call until false, often:
    // every pass of core 0's loop.
    bool next(uint32_t now_us, activity::DriveEvent& out);

    bool running() const { return op_ < count_; }
    uint8_t cylinder() const { return head_.cylinder(); }

private:
    enum class Kind : uint8_t { MotorOn, MotorOff, Wait, Cylinder, StepsIn, StepsOut };
    struct Op {
        Kind kind;
        uint32_t n;        // ms for a wait; steps; a cylinder
        uint32_t period_us;
    };
    Op ops_[MAX_OPS];
    size_t count_ = 0, op_ = 0;
    uint32_t done_ = 0;     // steps of the current op made
    uint32_t due_us_ = 0;   // when the current op's next event is due
    head::Head head_;
};

}  // namespace sound_test
