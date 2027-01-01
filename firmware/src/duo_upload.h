// A file sent to the card over SynthWifi's link: a disk image, or the cover
// (.PNG) or info (.TXT) beside one. Pure C++, host-tested (test_upload.cpp);
// sd_image.cpp's Store writes the card.
//
// SynthWifi sends `FDC,1,PUT`, then the file in pieces (`FDC,1,DATA`), then
// `FDC,1,END` with the whole file's CRC-32 (duo_commands.h). The pieces go to
// a file of their own, and only a whole file whose CRC matches takes its name
// on the card: one that's cut short, or arrives damaged, leaves the card's
// files as they were.
//
// SynthWifi repeats a request whose reply it didn't hear, so the last piece,
// and the END, may come twice: each is acknowledged again, and not done again.
#pragma once

#include <cstddef>
#include <cstdint>

#include "image_list.h"

namespace duo {

// CRC-32 as PNG, ZIP and Ethernet use it. Start from 0; feed the result back
// in to continue.
uint32_t crc32(uint32_t crc, const uint8_t* data, size_t n);

class Upload {
public:
    static constexpr uint32_t PIECE_MAX = 768;             // bytes a DATA: 1,024 characters of base64
    static constexpr uint32_t IMAGE_MAX = 8 * 1024 * 1024;  // an HFE of an HD disk is about 4 MB
    static constexpr uint32_t COVER_MAX = 256 * 1024;      // SynthWifi's own limit for one
    static constexpr uint32_t INFO_MAX = 1536;             // what an INFO reply holds

    // Where the pieces go. Each returns nullptr, or the reason it couldn't.
    class Store {
    public:
        // Whether the card would take `name` (`size` bytes; `over`: in place
        // of one already there), and somewhere to put it.
        virtual const char* begin(const char* name, uint32_t size, bool over) = 0;
        virtual const char* write(const uint8_t* data, uint32_t n) = 0;
        // All in: gives it its name, dated `stamp` (Beside::stamp's form; 0: none).
        virtual const char* finish(uint32_t stamp) = 0;

    protected:
        ~Store() = default;
    };

    explicit Upload(Store& store) : store_(store) {}

    const char* start(const char* name, uint32_t size, bool over, uint32_t stamp);
    const char* data(uint32_t offset, const uint8_t* bytes, uint32_t n);
    const char* end(uint32_t crc);
    // How much has arrived: where the next piece starts.
    uint32_t next() const { return at_; }
    bool active() const { return state_ == State::Receiving; }

private:
    enum class State : uint8_t { None, Receiving, Done };

    Store& store_;
    State state_ = State::None;
    uint32_t size_ = 0, at_ = 0, last_at_ = 0;  // last_at_: where the last piece started
    uint32_t crc_ = 0, stamp_ = 0;
};

// Whether `name` could be a file this puts on the card: an image's, a cover's
// or an info's (image_list.h), with nothing in it FAT or a sentence can't
// hold. So never a folder's, nor FDDSYNTH.CFG or IMG.CFG.
bool uploadName(const char* name);

}  // namespace duo
