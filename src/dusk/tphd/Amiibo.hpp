#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// TPHD amiibo support. The Wii U reads amiibo through nn::nfp from a worker thread (RPX
// "AmiiboInterfaceThread", 0x02002d24 / 0x020025d0). Here the tags are the user's own .bin dumps
// (folder set in backend.amiiboPath, with their own key_retail.bin): "touching" an amiibo is picking
// one in a list, and the requests of the game run the same steps as the RPX worker on that file.
namespace dusk::tphd::amiibo {

// Character kinds of the RPX table 0x10000140 (character id 0x0100..0x0103 -> 1..4, other -> 5).
enum Type : uint8_t {
    TYPE_NONE = 0,
    TYPE_LINK = 1,         // Link, Toon Link (0x0100)
    TYPE_ZELDA = 2,        // Zelda, Sheik (0x0101)
    TYPE_GANONDORF = 3,    // 0x0102
    TYPE_WOLF_LINK = 4,    // 0x0103
    TYPE_UNSUPPORTED = 5,
};

// Requests of the RPX interface (0x02002f9c argument): 2 stop detection, 3 read the tag, 4 read
// the TPHD application area, 5 write it.
enum Mode : int {
    MODE_NONE = 0,
    MODE_STOP = 2,
    MODE_IDENTIFY = 3,
    MODE_READ = 4,
    MODE_WRITE = 5,
};

// Status of the last request (RPX 0x100d3b10 / 0x0200308c): busy, waiting for a tag, done, failed.
enum Status : int {
    STATUS_IDLE = 0,
    STATUS_WAITING = 1,
    STATUS_DONE = 2,
    STATUS_FAILED = 3,
};

// nn::nfp result codes the game checks (module 0x1b descriptions, ranges of 0x02004100 and the
// worker) and the TPHD own codes 0xa7e0000x.
constexpr uint32_t kResultOk = 0;
constexpr uint32_t kResultNotWolfLink = 0xa7e00002;    // modes 4 / 5 with another amiibo
constexpr uint32_t kResultUnsupported = 0xa7e00001;    // not an amiibo of the table
constexpr uint32_t kResultWrongTag = 0xa1b11d00;       // write: not the tag of the read
constexpr uint32_t kResultNoAppArea = 0xa1b10400;      // OpenApplicationArea: no area [0x10400,0x108ff]
constexpr uint32_t kResultOtherAppArea = 0xa1b11300;   // area of another game, msg 0x5fe [0x11300,0x11800)
constexpr uint32_t kResultCorrupted = 0xa1b0ff00;      // HMAC mismatch, msg 0x5fc [0xff00,0x10400)
constexpr uint32_t kResultWriteFailed = 0xa1b3e880;    // msg 0x607 [0x3e880,0x3ea80)

constexpr uint32_t kAccessId = 0x1019c800;  // TPHD application area id
constexpr size_t kAppAreaSize = 0x34;

// nn::nfp::TagInfo head: id size and the 7-byte UID (the game compares size + 10 bytes, 0x0200248c).
struct TagInfo {
    uint8_t idSize = 0;
    uint8_t id[10] = {};
    uint8_t pad[0x54 - 11] = {};
};
static_assert(sizeof(TagInfo) == 0x54);

// nn::nfp::CommonInfo: 0x06 character id (3 bytes), 0x09 series, 0x0a model number, 0x0c type.
struct CommonInfo {
    uint8_t data[0x40] = {};
};

// nn::nfp::RegisterInfo: owner Mii (0x60), nickname UTF-16 (0x16 at 0x60).
struct RegisterInfo {
    uint8_t data[0xa8] = {};
};

struct TagFile {
    std::filesystem::path path;
    std::string name;  // file name without .bin
    Type type = TYPE_NONE;
};

// Folder of the dumps and its key_retail.bin.
std::filesystem::path folder();
bool keys_available();
std::vector<TagFile> list_tags();
// Whether the folder has dumps (rescanned at most every 2 s, cheap enough to call every frame).
bool has_tags();

// ---- RPX interface (0x02002e98 .. 0x02003198) -----------------------------------------------

// Starts a request (0x0200316c / 0x02003198 / 0x020031ec). For MODE_WRITE `data` is the 0x34-byte
// area, written to the tag read last (same UID required, error 0xa1b11d00 otherwise).
void request(Mode mode, const uint8_t* data = nullptr);
Mode current_mode();
Status status();
uint32_t result();
bool tag_present();
Type type();
bool registered();                  // GetNfpRegisterInfo succeeded (owner set)
const TagInfo& tag_info();          // 0x02003100
const CommonInfo& common_info();    // 0x0200310c
const RegisterInfo& register_info();  // 0x02003130
uint8_t* app_area();                // 0x02003148: 0x34 bytes
// The tag a MODE_WRITE must go to (0x02004d30 mask 2: the TagInfo head, 0x20 bytes).
void set_write_target(const uint8_t* tagInfo);

// The user picked a dump while a request was waiting: runs it (0x020025d0 steps).
void touch(const TagFile& tag);

// Erases the TPHD data of a Wolf Link dump: the application area goes back to the state the
// game creates (0x02002174: zeros, create info 0xffffffff), i.e. no hearts and no record.
// Returns an empty string on success, else the reason.
std::string erase_tphd_data(const TagFile& tag);
// Lists the Wolf Link dumps and erases the picked one after a confirmation.
bool open_erase_picker();

// ---- Effects of the other amiibo (RPX 0x029bb214) -------------------------------------------

// RPX 0x02aa74f4 on the file table 0x10145ca0 (10 x {OSTime, TagInfo head 11 bytes}): an amiibo
// works once per calendar day, at most 10 different ones a day. Returns 0 (allowed; with `record`
// the use is stored), 1 (this amiibo was already used today) or 2 (10 amiibo used today).
// PC: the GC save has no room for the table, it is kept per file slot in the amiibo folder.
int daily_use(const TagInfo& tag, int fileSlot, bool record);

// RPX 0x02905110 / 0x0290511c (0x1016399f): Ganondorf amiibo, Link takes double damage (0x02905130)
// and the hearts turn blue (0x02a25c88). Not saved: cleared on the title screen, a file load and
// the game over.
void set_ganondorf(bool on);
bool ganondorf_active();
// 0x02905130 (Ganondorf part): the damage given to it is doubled while the amiibo is active.
inline float ganondorf_damage(float d) {
    return ganondorf_active() ? d + d : d;
}

// Opens the list of dumps; picking one calls touch(). False when there is no dump to list.
bool open_picker();
bool picker_open();

}  // namespace dusk::tphd::amiibo
