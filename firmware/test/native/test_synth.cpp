// Tests for the FDD Synth mixer (src/synth.*) beyond what the comparison
// with the Python player covers (host/tests/test_synth.py): the WAV parser
// on the stand-in pack, voice stealing, incomplete packs, and the volume.
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <vector>

#include "check.h"
#include "synth.h"
#include "wav.h"

namespace {  // this file's own helpers and tests

static std::vector<uint8_t> readFile(const char* path) {
    std::vector<uint8_t> out;
    FILE* f = std::fopen(path, "rb");
    if (!f) return out;
    uint8_t buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.insert(out.end(), buf, buf + n);
    std::fclose(f);
    return out;
}

TEST(test_wav_stand_in_pack) {
    // Run from the repo root (run_native_tests.sh does).
    const char* names[] = {"spinup", "spin", "spindown", "step", "seek", "bump", "insert", "eject"};
    for (const char* name : names) {
        char path[128];
        std::snprintf(path, sizeof path, "samples/Placeholder/%s.wav", name);
        std::vector<uint8_t> f = readFile(path);
        WavInfo info;
        CHECK(!f.empty());
        CHECK(parseWavHeader(f.data(), f.size(), uint32_t(f.size()), info) == WavError::Ok);
        CHECK(wavIsPlayable(info));
        CHECK_EQ(info.sampleRate, 22050u);
    }
    // Not a WAV at all.
    const uint8_t junk[64] = {'R', 'I', 'F', 'X'};
    WavInfo info;
    CHECK(parseWavHeader(junk, sizeof junk, sizeof junk, info) == WavError::NotRiff);
}

// A pack of constant tones, easy to reason about.
struct ToyPack {
    std::vector<int16_t> one = std::vector<int16_t>(100, 100);
    std::vector<int16_t> loop = std::vector<int16_t>(10, 10);
    synth::Pack pack;
    ToyPack() {
        synth::Sample s{one.data(), uint32_t(one.size())}, l{loop.data(), uint32_t(loop.size())};
        pack.rate = 22050;
        pack.spinup = pack.spindown = pack.step = pack.bump = pack.insert = pack.eject = s;
        pack.spin = pack.seek = l;
    }
};

static activity::Event ev(activity::Sound s) { return activity::Event{0, s, false, 0, 0}; }

TEST(test_synth_silent_without_events) {
    ToyPack t;
    synth::Mixer m(t.pack);
    std::vector<int16_t> out(500, 1);
    m.render(out.data(), out.size());
    bool silent = true;
    for (int16_t v : out) silent = silent && v == 0;
    CHECK(silent);
    CHECK_EQ(m.position(), 500u);
}

TEST(test_synth_one_shot_and_loop) {
    ToyPack t;
    synth::Mixer m(t.pack);
    m.event(ev(activity::Sound::MotorOn));
    std::vector<int16_t> out(300);
    m.render(out.data(), out.size());
    CHECK_EQ(out[0], 100);    // spin-up
    CHECK_EQ(out[99], 100);
    CHECK_EQ(out[100], 10);   // the loop takes over
    CHECK_EQ(out[299], 10);
    m.event(ev(activity::Sound::MotorOff));
    m.render(out.data(), 200);
    CHECK_EQ(out[0], 100);    // spin-down, loop stopped
    CHECK_EQ(out[100], 0);
}

TEST(test_synth_steals_the_oldest_voice) {
    ToyPack t;
    synth::Mixer m(t.pack);
    std::vector<int16_t> out(1);
    for (int i = 0; i < 40; ++i) {
        m.event(ev(activity::Sound::Step));  // steps stack (bumps damp each other)
        m.render(out.data(), 1);
    }
    CHECK_EQ(m.voicesStolen(), 8u);
    CHECK_EQ(out[0], 32 * 100);  // 32 voices at once, no more
}

TEST(test_synth_saturates) {
    std::vector<int16_t> loud(10, 30000);
    synth::Pack p;
    p.rate = 22050;
    p.step = synth::Sample{loud.data(), 10};
    synth::Mixer m(p);
    m.event(ev(activity::Sound::Step));
    m.event(ev(activity::Sound::Step));
    std::vector<int16_t> out(10);
    m.render(out.data(), out.size());
    CHECK_EQ(out[0], 32767);
}

TEST(test_synth_a_bump_damps_the_last) {
    // Bumps 10 samples apart, each 100 long: one rings at a time, never a pile.
    ToyPack t;
    synth::Mixer m(t.pack);
    std::vector<int16_t> out(10);
    for (int i = 0; i < 5; ++i) {
        m.event(ev(activity::Sound::Bump));
        m.render(out.data(), out.size());
        CHECK_EQ(out[0], 100);
        CHECK_EQ(out[9], 100);
    }
    CHECK_EQ(m.voicesStolen(), 0u);
    // The last rings out whole: 100 samples from its start.
    std::vector<int16_t> tail(100);
    m.render(tail.data(), tail.size());
    CHECK_EQ(tail[89], 100);
    CHECK_EQ(tail[90], 0);
    // A step doesn't damp a bump, nor a bump a step.
    m.event(ev(activity::Sound::Step));
    m.event(ev(activity::Sound::Bump));
    m.render(out.data(), 1);
    CHECK_EQ(out[0], 200);
}

TEST(test_synth_pack_complete) {
    ToyPack t;
    CHECK(t.pack.complete());
    t.pack.insert = t.pack.eject = synth::Sample{};
    CHECK(t.pack.complete());  // optional
    t.pack.seek = synth::Sample{};
    CHECK(!t.pack.complete());
}

// A held tone, for the volume tests.
struct Tone {
    std::vector<int16_t> data = std::vector<int16_t>(4000, -1000);
    synth::Pack pack;
    Tone() {
        pack.rate = 22050;
        pack.spinup = synth::Sample{data.data(), uint32_t(data.size())};
    }
};

TEST(test_synth_reset_for_a_new_pack) {
    // Mid spin-up, a step and a seek playing: a new pack comes in.
    ToyPack t;
    synth::Mixer m(t.pack);
    m.event(ev(activity::Sound::MotorOn));
    m.event(ev(activity::Sound::Step));
    m.event(ev(activity::Sound::SeekStart));
    std::vector<int16_t> out(20);
    m.render(out.data(), out.size());
    CHECK_EQ(out[0], 100 + 100 + 10);  // spinup + step + seek loop
    m.reset();
    m.render(out.data(), out.size());
    bool spin_only = true;
    for (int16_t v : out) spin_only = spin_only && v == 10;
    CHECK(spin_only);  // the spin loop at once, no spin-up; the rest stopped
    // Motor off: nothing after a reset.
    m.event(ev(activity::Sound::MotorOff));
    m.reset();
    m.render(out.data(), out.size());
    bool silent = true;
    for (int16_t v : out) silent = silent && v == 0;
    CHECK(silent);
    // And the motor still stops as normal after a reset with it running.
    m.event(ev(activity::Sound::MotorOn));
    m.reset();
    m.event(ev(activity::Sound::MotorOff));
    m.render(out.data(), out.size());
    CHECK_EQ(out[0], 100);  // spindown only
}

TEST(test_synth_volume_unity_is_the_mix) {
    Tone t;
    synth::Mixer m(t.pack);
    CHECK_EQ(m.gain(), synth::Mixer::UNITY);
    m.setVolume(100);
    m.event(ev(activity::Sound::MotorOn));
    std::vector<int16_t> out(100);
    m.render(out.data(), out.size());
    bool same = true;
    for (int16_t v : out) same = same && v == -1000;
    CHECK(same);  // what the player makes, exactly
}

TEST(test_synth_volume_glides) {
    Tone t;
    synth::Mixer m(t.pack);
    m.event(ev(activity::Sound::MotorOn));
    m.setVolume(50);  // a quarter of the gain: 50% squared
    std::vector<int16_t> out(1000);
    m.render(out.data(), out.size());
    // Down from the full level a little at a time: no click.
    bool smooth = true;
    for (size_t i = 1; i < out.size(); ++i) smooth = smooth && std::abs(out[i] - out[i - 1]) <= 5;
    CHECK(smooth);
    CHECK(out[0] < -990);
    CHECK_EQ(out[synth::Mixer::VOLUME_RAMP], -250);  // there within the ramp
    CHECK_EQ(out[999], -250);
    m.setVolume(0);
    m.render(out.data(), out.size());
    CHECK_EQ(out[999], 0);
    CHECK_EQ(m.gain(), 0u);
}

// A pack with its own head sounds each way: each a constant, so the output
// says which is playing.
struct DirectionPack : ToyPack {
    std::vector<int16_t> step_in = std::vector<int16_t>(50, 1), step_out = std::vector<int16_t>(50, 2);
    std::vector<int16_t> seek_in = std::vector<int16_t>(10, 3), seek_out = std::vector<int16_t>(10, 4);
    std::vector<int16_t> stop_in = std::vector<int16_t>(30, 5), stop_out = std::vector<int16_t>(30, 6);
    DirectionPack() {
        auto s = [](std::vector<int16_t>& v) { return synth::Sample{v.data(), uint32_t(v.size())}; };
        pack.step_in = s(step_in), pack.step_out = s(step_out);
        pack.seek_in = s(seek_in), pack.seek_out = s(seek_out);
        pack.stop_in = s(stop_in), pack.stop_out = s(stop_out);
    }
};

static activity::Event dir(activity::Sound s, bool inwards) { return activity::Event{0, s, inwards, 0, 0}; }

TEST(test_synth_steps_by_direction) {
    DirectionPack t;
    synth::Mixer m(t.pack);
    std::vector<int16_t> out(60);
    m.event(dir(activity::Sound::Step, true));
    m.render(out.data(), out.size());
    CHECK_EQ(out[0], 1);
    CHECK_EQ(out[49], 1);
    CHECK_EQ(out[50], 0);
    m.event(dir(activity::Sound::Step, false));
    m.render(out.data(), out.size());
    CHECK_EQ(out[0], 2);
    // A pack with one direction only: the other plays the shared step.
    t.pack.step_out = synth::Sample{};
    m.event(dir(activity::Sound::Step, false));
    m.render(out.data(), out.size());
    CHECK_EQ(out[0], 100);
}

TEST(test_synth_seek_lands_with_its_stop) {
    DirectionPack t;
    synth::Mixer m(t.pack);
    std::vector<int16_t> out(40);
    m.event(dir(activity::Sound::SeekStart, false));
    m.render(out.data(), 20);
    CHECK_EQ(out[0], 4);   // seek_out's loop
    CHECK_EQ(out[19], 4);
    m.event(dir(activity::Sound::SeekEnd, true));  // SEEK_END's direction doesn't matter: the seek's does
    m.render(out.data(), out.size());
    CHECK_EQ(out[0], 6);   // stop_out, and the loop stopped at once
    CHECK_EQ(out[29], 6);
    CHECK_EQ(out[30], 0);
}

TEST(test_synth_seek_without_a_stop_rings_on) {
    // No stop sounds: the loop runs one step-sample past the end, as before.
    DirectionPack t;
    t.pack.stop_in = t.pack.stop_out = synth::Sample{};
    synth::Mixer m(t.pack);
    std::vector<int16_t> out(60);
    m.event(dir(activity::Sound::SeekStart, true));
    m.render(out.data(), 5);
    m.event(dir(activity::Sound::SeekEnd, true));
    m.render(out.data(), out.size());
    CHECK_EQ(out[0], 3);   // seek_in
    CHECK_EQ(out[49], 3);  // for step_in's 50 samples more
    CHECK_EQ(out[50], 0);
}

TEST(test_synth_pack_info) {
    ToyPack t;
    CHECK_EQ(t.pack.loadedMask(), 0xFF);
    t.pack.insert = synth::Sample{};
    CHECK_EQ(t.pack.loadedMask(), 0xBF);  // bit 6: insert, as ui::SOUND_NAMES
    CHECK_EQ(t.pack.bytes(), uint32_t(2 * (5 * 100 + 2 * 10)));
    DirectionPack d;
    CHECK_EQ(d.pack.loadedMask(), 0x3FFF);  // all but grind, as synth::Pack::NAMES
    CHECK_STR(synth::Pack::NAMES[12], "stop_in");
    CHECK(d.pack.slot(12) == &d.pack.stop_in);
    CHECK_STR(synth::Pack::NAMES[14], "grind");
    CHECK(d.pack.slot(14) == &d.pack.grind);
    CHECK(d.pack.slot(15) == nullptr);
}

// A direction's travel is a whole stroke, played from where the head is.
TEST(test_synth_travel_starts_where_the_head_is) {
    DirectionPack t;
    std::vector<int16_t> stroke(2 * synth::Mixer::TRAVEL_STEPS);  // two samples a step-period
    for (size_t i = 0; i < stroke.size(); ++i) stroke[i] = int16_t(1000 + i);
    t.pack.seek_in = t.pack.seek_out = synth::Sample{stroke.data(), uint32_t(stroke.size())};
    t.pack.stop_in = t.pack.stop_out = synth::Sample{};
    auto first = [&](bool inwards, uint8_t cylinder) {
        synth::Mixer m(t.pack);
        int16_t out[4];
        m.event(activity::Event{0, activity::Sound::SeekStart, inwards, cylinder, 0});
        m.render(out, 4);
        return int(out[0]);
    };
    CHECK_EQ(first(true, 2), 1000);         // from cylinder 0: the stroke's start
    CHECK_EQ(first(true, 40), 1000 + 76);   // 38 step-periods on
    CHECK_EQ(first(false, 77), 1000);       // out from 79: the start
    CHECK_EQ(first(false, 40), 1000 + 74);  // 37 on
    CHECK_EQ(first(false, 0), 1000);        // past the end: round again
    CHECK_EQ(first(true, 81), 1000);        // (the mailbox's 82) the same
    // The shared seek plays from its start, wherever the head is.
    t.pack.seek_in = synth::Sample{};
    CHECK_EQ(first(true, 40), 10);  // ToyPack's seek: a constant 10
}

// Knocks 3 ms apart (66 samples) with a grind sound: the first knock plays
// bump, the rest one unbroken grind loop, which stops two intervals after the
// last knock.
TEST(test_synth_knocks_grind) {
    ToyPack t;
    std::vector<int16_t> grind(200);
    for (size_t i = 0; i < grind.size(); ++i) grind[i] = int16_t(1000 + i);  // says where in the loop it is
    t.pack.grind = synth::Sample{grind.data(), uint32_t(grind.size())};
    synth::Mixer m(t.pack);
    std::vector<int16_t> out(66 * 4 + 200);
    m.event(ev(activity::Sound::Bump));
    m.render(out.data(), 66);
    CHECK_EQ(out[0], 100);  // the first knock: bump
    for (int k = 1; k <= 4; ++k) {
        m.event(ev(activity::Sound::Bump));
        m.render(out.data() + 66 * k, k < 4 ? 66 : 200);
    }
    CHECK_EQ(out[66], 1000);       // the grind, the bump cut
    CHECK_EQ(out[66 * 2], 1066);   // unbroken by the next knock
    CHECK_EQ(out[66 * 3], 1132);
    CHECK_EQ(out[66 * 4], 1000 + (66 * 3) % 200);
    CHECK_EQ(out[66 * 4 + 131], 1000 + (66 * 3 + 131) % 200);  // two intervals on: still going
    CHECK_EQ(out[66 * 4 + 132], 0);                              // then stopped
    // A knock long after: a bump again.
    m.render(out.data(), 400);
    m.render(out.data(), 400);
    m.event(ev(activity::Sound::Bump));
    m.render(out.data(), 10);
    CHECK_EQ(out[0], 100);
}

}  // namespace

void runSynthTests() {
    RUN(test_wav_stand_in_pack);
    RUN(test_synth_silent_without_events);
    RUN(test_synth_one_shot_and_loop);
    RUN(test_synth_steals_the_oldest_voice);
    RUN(test_synth_saturates);
    RUN(test_synth_a_bump_damps_the_last);
    RUN(test_synth_pack_complete);
    RUN(test_synth_reset_for_a_new_pack);
    RUN(test_synth_volume_unity_is_the_mix);
    RUN(test_synth_volume_glides);
    RUN(test_synth_steps_by_direction);
    RUN(test_synth_seek_lands_with_its_stop);
    RUN(test_synth_seek_without_a_stop_rings_on);
    RUN(test_synth_pack_info);
    RUN(test_synth_knocks_grind);
    RUN(test_synth_travel_starts_where_the_head_is);
}
