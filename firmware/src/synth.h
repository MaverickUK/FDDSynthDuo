// The FDD Synth's mixer: sound events in, samples out. Pure C++,
// host-tested, and checked sample for sample against the Python player
// (host/fddproto/player.py, which is the spec: docs/activity.md).
//
// The rules:
//   MOTOR_ON    spinup plays once; the spin loop starts where it ends
//   MOTOR_OFF   the spin loop stops; spindown plays once
//   STEP        step_in or step_out plays once, by the step's direction
//               (step if the pack has no sound for that direction)
//   SEEK_START  seek_in or seek_out loops, by the seek's direction (or seek).
//               The direction's own is a whole stroke of travel (TRAVEL_STEPS
//               step-periods: in, from cylinder 2 to 79; out, from 77 to 0),
//               so it plays from where the head is: in, from length *
//               (cylinder - 2) / TRAVEL_STEPS; out, from length * (77 -
//               cylinder) / TRAVEL_STEPS (SEEK_START's cylinder, after the
//               seek's second step, clamped to the stroke). The shared seek
//               plays from its start
//   SEEK_END    with stop_in or stop_out (the seek's direction): the loop
//               stops and the stop plays, the head landing. Without: the
//               loop stops one step-sample later (the last click's tail)
//   BUMP        bump plays once, cutting the last bump short if it's still
//               playing (a grind is a buzz of knocks, not a pile of them).
//               With a grind sound, a bump within GRIND_GAP_MS of the last
//               is a grind instead: the head held at the stop, buzzing.
//               The first knock is cut, grind loops from its start, and it
//               stops two knock-intervals (each at least 1 ms) after the
//               last knock: each knock finds it still going, so it runs on
//               unbroken.
//   INSERT, EJECT  insert, eject play once
// The direction sounds are optional: a pack without them plays as before.
// Loops play from their own start, so each begins at its first sample. The
// mix is the plain sum of everything playing, saturated to 16 bits. The
// volume then scales it, like an amp's volume knob: at 100% (the default)
// the output is the mix itself, which the player is the spec for.
//
// An event applies at the mixer's current position: the caller renders up to
// where the event belongs, then hands it over. On the board, events arrive
// as they happen and the output buffer adds a fixed delay.
#pragma once

#include <cstddef>
#include <cstdint>

#include "activity.h"

namespace synth {

struct Sample {
    const int16_t* data = nullptr;
    uint32_t length = 0;  // samples (mono)
};

struct Pack {
    // How many sounds a pack can have, and their files' names (without
    // .wav), in the order of the slots below and of loadedMask()'s bits.
    static constexpr int SOUNDS = 15;
    static constexpr const char* NAMES[SOUNDS] = {"spinup",  "spin",     "spindown", "step",    "seek",
                                                  "bump",    "insert",   "eject",    "step_in", "step_out",
                                                  "seek_in", "seek_out", "stop_in",  "stop_out", "grind"};

    uint32_t rate = 0;  // every sample shares it
    Sample spinup, spin, spindown, step, seek, bump, insert, eject;
    // The head's sounds for each direction (docs/activity.md): optional.
    // In is towards the higher cylinders (the hub), out towards cylinder 0.
    Sample step_in, step_out, seek_in, seek_out, stop_in, stop_out;
    // The head knocking the stop again and again (a blind recalibrate):
    // optional; without it, each knock plays bump.
    Sample grind;

    Sample* slot(int i) {
        Sample* all[SOUNDS] = {&spinup, &spin,    &spindown, &step,     &seek,    &bump,    &insert,
                               &eject,  &step_in, &step_out, &seek_in, &seek_out, &stop_in, &stop_out, &grind};
        return i >= 0 && i < SOUNDS ? all[i] : nullptr;
    }
    const Sample* slot(int i) const { return const_cast<Pack*>(this)->slot(i); }

