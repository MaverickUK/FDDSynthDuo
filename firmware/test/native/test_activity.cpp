// Tests for slice 4: the drive observer and the sound-event tracker, first
// on their own, then fed by the virtual hosts through the drive model.
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "activity.h"
#include "sound_test.h"
#include "check.h"
#include "drive.h"
#include "virtual_hosts.h"

using activity::DriveEvent;
using activity::Input;
using activity::Sound;

namespace {  // this file's own helpers and tests

// ---- Helpers ----------------------------------------------------------------------

static DriveEvent stepAt(uint32_t t, head::Step outcome, uint8_t cylinder) {
    return DriveEvent{t, Input::Step, outcome, cylinder};
}

static std::vector<activity::Event> drain(activity::Tracker& tr) {
    std::vector<activity::Event> out;
    activity::Event e;
    while (tr.pop(e)) out.push_back(e);
    return out;
}

static std::vector<std::string> lines(const std::vector<activity::Event>& events) {
    std::vector<std::string> out;
    for (const auto& e : events) {
        char buf[64];
        size_t n = activity::format(e, buf, sizeof buf);
        out.emplace_back(buf, n ? n - 1 : 0);  // without the newline
    }
    return out;
}

// The moving steps the events account for. A seek's first step is also a
// click, and its SEEK_END count includes that step, so it counts once.
static unsigned movingSteps(const std::vector<activity::Event>& events) {
    unsigned n = 0;
    for (const auto& e : events) {
        if (e.sound == Sound::Step) ++n;
        if (e.sound == Sound::SeekEnd) n += e.steps - 1u;
    }
    return n;
}

// ---- Tracker on its own -----------------------------------------------------------

TEST(test_tracker_single_steps_click) {
    activity::Tracker tr;
    tr.onDriveEvent(stepAt(1000, head::Step::In, 1));
    tr.onDriveEvent(stepAt(31000, head::Step::In, 2));  // 30 ms later: separate
    tr.update(100000);
    auto ev = drain(tr);
    CHECK_EQ(ev.size(), 2u);
    CHECK(ev[0].sound == Sound::Step && ev[1].sound == Sound::Step);
    CHECK_EQ(tr.clicks(), 2u);
    CHECK(!tr.seeking());
}

TEST(test_tracker_close_steps_are_a_seek) {
    activity::Tracker tr;
    for (uint32_t i = 0; i < 10; ++i) tr.onDriveEvent(stepAt(1000 + i * 3000, head::Step::Out, uint8_t(9 - i)));
    CHECK(tr.seeking());
    CHECK_EQ(tr.endGapUs(), 9000u);  // three of its 3 ms steps
    tr.update(1000 + 9 * 3000 + 9000);  // exactly the gap: not over yet
    CHECK(tr.seeking());
    tr.update(1000 + 9 * 3000 + 9001);
    CHECK(!tr.seeking());
    auto ev = lines(drain(tr));
    CHECK_EQ(ev.size(), 3u);
    CHECK_STR(ev[0], "ACT 1000 STEP OUT 9");
    CHECK_STR(ev[1], "ACT 4000 SEEK_START OUT 8");
    CHECK_STR(ev[2], "ACT 28000 SEEK_END 0 10");  // timed at its last step
}

TEST(test_tracker_seek_end_follows_its_step_rate) {
    // A Greaseweazle's 10 ms steps: three would be 30 ms, so the 20 ms cap.
    activity::Tracker slow;
    for (uint32_t i = 0; i < 5; ++i) slow.onDriveEvent(stepAt(i * 10000, head::Step::In, uint8_t(i + 1)));
    CHECK_EQ(slow.endGapUs(), 20000u);
    // 1 ms steps: three would be 3 ms, so the 6 ms floor.
    activity::Tracker fast;
    for (uint32_t i = 0; i < 5; ++i) fast.onDriveEvent(stepAt(i * 1000, head::Step::In, uint8_t(i + 1)));
    CHECK_EQ(fast.endGapUs(), 6000u);
    // A USB floppy's 4.4 ms: 13.2 ms.
    activity::Tracker usb;
    for (uint32_t i = 0; i < 5; ++i) usb.onDriveEvent(stepAt(i * 4400, head::Step::In, uint8_t(i + 1)));
    CHECK_EQ(usb.endGapUs(), 13200u);
}

TEST(test_tracker_head_starting_again_clicks) {
    // A seek at 3 ms, a 15 ms pause (over its 9 ms end, under the 20 ms gap),
    // then on the same way: the head stopped, so it starts again with a click.
    activity::Tracker tr;
    for (uint32_t i = 0; i < 4; ++i) tr.onDriveEvent(stepAt(i * 3000, head::Step::In, uint8_t(i + 1)));
    tr.onDriveEvent(stepAt(9000 + 15000, head::Step::In, 5));
    tr.onDriveEvent(stepAt(9000 + 18000, head::Step::In, 6));
    tr.update(100000);
    auto ev = lines(drain(tr));
    CHECK_EQ(ev.size(), 6u);
    CHECK_STR(ev[0], "ACT 0 STEP IN 1");
    CHECK_STR(ev[1], "ACT 3000 SEEK_START IN 2");
    CHECK_STR(ev[2], "ACT 9000 SEEK_END 4 4");
    CHECK_STR(ev[3], "ACT 24000 STEP IN 5");
    CHECK_STR(ev[4], "ACT 27000 SEEK_START IN 6");
    CHECK_STR(ev[5], "ACT 27000 SEEK_END 6 2");
}

TEST(test_tracker_reversal_ends_a_seek) {
    activity::Tracker tr;
    tr.onDriveEvent(stepAt(0, head::Step::In, 1));
    tr.onDriveEvent(stepAt(3000, head::Step::In, 2));
    tr.onDriveEvent(stepAt(6000, head::Step::In, 3));
    tr.onDriveEvent(stepAt(9000, head::Step::Out, 2));  // close, but back the other way
    auto ev = lines(drain(tr));
    CHECK_EQ(ev.size(), 4u);
    CHECK_STR(ev[2], "ACT 6000 SEEK_END 3 3");
    CHECK_STR(ev[3], "ACT 9000 STEP OUT 2");
}

TEST(test_tracker_trip_back_from_the_mailbox_is_silent) {
    activity::Config c;
    c.quiet_cylinder = 82;
    activity::Tracker tr(c);
    uint32_t t = 1000;
    // Out to SynthMinder's mailbox: a seek like any other, heard.
    for (uint8_t cyl = 1; cyl <= 82; ++cyl, t += 3000) tr.onDriveEvent(stepAt(t, head::Step::In, cyl));
    tr.update(t + 30000);
    auto out = lines(drain(tr));
    CHECK_EQ(out.size(), 3u);
    CHECK_STR(out.back(), "ACT " + std::to_string(t - 3000) + " SEEK_END 82 82");
    // ...and back to the disk: silent, all of it.
    t += 200000;
    for (int cyl = 81; cyl >= 0; --cyl, t += 3000) tr.onDriveEvent(stepAt(t, head::Step::Out, uint8_t(cyl)));
    tr.update(t + 30000);
    CHECK(drain(tr).empty());
    CHECK_EQ(tr.quietSteps(), 82u);
    // The next step, from cylinder 0, is heard again.
    tr.onDriveEvent(stepAt(t + 100000, head::Step::In, 1));
    CHECK_EQ(drain(tr).size(), 1u);
    // Without a quiet cylinder, the trip back is heard as before.
    activity::Tracker plain;
    for (int cyl = 81; cyl >= 70; --cyl) plain.onDriveEvent(stepAt(uint32_t(5000 + (81 - cyl) * 3000), head::Step::Out, uint8_t(cyl)));
    CHECK(!drain(plain).empty());
}

TEST(test_tracker_bumps) {
    activity::Tracker tr;
    tr.onDriveEvent(stepAt(0, head::Step::Out, 1));
    tr.onDriveEvent(stepAt(3000, head::Step::Out, 0));
    tr.onDriveEvent(stepAt(6000, head::Step::AtOuterStop, 0));  // ends the seek
    tr.onDriveEvent(stepAt(9000, head::Step::AtOuterStop, 0));
    tr.onDriveEvent(stepAt(500000, head::Step::AtInnerStop, 83));
    auto ev = lines(drain(tr));
    CHECK_EQ(ev.size(), 6u);
    CHECK_STR(ev[2], "ACT 6000 SEEK_END 0 2");
    CHECK_STR(ev[3], "ACT 6000 BUMP OUTER");
    CHECK_STR(ev[4], "ACT 9000 BUMP OUTER");
    CHECK_STR(ev[5], "ACT 500000 BUMP INNER");
    CHECK_EQ(tr.bumps(), 3u);
    // A move after bumps clicks: bumps don't start a seek.
    tr.onDriveEvent(stepAt(503000, head::Step::Out, 82));
    CHECK(drain(tr)[0].sound == Sound::Step);
}

TEST(test_tracker_motor_and_disk) {
    activity::Tracker tr;
    tr.onDriveEvent(DriveEvent{10, Input::MotorOn, head::Step::In, 0});
    tr.onDriveEvent(DriveEvent{20, Input::MotorOn, head::Step::In, 0});  // no change: no event
    tr.onDriveEvent(DriveEvent{30, Input::Eject, head::Step::In, 0});
    tr.onDriveEvent(DriveEvent{40, Input::Insert, head::Step::In, 0});
    tr.onDriveEvent(DriveEvent{50, Input::MotorOff, head::Step::In, 0});
    auto ev = lines(drain(tr));
    CHECK_EQ(ev.size(), 4u);
    CHECK_STR(ev[0], "ACT 10 MOTOR_ON");
    CHECK_STR(ev[1], "ACT 30 EJECT");
    CHECK_STR(ev[2], "ACT 40 INSERT");
    CHECK_STR(ev[3], "ACT 50 MOTOR_OFF");
    CHECK(!tr.motorOn());
}

TEST(test_tracker_queue_keeps_the_newest) {
    activity::Tracker tr;
    for (uint32_t i = 0; i < 40; ++i) tr.onDriveEvent(stepAt(i * 100000, head::Step::In, uint8_t(i)));
    auto ev = drain(tr);
    CHECK_EQ(ev.size(), 32u);
    CHECK_EQ(tr.dropped(), 8u);
    CHECK_EQ(ev.back().cylinder, 39);
}

TEST(test_format_truncates) {
    char buf[8];
    size_t n = activity::format(activity::Event{123456, Sound::MotorOn, false, 0, 0}, buf, sizeof buf);
    CHECK_EQ(n, 7u);
    CHECK_EQ(buf[7], '\0');
}

// ---- The observer --------------------------------------------------------------------

TEST(test_observer_reports_changes_only) {
    drive::Drive d;
    d.insertDisk(true);
    activity::DriveObserver obs;
    DriveEvent out[3];
    CHECK_EQ(obs.observe(0, d, drive::StepEvent{}, out), 0u);  // power-on state: nothing
    d.onSample(10, fdd::INPUT_MASK & ~fdd::maskOf(cfg::PIN_MOTEB));
    CHECK_EQ(obs.observe(10, d, drive::StepEvent{}, out), 0u);  // not yet: the hold
    const uint32_t on = 10 + activity::DriveObserver::MOTOR_HOLD_US;
    CHECK_EQ(obs.observe(on, d, drive::StepEvent{}, out), 1u);
    CHECK(out[0].input == Input::MotorOn);
    CHECK_EQ(out[0].time_us, on);
    CHECK_EQ(obs.observe(on + 1, d, drive::StepEvent{}, out), 0u);
    d.ejectDisk();
    drive::StepEvent step{true, head::Step::In, 1};
    CHECK_EQ(obs.observe(on + 2, d, step, out), 2u);
    CHECK(out[0].input == Input::Eject);
    CHECK(out[1].input == Input::Step);
    CHECK_EQ(out[1].cylinder, 1);
}

TEST(test_observer_ignores_motor_glitches) {
    // The Feather's pulse at the start of a command: up to 34 us, then
    // released. Neither edge is heard.
    drive::Drive d;
    d.insertDisk(true);
    activity::DriveObserver obs;
    DriveEvent out[3];
    const uint32_t motor_on = fdd::INPUT_MASK & ~fdd::maskOf(cfg::PIN_MOTEB);
    obs.observe(0, d, drive::StepEvent{}, out);
    unsigned heard = 0;
    for (uint32_t t = 100; t < 100 + 34; t += 2) {
        d.onSample(t, motor_on);
        heard += obs.observe(t, d, drive::StepEvent{}, out);
    }
    for (uint32_t t = 134; t < 5000; t += 2) {
        d.onSample(t, fdd::INPUT_MASK);
        heard += obs.observe(t, d, drive::StepEvent{}, out);
    }
    CHECK_EQ(heard, 0u);
    // A motor that stays off for less than the hold isn't heard stopping either.
    d.onSample(5000, motor_on);
    obs.observe(5000, d, drive::StepEvent{}, out);
    CHECK_EQ(obs.observe(5000 + activity::DriveObserver::MOTOR_HOLD_US, d, drive::StepEvent{}, out), 1u);
    d.onSample(8000, fdd::INPUT_MASK);
    CHECK_EQ(obs.observe(8000, d, drive::StepEvent{}, out), 0u);
    d.onSample(8500, motor_on);
    CHECK_EQ(obs.observe(8500, d, drive::StepEvent{}, out), 0u);
    CHECK_EQ(obs.observe(20000, d, drive::StepEvent{}, out), 0u);
}

// ---- Fed by the virtual hosts ----------------------------------------------------------

// A drive, a host and the activity pipeline, wired as core 1 and core 0 are:
// the events are taken off the tracker's queue as they come.
template <typename Host>
struct Pipeline {
    explicit Pipeline(drive::Config c = {}) : d(c), host(d) {
        d.insertDisk(true);
        host.on_sample = [this](uint32_t now, const drive::StepEvent& e) {
            DriveEvent out[3];
            unsigned n = obs.observe(now, d, e, out);
            for (unsigned i = 0; i < n; ++i) tr.onDriveEvent(out[i]);
            for (const auto& ev : drain(tr)) events.push_back(ev);
        };
        host.sample_every_us = 500;  // core 1 samples all the time, not only on a change
    }
    std::vector<activity::Event> finish() {
        host.idle(10000);  // long enough for a last motor change to be heard
        tr.update(host.now + 1000000);
        for (const auto& ev : drain(tr)) events.push_back(ev);
        CHECK_EQ(tr.dropped(), 0u);
        return events;
    }

