#include "Amiibo.hpp"

#include "AmiiboCrypto.hpp"

#include "dusk/settings.h"
#include "dusk/ui/modal.hpp"
#include "dusk/ui/ui.hpp"

#include <borealis/log.hpp>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>

namespace dusk::tphd::amiibo {
namespace {

constexpr borealis::Log AmiiboLog{"dusk::tphd::amiibo"};

using Plain = std::array<uint8_t, kDataSize>;
using Raw = std::array<uint8_t, kTagSize>;

struct State {
    Mode mode = MODE_NONE;
    Status status = STATUS_IDLE;
    uint32_t result = kResultOk;
    bool tagPresent = false;
    Type type = TYPE_NONE;
    bool registered = false;
    TagInfo tagInfo;
    CommonInfo commonInfo;
    RegisterInfo registerInfo;
    uint8_t appArea[kAppAreaSize] = {};
    uint8_t writeArea[kAppAreaSize] = {};
    bool pickerOpen = false;
};

State& state() {
    static State s;
    return s;
}

Type classify(uint16_t characterId) {
    // RPX 0x0200257c with the table 0x10000140 = {1, 2, 3, 4}.
    if (characterId < 0x100 || characterId > 0x103) {
        return TYPE_UNSUPPORTED;
    }
    return static_cast<Type>(characterId - 0x100 + 1);
}

std::optional<std::vector<uint8_t>> read_file(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return std::nullopt;
    }
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}

std::optional<Keys> load_user_keys() {
    const auto file = read_file(folder() / "key_retail.bin");
    Keys keys;
    if (!file || !load_keys(*file, keys)) {
        return std::nullopt;
    }
    return keys;
}

void put_be16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v >> 8);
    p[1] = static_cast<uint8_t>(v);
}

uint16_t get_be16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] << 8 | p[1]);
}

void put_be32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v >> 24);
    p[1] = static_cast<uint8_t>(v >> 16);
    p[2] = static_cast<uint8_t>(v >> 8);
    p[3] = static_cast<uint8_t>(v);
}

uint32_t get_be32(const uint8_t* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

void finish(uint32_t result) {
    auto& s = state();
    s.result = result;
    s.status = (result & 0x80000000) != 0 ? STATUS_FAILED : STATUS_DONE;
}

// Writes the tag back: packs (signs) it again, keeps a one-time backup of the original dump.
bool save_tag(const std::filesystem::path& path, const Keys& keys, const Plain& plain, Raw raw) {
    pack(keys, plain, raw);
    std::error_code ec;
    auto backup = path;
    backup += ".bak";
    if (!std::filesystem::exists(backup, ec)) {
        std::filesystem::copy_file(path, backup, ec);
    }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) {
        return false;
    }
    f.write(reinterpret_cast<const char*>(raw.data()), raw.size());
    return f.good();
}

// A flush of nn::nfp: the tag write counter (also part of the key seed) goes up.
void bump_write_counter(Plain& plain) {
    put_be16(&plain[0x029], static_cast<uint16_t>(get_be16(&plain[0x029]) + 1));
}

}  // namespace

std::filesystem::path folder() {
    return std::filesystem::path(getSettings().backend.amiiboPath.getValue());
}

bool keys_available() {
    return load_user_keys().has_value();
}

std::vector<TagFile> list_tags() {
    std::vector<TagFile> tags;
    std::error_code ec;
    const auto dir = folder();
    if (dir.empty() || !std::filesystem::is_directory(dir, ec)) {
        return tags;
    }
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".bin" ||
            entry.file_size(ec) != kTagSize)
        {
            continue;
        }
        const auto raw = read_file(entry.path());
        if (!raw) {
            continue;
        }
        TagFile tag;
        tag.path = entry.path();
        tag.name = entry.path().stem().string();
        // Model info is not encrypted: character id at tag 0x54.
        tag.type = classify(get_be16(raw->data() + 0x54));
        tags.push_back(std::move(tag));
    }
    std::ranges::sort(tags, {}, &TagFile::name);
    return tags;
}

bool has_tags() {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point s_next{};
    static bool s_has = false;
    const auto now = Clock::now();
    if (now >= s_next) {
        s_has = !list_tags().empty();
        s_next = now + std::chrono::seconds(2);
    }
    return s_has;
}

void request(Mode mode, const uint8_t* data) {
    auto& s = state();
    s.mode = mode;
    if (mode == MODE_STOP || mode == MODE_NONE) {
        s.status = STATUS_IDLE;
        s.tagPresent = false;
        return;
    }
    if (mode == MODE_READ) {
        // RPX 0x02003198: the area starts as "no data" (0x02002174: zeros, 0x10..0x13 = 0xff).
        std::memset(s.appArea, 0, sizeof(s.appArea));
        std::memset(s.appArea + 0x10, 0xff, 4);
    }
    if (mode == MODE_WRITE && data != nullptr) {
        std::memcpy(s.writeArea, data, kAppAreaSize);
    }
    if (mode == MODE_READ || mode == MODE_WRITE) {
        s.registered = false;
        s.type = TYPE_NONE;
    }
    s.status = STATUS_WAITING;
    s.result = kResultOk;
}