    // The sound for a step, seek or stop in a direction: the direction's own
    // if the pack has it, else the shared one (none for a stop).
    const Sample& stepFor(bool inwards) const { return pick(inwards ? step_in : step_out, step); }
    const Sample& seekFor(bool inwards) const { return pick(inwards ? seek_in : seek_out, seek); }
    const Sample& stopFor(bool inwards) const { return inwards ? stop_in : stop_out; }

    // The sounds the rules can't do without (the rest are optional).
    bool complete() const {
        return spinup.length && spin.length && spindown.length && step.length && seek.length && bump.length;
    }
    // Bit n: sound n of NAMES is loaded.
    uint16_t loadedMask() const {
        uint16_t mask = 0;
        for (int i = 0; i < SOUNDS; ++i)
            if (slot(i)->length) mask |= uint16_t(1u << i);
        return mask;
    }
    uint32_t bytes() const {
        uint32_t n = 0;
        for (int i = 0; i < SOUNDS; ++i) n += slot(i)->length;
        return 2 * n;
    }

private:
    static const Sample& pick(const Sample& own, const Sample& shared) { return own.length ? own : shared; }
};

class Mixer {
public:
    // Sounds playing at once. A grind of bumps 3 ms apart can need more; the
    // oldest is then cut short (voicesStolen()).
    static constexpr size_t ONE_SHOTS = 32;
    static constexpr size_t SEEK_LOOPS = 4;  // a new seek can start while the last one's tail plays
    // Knocks closer than this are a grind (with a pack that has one).
    static constexpr uint32_t GRIND_GAP_MS = 20;
    // The step-periods a direction's seek sound spans: a stroke from the
    // seek's second step (cylinder 2, or 77 out) to its last (79, or 0).
    static constexpr uint32_t TRAVEL_STEPS = 77;

    explicit Mixer(const Pack& pack) : pack_(pack) {}

    void event(const activity::Event& e);
    void render(int16_t* out, size_t frames);

    // For a new pack in the same Pack (the samples have moved): stops every
    // sound, which pointed into the old one. A running motor keeps running,
    // its spin loop restarting at once with no spin-up.
    void reset();

    // 0-100. Loudness follows the square of the setting, roughly as the ear
    // hears it. A change glides over VOLUME_RAMP samples, so it never clicks.
    void setVolume(int percent);
    static constexpr uint32_t UNITY = 32768;      // the gain at 100%, Q15
    static constexpr uint32_t VOLUME_RAMP = 256;  // 12 ms at 22.05 kHz
    uint32_t gain() const { return gain_; }

    // Samples rendered since the start.
    uint32_t position() const { return pos_; }
    uint32_t voicesStolen() const { return stolen_; }

private:
    struct OneShot {
        const Sample* sample = nullptr;  // nullptr: free
        uint32_t start = 0;
    };
    struct Loop {
        bool on = false;
        uint32_t start = 0;
        uint32_t stop = UINT32_MAX;  // the first sample not played
        const Sample* sample = nullptr;  // a seek's: by its direction
        bool inwards = false;            // a seek's direction, for its stop
        uint32_t offset = 0;             // where in the sample it starts
    };

    OneShot* play(const Sample& s);  // the voice it took, or nullptr

    const Pack& pack_;
    uint32_t pos_ = 0;
    OneShot shots_[ONE_SHOTS];
    Loop spin_;
    bool motor_ = false;
    Loop seeks_[SEEK_LOOPS];
    int seeking_ = -1;  // the seek loop a SEEK_END will stop
    OneShot* last_bump_ = nullptr;  // the last bump's voice (if it's still that bump)
    uint32_t last_bump_start_ = 0;
    bool knocked_ = false;      // a bump has come (last_bump_start_ is its position)
    Loop grind_;
    uint32_t stolen_ = 0;
    uint32_t gain_ = UNITY, target_gain_ = UNITY;
};

}  // namespace synth