    drive::Drive d;
    Host host;
    activity::DriveObserver obs;
    activity::Tracker tr;
    std::vector<activity::Event> events;
};

static unsigned countOf(const std::vector<activity::Event>& ev, Sound s) {
    unsigned n = 0;
    for (const auto& e : ev) n += e.sound == s;
    return n;
}

TEST(test_greaseweazle_seek_is_one_seek) {
    // 10 ms steps: a seek across the disk is one hum.
    Pipeline<VirtualGreaseweazle> p;
    p.host.select(true);
    CHECK(p.host.seek(79));
    auto ev = p.finish();
    CHECK_EQ(ev.size(), 3u);
    auto l = lines(ev);
    CHECK(l[0].find("STEP IN 1") != std::string::npos);
    CHECK(l[1].find("SEEK_START IN 2") != std::string::npos);
    CHECK(l[2].find("SEEK_END 79 79") != std::string::npos);
    CHECK_EQ(movingSteps(ev), 79u);
}

TEST(test_feather_steps_click) {
    // 26 ms steps: slow enough for every step to be its own click.
    Pipeline<VirtualAdafruitFloppy> p;
    p.host.select(true);
    CHECK(p.host.gotoTrack(10));
    auto ev = p.finish();
    CHECK_EQ(countOf(ev, Sound::Step), 10u);
    CHECK_EQ(countOf(ev, Sound::SeekStart), 0u);
    CHECK_EQ(movingSteps(ev), 10u);
}

TEST(test_feather_command_start_is_silent) {
    // `gw seek` then `gw rpm`, each starting with the Feather's pin set-up
    // glitches: one motor run (rpm's), no blips, no stray steps.
    Pipeline<VirtualAdafruitFloppy> p;
    p.host.commandStart();
    p.host.select(true);
    CHECK(p.host.gotoTrack(2));
    p.host.select(false);
    p.host.commandStart();
    p.host.select(true);
    CHECK(p.host.motorOn());
    p.host.motorOff();
    p.host.select(false);
    auto ev = p.finish();
    CHECK_EQ(countOf(ev, Sound::MotorOn), 1u);
    CHECK_EQ(countOf(ev, Sound::MotorOff), 1u);
    CHECK_EQ(movingSteps(ev), 2u);
}

TEST(test_feather_recalibrate_from_mid_disk) {
    drive::Config c;
    c.start_cylinder = 50;
    Pipeline<VirtualAdafruitFloppy> p(c);
    p.host.select(true);
    CHECK(p.host.gotoTrack(10));
    auto ev = p.finish();
    CHECK_EQ(movingSteps(ev), 60u);  // 50 out, 10 in
    CHECK_EQ(countOf(ev, Sound::Bump), 0u);
}

TEST(test_noclick_step_bumps) {
    Pipeline<VirtualGreaseweazle> p;
    p.host.select(true);
    p.host.noclickStep();
    auto ev = p.finish();
    CHECK_EQ(ev.size(), 1u);
    CHECK_STR(lines(ev)[0].substr(lines(ev)[0].find("BUMP")), "BUMP OUTER");
}

TEST(test_motor_on_and_off) {
    Pipeline<VirtualGreaseweazle> p;
    p.host.select(true);
    p.host.motor(true);
    p.host.motor(false);
    auto ev = p.finish();
    CHECK_EQ(ev.size(), 2u);
    CHECK(ev[0].sound == Sound::MotorOn);
    CHECK(ev[1].sound == Sound::MotorOff);
    CHECK_EQ(ev[1].time_us - ev[0].time_us, VirtualGreaseweazle::MOTOR_DELAY_US);
}

TEST(test_blind_recalibrate_grinds) {
    // A host that steps out 80 times without looking at TRK00, from
    // cylinder 5, at 3 ms: a short seek, then the head hammering the stop.
    drive::Config c;
    c.start_cylinder = 5;
    drive::Drive d(c);
    activity::DriveObserver obs;
    activity::Tracker tr;
    std::vector<activity::Event> ev;
    uint32_t t = 0;
    uint32_t pins = fdd::INPUT_MASK & ~fdd::maskOf(cfg::PIN_DRVSB);
    auto sample = [&](uint32_t p) {
        drive::StepEvent e = d.onSample(t, p);
        DriveEvent out[3];
        unsigned n = obs.observe(t, d, e, out);
        for (unsigned i = 0; i < n; ++i) tr.onDriveEvent(out[i]);
        for (const auto& x : drain(tr)) ev.push_back(x);
    };
    sample(pins);
    for (int i = 0; i < 80; ++i) {
        sample(pins & ~fdd::maskOf(cfg::PIN_STEP));
        t += 15;
        sample(pins);
        t += 3000;
    }
    tr.update(t + 1000000);
    for (const auto& x : drain(tr)) ev.push_back(x);
    CHECK_EQ(movingSteps(ev), 5u);
    CHECK_EQ(countOf(ev, Sound::SeekEnd), 1u);
    CHECK_EQ(countOf(ev, Sound::Bump), 75u);
    CHECK_EQ(tr.dropped(), 0u);
    // The seek ends at the first bump, where the head stopped moving.
    CHECK(ev[2].sound == Sound::SeekEnd && ev[3].sound == Sound::Bump);
    CHECK_EQ(ev[2].time_us, ev[3].time_us);
}


// ---- Console `v`: moves for the sound alone (sound_test.h) -------------------------------

// Runs a sound test to its end through a tracker, as core 0 does (a pass every 100 us).
static std::vector<std::string> playLine(const char* line, uint32_t t0 = 5000) {
    sound_test::Sequencer seq;
    CHECK(seq.start(line, std::strlen(line), t0) == nullptr);
    activity::Tracker tr;
    activity::DriveEvent in;
    uint32_t now = t0;
    for (int i = 0; i < 200000 && seq.running(); ++i, now += 100) {
        while (seq.next(now, in)) tr.onDriveEvent(in);
        tr.update(now);
    }
    tr.update(now + 100000);
    return lines(drain(tr));
}

TEST(test_sound_test_full_stroke) {
    auto ev = playLine("m1 w100 c0 i79/4000 w500 m0");
    CHECK_EQ(ev.size(), 5u);
    CHECK_STR(ev[0], "ACT 5000 MOTOR_ON");
    CHECK_STR(ev[1], "ACT 105000 STEP IN 1");
    CHECK_STR(ev[2], "ACT 109000 SEEK_START IN 2");
    CHECK_STR(ev[3], "ACT 417000 SEEK_END 79 79");  // 78 steps later
    // The wait starts a period after the last step: 417000 + 4000 + 500 ms.
    CHECK_STR(ev[4], "ACT 921000 MOTOR_OFF");
}

TEST(test_sound_test_bumps_at_the_stop) {
    auto ev = playLine("c1 o3/3000");
    CHECK_EQ(ev.size(), 3u);
    CHECK_STR(ev[0], "ACT 5000 STEP OUT 0");
    CHECK_STR(ev[1], "ACT 8000 BUMP OUTER");
    CHECK_STR(ev[2], "ACT 11000 BUMP OUTER");
}

TEST(test_sound_test_slow_steps_click) {
    auto ev = playLine("c40 i3/26000");  // the Feather's rate: three clicks
    CHECK_EQ(ev.size(), 3u);
    CHECK_STR(ev[2], "ACT 57000 STEP IN 43");
}

// SynthWifi's Preview: spin up, clicks, seeks and a knock while it spins,
// then the motor off early enough for any pack's spin-down to end by 5 s.
TEST(test_sound_preview) {
    auto ev = playLine(sound_test::PREVIEW, 0);
    auto at = [&](const char* what) {
        for (const auto& e : ev)
            if (e.find(what) != std::string::npos) return true;
        return false;
    };
    CHECK_STR(ev.front(), "ACT 0 MOTOR_ON");
    CHECK(at(" STEP IN "));
    CHECK(at(" STEP OUT "));
    CHECK(at(" SEEK_START IN "));
    CHECK(at(" SEEK_START OUT "));
    CHECK(at(" BUMP OUTER"));
    CHECK(ev.back().find("MOTOR_OFF") != std::string::npos);
    unsigned long off = std::strtoul(ev.back().c_str() + 4, nullptr, 10);
    CHECK(off >= 2000000 && off <= 3400000);  // + the longest spin-down, 1.55 s: under 5 s
    // The first move after the spin-up has had its time.
    CHECK(std::strtoul(ev[1].c_str() + 4, nullptr, 10) >= 800000);
}

TEST(test_sound_test_rejects_bad_lines) {
    sound_test::Sequencer seq;
    auto bad = [&](const char* l) { return seq.start(l, std::strlen(l), 0) != nullptr; };
    CHECK(bad(""));
    CHECK(bad("x5"));
    CHECK(bad("m2"));
    CHECK(bad("i0"));
    CHECK(bad("i5/100"));  // under 500 us
    CHECK(bad("c99"));
    CHECK(!seq.running());
    CHECK(!bad("i5/3000 w10 o2"));
    CHECK(seq.running());
}
}  // namespace

