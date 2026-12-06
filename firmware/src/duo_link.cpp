#include "duo_link.h"

#include <cstring>

#include "sentence.h"

namespace duo {

void Link::take(char c) {
    if (c == '\r') return;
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
    // then spread out to the front.
    static_assert(REPLY_MAX % 2 == 0, "");
    char* raw = out_ + REPLY_MAX / 2;
    uint32_t n = answer(duo_, LINK, line, n_line, raw, REPLY_MAX / 2);
    uint32_t len = 0;
    for (uint32_t i = 0; i < n; ++i) {
        if (raw[i] == '\n') out_[len++] = '\r';
        out_[len++] = raw[i];
    }
    len_ = len;
    at_ = 0;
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
