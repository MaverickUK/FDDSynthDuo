#include "duo_commands.h"

#include <strings.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "duo_upload.h"
#include "image_list.h"
#include "sentence.h"

namespace duo {

namespace {

// Builds the reply, a sentence at a time; a sentence that doesn't fit is
// left out (full() then says so).
class Reply {
public:
    Reply(char* out, uint32_t cap) : out_(out), cap_(cap) {}
    // `body` without `$` and checksum: "FDV,1,firmware,0.25.0".
    bool add(const char* body) {
        size_t n = sentence::make(body, std::strlen(body), out_ + len_, cap_ - len_);
        if (!n) {
            full_ = true;
            return false;
        }
        len_ += uint32_t(n);
        return true;
    }
    template <typename... Args>
    bool addf(const char* fmt, Args... args) {
        char body[160];
        std::snprintf(body, sizeof body, fmt, args...);
        return add(body);
    }
    uint32_t len() const { return len_; }
    bool full() const { return full_; }
    // Keeps `n` bytes back for what must come last (the acknowledgement),
    // until release().
    void reserve(uint32_t n) { held_ = n < cap_ - len_ ? n : cap_ - len_; cap_ -= held_; }
    void release() { cap_ += held_; held_ = 0; }

private:
    char* out_;
    uint32_t cap_;
    uint32_t len_ = 0;
    uint32_t held_ = 0;
    bool full_ = false;
};

// An image's cover or info tag for FILES: <size>.<stamp> in hex, or "-".
struct Tag {
    explicit Tag(const ImageList::Beside& b) {
        if (b.size) std::snprintf(text, sizeof text, "%lx.%lx", static_cast<unsigned long>(b.size),
                                  static_cast<unsigned long>(b.stamp));
        else std::strcpy(text, "-");
    }
    char text[20];
};

struct Clean {
    explicit Clean(const char* s) { sentence::clean(s ? s : "", text, sizeof text); }
    char text[72];
};

// A field as a NUL-terminated string.
struct Field {
    Field(const sentence::Parsed& p, size_t i) {
        size_t n = i < p.count ? p.len[i] : 0;
        if (n >= sizeof text) n = sizeof text - 1;
        if (n) std::memcpy(text, p.field[i], n);
        text[n] = 0;
    }
    char text[72];
};

void ack(Reply& r, const char* what, const char* reason) {
    if (reason)
        r.addf("FDK,1,%s,ERR,%s", what, reason);
    else
        r.addf("FDK,1,%s,OK,", what);
}

// "A" or "B" (any case) to the drive with that letter, or -1.
int driveByLetter(const Duo& duo, const sentence::Parsed& p, size_t i) {
    if (i >= p.count || p.len[i] != 1) return -1;
    char want = p.field[i][0] & ~0x20;
    for (unsigned d = 0; d < duo.drives(); ++d) {
        DriveInfo info;
        duo.driveInfo(d, info);
        if (info.letter == want) return int(d);
    }
    return -1;
}

void status(Duo& duo, unsigned drive, Reply& r) {
    r.addf("FDV,1,firmware,%s", Clean(duo.firmware()).text);
    char letters[4] = {};
    for (unsigned d = 0; d < duo.drives() && d < 3; ++d) {
        DriveInfo info;
        duo.driveInfo(d, info);
        letters[d] = info.letter;
    }
    r.addf("FDV,1,drives,%s", letters);
    if (drive < duo.drives()) {
        DriveInfo asked;
        duo.driveInfo(drive, asked);
        r.addf("FDV,1,mailbox,%c", asked.letter);
    } else {
        r.add("FDV,1,mailbox,link");
    }
    r.addf("FDV,1,volume,%d", duo.volume());
    if (duo.packCount()) {
        r.addf("FDV,1,pack,%s", Clean(duo.packName(duo.packIndex())).text);
        r.addf("FDV,1,pack_index,%u", unsigned(duo.packIndex()));
    }
    for (unsigned d = 0; d < duo.drives(); ++d) {
        DriveInfo info;
        duo.driveInfo(d, info);
        char k = char(info.letter | 0x20);
        r.addf("FDV,1,%c_disk,%s", k, info.disk_in ? Clean(info.disk).text : "-");
        if (!info.disk_in) continue;
        r.addf("FDV,1,%c_kb,%u", k, unsigned(info.kb));
        r.addf("FDV,1,%c_format,%s", k, Clean(info.format).text);
        r.addf("FDV,1,%c_cylinder,%u", k, info.cylinder);
        r.addf("FDV,1,%c_motor,%s", k, info.motor ? "on" : "off");
        r.addf("FDV,1,%c_protect,%s", k, info.write_protected ? "on" : "off");
    }
}

void files(Duo& duo, const sentence::Parsed& p, Reply& r) {
    size_t from = p.count > 3 ? size_t(std::strtoul(Field(p, 3).text, nullptr, 10)) : 0;
    size_t count = duo.imageCount();
    if (from >= count) {
        r.addf("FDF,1,%u,%u,-,0,-", unsigned(count), unsigned(count));  // none from there
        return;
    }
    for (size_t i = from; i < count; ++i) {
        Clean name(duo.imageName(i));
        ImageList::Beside cover = duo.beside(i, ImageList::Kind::Cover), info = duo.beside(i, ImageList::Kind::Info);
        char beside[3] = "-";
        if (cover.size || info.size) std::snprintf(beside, sizeof beside, "%s%s", cover.size ? "C" : "", info.size ? "M" : "");
        if (!r.addf("FDF,1,%u,%u,%s,%u,%c,%s,%s,%s", unsigned(i), unsigned(count), name.text,
                    unsigned(duo.imageKB(i)), imageKind(name.text), beside, Tag(cover).text, Tag(info).text))
            break;
    }
}

void packs(Duo& duo, Reply& r) {
    size_t count = duo.packCount();
    for (size_t i = 0; i < count; ++i)
        if (!r.addf("FDP,1,%u,%u,%s", unsigned(i), unsigned(count), Clean(duo.packName(i)).text)) break;
}

void settingsList(Duo& duo, Reply& r) {
    for (size_t i = 0; i < duo.settingCount(); ++i) {
        Setting s = duo.setting(i);
        Clean next(s.next), now(s.now);
        if (!r.addf("FDS,1,%s,%s,%s", s.key, next.text[0] ? next.text : "-", now.text[0] ? now.text : "-")) break;
    }
}

bool number(const sentence::Parsed& p, size_t i, long& out) {
    if (i >= p.count || p.len[i] == 0) return false;
    Field f(p, i);
    char* end = nullptr;
    out = std::strtol(f.text, &end, 10);
    return end && *end == 0;
}

size_t findImage(const Duo& duo, const char* name) {
    for (size_t i = 0; i < duo.imageCount(); ++i)
        if (strcasecmp(duo.imageName(i), name) == 0) return i;
    return duo.imageCount();
}

// ---- an image's info and cover, for SynthWifi's pages ----------------------

constexpr uint32_t INFO_MAX = 1536;         // of a .TXT: what fits a reply, escaped
constexpr uint32_t INFO_CHUNK = 100;        // escaped characters of a value in one sentence
constexpr uint32_t COVER_LINE = 96;         // bytes of cover a sentence: 128 in base64
constexpr uint32_t COVER_LINES = 12;        // a reply's worth on the link (2 KB)
constexpr uint32_t ACK_ROOM = 32;           // kept for the $FDK at the end

// The image a request names, after checking it may be answered here: or an
// acknowledgement of why not, and count().
size_t besideImage(Duo& duo, unsigned drive, const sentence::Parsed& p, Reply& r, const char* what,
                   ImageList::Kind kind) {
    size_t none = duo.imageCount();
    if (drive != LINK) {
        ack(r, what, "link");  // it reads the card: not in the middle of the PC's write
        return none;
    }
    size_t i = p.count > 3 ? findImage(duo, Field(p, 3).text) : none;
    if (i == none) {
        ack(r, what, "notfound");
    } else if (!duo.beside(i, kind).size) {
        ack(r, what, "none");
        i = none;
    }
    return i;
}

// A byte as it goes in an INFO value: itself, or %XX for the sentence's own
// characters, `%`, controls and anything past ASCII (so a value split across
// sentences never splits a character).
size_t escapeByte(uint8_t c, char* out) {
    if (c < 0x20 || c >= 0x7F || c == ',' || c == '*' || c == '$' || c == '%') {
        std::snprintf(out, 4, "%%%02X", c);
        return 3;
    }
    out[0] = char(c);
    out[1] = 0;
    return 1;
}

void info(Duo& duo, unsigned drive, const sentence::Parsed& p, Reply& r) {
    size_t i = besideImage(duo, drive, p, r, "INFO", ImageList::Kind::Info);
    if (i == duo.imageCount()) return;
    static char text[INFO_MAX];  // off core 0's stack
    uint32_t got = 0;
    const char* why = duo.readBeside(i, ImageList::Kind::Info, 0, reinterpret_cast<uint8_t*>(text), INFO_MAX, got);
    if (why) return ack(r, "INFO", why);
    r.reserve(ACK_ROOM);
    for (uint32_t at = 0; at < got && !r.full();) {
        uint32_t end = at;
        while (end < got && text[end] != '\n') ++end;
        // One line: key=value, both trimmed; `#` or `;` starts a comment line.
        uint32_t a = at, b = end;
        at = end + 1;
        while (a < b && (text[a] == ' ' || text[a] == '\t')) ++a;
        while (b > a && (text[b - 1] == '\r' || text[b - 1] == ' ' || text[b - 1] == '\t')) --b;
        if (a == b || text[a] == '#' || text[a] == ';') continue;
        const void* eq = std::memchr(text + a, '=', b - a);
        if (!eq) continue;
        uint32_t k_end = uint32_t(static_cast<const char*>(eq) - text), v = k_end + 1;
        while (k_end > a && (text[k_end - 1] == ' ' || text[k_end - 1] == '\t')) --k_end;
        while (v < b && (text[v] == ' ' || text[v] == '\t')) ++v;
        char key[25];
        uint32_t k = 0;
        bool ok = k_end > a && k_end - a < sizeof key;
        for (uint32_t c = a; ok && c < k_end; ++c) {
            char ch = char(text[c] | 0x20);
            ok = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
            key[k++] = ch;
        }
        if (!ok) continue;
        key[k] = 0;
        // The value, escaped, in sentences of INFO_CHUNK characters or fewer.
        char chunk[INFO_CHUNK + 4];
        size_t n = 0;
        bool sent = false;
        for (uint32_t c = v; c < b; ++c) {
            char unit[4];
            size_t u = escapeByte(uint8_t(text[c]), unit);
            if (n + u > INFO_CHUNK) {
                chunk[n] = 0;
                if (!r.addf("FDI,1,%s,%s", key, chunk)) break;
                sent = true;
                n = 0;
            }
            std::memcpy(chunk + n, unit, u);
            n += u;
        }
        chunk[n] = 0;
        if (n || !sent) r.addf("FDI,1,%s,%s", key, chunk);
    }
    r.release();
    ack(r, "INFO", nullptr);
}

void base64(const uint8_t* in, uint32_t n, char* out) {
    static const char ABC[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint32_t o = 0;
    for (uint32_t i = 0; i < n; i += 3) {
        uint32_t v = uint32_t(in[i]) << 16 | (i + 1 < n ? uint32_t(in[i + 1]) << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = ABC[v >> 18 & 63];
        out[o++] = ABC[v >> 12 & 63];
        out[o++] = i + 1 < n ? ABC[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? ABC[v & 63] : '=';
    }
    out[o] = 0;
}

void cover(Duo& duo, unsigned drive, const sentence::Parsed& p, Reply& r) {
    size_t i = besideImage(duo, drive, p, r, "COVER", ImageList::Kind::Cover);
    if (i == duo.imageCount()) return;
    uint32_t size = duo.beside(i, ImageList::Kind::Cover).size;
    uint32_t offset = p.count > 4 ? uint32_t(std::strtoul(Field(p, 4).text, nullptr, 10)) : 0;
    if (offset >= size) {
        r.addf("FDB,1,%lu,%lu,", static_cast<unsigned long>(size), static_cast<unsigned long>(size));
        return ack(r, "COVER", nullptr);
    }
    static uint8_t bytes[COVER_LINE * COVER_LINES];  // off core 0's stack
    uint32_t want = size - offset < sizeof bytes ? size - offset : uint32_t(sizeof bytes), got = 0;
    const char* why = duo.readBeside(i, ImageList::Kind::Cover, offset, bytes, want, got);
    if (why) return ack(r, "COVER", why);
    r.reserve(ACK_ROOM);
    for (uint32_t at = 0; at < got; at += COVER_LINE) {
        char text[COVER_LINE / 3 * 4 + 1];
        base64(bytes + at, got - at < COVER_LINE ? got - at : COVER_LINE, text);
        if (!r.addf("FDB,1,%lu,%lu,%s", static_cast<unsigned long>(offset + at), static_cast<unsigned long>(size), text))
            break;
    }
    r.release();
    ack(r, "COVER", nullptr);
}

// ---- a file for the card, from SynthWifi's pages ---------------------------

// Hex digits (1-8) to a number.
bool hex(const sentence::Parsed& p, size_t i, uint32_t& out) {
    if (i >= p.count || !p.len[i] || p.len[i] > 8) return false;
    out = 0;
    for (size_t c = 0; c < p.len[i]; ++c) {
        int d = sentence::hexDigit(p.field[i][c]);
        if (d < 0) return false;
        out = out << 4 | uint32_t(d);
    }
    return true;
}

int base64Digit(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    return c == '+' ? 62 : c == '/' ? 63 : -1;
}

// Base64 with its padding, into `out` (room `cap`): how many bytes, or -1.
int unbase64(const char* in, size_t n, uint8_t* out, size_t cap) {
    if (!n || n % 4) return -1;
    size_t pad = in[n - 1] != '=' ? 0 : in[n - 2] != '=' ? 1 : 2;
    size_t bytes = n / 4 * 3 - pad;
    if (bytes > cap) return -1;
    size_t o = 0;
    for (size_t i = 0; i < n; i += 4) {
        uint32_t v = 0;
        for (size_t k = 0; k < 4; ++k) {
            int d = i + k >= n - pad ? 0 : base64Digit(in[i + k]);
            if (d < 0) return -1;
            v = v << 6 | uint32_t(d);
        }
        for (int shift = 16; shift >= 0 && o < bytes; shift -= 8) out[o++] = uint8_t(v >> shift);
    }
    return int(bytes);
}

void put(Duo& duo, unsigned drive, const sentence::Parsed& p, Reply& r, const char* what) {
    if (drive != LINK) return ack(r, what, "link");  // it writes the card: not in the middle of the PC's write
    long size;
    uint32_t v = 0;
    if (p.is(2, "PUT")) {
        if (p.count < 6 || p.len[3] >= ImageList::NAME) return ack(r, what, "name");
        if (!number(p, 4, size) || size <= 0) return ack(r, what, "size");
        if (p.count > 6 && !hex(p, 6, v)) return ack(r, what, "value");
        return ack(r, what, duo.putStart(Field(p, 3).text, uint32_t(size), p.is(5, "over"), v));
    }
    if (p.is(2, "END")) return ack(r, what, hex(p, 3, v) ? duo.putEnd(v) : "value");
    static uint8_t bytes[Upload::PIECE_MAX];  // off core 0's stack
    long offset;
    if (!number(p, 3, offset) || offset < 0) return ack(r, what, "offset");
    int n = p.count == 5 ? unbase64(p.field[4], p.len[4], bytes, sizeof bytes) : -1;
    if (n <= 0) return ack(r, what, "base64");
    if (const char* why = duo.putData(uint32_t(offset), bytes, uint32_t(n))) return ack(r, what, why);
    r.addf("FDK,1,%s,OK,%lu", what, static_cast<unsigned long>(duo.putNext()));
}

void change(Duo& duo, unsigned drive, const sentence::Parsed& p, Reply& r) {
    Field what(p, 2);
    if (p.is(2, "INSERT")) {
        int d = driveByLetter(duo, p, 3);
        if (d < 0) return ack(r, what.text, "nodrive");
        size_t image = findImage(duo, Field(p, 4).text);
        if (image == duo.imageCount()) return ack(r, what.text, "notfound");
        return ack(r, what.text, duo.insert(unsigned(d), image, drive));
    }
    if (p.is(2, "EJECT")) {
        int d = driveByLetter(duo, p, 3);
        if (d < 0) return ack(r, what.text, "nodrive");
        return ack(r, what.text, duo.eject(unsigned(d), drive));
    }
    long v;
    if (p.is(2, "PACK")) {
        if (!number(p, 3, v) || v < 0 || size_t(v) >= duo.packCount()) return ack(r, what.text, "range");
        return ack(r, what.text, duo.setPack(size_t(v)));
    }
    if (p.is(2, "VOL")) {
        if (!number(p, 3, v) || v < 0 || v > 100) return ack(r, what.text, "range");
        return ack(r, what.text, duo.setVolume(int(v)));
    }
    if (p.is(2, "PUT") || p.is(2, "DATA") || p.is(2, "END")) return put(duo, drive, p, r, what.text);
    if (p.is(2, "PREVIEW")) return ack(r, what.text, duo.preview());
    if (p.is(2, "SET")) {
        if (p.count < 5) return ack(r, what.text, "value");
        // A value with commas in (`drive` = `a,b`) arrives as several fields: joined again.
        char value[72] = "";
        for (size_t i = 4; i < p.count; ++i) {
            if (i > 4) std::strncat(value, ",", sizeof value - std::strlen(value) - 1);
            std::strncat(value, Field(p, i).text, sizeof value - std::strlen(value) - 1);
        }
        return ack(r, what.text, duo.set(Field(p, 3).text, value));
    }
    ack(r, what.text, "unknown");
}

}  // namespace

uint32_t answer(Duo& duo, unsigned drive, const char* request, uint32_t n, char* out, uint32_t cap) {
    Reply r(out, cap);
    sentence::Parsed p;
    // The request may carry more than one line (version 1 sends one): the first is taken.
    const void* nl = std::memchr(request, '\n', n);
    uint32_t line = nl ? uint32_t(static_cast<const char*>(nl) - request) : n;
    if (!sentence::parse(request, line, p) || p.count < 3 || !p.is(1, "1")) {
        ack(r, "REQUEST", "invalid");
        return r.len();
    }
    if (p.is(0, "FDQ")) {
        if (p.is(2, "STATUS"))
            status(duo, drive, r);
        else if (p.is(2, "FILES"))
            files(duo, p, r);
        else if (p.is(2, "PACKS"))
            packs(duo, r);
        else if (p.is(2, "SETTINGS"))
            settingsList(duo, r);
        else if (p.is(2, "INFO"))
            info(duo, drive, p, r);
        else if (p.is(2, "COVER"))
            cover(duo, drive, p, r);
        else
            ack(r, Field(p, 2).text, "unknown");
    } else if (p.is(0, "FDC")) {
        change(duo, drive, p, r);
    } else {
        ack(r, Field(p, 0).text, "unknown");
    }
    return r.len();
}

void describe(const ibm::Format& fmt, char* out, size_t cap) {
    if (fmt.encoding == ibm::ENCODING_RAW) {
        std::snprintf(out, cap, "flux %u rpm", unsigned(fmt.rpm));
        return;
    }
    if (fmt.encoding == ibm::ENCODING_AMIGA) {
        std::snprintf(out, cap, "Amiga %s", fmt.rate >= 500000 ? "HD" : "DD");
        return;
    }
    uint32_t bytes = 0;
    for (uint8_t c = 0; c < fmt.cyls; ++c)
        for (uint8_t h = 0; h < fmt.heads; ++h) bytes += fmt.track(c, h).dataBytes();
    std::snprintf(out, cap, "%u KB %s %u rpm", unsigned(bytes / 1024), fmt.kinds[0].fm ? "FM" : "MFM",
                  unsigned(fmt.rpm));
}

char imageKind(const char* name) {
    if (ImageList::hfeName(name)) return 'H';
    if (ImageList::adfName(name)) return 'A';
    return 'I';
}

}  // namespace duo
