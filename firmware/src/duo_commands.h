// What the drive answers through SynthMinder's mailbox (mailbox.h): the
// `$FD…` sentences. Pure C++, host-tested (test_mailbox.cpp) against a
// pretend drive; main.cpp's `Duo` is the real one.
//
// Requests (`$FDQ` asks, `$FDC` changes) and their replies:
//   FDQ,1,STATUS          one $FDV,1,<key>,<value> per value (`mailbox`: the
//                         drive asked through, or `link`)
//   FDQ,1,FILES[,<from>]  $FDF,1,<index>,<count>,<name>,<KB>,<kind>,<beside>,
//                         <cover tag>,<info tag> per image from image <from>
//                         (0 if left out), as many as fit; SynthMinder asks
//                         again from the next. Kind: I a sector image, H a
//                         flux image (HFE), A an Amiga disk. Beside: C if the
//                         card has its cover (<name less extension>.PNG), M
//                         if its info (.TXT), both, or -; a tag is the file's
//                         size and stamp in hex, <size>.<stamp>, or -
//   FDQ,1,INFO,<name>     $FDI,1,<key>,<value> per line of the image's .TXT
//                         (key=value; keys in lower case), values %-escaped
//                         (%2C for `,`, %2A `*`, %24 `$`, %25 `%`); a value
//                         too long for one sentence comes in several, the
//                         same key each, to be joined. Then $FDK,1,INFO,OK,
//   FDQ,1,COVER,<name>,<offset>  $FDB,1,<offset>,<size>,<base64> per 96
//                         bytes of the image's .PNG from <offset>, as many as
//                         fit; then $FDK,1,COVER,OK, (asked again from where
//                         the last ended, until <size>)
//   INFO and COVER read the card: they're answered only on SynthWifi's link
//   (ERR,link through the mailbox), and only with the drives idle (ERR,busy:
//   ask again). ERR,notfound: no such image; ERR,none: it has no such file.
//   FDQ,1,PACKS           $FDP,1,<index>,<count>,<name> per sample pack
//   FDQ,1,SETTINGS        $FDS,1,<key>,<next>,<now> per setting SET changes
//   FDC,1,INSERT,<A|B>,<name>  the disk into that drive, as the front panel
//   FDC,1,EJECT,<A|B>
//   FDC,1,PACK,<index>
//   FDC,1,VOL,<0-100>
//   FDC,1,SET,<key>,<value>    into FDDSYNTH.CFG, from the next power-on (a
//                              value may hold commas: `drive`'s `a,b`)
//   FDC,1,PUT,<name>,<size>,<new|over>[,<stamp>]  a file for the card follows
//                              (duo_upload.h): an image, or the .PNG or .TXT
//                              beside one; `over` may replace it. <stamp>:
//                              its FAT date and time in hex (Beside::stamp)
//   FDC,1,DATA,<offset>,<base64>  the next piece, up to 768 bytes. OK's last
//                              field is how much has arrived
//   FDC,1,END,<CRC-32 in hex>  that's all of it: checked, and it takes its name
//   PUT, DATA and END write the card: as INFO and COVER, only on SynthWifi's
//   link, and only with the drives idle (ERR,busy: ask again, nothing lost).
//   PUT's reasons: name, size, exists, inuse (that disk is in a drive),
//   format (not a size or header the drive knows), noimage (a .PNG or .TXT
//   with no image), many (the list is full), full (the card is), card.
//   DATA's: nofile (no PUT), offset, size, base64, card. END's: nofile,
//   short, crc, format, card.
// Each change answers $FDK,1,<what>,OK, or $FDK,1,<what>,ERR,<reason>.
// A request that isn't a sentence: $FDK,1,REQUEST,ERR,invalid; one it
// doesn't know: $FDK,1,<its first word>,ERR,unknown. Values never hold `,`,
// `*` or `$` (they become `_`).
#pragma once

#include <cstddef>
#include <cstdint>

#include "ibm_track.h"
#include "image_list.h"
#include "mailbox.h"

