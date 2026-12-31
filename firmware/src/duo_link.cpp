#include "duo_link.h"

#include <cstdio>
#include <cstring>

#include "sentence.h"

namespace duo {

void Link::take(char c) {
    if (c == '\r') return;
    // A sentence starts at its $: anything before it on the line is noise (a
    // request SynthWifi tried at the other baud rate reads as bytes with no
    // LF), dropped, so it can't spoil the sentence after it.
    if (c == '$' && (line_len_ || too_long_)) {
        ++ignored_;
        line_len_ = 0;
        too_long_ = false;
    }
    if (c != '\n') {
        if (line_len_ < LINE_MAX)
            line_[line_len_++] = c;
        else
            too_long_ = true;
        return;
    }
    if (too_long_ || line_len_ == 0) {
        if (too_long_) ++ignored_;
        line_len_ = 0;
        too_long_ = false;
        return;
    }
    if (sending()) {  // keep it until the reply has gone
        std::memcpy(waiting_, line_, line_len_);
        waiting_len_ = line_len_;
    } else {
        answerLine(line_, line_len_);
    }
    line_len_ = 0;
}

void Link::answerLine(const char* line, uint32_t n_line) {
    sentence::Parsed p;
    if (!sentence::parse(line, n_line, p)) {
        ++ignored_;
        return;
    }
    ++requests_;
    // Room for a CR before each LF: the reply is written to the back half,
    // then spread out to the front by queue().
    static_assert(REPLY_MAX % 2 == 0, "");
    char* raw = out_ + REPLY_MAX / 2;
    len_ = at_ = 0;
    queue(raw, answer(duo_, LINK, line, n_line, raw, REPLY_MAX / 2));
}

void Link::queue(const char* text, uint32_t n) {
    for (uint32_t i = 0; i < n && len_ + 2 <= REPLY_MAX; ++i) {
        if (text[i] == '\n') out_[len_++] = '\r';
        out_[len_++] = text[i];
    }
}

size_t Link::values(const char* text, uint32_t n, char (*out)[VALUE_LEN]) {
    static const char PREFIX[] = "$FDV,1,";
    const uint32_t p = sizeof PREFIX - 1;
    size_t count = 0;
    for (uint32_t at = 0; at < n && count < VALUES_MAX;) {
        uint32_t end = at;
        while (end < n && text[end] != '\n') ++end;
        if (end - at > p + 3 && std::memcmp(text + at, PREFIX, p) == 0) {
            uint32_t from = at + p, to = end - 3;  // up to the `*CS`
            uint32_t len = to - from < VALUE_LEN - 1 ? to - from : VALUE_LEN - 1;
            std::memcpy(out[count], text + from, len);
            out[count][len] = 0;
            ++count;
        }
        at = end + 1;
    }
    return count;
}

// The length of a `key,value`'s key.
static size_t keyLen(const char* kv) {
    const char* comma = std::strchr(kv, ',');
    return comma ? size_t(comma - kv) : std::strlen(kv);
}

void Link::event(const char* key_value) {
    char body[VALUE_LEN + 8], line[VALUE_LEN + 16];
    int n = std::snprintf(body, sizeof body, "FDE,1,%s", key_value);
    if (n <= 0 || size_t(n) >= sizeof body) return;
    queue(line, uint32_t(sentence::make(body, size_t(n), line, sizeof line)));
    ++events_;
}

void Link::watch() {
    if (sending()) return;
    if (!told_started_) {
        // Once, as soon as it runs, asked or not: it has started. A SynthWifi
        // page left open (its live link kept) knows nothing of the restart,
        // and asks for everything again: the drives, disks and settings may
        // differ.
        told_started_ = true;
        char started[VALUE_LEN];
        std::snprintf(started, sizeof started, "started,%s", duo_.firmware());
        len_ = at_ = 0;
        event(started);
        return;
    }
    if (!requests_) return;  // then silent until SynthWifi has spoken
    char req[32];
    size_t rn = sentence::make("FDQ,1,STATUS", 12, req, sizeof req);
    size_t count = values(scratch_, answer(duo_, LINK, req, uint32_t(rn), scratch_, sizeof scratch_), now_);
    rn = sentence::make("FDQ,1,SETTINGS", 14, req, sizeof req);
    uint32_t sn = answer(duo_, LINK, req, uint32_t(rn), scratch_, sizeof scratch_);
    if (sn > sizeof settings_) sn = sizeof settings_;
    len_ = at_ = 0;
    if (watching_) {  // the first look only remembers
        for (size_t i = 0; i < count; ++i) {
            bool same = false;
            for (size_t j = 0; j < seen_count_ && !same; ++j) same = std::strcmp(now_[i], seen_[j]) == 0;
            if (!same) event(now_[i]);
        }
        for (size_t j = 0; j < seen_count_; ++j) {  // keys that went: `-`
            size_t k = keyLen(seen_[j]);
            bool still = false;
            for (size_t i = 0; i < count && !still; ++i)
                still = keyLen(now_[i]) == k && std::memcmp(now_[i], seen_[j], k) == 0;
            if (!still) {
                char gone[VALUE_LEN];
                std::snprintf(gone, sizeof gone, "%.*s,-", int(k), seen_[j]);
                event(gone);
            }
        }
        if (sn != settings_len_ || std::memcmp(scratch_, settings_, sn) != 0) event("settings,changed");
        if (duo_.cardChanges() != card_changes_) event("files,changed");
    }
    std::memcpy(seen_, now_, sizeof seen_);
    seen_count_ = count;
    std::memcpy(settings_, scratch_, sn);
    settings_len_ = sn;
    card_changes_ = duo_.cardChanges();
    watching_ = true;
}

void Link::sent(uint32_t n) {
    at_ += n;
    if (at_ < len_) return;
    at_ = len_ = 0;
    if (waiting_len_) {
        uint32_t n_wait = waiting_len_;
        waiting_len_ = 0;
        answerLine(waiting_, n_wait);
    }
}

}  // namespace duo
