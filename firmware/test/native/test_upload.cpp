// A file sent to the card over SynthWifi's link (duo_upload.h): whole and
// checked before it takes its name, with a repeated piece taken once.
#include <cstdint>
#include <cstring>
#include <map>
#include <string>

#include "check.h"
#include "duo_upload.h"
#include "ui.h"

namespace {

class FakeStore : public duo::Upload::Store {
public:
    const char* begin(const char* name, uint32_t, bool over) override {
        if (files.count(name) && !over) return "exists";
        name_ = name;
        temp.clear();
        return nullptr;
    }
    const char* write(const uint8_t* data, uint32_t n) override {
        if (full) return "full";
        temp.append(reinterpret_cast<const char*>(data), n);
        ++writes;
        return nullptr;
    }
    const char* finish(uint32_t s) override {
        files[name_] = temp;
        stamp = s;
        ++finishes;
        return nullptr;
    }
    std::map<std::string, std::string> files;
    std::string temp, name_;
    bool full = false;
    unsigned writes = 0, finishes = 0;
    uint32_t stamp = 0;
};

const uint8_t* bytes(const std::string& s) { return reinterpret_cast<const uint8_t*>(s.data()); }
std::string why(const char* w) { return w ? w : "ok"; }

TEST(test_upload_crc32) {
    CHECK_EQ(duo::crc32(0, bytes("123456789"), 9), 0xCBF43926u);  // the standard check value
    CHECK_EQ(duo::crc32(duo::crc32(0, bytes("1234"), 4), bytes("56789"), 5), 0xCBF43926u);
}

TEST(test_upload_names) {
    for (const char* ok : {"GAME.IMG", "game.adf", "A Game (1990).hfe", "GAME.PNG", "GAME.TXT", "x.dsk", "x.ima"})
        CHECK(duo::uploadName(ok));
    for (const char* bad : {"", "GAME", ".IMG", "FDDSYNTH.CFG", "IMG.CFG", "../X.IMG", "samples/X.IMG", "A,B.IMG", "A*.IMG",
                            "$A.IMG", ".hidden.IMG", "caf\xC3\xA9.IMG", "A?.PNG", "X.EXE", "UPLOAD.TMP"})
        CHECK(!duo::uploadName(bad));
    CHECK(!duo::uploadName((std::string(61, 'A') + ".IMG").c_str()));
}

TEST(test_upload_whole_file) {
    FakeStore s;
    duo::Upload u(s);
    std::string file(2000, 'x');
    CHECK_STR(why(u.start("A.IMG", 2000, false, 0x5B9F1234)), "ok");
    CHECK_STR(why(u.data(0, bytes(file), 768)), "ok");
    CHECK_STR(why(u.data(0, bytes(file), 768)), "ok");  // its reply wasn't heard: sent again
    CHECK_EQ(s.writes, 1u);
    CHECK_EQ(u.next(), 768u);
    CHECK_STR(why(u.data(1536, bytes(file), 464)), "offset");  // a piece missing
    CHECK_STR(why(u.data(768, bytes(file), 768)), "ok");
    CHECK_STR(why(u.end(0)), "short");
    CHECK_STR(why(u.data(1536, bytes(file), 465)), "size");  // past the end
    CHECK_STR(why(u.data(1536, bytes(file), 464)), "ok");
    CHECK(s.files.empty());  // not until it's checked
    uint32_t crc = duo::crc32(0, bytes(file), file.size());
    CHECK_STR(why(u.end(crc)), "ok");
    CHECK_STR(why(u.end(crc)), "ok");  // again
    CHECK_EQ(s.finishes, 1u);
    CHECK(s.files["A.IMG"] == file);
    CHECK_EQ(s.stamp, 0x5B9F1234u);
    CHECK_STR(why(u.data(0, bytes(file), 1)), "nofile");
    CHECK_STR(why(u.start("A.IMG", 2000, false, 0)), "exists");
    CHECK_STR(why(u.start("A.IMG", 2000, true, 0)), "ok");
}

TEST(test_upload_damaged_file_leaves_the_card) {
    FakeStore s;
    s.files["A.IMG"] = "old";
    duo::Upload u(s);
    u.start("A.IMG", 3, true, 0);
    u.data(0, bytes("new"), 3);
    CHECK_STR(why(u.end(1)), "crc");
    CHECK_STR(why(u.end(1)), "nofile");
    CHECK(s.files["A.IMG"] == "old");
    u.start("A.IMG", 3, true, 0);
    s.full = true;
    CHECK_STR(why(u.data(0, bytes("new"), 3)), "full");
    CHECK_STR(why(u.data(0, bytes("new"), 3)), "nofile");
}

TEST(test_upload_sizes) {
    FakeStore s;
    duo::Upload u(s);
    CHECK_STR(why(u.start("A.IMG", 0, false, 0)), "size");
    CHECK_STR(why(u.start("A.IMG", 8 * 1024 * 1024 + 1, false, 0)), "size");
    CHECK_STR(why(u.start("A.PNG", 256 * 1024 + 1, false, 0)), "size");
    CHECK_STR(why(u.start("A.TXT", 1537, false, 0)), "size");
    CHECK_STR(why(u.start("A.TXT", 1536, false, 0)), "ok");
    CHECK_STR(why(u.start("CONFIG.SYS", 10, false, 0)), "name");
}

// An image added while someone has the panel's disk list open: the row they're on stays theirs.
TEST(test_panel_list_follows_an_added_image) {
    static ImageList list;
    list.add("B.IMG", 1474560);
    list.add("C.IMG", 1474560);
    ui::Status st;
    st.images = &list;
    st.image = 0;
    ui::Model m;
    m.input(ui::Input::Press, st, 0);
    CHECK(m.screen() == ui::Screen::Disks);
    m.input(ui::Input::TurnDown, st, 1);
    CHECK_EQ(m.selection(), 1u);
    list.add("A.IMG", 1474560);
    m.imageAdded(list.find("A.IMG"));
    CHECK_STR(list.name(m.selection()), "C.IMG");
    list.add("D.IMG", 1474560);
    m.imageAdded(list.find("D.IMG"));
    CHECK_STR(list.name(m.selection()), "C.IMG");
}

}  // namespace

void runUploadTests() {
    RUN(test_upload_crc32);
    RUN(test_upload_names);
    RUN(test_upload_whole_file);
    RUN(test_upload_damaged_file_leaves_the_card);
    RUN(test_upload_sizes);
    RUN(test_panel_list_follows_an_added_image);
}
