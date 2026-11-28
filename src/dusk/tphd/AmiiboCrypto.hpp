#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// amiibo (NTAG215) dump encryption, the scheme every amiibo tool uses (amiitool / Cemu): the user's
// own key_retail.bin (two 80-byte master keys, "unfixed infos" and "locked secret") derives per tag
// AES-128-CTR and HMAC-SHA256 keys. Nintendo's keys are not part of the program.
namespace dusk::tphd::amiibo {

constexpr size_t kTagSize = 540;       // full NTAG215 dump (the last 0x14 bytes are tag config)
constexpr size_t kDataSize = 0x208;    // user memory covered by the crypto
constexpr size_t kKeyFileSize = 160;

// Offsets in the decrypted ("internal") layout.
constexpr size_t kSettingsFlags = 0x02C;  // bit 4: owner registered, bit 5: application data exists
constexpr size_t kNickname = 0x038;       // 10 UTF-16BE characters
constexpr size_t kAppWriteCounter = 0x0B4;  // u16 BE
constexpr size_t kAppId = 0x0B6;          // u32 BE
constexpr size_t kAppData = 0x0DC;        // application area, 0xD8 bytes
constexpr size_t kAppDataSize = 0xD8;
constexpr size_t kModelInfo = 0x1DC;      // character id (2), variant, type, model no (2), series

struct MasterKey {
    uint8_t hmacKey[16];
    char typeString[14];
    uint8_t rfu;
    uint8_t magicBytesSize;
    uint8_t magicBytes[16];
    uint8_t xorPad[32];
};
static_assert(sizeof(MasterKey) == 80);

struct Keys {
    MasterKey data;  // "unfixed infos"
    MasterKey tag;   // "locked secret"
};

bool load_keys(std::span<const uint8_t> file, Keys& out);

// Decrypts a tag dump into the internal layout (kDataSize bytes). False when the HMACs do not match
// (wrong keys or a corrupted dump).
bool unpack(const Keys& keys, std::span<const uint8_t, kTagSize> tag, std::array<uint8_t, kDataSize>& plain);

// Encrypts the internal layout back into a tag dump (signs it again). The bytes after kDataSize
// (tag config) are kept from `tag`.
void pack(const Keys& keys, const std::array<uint8_t, kDataSize>& plain, std::array<uint8_t, kTagSize>& tag);

}  // namespace dusk::tphd::amiibo