namespace duo {

struct DriveInfo {
    char letter = 'A';            // the PC's name for it
    bool disk_in = false;
    const char* disk = "";        // the image's name, or "welcome" / "generated"
    uint32_t kb = 0;
    char format[32] = "";         // describe()'s
    unsigned cylinder = 0;
    bool motor = false;
    bool write_protected = false;
};

struct Setting {
    const char* key;
    const char* next;  // FDDSYNTH.CFG's
    const char* now;   // what the drive runs with
};

// The drive SynthMinder talks to. Changes return nullptr when done (or
// started: a swap takes a second), or the reason they weren't.
class Duo {
public:
    virtual const char* firmware() const = 0;
    virtual unsigned drives() const = 0;
    virtual void driveInfo(unsigned drive, DriveInfo& out) const = 0;
    virtual int volume() const = 0;
    virtual size_t packCount() const = 0;
    virtual size_t packIndex() const = 0;
    virtual const char* packName(size_t index) const = 0;
    virtual size_t imageCount() const = 0;
    virtual const char* imageName(size_t index) const = 0;
    virtual uint32_t imageKB(size_t index) const = 0;
    virtual size_t settingCount() const = 0;
    virtual Setting setting(size_t index) const = 0;
    // An image's cover and info beside it on the card (ImageList::Beside).
    virtual ImageList::Beside beside(size_t image, ImageList::Kind kind) const = 0;
    // Up to `cap` bytes of one from `offset` into `out`, `got` saying how
    // many: nullptr, or the reason not (busy: the drives are in use; card).
    virtual const char* readBeside(size_t image, ImageList::Kind kind, uint32_t offset, uint8_t* out, uint32_t cap,
                                   uint32_t& got) = 0;

    // `asked_on`: the drive the request came through. A swap of that drive
    // waits until the head leaves the mailbox, so the PC can read the reply.
    virtual const char* insert(unsigned drive, size_t image, unsigned asked_on) = 0;
    virtual const char* eject(unsigned drive, unsigned asked_on) = 0;
    virtual const char* setPack(size_t index) = 0;
    virtual const char* setVolume(int volume) = 0;
    // Plays the pack's sounds for a few seconds (sound_test::PREVIEW) through
    // the speaker: nullptr, or why not (`busy`: a drive is in use or its motor
    // on, or a preview or a pack's loading under way; `nopack`).
    virtual const char* preview() = 0;
    virtual const char* set(const char* key, const char* value) = 0;

    // A file for the card (duo_upload.h), a piece at a time: nullptr, or the
    // reason not (busy: the drives are in use).
    virtual const char* putStart(const char* name, uint32_t size, bool over, uint32_t stamp) = 0;
    virtual const char* putData(uint32_t offset, const uint8_t* data, uint32_t n) = 0;
    virtual const char* putEnd(uint32_t crc) = 0;
    virtual uint32_t putNext() const = 0;  // how much has arrived
    // Counts up each time a file has been put on the card.
    virtual uint32_t cardChanges() const = 0;

protected:
    ~Duo() = default;
};

// `drive` for a request that came through no drive: SynthWifi's UART link
// (duo_link.h). STATUS's `mailbox` is then `link`, and swaps start at once.
constexpr unsigned LINK = 0xFF;

// The reply to one request (`$...*CS`, CR LF or not), as sentences each
// ending in a line feed; returns their length.
uint32_t answer(Duo& duo, unsigned drive, const char* request, uint32_t n, char* out, uint32_t cap);

// The mailbox's handler over a Duo.
class MailboxHandler final : public mailbox::Handler {
public:
    explicit MailboxHandler(Duo& duo) : duo_(duo) {}
    uint32_t answer(unsigned drive, const char* request, uint32_t n, char* reply, uint32_t cap) override {
        return duo::answer(duo_, drive, request, n, reply, cap);
    }

private:
    Duo& duo_;
};

// A disk's format in words: "1440 KB MFM 300 rpm", "flux 300 rpm", "Amiga DD".
void describe(const ibm::Format& fmt, char* out, size_t cap);

// An image's kind from its name: 'H' a flux image, 'A' an Amiga disk, 'I' a sector image.
char imageKind(const char* name);

}  // namespace duo
