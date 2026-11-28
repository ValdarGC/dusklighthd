#include "AmiiboCrypto.hpp"

#include <picosha2.h>

#include <cstring>
#include <vector>

namespace dusk::tphd::amiibo {
namespace {

// ---- SHA-256 HMAC ----------------------------------------------------------------------------

using Digest = std::array<uint8_t, 32>;

class HmacSha256 {
public:
    HmacSha256(const uint8_t* key, size_t keySize) {
        uint8_t k[64] = {};
        if (keySize > 64) {
            picosha2::hash256(key, key + keySize, k, k + 32);
        } else {
            std::memcpy(k, key, keySize);
        }
        for (int i = 0; i < 64; i++) {
            mInner[i] = k[i] ^ 0x36;
            mOuter[i] = k[i] ^ 0x5c;
        }
        mMsg.assign(mInner, mInner + 64);
    }
    void update(const uint8_t* data, size_t size) { mMsg.insert(mMsg.end(), data, data + size); }
    Digest finish() {
        Digest inner;
        picosha2::hash256(mMsg.begin(), mMsg.end(), inner.begin(), inner.end());
        std::vector<uint8_t> outer(mOuter, mOuter + 64);
        outer.insert(outer.end(), inner.begin(), inner.end());
        Digest out;
        picosha2::hash256(outer.begin(), outer.end(), out.begin(), out.end());
        return out;
    }

private:
    uint8_t mInner[64];
    uint8_t mOuter[64];
    std::vector<uint8_t> mMsg;
};

Digest hmac(const uint8_t* key, size_t keySize, const uint8_t* data, size_t size) {
    HmacSha256 h(key, keySize);
    h.update(data, size);
    return h.finish();
}

// ---- AES-128 (encryption only, enough for CTR) -----------------------------------------------

constexpr uint8_t kSbox[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
    0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
    0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
    0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
    0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
    0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
    0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
    0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
    0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
    0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
    0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16,
};

uint8_t xtime(uint8_t x) {
    return static_cast<uint8_t>((x << 1) ^ ((x & 0x80) ? 0x1b : 0x00));
}

class Aes128 {
public:
    explicit Aes128(const uint8_t key[16]) {
        std::memcpy(mRoundKeys, key, 16);
        uint8_t rcon = 1;
        for (int i = 16; i < 176; i += 4) {
            uint8_t t[4] = {mRoundKeys[i - 4], mRoundKeys[i - 3], mRoundKeys[i - 2], mRoundKeys[i - 1]};
            if (i % 16 == 0) {
                const uint8_t first = t[0];
                t[0] = static_cast<uint8_t>(kSbox[t[1]] ^ rcon);
                t[1] = kSbox[t[2]];
                t[2] = kSbox[t[3]];
                t[3] = kSbox[first];
                rcon = xtime(rcon);
            }
            for (int j = 0; j < 4; j++) {
                mRoundKeys[i + j] = mRoundKeys[i - 16 + j] ^ t[j];
            }
        }
    }

