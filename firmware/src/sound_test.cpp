#include "sound_test.h"

namespace sound_test {

static bool digit(char c) { return c >= '0' && c <= '9'; }

// A decimal number at s[i..len): advances i past it. False if none.
static bool number(const char* s, size_t len, size_t& i, uint32_t& out) {
    if (i >= len || !digit(s[i])) return false;
    uint64_t v = 0;
    while (i < len && digit(s[i])) {
        v = v * 10 + uint32_t(s[i++] - '0');
        if (v > 100000000) return false;
    }
    out = uint32_t(v);
    return true;
}

const char* Sequencer::start(const char* line, size_t len, uint32_t now_us) {
    size_t count = 0;
    Op ops[MAX_OPS];
    size_t i = 0;
    while (i < len) {
        char c = line[i];
        if (c == ' ' || c == '\t' || c == ',' || c == ';' || c == '\r' || c == '\n') {
            ++i;
            continue;
        }
        if (count == MAX_OPS) return "too many moves for one line";
        ++i;
        Op op{Kind::Wait, 0, DEFAULT_STEP_US};
        uint32_t v = 0;
        switch (c) {
            case 'm':
                if (!number(line, len, i, v) || v > 1) return "m takes 1 or 0";
                op.kind = v ? Kind::MotorOn : Kind::MotorOff;
                break;
            case 'w':
                if (!number(line, len, i, op.n)) return "w takes milliseconds";
                op.kind = Kind::Wait;
                break;
            case 'c':
                if (!number(line, len, i, op.n) || op.n > head::DEFAULT_LAST_CYLINDER) return "c takes a cylinder";
                op.kind = Kind::Cylinder;
                break;
            case 'i':
            case 'o':
                if (!number(line, len, i, op.n) || !op.n) return "i and o take a number of steps";
                op.kind = c == 'i' ? Kind::StepsIn : Kind::StepsOut;
                if (i < len && line[i] == '/') {
                    ++i;
                    if (!number(line, len, i, op.period_us) || op.period_us < 500) return "a step period is 500 us or more";
                }
                break;
            default:
                return "unknown move: m1 m0 w<ms> c<cyl> i<n>/<us> o<n>/<us>";
        }
        ops[count++] = op;
    }
    if (!count) return "nothing to play";
    for (size_t k = 0; k < count; ++k) ops_[k] = ops[k];
    count_ = count;
    op_ = 0;
    done_ = 0;
    due_us_ = now_us;
    return nullptr;
}

bool Sequencer::next(uint32_t now_us, activity::DriveEvent& out) {
    while (op_ < count_) {
        if (int32_t(now_us - due_us_) < 0) return false;  // not yet (wraps safely)
        const Op& op = ops_[op_];
        switch (op.kind) {
            case Kind::MotorOn:
            case Kind::MotorOff:
                out = activity::DriveEvent{due_us_, op.kind == Kind::MotorOn ? activity::Input::MotorOn
                                                                             : activity::Input::MotorOff,
                                           head::Step::In, 0};
                ++op_;
                return true;
            case Kind::Wait:
                due_us_ += op.n * 1000;
                ++op_;
                continue;
            case Kind::Cylinder:
                head_ = head::Head(head::DEFAULT_LAST_CYLINDER, uint8_t(op.n));
                ++op_;
                continue;
            case Kind::StepsIn:
            case Kind::StepsOut: {
                head::Step outcome = head_.step(op.kind == Kind::StepsIn);
                out = activity::DriveEvent{due_us_, activity::Input::Step, outcome, head_.cylinder()};
                if (++done_ == op.n) {
                    done_ = 0;
                    ++op_;
                }
                // The next step, or the next op, one period on: a host's
                // last step is followed by its settle, not the next command.
                due_us_ += op.period_us;
                return true;
            }
        }
    }
    return false;
}

}  // namespace sound_test