Mode current_mode() { return state().mode; }
Status status() { return state().status; }
uint32_t result() { return state().result; }
bool tag_present() { return state().tagPresent; }
Type type() { return state().type; }
bool registered() { return state().registered; }
const TagInfo& tag_info() { return state().tagInfo; }
const CommonInfo& common_info() { return state().commonInfo; }
const RegisterInfo& register_info() { return state().registerInfo; }
uint8_t* app_area() { return state().appArea; }

void set_write_target(const uint8_t* tagInfo) {
    if (tagInfo != nullptr && tagInfo[0] != 0) {
        std::memcpy(&state().tagInfo, tagInfo, 0x20);
    }
}

void touch(const TagFile& tag) {
    auto& s = state();
    if (s.status != STATUS_WAITING) {
        return;
    }
    s.tagPresent = true;
    const Mode mode = s.mode;

    // GetTagInfo: the UID of the dump (bytes 0..2 + 4..7 of the tag).
    const auto rawFile = read_file(tag.path);
    if (!rawFile || rawFile->size() != kTagSize) {
        finish(kResultCorrupted);
        return;
    }
    Raw raw;
    std::copy(rawFile->begin(), rawFile->end(), raw.begin());
    TagInfo info;
    info.idSize = 7;
    std::memcpy(info.id, raw.data(), 3);
    std::memcpy(info.id + 3, raw.data() + 4, 4);

    // Write: only to the tag the request was made for (0x020025d0 mode 5, 0xa1b11d00).
    if (mode == MODE_WRITE && s.tagInfo.idSize != 0 &&
        (s.tagInfo.idSize != info.idSize || std::memcmp(s.tagInfo.id, info.id, 10) != 0))
    {
        finish(kResultWrongTag);
        return;
    }
    s.tagInfo = info;

    // Mount: decrypt with the user's keys.
    const auto keys = load_user_keys();
    Plain plain;
    if (!keys || !unpack(*keys, std::span<const uint8_t, kTagSize>(raw), plain)) {
        AmiiboLog.warn("{}: {}", tag.path.string(),
                       keys ? "signature mismatch (wrong keys or damaged dump)" : "key_retail.bin missing");
        finish(kResultCorrupted);
        return;
    }

    // GetNfpCommonInfo: character id, series, model, type (model info at internal 0x1dc).
    std::memset(s.commonInfo.data, 0, sizeof(s.commonInfo.data));
    put_be16(&s.commonInfo.data[0x04], get_be16(&plain[0x029]));
    std::memcpy(&s.commonInfo.data[0x06], &plain[kModelInfo], 8);
    put_be16(&s.commonInfo.data[0x0e], static_cast<uint16_t>(kAppDataSize));
    s.type = classify(get_be16(&plain[kModelInfo]));
    if (s.type == TYPE_UNSUPPORTED) {
        finish(kResultUnsupported);
        return;
    }
    if (mode != MODE_READ && mode != MODE_WRITE) {
        finish(kResultOk);
        return;
    }
    if (s.type != TYPE_WOLF_LINK) {
        finish(kResultNotWolfLink);
        return;
    }

    // GetNfpRegisterInfo. There is no amiibo settings applet: an amiibo without an owner counts
    // as registered (as in Cemu) and its nickname is the file name.
    std::memset(s.registerInfo.data, 0, sizeof(s.registerInfo.data));
    if ((plain[kSettingsFlags] & 0x10) != 0) {
        std::memcpy(&s.registerInfo.data[0x00], &plain[0x04c], 0x60);
        for (int i = 0; i < 10; i++) {
            // nn::nfp nickname is UTF-16 (big endian on the Wii U, as in the tag).
            s.registerInfo.data[0x60 + i * 2] = plain[kNickname + i * 2];
            s.registerInfo.data[0x61 + i * 2] = plain[kNickname + i * 2 + 1];
        }
    } else {
        for (size_t i = 0; i < 10 && i < tag.name.size(); i++) {
            s.registerInfo.data[0x61 + i * 2] = static_cast<uint8_t>(tag.name[i]);
        }
    }
    s.registered = true;

    // OpenApplicationArea(0x1019c800).
    const bool hasArea = (plain[kSettingsFlags] & 0x20) != 0;
    const bool ours = hasArea && get_be32(&plain[kAppId]) == kAccessId;
    if (hasArea && !ours) {
        finish(kResultOtherAppArea);
        return;
    }

    if (mode == MODE_READ) {
        if (ours) {
            std::memcpy(s.appArea, &plain[kAppData], kAppAreaSize);
        }
        // No area: the read still succeeds with the "no data" area (0x02002be4).
        finish(kResultOk);
        return;
    }

    // Write. CreateApplicationArea when there is none (title id, access id, flags).
    if (!ours) {
        std::memset(&plain[kAppData], 0, kAppDataSize);
        std::memset(&plain[kAppData + 0x10], 0xff, 4);  // the create info data (0x02002174)
        static const uint8_t kTitleId[8] = {0x00, 0x05, 0x00, 0x00, 0x10, 0x19, 0xe6, 0x00};
        std::memcpy(&plain[0x0ac], kTitleId, 8);
        put_be32(&plain[kAppId], kAccessId);
        plain[kSettingsFlags] |= 0x20;
    }
    std::memcpy(&plain[kAppData], s.writeArea, kAppAreaSize);
    put_be16(&plain[kAppWriteCounter], static_cast<uint16_t>(get_be16(&plain[kAppWriteCounter]) + 1));
    bump_write_counter(plain);
    if (!save_tag(tag.path, *keys, plain, raw)) {
        finish(kResultWriteFailed);
        return;
    }
    std::memcpy(s.appArea, s.writeArea, kAppAreaSize);
    AmiiboLog.info("{}: TPHD data written", tag.path.string());
    finish(kResultOk);
}

