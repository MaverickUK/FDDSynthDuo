#include "synth.h"

namespace synth {

Mixer::OneShot* Mixer::play(const Sample& s) {
    if (!s.length) return nullptr;
    OneShot* slot = nullptr;
    for (OneShot& o : shots_)
        if (!o.sample) {
            slot = &o;
            break;
        }
    if (!slot) {
        // All busy: cut the one that started first.
        slot = &shots_[0];
        for (OneShot& o : shots_)
            if (o.start < slot->start) slot = &o;
        ++stolen_;
    }
    *slot = OneShot{&s, pos_};
    return slot;
}

void Mixer::event(const activity::Event& e) {
    using activity::Sound;
    switch (e.sound) {
        case Sound::MotorOn:
            if (motor_) return;
            motor_ = true;
            play(pack_.spinup);
            spin_ = Loop{true, pos_ + pack_.spinup.length, UINT32_MAX};
            return;
        case Sound::MotorOff:
            if (!motor_) return;
            motor_ = false;
            spin_.stop = pos_;
            play(pack_.spindown);
            return;
        case Sound::Step:
            play(pack_.stepFor(e.inwards));
            return;
        case Sound::SeekStart: {
            if (seeking_ >= 0) return;
            // A direction's own travel starts where the head is along the stroke.
            const Sample& travel = pack_.seekFor(e.inwards);
            uint32_t offset = 0;
            if (&travel != &pack_.seek) {
                int k = e.inwards ? int(e.cylinder) - 2 : int(TRAVEL_STEPS) - int(e.cylinder);
                k = k < 0 ? 0 : k > int(TRAVEL_STEPS) ? int(TRAVEL_STEPS) : k;
                offset = uint32_t(uint64_t(travel.length) * uint32_t(k) / TRAVEL_STEPS);
            }
            for (size_t i = 0; i < SEEK_LOOPS; ++i) {
                if (!seeks_[i].on) {
                    seeks_[i] = Loop{true, pos_, UINT32_MAX, &travel, e.inwards, offset};
                    seeking_ = int(i);
                    return;
                }
            }
            return;  // all four still sounding their tails: this seek stays silent
        }
        case Sound::SeekEnd: {
            if (seeking_ < 0) return;
            Loop& l = seeks_[seeking_];
            seeking_ = -1;
            const Sample& stop = pack_.stopFor(l.inwards);
            if (stop.length) {
                // The head lands: the travel stops and the landing plays.
                l.stop = pos_;
                play(stop);
            } else {
                l.stop = pos_ + pack_.stepFor(l.inwards).length;  // the last click's tail
            }
            return;
        }
        case Sound::Bump: {
            uint32_t since = pos_ - last_bump_start_;
            bool close = knocked_ && uint64_t(since) * 1000 <= uint64_t(GRIND_GAP_MS) * pack_.rate;
            // A knock damps the one before: the last bump, if it's still
            // ringing, stops here. Stacked, a grind's knocks (3 ms apart, each
            // 100 ms long) summed to a roar at full scale.
            if (last_bump_ && last_bump_->sample == &pack_.bump && last_bump_->start == last_bump_start_)
                last_bump_->sample = nullptr;
            knocked_ = true;
            last_bump_start_ = pos_;
            if (close && pack_.grind.length) {
                // The head held at the stop, buzzing: until two knock-intervals
                // after the last knock, so the next knock finds it still going
                // and the loop runs on unbroken.
                uint32_t min = pack_.rate / 1000;
                uint32_t stop = pos_ + 2 * (since > min ? since : min);
                if (grind_.on) grind_.stop = stop;
                else grind_ = Loop{true, pos_, stop, &pack_.grind, false};
                last_bump_ = nullptr;
                return;
            }
            last_bump_ = play(pack_.bump);
            return;
        }
        case Sound::Insert:
            play(pack_.insert);
            return;
        case Sound::Eject:
            play(pack_.eject);
            return;
    }
}

// Adds a loop's samples for [from, from + n) to `mix`.
// The loop starts `offset` samples into the sample.
static void addLoop(int32_t* mix, size_t n, uint32_t from, uint32_t start, uint32_t stop, const Sample& s,
                    uint32_t offset = 0) {
    if (!s.length) return;
    for (size_t k = 0; k < n; ++k) {
        uint32_t i = from + uint32_t(k);
        if (i >= start && i < stop) mix[k] += s.data[(i - start + offset) % s.length];
    }
}

void Mixer::reset() {
    for (OneShot& o : shots_) o = OneShot{};
    last_bump_ = nullptr;
    knocked_ = false;
    grind_ = Loop{};
    for (Loop& l : seeks_) l = Loop{};
    seeking_ = -1;
    spin_ = motor_ ? Loop{true, pos_, UINT32_MAX} : Loop{};
}

void Mixer::setVolume(int percent) {
    percent = percent < 0 ? 0 : percent > 100 ? 100 : percent;
    target_gain_ = UNITY * uint32_t(percent * percent) / 10000;
}

void Mixer::render(int16_t* out, size_t frames) {
    constexpr size_t BLOCK = 64;
    int32_t mix[BLOCK];
    while (frames) {
        size_t n = frames < BLOCK ? frames : BLOCK;
        for (size_t k = 0; k < n; ++k) mix[k] = 0;

        for (OneShot& o : shots_) {
            if (!o.sample) continue;
            for (size_t k = 0; k < n; ++k) {
                uint32_t at = pos_ + uint32_t(k) - o.start;
                if (at >= o.sample->length) break;
                mix[k] += o.sample->data[at];
            }
            if (pos_ + n - o.start >= o.sample->length) o.sample = nullptr;  // finished
        }
        if (spin_.on) {
            addLoop(mix, n, pos_, spin_.start, spin_.stop, pack_.spin);
            if (pos_ + n >= spin_.stop) spin_.on = false;
        }
        if (grind_.on) {
            addLoop(mix, n, pos_, grind_.start, grind_.stop, pack_.grind);
            if (pos_ + n >= grind_.stop) grind_.on = false;
        }
        for (Loop& l : seeks_) {
            if (!l.on) continue;
            addLoop(mix, n, pos_, l.start, l.stop, *l.sample, l.offset);
            if (pos_ + n >= l.stop) l.on = false;
        }

        for (size_t k = 0; k < n; ++k) {
            int32_t v = mix[k];
            v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
            if (gain_ != target_gain_) {
                constexpr uint32_t step = UNITY / VOLUME_RAMP;
                if (gain_ < target_gain_) gain_ = target_gain_ - gain_ < step ? target_gain_ : gain_ + step;
                else gain_ = gain_ - target_gain_ < step ? target_gain_ : gain_ - step;
            }
            // At unity this is v exactly. (Shifting a negative right rounds
            // down, on every compiler the firmware and tests use.)
            out[k] = int16_t((v * int32_t(gain_)) >> 15);
        }
        out += n;
        frames -= n;
        pos_ += uint32_t(n);
    }
}

}  // namespace synth
