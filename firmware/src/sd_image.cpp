#include "sd_image.h"

#include <Arduino.h>
#include <SPI.h>
#include <SdFat.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "config.h"
#include "amiga_track.h"
#include "hfe.h"
#include "img_cfg.h"
#include "settings.h"
#include "wav.h"

namespace sd_image {

static SdFs s_sd;
static ImageList s_images;
static PackList s_packs;
static int16_t* s_pool = nullptr;  // the loaded pack's samples
// IMG.CFG's text, kept from mount() for each open(): community files are a
// few KB.
constexpr size_t IMG_CFG_MAX = 8192;
static char* s_img_cfg = nullptr;
static size_t s_img_cfg_len = 0;

// An image's format: its IMG.CFG section if one matches, else its size.
// `report` prints why a matching section can't be used.
static bool formatOf(const char* name, uint32_t size, ibm::Format& out, bool report) {
    if (ImageList::adfName(name)) {  // an Amiga disk: DD (HD ADFs need a 150 RPM drive)
        if (size != amiga::ADF_BYTES) return false;
        out = ibm::amigaDD();
        return true;
    }
    if (s_img_cfg) {
        img_cfg::Match m = img_cfg::find(s_img_cfg, s_img_cfg_len, name, size, out);
        if (m.result == img_cfg::Result::Ok) return true;
        if (m.result != img_cfg::Result::NoMatch && report)
            Serial.printf("# IMG.CFG line %u, for %s: %s%s; going by its size\n", m.line, name,
                          m.result == img_cfg::Result::Unsupported ? "not supported yet: " : "", m.why);
    }
    return ibm::formatForSize(size, out);
}

// An open file on the card, for the HFE reader.
class CardFile : public hfe::File {
public:
    explicit CardFile(FsFile& f) : f_(f) {}
    bool read(uint32_t at, uint8_t* out, uint32_t n) override { return f_.seekSet(at) && f_.read(out, n) == int(n); }
    bool write(uint32_t at, const uint8_t* data, uint32_t n) override {
        return f_.seekSet(at) && f_.write(data, n) == n;
    }
    bool flush() override { return f_.sync(); }

private:
    FsFile& f_;
};

// A drive's open image: sectors (IMG, ADF), or a flux image (HFE).
class ImageSource : public TrackSource {
public:
    const ibm::Format& format() const override { return flux ? disk.format() : fmt; }
    bool readTrack(uint8_t cylinder, uint8_t head, uint8_t* out) override {
        if (flux) return disk.readTrack(cylinder, head, out);
        if (!hasTrack(fmt, cylinder, head)) return false;
        uint32_t n = fmt.trackDataBytes(cylinder, head);
        return file.seekSet(fmt.trackOffset(cylinder, head)) && file.read(out, n) == int(n);
    }
    void readCylinder(uint8_t cylinder, uint8_t* out0, uint8_t* out1, bool ok[2]) override {
        if (flux)
            disk.readCylinder(cylinder, out0, out1, ok);
        else
            TrackSource::readCylinder(cylinder, out0, out1, ok);
    }
    // Written through at once, and synced by flush() at the burst's end:
    // the card holds every sector before the live track shows it.
    bool writeSector(uint8_t cylinder, uint8_t head, uint8_t sector, const uint8_t* data) override {
        if (flux || !writable_ || !hasTrack(fmt, cylinder, head) || sector >= fmt.track(cylinder, head).sectors) return false;
        uint32_t n = fmt.track(cylinder, head).sectorBytes();
        return file.seekSet(fmt.trackOffset(cylinder, head) + sector * n) && file.write(data, n) == n;
    }
    bool flush() override { return file.sync(); }
    // A flux image's write: synced once it's all in.
    bool writeTrackBytes(uint8_t cylinder, uint8_t head, uint32_t at, const uint8_t* data, uint32_t n) override {
        return flux && disk.writeTrackBytes(cylinder, head, at, data, n);
    }
    bool writable() const override { return flux ? disk.writable() : writable_; }