std::string erase_tphd_data(const TagFile& tag) {
    const auto rawFile = read_file(tag.path);
    if (!rawFile || rawFile->size() != kTagSize) {
        return "The file is not a 540-byte amiibo dump.";
    }
    Raw raw;
    std::copy(rawFile->begin(), rawFile->end(), raw.begin());
    const auto keys = load_user_keys();
    if (!keys) {
        return "key_retail.bin is missing.";
    }
    Plain plain;
    if (!unpack(*keys, std::span<const uint8_t, kTagSize>(raw), plain)) {
        return "Signature mismatch (wrong keys or damaged dump).";
    }
    if (classify(get_be16(&plain[kModelInfo])) != TYPE_WOLF_LINK) {
        return "This amiibo is not Wolf Link.";
    }
    const bool hasArea = (plain[kSettingsFlags] & 0x20) != 0;
    if (!hasArea) {
        return "";  // never written by TPHD: nothing to erase
    }
    if (get_be32(&plain[kAppId]) != kAccessId) {
        return "The application data belongs to another game.";
    }
    std::memset(&plain[kAppData], 0, kAppDataSize);
    std::memset(&plain[kAppData + 0x10], 0xff, 4);
    put_be16(&plain[kAppWriteCounter], static_cast<uint16_t>(get_be16(&plain[kAppWriteCounter]) + 1));
    bump_write_counter(plain);
    if (!save_tag(tag.path, *keys, plain, raw)) {
        return "The file could not be written.";
    }
    auto& s = state();
    if (s.tagInfo.idSize == 7 && std::memcmp(s.tagInfo.id, raw.data(), 3) == 0 &&
        std::memcmp(s.tagInfo.id + 3, raw.data() + 4, 4) == 0)
    {
        std::memset(s.appArea, 0, kAppAreaSize);
        std::memset(s.appArea + 0x10, 0xff, 4);
    }
    AmiiboLog.info("{}: TPHD data erased", tag.path.string());
    return "";
}

bool open_erase_picker() {
    std::vector<TagFile> wolves;
    for (const auto& tag : list_tags()) {
        if (tag.type == TYPE_WOLF_LINK) {
            wolves.push_back(tag);
        }
    }
    // Each modal gets the focus when it is pushed (as show_data_folder_error_modal does), so the
    // press that opened it does not reach the window below.
    auto push = [](ui::Modal::Props props) {
        ui::push_document(std::make_unique<ui::Modal>(std::move(props)));
        if (auto* doc = ui::top_document()) {
            doc->focus();
        }
    };
    auto result = [push](const std::string& title, const std::string& body) {
        push(ui::Modal::Props{
            .title = title,
            .bodyText = body,
            .actions = {{.label = "OK", .onPressed = [](ui::Modal& m) { m.pop(); }}},
            .onDismiss = [](ui::Modal& m) { m.pop(); },
        });
    };
    if (wolves.empty()) {
        result("Erase Wolf Link amiibo data", "There is no Wolf Link dump in the amiibo folder.");
        return false;
    }
    std::vector<ui::ModalAction> actions;
    for (const auto& tag : wolves) {
        actions.push_back({
            .label = tag.name,
            .onPressed =
                [tag, result, push](ui::Modal& modal) {
                    modal.pop();
                    auto done = std::make_shared<bool>(false);  // one erase per confirmation
                    push(ui::Modal::Props{
                        .title = "Erase " + tag.name + "?",
                        .bodyText = "Its Cave of Shadows hearts and floors are erased (a .bin.bak "
                                    "copy of the original dump is kept). This cannot be undone "
                                    "from the game.",
                        .actions =
                            {
                                {.label = "Erase",
                                 .onPressed =
                                     [tag, result, done](ui::Modal& m) {
                                         if (*done) {
                                             return;
                                         }
                                         *done = true;
                                         m.pop();
                                         const std::string err = erase_tphd_data(tag);
                                         result(err.empty() ? "Data erased" : "Could not erase",
                                                err.empty() ? tag.name + " has no hearts saved now."
                                                            : err);
                                     }},
                                {.label = "Cancel", .onPressed = [](ui::Modal& m) { m.pop(); }},
                            },
                        .onDismiss = [](ui::Modal& m) { m.pop(); },
                    });
                },
        });
    }
    actions.push_back({.label = "Cancel", .onPressed = [](ui::Modal& modal) { modal.pop(); }});
    push(ui::Modal::Props{
        .title = "Erase Wolf Link amiibo data",
        .actions = std::move(actions),
        .onDismiss = [](ui::Modal& modal) { modal.pop(); },
        .isVertical = true,
    });
    return true;
}

