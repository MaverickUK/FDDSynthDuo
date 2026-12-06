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
    static constexpr uint32_t LINE_MAX = 160;
    static constexpr uint32_t REPLY_MAX = 8192;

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

private:
    void answerLine(const char* line, uint32_t n);

    Duo& duo_;
    char line_[LINE_MAX + 1] = {};
    uint32_t line_len_ = 0;
    bool too_long_ = false;
    // A request held back while a reply was still going out.
    char waiting_[LINE_MAX + 1] = {};
    uint32_t waiting_len_ = 0;
    char out_[REPLY_MAX];
    uint32_t len_ = 0, at_ = 0;
    uint32_t requests_ = 0, ignored_ = 0;
};

}  // namespace duo
