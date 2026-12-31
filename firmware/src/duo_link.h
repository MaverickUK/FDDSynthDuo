// SynthWifi's link: SynthMinder's sentences (duo_commands.h) on a UART
// instead of cylinder 82's sectors. Pure C++, host-tested (test_mailbox.cpp).
//
// SynthWifi (the SynthWifiPrototype repo, its docs/link.md) sends one request
// a line, `$FDQ,1,STATUS*CS` ending in LF (a CR before it ignored), and waits
// for the whole reply before sending the next. The drive answers it with the
// code that answers SynthMinder, each reply sentence a line ending in CR LF.
// A line that isn't a sentence (noise while a wire was loose, a line too
// long) is ignored: no reply.
//
// The firmware feeds it the bytes the UART received (take) and sends what it
// has queued as the UART has room (pending, sent), so core 0 never waits on
// the UART: the audio is serviced between.
//
// Changes, as they happen: once SynthWifi has sent a request, watch() (every
// WATCH_MS) compares STATUS's values with the last and sends each that
// changed, unasked, as `$FDE,1,<key>,<value>` (`-` for a key that went, such
// as a_format at an eject), so the pages follow the encoder, the panel and
// the PC. A change to SETTINGS sends `$FDE,1,settings,changed`. Never inside
// a reply: they wait until it has gone, and a request waits for them. A file
// put on the card sends `$FDE,1,files,changed`.
// Before that, once, as soon as it runs: `$FDE,1,started,<firmware>`, so a
// page left open across a restart asks for everything again.
//
// Differences from the mailbox: no sector limit (a FILES reply holds every
// image that fits in REPLY_MAX), STATUS's `mailbox` is `link`, and a swap of
// any drive starts at once: the request didn't come through a drive.
#pragma once

#include <cstddef>
#include <cstdint>

#include "duo_commands.h"

namespace duo {

class Link {
public:
    static constexpr uint32_t LINE_MAX = 1100;  // a DATA: 1,024 characters of base64 (duo_upload.h)
    static constexpr uint32_t REPLY_MAX = 4096;  // a reply of 2 KB: FILES's 50 images or so; SynthWifi asks for the rest
    static constexpr uint32_t WATCH_MS = 250;
    static constexpr size_t VALUES_MAX = 24;  // STATUS has 18 with two drives
    static constexpr size_t VALUE_LEN = 64;

    explicit Link(Duo& duo) : duo_(duo) {}

    // A byte from the UART. A request's reply is queued at its LF; one that
    // arrives while a reply is still being sent waits until that has gone
    // (SynthWifi doesn't send one, so it never happens).
    void take(char c);

    // The reply's bytes still to send: `n` gets how many, from the pointer.
    const char* pending(uint32_t& n) const {
        n = len_ - at_;
        return out_ + at_;
    }
    // `n` of them were sent.
    void sent(uint32_t n);
    bool sending() const { return at_ < len_; }

    uint32_t requests() const { return requests_; }
    uint32_t ignored() const { return ignored_; }
    uint32_t events() const { return events_; }

    // Sends what changed since the last call (see the top). Does nothing
    // until a request has come, or while a reply is going out.
    void watch();

private:
    void answerLine(const char* line, uint32_t n);
    // Sentences, each ending in LF, onto what's to send, each LF made CR LF.
    void queue(const char* text, uint32_t n);
    // `<key>,<value>` of each `$FDV,1,` line in `text`; returns how many.
    static size_t values(const char* text, uint32_t n, char (*out)[VALUE_LEN]);
    void event(const char* key_value);

    Duo& duo_;
    char line_[LINE_MAX + 1] = {};
    uint32_t line_len_ = 0;
    bool too_long_ = false;
    // A request held back while a reply was still going out.
    char waiting_[LINE_MAX + 1] = {};
    uint32_t waiting_len_ = 0;
    char out_[REPLY_MAX];
    uint32_t len_ = 0, at_ = 0;
    uint32_t requests_ = 0, ignored_ = 0, events_ = 0;
    // What watch() last saw: STATUS's values, and SETTINGS's reply.
    bool watching_ = false;
    bool told_started_ = false;  // `started` sent, at the first watch()
    char seen_[VALUES_MAX][VALUE_LEN] = {};
    size_t seen_count_ = 0;
    char now_[VALUES_MAX][VALUE_LEN] = {};
    char scratch_[1024] = {};
    char settings_[512] = {};
    uint32_t settings_len_ = 0;
    uint32_t card_changes_ = 0;
};

}  // namespace duo