    FsFile file;
    char name[ImageList::NAME] = "";
    bool writable_ = false;
    ibm::Format fmt = ibm::HD_1440;
    bool flux = false;
    CardFile card{file};
    hfe::Disk disk;
};

static ImageSource s_sources[bus::MAX_DRIVES];
static void (*s_between_reads)() = nullptr;

void setBetweenReads(void (*between)()) { s_between_reads = between; }

bool mount() {
    // The BB48R's slot, in SPI mode on SPI1. SdFat drives the chip select.
    SPI1.setRX(cfg::PIN_SD_MISO);
    SPI1.setTX(cfg::PIN_SD_MOSI);
    SPI1.setSCK(cfg::PIN_SD_SCK);
    if (!s_sd.begin(SdSpiConfig(cfg::PIN_SD_CS, DEDICATED_SPI, SD_SCK_MHZ(cfg::SD_SPI_MHZ), &SPI1))) return false;
    // IMG.CFG, for images that aren't PC ones.
    std::free(s_img_cfg);
    s_img_cfg = nullptr;
    s_img_cfg_len = 0;
    FsFile cfg;
    if (cfg.open("/IMG.CFG", O_RDONLY) || cfg.open("/FF/IMG.CFG", O_RDONLY)) {
        size_t size = size_t(cfg.fileSize());
        if (size > IMG_CFG_MAX) Serial.printf("# IMG.CFG is over %u bytes: only the start is read\n", unsigned(IMG_CFG_MAX));
        size_t n = size < IMG_CFG_MAX ? size : IMG_CFG_MAX;
        s_img_cfg = static_cast<char*>(std::malloc(n ? n : 1));
        int got = s_img_cfg ? cfg.read(s_img_cfg, n) : -1;
        s_img_cfg_len = got > 0 ? size_t(got) : 0;
        cfg.close();
    }
    s_images.clear();
    FsFile root, f;
    if (!root.open("/")) return false;
    while (f.openNext(&root, O_RDONLY)) {
        char name[ImageList::NAME];
        ibm::Format fmt;
        if (!f.isDir() && f.getName(name, sizeof name) && ImageList::imageName(name)) {
            bool ok;
            if (ImageList::hfeName(name)) {  // a flux image: by its header
                uint8_t block0[64];
                hfe::Header h;
                const char* why = f.read(block0, sizeof block0) == int(sizeof block0)
                                      ? hfe::parseHeader(block0, sizeof block0, h)
                                      : "can't read it";
                if (why) Serial.printf("# %s: %s\n", name, why);
                ok = !why;
            } else {
                ok = formatOf(name, uint32_t(f.fileSize()), fmt, true);
            }
            if (ok) s_images.add(name, uint32_t(f.fileSize()));
        }
        f.close();
    }
    // Then the files beside them: each image's cover (.PNG) and info (.TXT),
    // by the image's name less its extension (ImageList::addBeside).
    root.rewind();
    while (f.openNext(&root, O_RDONLY)) {
        char name[ImageList::NAME];
        ImageList::Kind kind;
        uint16_t date = 0, time = 0;
        if (!f.isDir() && f.getName(name, sizeof name) && ImageList::besideKind(name, kind) &&
            f.getModifyDateTime(&date, &time))
            s_images.addBeside(name, uint32_t(f.fileSize()), uint32_t(date) << 16 | time);
        f.close();
    }
    root.close();
    s_packs.clear();
    FsFile dir;
    if (dir.open("/samples")) {
        while (f.openNext(&dir, O_RDONLY)) {
            char name[PackList::NAME];
            if (f.isDir() && f.getName(name, sizeof name)) s_packs.add(name);
            f.close();
        }
        dir.close();
    }
    return true;
}

const PackList& packs() { return s_packs; }

size_t readSettings(char* out, size_t cap) {
    FsFile f;
    if (!f.open(settings::PATH, O_RDONLY)) return 0;
    int n = f.read(out, cap);
    f.close();
    return n > 0 ? size_t(n) : 0;
}

bool writeSettings(const char* text, size_t len) {
    FsFile f;
    if (!f.open(settings::PATH, O_WRONLY | O_CREAT | O_TRUNC)) return false;
    bool ok = f.write(text, len) == len;
    return f.close() && ok;
}

const ImageList& images() { return s_images; }

TrackSource* open(size_t index, unsigned drive) {
    if (index >= s_images.count() || drive >= bus::MAX_DRIVES) return nullptr;
    ImageSource& src = s_sources[drive];
    if (src.file.isOpen()) src.file.close();
    src.name[0] = 0;
    const char* name = s_images.name(index);
    if (!src.file.open(name, O_RDONLY)) return nullptr;
    // Writable unless the file is marked read-only (the card's way of
    // write-protecting a disk), or the other drive has it open.
    bool shared = false;
    for (unsigned d = 0; d < bus::MAX_DRIVES; ++d)
        shared = shared || (d != drive && s_sources[d].file.isOpen() && std::strcmp(s_sources[d].name, name) == 0);
    src.writable_ = false;
    if (!src.file.isReadOnly() && !shared) {
        src.file.close();
        src.writable_ = src.file.open(name, O_RDWR);
        if (!src.writable_ && !src.file.open(name, O_RDONLY)) return nullptr;
    }
    std::strcpy(src.name, name);
    src.flux = ImageList::hfeName(name);
    if (src.flux) {
        src.disk.between_reads = s_between_reads;
        if (const char* why = src.disk.open(src.card, src.writable_)) {
            Serial.printf("# %s: %s\n", name, why);
            return nullptr;
        }
        if (src.disk.variableRateTracks())
            Serial.printf("# %s: %u tracks change bit rate along them: served at one rate\n", name,
                          src.disk.variableRateTracks());
        if (src.disk.header().version == 3) Serial.printf("# %s: HFE v3, so read-only\n", name);
        return &src;
    }
    if (!formatOf(name, s_images.size(index), src.fmt, false)) return nullptr;
    return &src;
}

bool loadPack(synth::Pack& pack, size_t index, size_t max_bytes) {
    std::free(s_pool);  // the last pack's samples
    s_pool = nullptr;
    pack = synth::Pack{};
    // Never all the RAM: what's allocated after (a swap's, the bench's) must
    // still find some. A pack too big for what's left is cut short, as one
    // over max_bytes is. (0.25.0-dev.10 loaded a 159 KB pack before the
    // drives were made, and the drives' `new` then failed at power-on.)
    size_t free_heap = size_t(rp2040.getFreeHeap());
    size_t room = free_heap > cfg::SAMPLE_POOL_RESERVE_BYTES ? free_heap - cfg::SAMPLE_POOL_RESERVE_BYTES : 0;
    if (room < max_bytes) {
        Serial.printf("# sample pack: %u KB of RAM free, so at most %u KB of samples\n", unsigned(free_heap / 1024),
                      unsigned(room / 1024));
        max_bytes = room;
    }
    if (index >= s_packs.count()) return false;
    const char* best = s_packs.name(index);

    struct Sound {
        const char* file = nullptr;
        synth::Sample* slot = nullptr;
        uint32_t offset = 0;  // of the samples in the file
        size_t count = 0;     // samples to load (0: missing or unplayable)
    } sounds[synth::Pack::SOUNDS];
    for (int i = 0; i < synth::Pack::SOUNDS; ++i) sounds[i] = Sound{synth::Pack::NAMES[i], pack.slot(i)};
    auto path = [&](const Sound& s, char* out, size_t len) { std::snprintf(out, len, "/samples/%s/%s.wav", best, s.file); };

    // First pass: the headers, so the pool can be sized to the pack.
    static uint8_t header[cfg::WAV_HEADER_BYTES];
    size_t total = 0;
    for (Sound& s : sounds) {
        char p[ImageList::NAME * 2 + 24];
        path(s, p, sizeof p);
        FsFile f;
        if (!f.open(p, O_RDONLY)) continue;
        int n = f.read(header, sizeof header);
        WavInfo info;
        if (n > 0 && parseWavHeader(header, size_t(n), uint32_t(f.fileSize()), info) == WavError::Ok &&
            wavIsPlayable(info) && (!pack.rate || info.sampleRate == pack.rate)) {
            s.offset = info.dataOffset;
            s.count = info.dataBytes / 2;
            if ((total + s.count) * 2 > max_bytes) s.count = max_bytes / 2 - total;  // cut short to fit
            total += s.count;
            pack.rate = info.sampleRate;
        }
        f.close();
    }
    if (!total) return false;
    int16_t* pool = static_cast<int16_t*>(std::malloc(total * 2));
    if (!pool) {
        pack = synth::Pack{};
        return false;
    }
    s_pool = pool;

    // Second pass: the samples.
    size_t used = 0;
    for (Sound& s : sounds) {
        if (!s.count) continue;
        char p[ImageList::NAME * 2 + 24];
        path(s, p, sizeof p);
        FsFile f;
        if (f.open(p, O_RDONLY) && f.seekSet(s.offset) && f.read(pool + used, s.count * 2) == int(s.count * 2)) {
            *s.slot = synth::Sample{pool + used, uint32_t(s.count)};
            used += s.count;
        }
        f.close();
    }
    return pack.complete();
}

const char* name(unsigned drive) { return drive < bus::MAX_DRIVES ? s_sources[drive].name : ""; }

int readBeside(size_t index, ImageList::Kind kind, uint32_t offset, uint8_t* out, uint32_t cap) {
    if (index >= s_images.count()) return -1;
    // The image's name less its extension, then .png or .txt: FAT finds it in any case.
    char path[ImageList::NAME + 2] = "/";
    std::strncat(path, s_images.name(index), ImageList::NAME - 1);
    char* dot = std::strrchr(path, '.');
    if (!dot || size_t(dot - path) + 5 > sizeof path) return -1;
    std::strcpy(dot, kind == ImageList::Kind::Cover ? ".png" : ".txt");
    FsFile f;
    if (!f.open(path, O_RDONLY)) return -1;
    int n = f.seekSet(offset) ? f.read(out, cap) : -1;
    f.close();
    return n;
}

// ---- files from SynthWifi ----------------------------------------------------------

static int s_added = -1;

int takeAdded() {
    int at = s_added;
    s_added = -1;
    return at;
}

class CardStore final : public duo::Upload::Store {
public:
    const char* begin(const char* name, uint32_t size, bool over) override {
        if (file_.isOpen()) file_.close();  // one that never ended
        if (ImageList::imageName(name)) {
            // A sector image is known by its size (or IMG.CFG); a flux image
            // by its header, once it's in.
            ibm::Format fmt;
            if (!ImageList::hfeName(name) && !formatOf(name, size, fmt, false)) return "format";
            for (unsigned d = 0; d < bus::MAX_DRIVES; ++d)
                if (s_sources[d].file.isOpen() && strcasecmp(s_sources[d].name, name) == 0) return "inuse";
            if (s_images.full() && s_images.find(name) == s_images.count()) return "many";
        } else if (!s_images.hasImageFor(name)) {
            return "noimage";
        }
        FsFile old;
        if (old.open(name, O_RDONLY)) {
            bool dir = old.isDir(), read_only = old.isReadOnly();
            old.close();
            if (dir) return "name";
            if (!over) return "exists";
            if (read_only) return "readonly";
        }
        if (!file_.open(TEMP, O_RDWR | O_CREAT | O_TRUNC)) return "card";
        // In one run of clusters if there is one: an image loads fastest then.
        allocated_ = file_.preAllocate(size);
        std::strcpy(name_, name);
        return nullptr;
    }