bool picker_open() {
    return state().pickerOpen;
}

bool open_picker() {
    auto tags = list_tags();
    if (tags.empty() || state().pickerOpen) {
        return false;
    }
    state().pickerOpen = true;
    std::vector<ui::ModalAction> actions;
    for (const auto& tag : tags) {
        actions.push_back({
            .label = tag.name,
            .onPressed =
                [tag](ui::Modal& modal) {
                    state().pickerOpen = false;
                    modal.pop();
                    touch(tag);
                },
        });
    }
    actions.push_back({
        .label = "Cancel",
        .onPressed =
            [](ui::Modal& modal) {
                state().pickerOpen = false;
                modal.pop();
            },
    });
    ui::push_document(std::make_unique<ui::Modal>(ui::Modal::Props{
        .title = "Touch an amiibo",
        .actions = std::move(actions),
        .onDismiss =
            [](ui::Modal& modal) {
                state().pickerOpen = false;
                modal.pop();
            },
        .isVertical = true,
    }));
    return true;
}

namespace {
bool s_ganondorf = false;

std::filesystem::path daily_path(int fileSlot) {
    return folder() / ("tphd_amiibo_daily_" + std::to_string(fileSlot) + ".bin");
}

// Calendar day of a time (0x04004008 OSTicksToCalendarTime: mday, mon, year compared).
bool same_day(int64_t a, int64_t b) {
    std::time_t ta = (std::time_t)a;
    std::time_t tb = (std::time_t)b;
    std::tm da{};
    std::tm db{};
#ifdef _WIN32
    localtime_s(&da, &ta);
    localtime_s(&db, &tb);
#else
    localtime_r(&ta, &da);
    localtime_r(&tb, &db);
#endif
    return da.tm_mday == db.tm_mday && da.tm_mon == db.tm_mon && da.tm_year == db.tm_year;
}
}  // namespace

int daily_use(const TagInfo& tag, int fileSlot, bool record) {
    constexpr size_t kEntry = 0x20;
    constexpr int kCount = 10;
    std::array<uint8_t, kEntry * kCount> table{};
    if (auto data = read_file(daily_path(fileSlot)); data && data->size() == table.size()) {
        std::copy(data->begin(), data->end(), table.begin());
    }
    const int64_t now = (int64_t)std::time(nullptr);
    const uint8_t* id = reinterpret_cast<const uint8_t*>(&tag);
    int slot = -1;
    for (int i = 0; i < kCount; i++) {
        uint8_t* e = &table[i * kEntry];
        int64_t t = 0;
        for (int b = 0; b < 8; b++) {
            t = (t << 8) | e[b];
        }
        const bool today = t != 0 && same_day(now, t);
        // 0x02aa5414: same id size and id (11 bytes).
        if (std::memcmp(e + 8, id, 11) == 0 && id[0] != 0) {
            if (today) {
                return 1;
            }
            slot = i;
            break;
        }
        if (!today && slot < 0) {
            slot = i;
        }
    }
    if (slot < 0) {
        return 2;
    }
    if (record) {
        uint8_t* e = &table[slot * kEntry];
        for (int b = 0; b < 8; b++) {
            e[b] = (uint8_t)((uint64_t)now >> (56 - b * 8));
        }
        std::memcpy(e + 8, id, 11);
        std::ofstream out(daily_path(fileSlot), std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(table.data()), (std::streamsize)table.size());
    }
    return 0;
}

void set_ganondorf(bool on) {
    s_ganondorf = on;
}

bool ganondorf_active() {
    return s_ganondorf;
}

}  // namespace dusk::tphd::amiibo