    void encrypt(const uint8_t in[16], uint8_t out[16]) const {
        uint8_t s[16];
        for (int i = 0; i < 16; i++) {
            s[i] = in[i] ^ mRoundKeys[i];
        }
        for (int round = 1; round <= 10; round++) {
            uint8_t t[16];
            // SubBytes + ShiftRows (state is column-major: byte index = col * 4 + row).
            for (int c = 0; c < 4; c++) {
                for (int r = 0; r < 4; r++) {
                    t[c * 4 + r] = kSbox[s[((c + r) % 4) * 4 + r]];
                }
            }
            if (round != 10) {
                for (int c = 0; c < 4; c++) {
                    uint8_t* col = &t[c * 4];
                    const uint8_t a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
                    const uint8_t all = a0 ^ a1 ^ a2 ^ a3;
                    col[0] = a0 ^ all ^ xtime(a0 ^ a1);
                    col[1] = a1 ^ all ^ xtime(a1 ^ a2);
                    col[2] = a2 ^ all ^ xtime(a2 ^ a3);
                    col[3] = a3 ^ all ^ xtime(a3 ^ a0);
                }
            }
            for (int i = 0; i < 16; i++) {
                s[i] = t[i] ^ mRoundKeys[round * 16 + i];
            }
        }
        std::memcpy(out, s, 16);
    }

private:
    uint8_t mRoundKeys[176];
};

void aes128_ctr(const uint8_t key[16], const uint8_t iv[16], uint8_t* data, size_t size) {
    const Aes128 aes(key);
    uint8_t counter[16];
    std::memcpy(counter, iv, 16);
    for (size_t off = 0; off < size; off += 16) {
        uint8_t stream[16];
        aes.encrypt(counter, stream);
        for (size_t i = 0; i < 16 && off + i < size; i++) {
            data[off + i] ^= stream[i];
        }
        for (int i = 15; i >= 0; i--) {
            if (++counter[i] != 0) {
                break;
            }
        }
    }
}

// ---- Key derivation ---------------------------------------------------------------------------

struct DerivedKeys {
    uint8_t aesKey[16];
    uint8_t aesIv[16];
    uint8_t hmacKey[16];
};

using Internal = std::array<uint8_t, kDataSize>;

void tag_to_internal(const uint8_t* tag, uint8_t* intl) {
    std::memcpy(intl + 0x000, tag + 0x008, 0x008);
    std::memcpy(intl + 0x008, tag + 0x080, 0x020);
    std::memcpy(intl + 0x028, tag + 0x010, 0x024);
    std::memcpy(intl + 0x04C, tag + 0x0A0, 0x168);
    std::memcpy(intl + 0x1B4, tag + 0x034, 0x020);
    std::memcpy(intl + 0x1D4, tag + 0x000, 0x008);
    std::memcpy(intl + 0x1DC, tag + 0x054, 0x02C);
}

void internal_to_tag(const uint8_t* intl, uint8_t* tag) {
    std::memcpy(tag + 0x008, intl + 0x000, 0x008);
    std::memcpy(tag + 0x080, intl + 0x008, 0x020);
    std::memcpy(tag + 0x010, intl + 0x028, 0x024);
    std::memcpy(tag + 0x0A0, intl + 0x04C, 0x168);
    std::memcpy(tag + 0x034, intl + 0x1B4, 0x020);
    std::memcpy(tag + 0x000, intl + 0x1D4, 0x008);
    std::memcpy(tag + 0x054, intl + 0x1DC, 0x02C);
}

DerivedKeys derive(const MasterKey& mk, const uint8_t* intl) {
    // 64-byte base seed of the tag.
    uint8_t seed[64] = {};
    std::memcpy(seed + 0x00, intl + 0x029, 0x02);
    std::memcpy(seed + 0x10, intl + 0x1D4, 0x08);
    std::memcpy(seed + 0x18, intl + 0x1D4, 0x08);
    std::memcpy(seed + 0x20, intl + 0x1E8, 0x20);

    // Seed of the generator: type string (with its NUL), seed head, magic bytes, seed 0x10..0x1f,
    // seed 0x20..0x3f xored with the key pad.
    std::vector<uint8_t> prepared;
    size_t typeLen = 0;
    while (typeLen < sizeof(mk.typeString) && mk.typeString[typeLen] != '\0') {
        typeLen++;
    }
    if (typeLen < sizeof(mk.typeString)) {
        typeLen++;
    }
    prepared.insert(prepared.end(), mk.typeString, mk.typeString + typeLen);
    const size_t magic = mk.magicBytesSize <= 16 ? mk.magicBytesSize : 16;
    prepared.insert(prepared.end(), seed, seed + (16 - magic));
    prepared.insert(prepared.end(), mk.magicBytes, mk.magicBytes + magic);
    prepared.insert(prepared.end(), seed + 0x10, seed + 0x20);
    for (int i = 0; i < 32; i++) {
        prepared.push_back(seed[0x20 + i] ^ mk.xorPad[i]);
    }

    // HMAC-SHA256 DRBG: block n = HMAC(key, u16be(n) || seed).
    uint8_t out[64];
    for (uint16_t n = 0; n < 2; n++) {
        HmacSha256 h(mk.hmacKey, sizeof(mk.hmacKey));
        const uint8_t counter[2] = {static_cast<uint8_t>(n >> 8), static_cast<uint8_t>(n)};
        h.update(counter, 2);
        h.update(prepared.data(), prepared.size());
        const Digest d = h.finish();
        std::memcpy(out + n * 32, d.data(), 32);
    }
    DerivedKeys k;
    std::memcpy(&k, out, sizeof(k));
    return k;
}

// Encrypts / decrypts 0x02C..0x1B4 and copies the plain fields (the two HMACs are not copied).
void cipher(const DerivedKeys& k, const uint8_t* in, uint8_t* out) {
    std::memcpy(out + 0x02C, in + 0x02C, 0x188);
    aes128_ctr(k.aesKey, k.aesIv, out + 0x02C, 0x188);
    std::memcpy(out + 0x000, in + 0x000, 0x008);
    std::memcpy(out + 0x028, in + 0x028, 0x004);
    std::memcpy(out + 0x1D4, in + 0x1D4, 0x034);
}

}  // namespace

bool load_keys(std::span<const uint8_t> file, Keys& out) {
    if (file.size() != kKeyFileSize) {
        return false;
    }
    std::memcpy(&out, file.data(), sizeof(out));
    return out.data.magicBytesSize <= 16 && out.tag.magicBytesSize <= 16;
}

bool unpack(const Keys& keys, std::span<const uint8_t, kTagSize> tag, std::array<uint8_t, kDataSize>& plain) {
    Internal intl{};
    tag_to_internal(tag.data(), intl.data());
    const DerivedKeys dataKeys = derive(keys.data, intl.data());
    const DerivedKeys tagKeys = derive(keys.tag, intl.data());
    plain.fill(0);
    cipher(dataKeys, intl.data(), plain.data());
    // The data HMAC covers the tag HMAC: tag first.
    const Digest tagHmac = hmac(tagKeys.hmacKey, 16, plain.data() + 0x1D4, 0x34);
    std::memcpy(plain.data() + 0x1B4, tagHmac.data(), 32);
    const Digest dataHmac = hmac(dataKeys.hmacKey, 16, plain.data() + 0x029, 0x1DF);
    std::memcpy(plain.data() + 0x008, dataHmac.data(), 32);
    return std::memcmp(plain.data() + 0x008, intl.data() + 0x008, 32) == 0 &&
           std::memcmp(plain.data() + 0x1B4, intl.data() + 0x1B4, 32) == 0;
}

void pack(const Keys& keys, const std::array<uint8_t, kDataSize>& plain, std::array<uint8_t, kTagSize>& tag) {
    const DerivedKeys tagKeys = derive(keys.tag, plain.data());
    const DerivedKeys dataKeys = derive(keys.data, plain.data());
    Internal signedPlain = plain;
    const Digest tagHmac = hmac(tagKeys.hmacKey, 16, plain.data() + 0x1D4, 0x34);
    std::memcpy(signedPlain.data() + 0x1B4, tagHmac.data(), 32);
    const Digest dataHmac = hmac(dataKeys.hmacKey, 16, signedPlain.data() + 0x029, 0x1DF);
    Internal enc{};
    cipher(dataKeys, signedPlain.data(), enc.data());
    std::memcpy(enc.data() + 0x008, dataHmac.data(), 32);
    std::memcpy(enc.data() + 0x1B4, tagHmac.data(), 32);
    internal_to_tag(enc.data(), tag.data());
}

}  // namespace dusk::tphd::amiibo