    const char* write(const uint8_t* data, uint32_t n) override {
        if (file_.write(data, n) == n) return nullptr;
        file_.close();
        s_sd.remove(TEMP);
        return allocated_ ? "card" : "full";
    }

    const char* finish(uint32_t stamp) override {
        if (ImageList::hfeName(name_)) {
            uint8_t block0[64];
            hfe::Header h;
            if (!file_.seekSet(0) || file_.read(block0, sizeof block0) != int(sizeof block0) ||
                hfe::parseHeader(block0, sizeof block0, h)) {
                file_.close();
                s_sd.remove(TEMP);
                return "format";
            }
        }
        if (stamp) {  // the board has no clock: the browser's
            uint32_t date = stamp >> 16, time = stamp & 0xFFFF;
            file_.timestamp(T_WRITE, uint16_t(FS_YEAR(date)), FS_MONTH(date), FS_DAY(date), FS_HOUR(time),
                            FS_MINUTE(time), FS_SECOND(time));
        }
        uint32_t size = uint32_t(file_.fileSize());
        uint16_t date = 0, time = 0;
        file_.getModifyDateTime(&date, &time);
        if (!file_.close()) return "card";
        // One being replaced steps aside first, so there's always a whole file under one name or the other.
        s_sd.remove(ASIDE);
        bool replacing = s_sd.exists(name_);
        if (replacing && !s_sd.rename(name_, ASIDE)) return "card";
        if (!s_sd.rename(TEMP, name_)) {
            if (replacing) s_sd.rename(ASIDE, name_);
            return "card";
        }
        if (replacing) s_sd.remove(ASIDE);
        list(size, uint32_t(date) << 16 | time);
        Serial.printf("# SynthWifi sent %s, %lu bytes%s\n", name_, static_cast<unsigned long>(size),
                      replacing ? ", replacing it" : "");
        return nullptr;
    }

private:
    static constexpr const char* TEMP = "UPLOAD.TMP";
    static constexpr const char* ASIDE = "REPLACED.TMP";

