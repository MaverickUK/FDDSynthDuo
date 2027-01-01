#include "duo_upload.h"

#include <cstring>

namespace duo {

uint32_t crc32(uint32_t crc, const uint8_t* data, size_t n) {
    // Four bits at a time: a 16-word table, instead of 1 KB for eight.
    static constexpr uint32_t TABLE[16] = {0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4,
                                           0x4DB26158, 0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
                                           0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
    crc = ~crc;
    for (size_t i = 0; i < n; ++i) {
        crc ^= data[i];
        crc = crc >> 4 ^ TABLE[crc & 15];
        crc = crc >> 4 ^ TABLE[crc & 15];
    }
    return ~crc;
}

bool uploadName(const char* name) {
    ImageList::Kind kind;
    if (!ImageList::imageName(name) && !ImageList::besideKind(name, kind)) return false;
    if (name[0] == '.' || name[0] == ' ') return false;
    for (const char* p = name; *p; ++p)
        if (uint8_t(*p) < 0x20 || uint8_t(*p) >= 0x7F || std::strchr("\\/:*?\"<>|,$", *p)) return false;
    return true;
}

const char* Upload::start(const char* name, uint32_t size, bool over, uint32_t stamp) {
    state_ = State::None;  // one that never ended is given up
    if (!uploadName(name)) return "name";
    ImageList::Kind kind;
    const uint32_t most = !ImageList::besideKind(name, kind)    ? IMAGE_MAX
                          : kind == ImageList::Kind::Cover ? COVER_MAX
                                                           : INFO_MAX;
    if (!size || size > most) return "size";
    if (const char* why = store_.begin(name, size, over)) return why;
    state_ = State::Receiving;
    size_ = size;
    at_ = last_at_ = 0;
    crc_ = 0;
    stamp_ = stamp;
    return nullptr;
}

const char* Upload::data(uint32_t offset, const uint8_t* bytes, uint32_t n) {
    if (state_ != State::Receiving) return "nofile";
    if (at_ && offset == last_at_ && offset + n == at_) return nullptr;  // the last piece again: it's in
    if (offset != at_) return "offset";
    if (!n || n > size_ - at_) return "size";
    if (const char* why = store_.write(bytes, n)) {
        state_ = State::None;
        return why;
    }
    crc_ = crc32(crc_, bytes, n);
    last_at_ = at_;
    at_ += n;
    return nullptr;
}

const char* Upload::end(uint32_t crc) {
    if (state_ == State::Done && crc == crc_) return nullptr;  // END again: it's done
    if (state_ != State::Receiving) return "nofile";
    if (at_ != size_) return "short";
    state_ = State::None;
    if (crc != crc_) return "crc";
    if (const char* why = store_.finish(stamp_)) return why;
    state_ = State::Done;
    return nullptr;
}

}  // namespace duo