void runActivityTests() {
    RUN(test_tracker_single_steps_click);
    RUN(test_tracker_close_steps_are_a_seek);
    RUN(test_tracker_seek_end_follows_its_step_rate);
    RUN(test_tracker_head_starting_again_clicks);
    RUN(test_tracker_reversal_ends_a_seek);
    RUN(test_sound_test_full_stroke);
    RUN(test_sound_test_bumps_at_the_stop);
    RUN(test_sound_test_slow_steps_click);
    RUN(test_sound_preview);
    RUN(test_sound_test_rejects_bad_lines);
    RUN(test_tracker_bumps);
    RUN(test_tracker_motor_and_disk);
    RUN(test_tracker_trip_back_from_the_mailbox_is_silent);
    RUN(test_tracker_queue_keeps_the_newest);
    RUN(test_format_truncates);
    RUN(test_observer_reports_changes_only);
    RUN(test_observer_ignores_motor_glitches);
    RUN(test_greaseweazle_seek_is_one_seek);
    RUN(test_feather_steps_click);
    RUN(test_feather_command_start_is_silent);
    RUN(test_feather_recalibrate_from_mid_disk);
    RUN(test_noclick_step_bumps);
    RUN(test_motor_on_and_off);
    RUN(test_blind_recalibrate_grinds);
}