    // The new file into images().
    void list(uint32_t size, uint32_t stamp) {
        if (!ImageList::imageName(name_)) {
            s_images.addBeside(name_, size, stamp);
            return;
        }
        size_t at = s_images.find(name_);
        if (at < s_images.count()) {
            s_images.replace(at, name_, size);
            return;
        }
        if (!s_images.add(name_, size)) return;
        s_added = int(s_images.find(name_));
        // A cover and info already on the card for it (another image's of the same name).
        for (const char* ext : {".PNG", ".TXT"}) {
            char beside[ImageList::NAME];
            std::strcpy(beside, name_);
            std::strcpy(std::strrchr(beside, '.'), ext);  // every image's extension is four characters
            FsFile f;
            uint16_t date = 0, time = 0;
            if (f.open(beside, O_RDONLY) && !f.isDir() && f.getModifyDateTime(&date, &time))
                s_images.addBeside(beside, uint32_t(f.fileSize()), uint32_t(date) << 16 | time);
            f.close();
        }
    }

    FsFile file_;
    char name_[ImageList::NAME] = "";
    bool allocated_ = false;
};

static CardStore s_store;
duo::Upload::Store& uploads() { return s_store; }

bool contiguous(unsigned drive) { return drive < bus::MAX_DRIVES && s_sources[drive].file.isContiguous(); }

}  // namespace sd_image
