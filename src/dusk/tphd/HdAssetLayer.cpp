#include "HdAssetLayer.hpp"
#include "HdUi.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <aurora/dvd.h>
#include <nod.h>
#include <aurora/texture.hpp>
#include <borealis/io.hpp>
#include <borealis/log.hpp>
#include <dolphin/dvd.h>
#include <dolphin/gx.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_iostream.h>
#include <xxhash.h>

#include "JSystem/J3DGraphLoader/J3DModelLoader.h"
#include "JSystem/JKernel/JKRArchive.h"
#include "JSystem/JKernel/JKRDecomp.h"
#include "JSystem/JUtility/JUTTexture.h"
#include "helpers/endian.h"
#include "AddrLib.hpp"
#include "GtxParser.hpp"
#include "HdTextureExport.hpp"
#include "LosTable.hpp"
#include "TphdPack.hpp"
#include "tracy/Tracy.hpp"

constexpr borealis::Log HdLog{"dusk::tphd::hd"};

namespace dusk::tphd {

namespace {

std::filesystem::path g_contentPath;
std::mutex g_cacheMutex;

// Heap-allocated, never freed — these must outlive g_dComIfG_gameInfo's
// static destructor which holds JKRArchives referencing these bytes.
std::list<std::vector<u8>>& g_mountBuffers() {
    static auto* p = new std::list<std::vector<u8>>{};
    return *p;
}

std::list<std::vector<u8>>& g_textureBuffers() {
    static auto* p = new std::list<std::vector<u8>>{};
    return *p;
}

std::unordered_map<std::string, std::shared_ptr<const TphdPack>>& g_packCache() {
    static auto* p = new std::unordered_map<std::string, std::shared_ptr<const TphdPack>>{};
    return *p;
}

aurora::texture::ReplacementGroup& g_textureReplacementGroup() {
    static auto* p = new aurora::texture::ReplacementGroup{};
    return *p;
}

struct HdArcRange {
    const void* begin = nullptr;
    size_t size = 0;
    std::string label;
};

std::vector<HdArcRange>& g_arcRanges() {
    static auto* p = new std::vector<HdArcRange>{};
    return *p;
}

struct HdOverlayEntry {
    std::string dvdPath;
    std::filesystem::path arcPath;
    std::filesystem::path packPath;
    std::filesystem::path gcPackPath;  // per-texture fallback when packPath lacks an entry
    size_t size = 0;
};

std::list<HdOverlayEntry>& g_overlayEntries() {
    static auto* p = new std::list<HdOverlayEntry>{};
    return *p;
}

std::unordered_map<s32, HdOverlayEntry*>& g_entryNumToOverlay() {
    static auto* p = new std::unordered_map<s32, HdOverlayEntry*>{};
    return *p;
}

bool g_overlayCallbacksRegistered = false;

// Mod overlay files, merged over the HD ones (aurora has a single overlay set and a single set
// of callbacks, so the TPHD layer registers both).
struct ModOverlayFile {
    std::string dvdPath;
    void* userData = nullptr;
    size_t size = 0;
};
std::vector<ModOverlayFile> g_modOverlayFiles;
const AuroraOverlayCallbacks* g_modOverlayCallbacks = nullptr;

// aurora userData of every overlay file. Never freed: a file may still be opened from another
// thread while the overlay is rebuilt.
struct OverlaySource {
    bool mod;
    void* userData;
    const std::vector<u8>* buffer = nullptr;  // merged message archive (served from memory)
};

// Message archives of text mods merged over the HD ones (see merge_message_arc).
std::list<std::vector<u8>>& g_mergedOverlayBuffers() {
    static auto* p = new std::list<std::vector<u8>>{};
    return *p;
}

struct BufferHandle {
    const std::vector<u8>* data;
    size_t pos;
};
std::list<OverlaySource>& g_overlaySources() {
    static auto* p = new std::list<OverlaySource>{};
    return *p;
}

struct OverlayHandle {
    bool mod;
    void* handle;
    BufferHandle* buffer = nullptr;
};

void clear_hd_texture_registrations_locked() {
    aurora::texture::unregister_replacements(g_textureReplacementGroup());
    g_textureReplacementGroup().registrations.clear();
    g_textureBuffers().clear();
}

void register_hd_arc_range_locked(const void* begin, size_t size, std::string_view label) {
    if (begin == nullptr || size == 0) return;
    g_arcRanges().push_back({
        .begin = begin,
        .size = size,
        .label = std::string(label),
    });
}

bool endsWithSuffix(std::string_view s, std::string_view suffix) {
    return s.size() >= suffix.size() &&
           s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool path_exists(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}

struct SDL_IODeleter {
    void operator()(SDL_IOStream* io) const {
        if (io != nullptr) {
            SDL_CloseIO(io);
        }
    }
};

using IOStream = std::unique_ptr<SDL_IOStream, SDL_IODeleter>;

IOStream open_stream(const std::filesystem::path& path) {
    const auto pathString = borealis::io::fs_path_to_string(path);
    return IOStream{SDL_IOFromFile(pathString.c_str(), "rb")};
}

std::optional<size_t> get_file_size(const std::filesystem::path& path) {
    auto stream = open_stream(path);
    if (stream == nullptr) {
        return std::nullopt;
    }

    const Sint64 size = SDL_GetIOSize(stream.get());
    if (size < 0) {
        return std::nullopt;
    }
    return size;
}

// On-disk Yaz0 file header.
struct Yaz0Header {
    /* 0x00 */ char magic[4];     // "Yaz0"
    /* 0x04 */ BE(u32) decompressedSize;
    /* 0x08 */ u8 pad[8];
};
static_assert(sizeof(Yaz0Header) == 0x10);

// If `bytes` is a Yaz0 stream, return the inflated payload; otherwise nullopt.
std::optional<std::vector<u8>> tryDecodeYaz0(std::span<const u8> bytes) {
    if (bytes.size() < sizeof(Yaz0Header) ||
        std::memcmp(bytes.data(), "Yaz0", 4) != 0) {
        return std::nullopt;
    }
    ZoneScoped;
    const auto* hdr = reinterpret_cast<const Yaz0Header*>(bytes.data());
    const u32 expandedSize = hdr->decompressedSize;
    std::vector<u8> decoded(expandedSize);
    JKRDecomp::decodeSZS(const_cast<u8*>(bytes.data()), decoded.data(),
                         expandedSize, 0);
    return decoded;
}

std::optional<std::vector<u8>> read_file(const std::filesystem::path& path) {
    auto stream = open_stream(path);
    if (stream == nullptr) {
        return std::nullopt;
    }
    const Sint64 len = SDL_GetIOSize(stream.get());
    if (len < 0) {
        return std::nullopt;
    }
    std::vector<u8> buf(len);
    size_t total = 0;
    while (total < buf.size()) {
        const size_t got = SDL_ReadIO(stream.get(), buf.data() + total, buf.size() - total);
        if (got == 0) {
            break;
        }
        total += got;
    }
    if (total != buf.size() || SDL_GetIOStatus(stream.get()) == SDL_IO_STATUS_ERROR) {
        return std::nullopt;
    }
    return buf;
}

std::optional<TphdPack> load_pack_from_file(const std::filesystem::path& path) {
    auto raw = read_file(path);
    if (!raw) {
        return std::nullopt;
    }
    return TphdPack::loadFromMemory(*raw);
}

std::shared_ptr<const TphdPack> load_pack_cached(const std::filesystem::path& path) {
    const auto key = borealis::io::fs_path_to_string(path);
    {
        std::lock_guard lk{g_cacheMutex};
        const auto it = g_packCache().find(key);
        if (it != g_packCache().end()) {
            return it->second;
        }
    }

    auto loaded = load_pack_from_file(path);
    if (!loaded) {
        return {};
    }

    auto pack = std::make_shared<TphdPack>(std::move(*loaded));
    {
        std::lock_guard lk{g_cacheMutex};
        auto [it, inserted] = g_packCache().emplace(key, pack);
        if (!inserted) {
            return it->second;
        }
    }
    return pack;
}

// Extract the path portion under "res/" from JSystem's absolute path.
// Example: "/arcName/res/Stage/D_SB10/R00_00.arc" -> "res/Stage/D_SB10/R00_00.arc"
std::string_view extractResPath(std::string_view gcPath) {
    auto p = gcPath.find("res/");
    if (p == std::string_view::npos) return {};
    return gcPath.substr(p);
}


// Case-insensitive ASCII suffix match — RARC archives lowercase filenames
// at build time, but our HD pack.gz preserves the original Wii-U authoring
// camelCase. Example: RARC has "coverbg.bti", pack has "coverBG.bti.gtx".
bool endsWithSuffixCI(std::string_view s, std::string_view suffix) {
    if (s.size() < suffix.size()) return false;
    auto toLower = [](unsigned char c) -> unsigned char {
        return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
    };
    const char* a = s.data() + (s.size() - suffix.size());
    for (size_t i = 0; i < suffix.size(); ++i) {
        if (toLower(a[i]) != toLower(suffix[i])) return false;
    }
    return true;
}

// Match an arc-relative path (e.g. "bmdr/model.bmd") against the Gfx2 entries
// in the HD pack, which look like "tex/.../<arc-rel>.gtx".
const TmpkEntry* findGtxBySuffix(const TphdPack& pack, std::string_view arcRelPath) {
    const std::string tail = "/" + std::string(arcRelPath) + ".gtx";
    for (const auto& e : pack.entries()) {
        if (e.data.size() < 4 || std::memcmp(e.data.data(), "Gfx2", 4) != 0) continue;
        if (endsWithSuffixCI(e.name, tail)) return &e;
    }
    return nullptr;
}

// HD (Revo) pack first; per-texture fallback to the GC sibling pack.
const TmpkEntry* findGtxBySuffixChain(const TphdPack& pack, const TphdPack* gcPack,
                                      std::string_view arcRelPath) {
    if (const TmpkEntry* e = findGtxBySuffix(pack, arcRelPath)) return e;
    return gcPack != nullptr ? findGtxBySuffix(*gcPack, arcRelPath) : nullptr;
}

// Post-deswizzle CPU expansions to RGBA8. Used for formats whose HD layout
// can't be directly sampled with a GPU view swizzle (IA4 nibble unpack,
// RGB565 16-bit), and as a fallback if R8_PC/RG8_PC view swizzle isn't
// available. GC sampling semantics: I8 -> (I,I,I,I); IA4/IA8 -> (I,I,I,A).

std::vector<u8> expandR5G6B5toRgba8(std::span<const u8> in, u32 width, u32 height) {
    std::vector<u8> out(static_cast<size_t>(width) * height * 4);
    const size_t pixelCount = static_cast<size_t>(width) * height;
    for (size_t i = 0; i < pixelCount && (i * 2 + 1) < in.size(); ++i) {
        // GX2 stores RGB565 pixel data in GPU-native LE
        u16 px;
        std::memcpy(&px, &in[i * 2], sizeof(px));
        u8 b5 = static_cast<u8>((px >> 11) & 0x1F);
        u8 g6 = static_cast<u8>((px >> 5) & 0x3F);
        u8 r5 = static_cast<u8>(px & 0x1F);
        out[i * 4 + 0] = static_cast<u8>((r5 << 3) | (r5 >> 2));
        out[i * 4 + 1] = static_cast<u8>((g6 << 2) | (g6 >> 4));
        out[i * 4 + 2] = static_cast<u8>((b5 << 3) | (b5 >> 2));
        out[i * 4 + 3] = 0xFF;
    }
    return out;
}

// IA4: high nibble = A, low nibble = I (matches aurora's GC IA4 decoder).
std::vector<u8> expandIA4toRgba8(std::span<const u8> in, u32 width, u32 height) {
    std::vector<u8> out(static_cast<size_t>(width) * height * 4);
    const size_t pixelCount = static_cast<size_t>(width) * height;
    for (size_t i = 0; i < pixelCount && i < in.size(); ++i) {
        u8 b = in[i];
        u8 A = static_cast<u8>((b & 0xF0) | (b >> 4));
        u8 I = static_cast<u8>(((b & 0x0F) << 4) | (b & 0x0F));
        out[i * 4 + 0] = I; out[i * 4 + 1] = I; out[i * 4 + 2] = I; out[i * 4 + 3] = A;
    }
    return out;
}

enum class Expansion {
    None,
    R5G6B5_to_RGBA8,
    IA4_to_RGBA8,
};

struct Gx2FormatMapping {
    u32 gx2Format;       // GX2 surface format
    u8 newGxFormat;      // Aurora PC-target format
    u32 bpp;             // Deswizzle bits-per-pixel (per pixel, or per 4x4 block for BCn)
    bool isBcn;
    Expansion expansion; // Optional post-deswizzle CPU expansion
};

// I8/IA8 pass through as R8_PC/RG8_PC (aurora applies .rrrr/.rrrg view
// swizzle on the GPU side — half / quarter the VRAM of CPU-expanded RGBA8).
// IA4 + RGB565 need CPU expansion (nibble / 16-bit unpack). CMPR stays
// BC1_PC (compressed on the GPU).
constexpr Gx2FormatMapping kFormatMap[] = {
    // gx2 fmt          PC target            bpp  isBcn  expansion
    { 0x01 /* I8     */, 0x41 /* R8_PC    */,  8,  false, Expansion::None },
    { 0x02 /* IA4    */, 0x46 /* RGBA8_PC */,  8,  false, Expansion::IA4_to_RGBA8 },
    { 0x07 /* IA8    */, 0x43 /* RG8_PC   */, 16,  false, Expansion::None },
    { 0x08 /* RGB565 */, 0x46 /* RGBA8_PC */, 16,  false, Expansion::R5G6B5_to_RGBA8 },
    { 0x1A /* RGBA8  */, 0x46 /* RGBA8_PC */, 32,  false, Expansion::None },
    { 0x31 /* CMPR   */, 0x4E /* BC1_PC   */, 64,  true,  Expansion::None },
};

const Gx2FormatMapping* findFormatMapping(u32 gx2Format) {
    for (const auto& m : kFormatMap) {
        if (m.gx2Format == gx2Format) return &m;
    }
    return nullptr;
}

std::vector<u8> applyExpansion(Expansion exp, std::vector<u8> linear, u32 w, u32 h) {
    switch (exp) {
    case Expansion::R5G6B5_to_RGBA8: return expandR5G6B5toRgba8(linear, w, h);
    case Expansion::IA4_to_RGBA8:    return expandIA4toRgba8(linear, w, h);
    case Expansion::None: break;
    }
    return linear;
}

// Per-mip tile-mode + pitch. Demote rule mirrored from decaf-emu's
// R600AddrLib::ComputeSurfaceMipLevelTileMode (MIT, AMD-derived) — see
// AddrLib.cpp header for the full copyright notice.
//
// R700 macro-tile size: 32 × 16 elements (BCN element = 4×4 block).
// Mips below that are demoted to Tiled1DThin1 (microtile-only, 8-element
// align).
struct MipLevelDesc {
    u32 width;
    u32 height;
    u32 pitch;
    addrlib::TileMode tileMode;
};

MipLevelDesc mipLevelDesc(const GtxSurface& s, u32 level, bool isBcn, u32 bpp) {
    MipLevelDesc d{};
    d.width    = std::max(1u, s.width  >> level);
    d.height   = std::max(1u, s.height >> level);

    if (level == 0) {
        d.pitch    = s.pitch;
        d.tileMode = static_cast<addrlib::TileMode>(s.tileMode);
        return d;
    }

    const addrlib::SurfaceInfoIn si{
        .width    = s.width,
        .height   = s.height,
        .bpp      = bpp,
        .mipLevel = level,
        .tileMode = static_cast<addrlib::TileMode>(s.tileMode),
        .isBcn    = isBcn,
    };
    addrlib::SurfaceInfoOut so{};
    addrlib::computeSurfaceInfo(si, so);
    d.pitch    = so.pitch;     // block units for BCN, pixel units for plain.
    d.tileMode = so.tileMode;
    return d;
}

// Slice the bytes for a single mip level. Wii-U quirk: mipOffsets[0] is
// often image_size, not a mipData offset. Level 1
// always starts at 0 in mipData; level >= 2 uses mipOffsets[level - 1].
std::span<const u8> mipLevelData(const GtxSurface& s, u32 level) {
    if (level == 0) return s.baseData;
    if (level >= s.mipCount) return {};

    u32 start = 0;
    if (level >= 2 && level - 1 < s.mipOffsets.size()) {
        start = s.mipOffsets[level - 1];
    }
    if (start >= s.mipData.size()) return {};

    u32 end = static_cast<u32>(s.mipData.size());
    if (level + 1 < s.mipCount && level < s.mipOffsets.size()) {
        const u32 next = s.mipOffsets[level];
        if (next > start && next <= s.mipData.size()) end = next;
    }
    return s.mipData.subspan(start, end - start);
}

struct DeswizzleResult {
    std::vector<u8> bytes;
    u32 mipCount;
};

DeswizzleResult deswizzleAllMips(const Gx2FormatMapping& m, const GtxSurface& s) {
    ZoneScoped;
    DeswizzleResult out{};
    const u32 maxLevels = std::min(s.mipCount, 13u);
    for (u32 level = 0; level < maxLevels; ++level) {
        const std::span<const u8> slice = mipLevelData(s, level);
        if (slice.empty()) break;

        const MipLevelDesc lvl = mipLevelDesc(s, level, m.isBcn, m.bpp);
        const addrlib::SurfaceDesc desc{
            .width    = lvl.width,
            .height   = lvl.height,
            .pitch    = lvl.pitch,
            .bpp      = m.bpp,
            .tileMode = lvl.tileMode,
            .swizzle  = s.swizzle,
            .isBcn    = m.isBcn,
            .isDepth  = false,
        };

        auto linear = applyExpansion(m.expansion,
                                     addrlib::deswizzle(desc, slice),
                                     lvl.width, lvl.height);
        out.bytes.insert(out.bytes.end(), linear.begin(), linear.end());
        out.mipCount = level + 1;
    }
    return out;
}

std::mutex g_hdDimsMutex;
std::unordered_map<const void*, std::pair<u16, u16>>& g_hdDims() {
    static auto* p = new std::unordered_map<const void*, std::pair<u16, u16>>{};
    return *p;
}

// How to register again the HD texture of a pointer (gc_override_apply takes it off while a mod
// replaces the GC texture there). Guarded by g_cacheMutex.
std::unordered_map<const void*, std::function<aurora::texture::ReplacementRegistration()>>& g_hdRegistrars() {
    static auto* m = new std::unordered_map<const void*, std::function<aurora::texture::ReplacementRegistration()>>{};
    return *m;
}

void registerHdSurface(const Gx2FormatMapping& m, const GtxSurface& s,
                       const void* pixelPtr, std::string_view gtxName,
                       u32 surfaceIdx, bool replaceExistingPointer = false) {
    ZoneScoped;
    if (pixelPtr == nullptr) {
        return;
    }
    {
        std::lock_guard dl{g_hdDimsMutex};
        g_hdDims()[pixelPtr] = {static_cast<u16>(s.width), static_cast<u16>(s.height)};
    }

    // A mod bundle or user texture pack file with this texture's hash wins over the HD texture.
    // A mod bundle texture is extracted once to the cache folder (mod_hd_texture_file).
    // The higher priority wins between the mod bundles and texture_replacements (a folder named
    // after an active mod beats that mod's bundle; other folders lose to every mod).
    std::optional<std::filesystem::path> userPath;
    const auto modTex = find_mod_hd_texture(s);
    const auto userTex = find_user_hd_texture(s);
    if (modTex && (!userTex || modTex->priority >= userTex->priority)) {
        userPath = mod_hd_texture_file(*modTex);
    }
    if (!userPath && userTex) {
        userPath = userTex->path;
    }
    if (userPath) {
        aurora::texture::ReplacementKey key{aurora::texture::TexturePointerKey{.data = pixelPtr}};
        if (replaceExistingPointer) {
            aurora::texture::unregister_replacements(key);
        }
        const std::filesystem::path file = *userPath;
        auto make = [pixelPtr, file] {
            return aurora::texture::register_file_replacement(
                aurora::texture::ReplacementKey{aurora::texture::TexturePointerKey{.data = pixelPtr}}, file,
                {.synchronous = true});
        };
        auto registration = make();
        if (registration.id != 0) {
            std::lock_guard lk{g_cacheMutex};
            g_textureReplacementGroup().registrations.push_back(std::move(registration));
            g_hdRegistrars()[pixelPtr] = std::move(make);
            return;
        }
    }

    auto decoded = deswizzleAllMips(m, s);

    HdLog.debug("HD reg: ptr={} fmt=0x{:02X} {}x{} mips={}/{} bytes={} gtx={}[{}]",
               pixelPtr, m.newGxFormat, s.width, s.height,
               decoded.mipCount, s.mipCount, decoded.bytes.size(),
               gtxName, surfaceIdx);

    if (decoded.bytes.empty() || pixelPtr == nullptr) {
        return;
    }

    std::lock_guard lk{g_cacheMutex};
    g_textureBuffers().emplace_back(std::move(decoded.bytes));
    const auto& bytes = g_textureBuffers().back();
    const u32 texWidth  = m.isBcn ? ((s.width  + 3u) & ~3u) : s.width;
    const u32 texHeight = m.isBcn ? ((s.height + 3u) & ~3u) : s.height;
    const aurora::texture::RawTextureReplacement replacement{
        .bytes = {bytes.data(), bytes.size()},
        .width = texWidth,
        .height = texHeight,
        .mipCount = std::max(decoded.mipCount, 1u),
        .gxFormat = m.newGxFormat,
        .label = gtxName,
    };

    aurora::texture::ReplacementKey replacementKey{
        aurora::texture::TexturePointerKey{.data = pixelPtr},
    };
    if (replaceExistingPointer) {
        aurora::texture::unregister_replacements(replacementKey);
    }
    auto registration = aurora::texture::register_replacement(std::move(replacementKey), replacement);
    if (registration.id != 0) {
        g_textureReplacementGroup().registrations.push_back(std::move(registration));
        g_hdRegistrars()[pixelPtr] = [pixelPtr, replacement] {
            return aurora::texture::register_replacement(
                aurora::texture::ReplacementKey{aurora::texture::TexturePointerKey{.data = pixelPtr}}, replacement);
        };
    }
}

void applyTimgAttributes(ResTIMG* timg, const GtxSurface& s, s32 imageOffset) {
    timg->imageOffset = imageOffset;
    const u8 hdMips = static_cast<u8>(std::clamp<u32>(s.mipCount, 1u, 11u));
    timg->mipmapCount = hdMips;
    timg->maxLOD = static_cast<s8>((hdMips - 1) * 8);
    timg->maxAnisotropy = GX_ANISO_4;
}

u32 gx_base_level_size(u32 format, u32 w, u32 h);
void alias_gc_source_key(const ResTIMG* timg, const u8* pixels, const u8* end);

bool register_hd_bti_replacement_for_buffer(const TphdPack& pack, const TphdPack* gcPack,
    std::string_view resourceName, void* buffer, size_t resourceSize, bool replaceExistingPointer) {
    if (buffer == nullptr || resourceSize < 0x20 || !endsWithSuffixCI(resourceName, ".bti")) {
        return false;
    }

    const TmpkEntry* gtx = findGtxBySuffixChain(pack, gcPack, resourceName);
    if (!gtx) {
        return false;
    }

    auto surfaces = parseGtx(gtx->data);
    if (surfaces.empty()) {
        return false;
    }

    const auto& s = surfaces[0];
    if (s.baseData.empty()) {
        return false;
    }

    const Gx2FormatMapping* m = findFormatMapping(s.format);
    if (!m) {
        return false;
    }

    auto* timg = reinterpret_cast<ResTIMG*>(buffer);
    // A GC texture with its pixels right after the header (hybrid archives): its GC source key is
    // aliased to the HD texture, so a mod replacing the GC texture changes it.
    const bool realData = s32(timg->imageOffset) == 0x20 &&
        0x20 + size_t(gx_base_level_size(timg->format, timg->width, timg->height)) <= resourceSize &&
        gx_base_level_size(timg->format, timg->width, timg->height) != 0;
    // A GC texture keeps its own header (mip count): code that reads its pixels (mods) must
    // not size them by the HD mips. The HD texture is still drawn on it.
    if (!realData) {
        applyTimgAttributes(timg, s, 0x20);
    }
    registerHdSurface(*m, s, static_cast<u8*>(buffer) + 0x20, gtx->name, 0, replaceExistingPointer);
    if (realData) {
        alias_gc_source_key(timg, static_cast<u8*>(buffer) + 0x20, static_cast<u8*>(buffer) + resourceSize);
    }
    return true;
}

// Absolute offset of slot `slotIdx`'s BTI header within a BMD's TEX1 block.
// Returns 0 on failure (the TEX1 table never sits at offset 0, so 0 is a
// safe sentinel).
u32 bmdSlotBtiOffset(std::span<const u8> bmd, u32 slotIdx) {
    constexpr size_t kBlocksOffset = offsetof(J3DModelFileData, mBlocks);  // = 0x20
    if (bmd.size() < kBlocksOffset ||
        std::memcmp(bmd.data(), "J3D2", 4) != 0) return 0;

    const auto* fileData = reinterpret_cast<const J3DModelFileData*>(bmd.data());
    const u32 numSections = fileData->mBlockNum;
    size_t pos = kBlocksOffset;

    for (u32 i = 0; i < numSections && pos + sizeof(J3DModelBlock) <= bmd.size(); ++i) {
        const auto* blk = reinterpret_cast<const J3DModelBlock*>(bmd.data() + pos);
        const u32 blockSize = blk->mBlockSize;
        if (blk->mBlockType == 'TEX1') {
            const auto* tex1 = reinterpret_cast<const J3DTextureBlock*>(bmd.data() + pos);
            const u16 numTex = tex1->mTextureNum;
            if (slotIdx >= numTex) return 0;
            const size_t btiAbs = pos + static_cast<u32>(tex1->mpTextureRes) + slotIdx * 0x20;
            if (btiAbs + 0x20 > bmd.size()) return 0;
            return static_cast<u32>(btiAbs);
        }
        if (blockSize == 0) break;
        pos += blockSize;
    }
    return 0;
}

// Size of the base level of a GX texture (the part aurora hashes for source keys).
u32 gx_base_level_size(u32 format, u32 w, u32 h) {
    u32 bw = 4, bh = 4, bytes = 32;
    switch (format) {
    case GX_TF_I4: case GX_TF_C4: case GX_TF_CMPR: bw = 8; bh = 8; break;
    case GX_TF_I8: case GX_TF_IA4: case GX_TF_C8: bw = 8; bh = 4; break;
    case GX_TF_IA8: case GX_TF_RGB565: case GX_TF_RGB5A3: case GX_TF_C14X2: break;
    case GX_TF_RGBA8: bytes = 64; break;
    default: return 0;
    }
    return ((w + bw - 1) / bw) * ((h + bh - 1) / bh) * bytes;
}

// GC textures of hybrid archives under an HD texture (registered on their pixels). When a mod
// replaces such a GC texture (by its content: a recolour, a GC texture pack), the HD texture is
// taken off that pointer so aurora draws the mod one; it comes back when the mod removes it.
// Palette textures are left out.
struct GcOverride {
    ResTIMG header;
    u32 size;
    bool hdOff = false;
};
std::mutex g_gcOverrideMutex;
std::unordered_map<const u8*, GcOverride>& g_gcOverrides() {
    static auto* m = new std::unordered_map<const u8*, GcOverride>{};
    return *m;
}

// A mod replacement exists for the GC texture at `pixels`. Asked on a copy of the pixels: the
// pointer lookup then misses and only a replacement keyed by the GC content answers.
bool gc_texture_replaced(const u8* pixels, const GcOverride& o) {
    std::vector<u8> copy(pixels, pixels + o.size);
    GXTexObj obj;
    GXInitTexObj(&obj, copy.data(), o.header.width, o.header.height, (GXTexFmt)o.header.format, GX_CLAMP,
                 GX_CLAMP, GX_FALSE);
    return aurora::texture::has_replacement(&obj);
}

void gc_override_apply(const u8* pixels, GcOverride& o) {
    const bool replaced = gc_texture_replaced(pixels, o);
    if (replaced == o.hdOff) {
        return;
    }
    if (replaced) {
        aurora::texture::unregister_replacements(
            aurora::texture::ReplacementKey{aurora::texture::TexturePointerKey{.data = pixels}});
        o.hdOff = true;
        return;
    }
    std::lock_guard lk{g_cacheMutex};
    if (const auto it = g_hdRegistrars().find(pixels); it != g_hdRegistrars().end()) {
        auto registration = it->second();
        if (registration.id != 0) {
            g_textureReplacementGroup().registrations.push_back(std::move(registration));
        }
    }
    o.hdOff = false;
}

void alias_gc_source_key(const ResTIMG* timg, const u8* pixels, const u8* end) {
    if (timg->indexTexture != 0 || timg->numColors != 0) {
        return;
    }
    const u32 size = gx_base_level_size(timg->format, timg->width, timg->height);
    if (size == 0 || pixels + size > end) {
        return;
    }
    std::lock_guard lk{g_gcOverrideMutex};
    GcOverride& o = g_gcOverrides()[pixels];
    o.header = *timg;
    o.size = size;
    o.hdOff = false;
    gc_override_apply(pixels, o);
}

size_t register_hd_bmd_textures_for_buffer(const TphdPack& pack, const TphdPack* gcPack,
    std::string_view resourceName, void* buffer, size_t resourceSize, bool replaceExistingPointer) {
    if (buffer == nullptr || resourceSize < 0x20) return 0;
    if (!endsWithSuffixCI(resourceName, ".bmd") &&
        !endsWithSuffixCI(resourceName, ".bdl")) return 0;

    const TmpkEntry* gtx = findGtxBySuffixChain(pack, gcPack, resourceName);
    if (gtx == nullptr) return 0;

    std::span<u8> bmdBytes(static_cast<u8*>(buffer), resourceSize);
    auto surfaces = parseGtx(gtx->data);
    size_t reg = 0;
    // A hybrid BMD (build_hybrid_arc: Wii U model with the GC TEX1) has the real GC pixels: every
    // slot keeps its own data, the HD texture is registered on it and the GC source key of the
    // slot is aliased to it, so a mod replacing that GC texture changes the HD model.
    bool realData = !surfaces.empty();
    {
        // Wii U stubs point the slots into the header table itself; real data (the GC TEX1 of a
        // hybrid model) comes after the headers, with room for the base level of each slot.
        const u32 lastHdr = surfaces.empty() ? 0 : bmdSlotBtiOffset(bmdBytes, u32(surfaces.size() - 1));
        const size_t headersEnd = lastHdr == 0 ? 0 : size_t(lastHdr) + 0x20;
        for (u32 i = 0; i < surfaces.size() && realData; ++i) {
            const u32 btiAbs = bmdSlotBtiOffset(bmdBytes, i);
            if (btiAbs == 0) continue;
            const auto* timg = reinterpret_cast<const ResTIMG*>(bmdBytes.data() + btiAbs);
            const s64 abs = s64(btiAbs) + s32(timg->imageOffset);
            const u32 base = gx_base_level_size(timg->format, timg->width, timg->height);
            realData = headersEnd != 0 && timg->imageOffset != 0 && base != 0 &&
                       abs >= s64(headersEnd) && size_t(abs) + base <= resourceSize;
        }
    }
    for (u32 i = 0; i < surfaces.size(); ++i) {
        const auto& s = surfaces[i];
        if (s.baseData.empty()) continue;
        const Gx2FormatMapping* m = findFormatMapping(s.format);
        if (!m) continue;

        // HD-stub BMDs collapse every BTI's imageOffset to the same
        // pixel address. Rewrite each to be slot-unique so our pointer
        // map doesn't overwrite.
        const u32 btiAbs = bmdSlotBtiOffset(bmdBytes, i);
        if (btiAbs == 0) continue;
        auto* timg = reinterpret_cast<ResTIMG*>(bmdBytes.data() + btiAbs);
        if (timg->imageOffset == 0) {
            HdLog.debug("Skip cross-arc placeholder slot {} in {}: "
                        "imageOffset==0",
                        i, gtx->name);
            continue;
        }

        if (realData) {
            u8* pixels = bmdBytes.data() + btiAbs + static_cast<s32>(timg->imageOffset);
            registerHdSurface(*m, s, pixels, gtx->name, i, replaceExistingPointer);
            alias_gc_source_key(timg, pixels, bmdBytes.data() + resourceSize);
            ++reg;
            continue;
        }
        const u32 newImgOff = 0x20 + i * 0x20;
        applyTimgAttributes(timg, s, static_cast<s32>(newImgOff));
        registerHdSurface(*m, s, bmdBytes.data() + btiAbs + newImgOff, gtx->name, i,
                          replaceExistingPointer);
        ++reg;
    }
    return reg;
}

// Lightweight RARC walker that returns per-file offsets without copying
// arc bytes — we need absolute pointers into the cached HD arc bytes
// (stable address) to match what the game later passes to GXInitTexObj.
struct ArcFileInfo {
    std::string path;  // e.g. "bmdr/model.bmd"
    u32 dataOffset;    // absolute offset from arc base
    u32 dataSize;
    bool compressed;
};

std::vector<ArcFileInfo> parseRarcFiles(std::span<const u8> arc) {
    std::vector<ArcFileInfo> out;
    if (arc.size() < 0x40 || std::memcmp(arc.data(), "RARC", 4) != 0) return out;

    constexpr size_t kMetaBase = sizeof(SArcHeader);  // = 0x20
    if (arc.size() < kMetaBase + sizeof(SArcDataInfo)) return out;

    const auto* hdr = reinterpret_cast<const SArcHeader*>(arc.data());
    const auto* dataInfo = reinterpret_cast<const SArcDataInfo*>(arc.data() + kMetaBase);

    const u32 nodeCount   = dataInfo->num_nodes;
    const size_t nodeTbl  = dataInfo->node_offset + kMetaBase;
    const size_t fileTbl  = dataInfo->file_entry_offset + kMetaBase;
    const size_t strTbl   = dataInfo->string_table_offset + kMetaBase;
    const size_t dataBase = kMetaBase + hdr->file_data_offset;

    auto readStringAt = [&](u32 offset) -> std::string {
        const u8* start = arc.data() + strTbl + offset;
        const u8* bufferEnd = arc.data() + arc.size();
        if (start >= bufferEnd) return {};

        const void* nul = std::memchr(start, 0,
                                      static_cast<size_t>(bufferEnd - start));
        const u8* terminator = nul ? static_cast<const u8*>(nul) : bufferEnd;
        return std::string(reinterpret_cast<const char*>(start),
                           static_cast<size_t>(terminator - start));
    };

    const auto* nodes = reinterpret_cast<const JKRArchive::SDIDirEntry*>(
        arc.data() + nodeTbl);
    const auto* files = reinterpret_cast<const JKRArchive::SDIFileEntry*>(
        arc.data() + fileTbl);

    for (u32 ni = 0; ni < nodeCount; ++ni) {
        const auto& node = nodes[ni];
        const std::string dirName = readStringAt(node.name_offset);
        const u16 fc       = node.num_entries;
        const u32 firstIdx = node.first_file_index;
        const bool isRoot = (ni == 0);

        for (u32 fi = 0; fi < fc; ++fi) {
            const auto& entry = files[firstIdx + fi];
            const u32 typeFlagsAndName = entry.type_flags_and_name_offset;
            const u8  typeFlags = static_cast<u8>(typeFlagsAndName >> 24);
            // Bit 0x01 = file, 0x02 = directory. We only want files.
            if ((typeFlags & 0x03) != 0x01) continue;

            std::string fname = readStringAt(typeFlagsAndName & 0xFFFFFF);
            if (fname == "." || fname == "..") continue;

            out.push_back({
                (!isRoot && !dirName.empty())
                    ? dirName + "/" + fname
                    : std::move(fname),
                static_cast<u32>(dataBase + entry.data_offset),
                entry.data_size,
                (typeFlags & JKRARCHIVE_ATTR_COMPRESSION) != 0,
            });
        }
    }
    return out;
}

// Walk the HD arc, pair BMDs with their pack.gz GTX entries, deswizzle each
// HD surface, and register the decoded bytes with aurora under the absolute
// pointer that GXInitTexObj will later receive.
//
// arcBytes must point at the mounted archive bytes the game will later use;
// aurora's pointer lookups depend on those addresses staying valid.
// Font sheets: a .bfn GLY1 block stores N glyph sheets back to back; JUTResFont hands each
// sheet's pixel pointer straight to GXInitTexObj. The TPHD pack keeps one GTX surface per sheet
// (same size and glyph grid, Wii U glyph design), so register surface i for sheet i.
size_t register_hd_bfn_sheets_for_buffer(const TphdPack& pack, const TphdPack* gcPack,
    std::string_view resourceName, u8* buffer, size_t resourceSize) {
    if (buffer == nullptr || resourceSize < 0x40 || !endsWithSuffixCI(resourceName, ".bfn")) {
        return 0;
    }
    const TmpkEntry* gtx = findGtxBySuffixChain(pack, gcPack, resourceName);
    if (!gtx) {
        return 0;
    }
    auto surfaces = parseGtx(gtx->data);
    if (surfaces.empty()) {
        return 0;
    }
    auto be32 = [](const u8* q) -> u32 {
        return (u32(q[0]) << 24) | (u32(q[1]) << 16) | (u32(q[2]) << 8) | u32(q[3]);
    };
    size_t reg = 0;
    u32 sheet = 0;
    size_t pos = 0x20;
    while (pos + 0x20 <= resourceSize) {
        const u8* b = buffer + pos;
        const u32 blkSize = be32(b + 4);
        if (blkSize < 8 || pos + blkSize > resourceSize) {
            break;
        }
        if (b[0] == 'G' && b[1] == 'L' && b[2] == 'Y' && b[3] == '1') {
            const u32 sheetSize = be32(b + 0x10);
            const u32 nSheets = sheetSize != 0 ? (blkSize - 0x20) / sheetSize : 0;
            for (u32 i = 0; i < nSheets && sheet < surfaces.size(); ++i, ++sheet) {
                const auto& srf = surfaces[sheet];
                const Gx2FormatMapping* m = findFormatMapping(srf.format);
                if (m == nullptr || srf.baseData.empty()) {
                    continue;
                }
                registerHdSurface(*m, srf, b + 0x20 + size_t(i) * sheetSize, resourceName, sheet, true);
                ++reg;
            }
        }
        pos += blkSize;
    }
    return reg;
}

void register_hd_textures_for_arc(std::span<u8> arcBytes, const std::vector<ArcFileInfo>& files,
    const TphdPack& pack, const TphdPack* gcPack, std::string_view arcLabel) {
    ZoneScoped;
    ZoneText(arcLabel.data(), arcLabel.size());
    size_t bmdReg = 0;
    size_t btiReg = 0;
    size_t deferred = 0;

    // Phase A: per-slot textures inside BMD/BDL models.
    for (const auto& f : files) {
        if (f.compressed) {
            ++deferred;
            continue;
        }
        bmdReg += register_hd_bmd_textures_for_buffer(pack, gcPack, f.path, arcBytes.data() + f.dataOffset, f.dataSize, false);
    }

    // Phase B: standalone .bti files. Each BTI is its own arc entry; the
    // game loads it via JUTTexture (or similar) which calls GXInitTexObj
    // with `(u8*)resTIMG + imageOffset`. Register that exact pointer.
    for (const auto& f : files) {
        if (f.compressed) continue;
        if (register_hd_bti_replacement_for_buffer(pack, gcPack, f.path, arcBytes.data() + f.dataOffset, f.dataSize, false)) {
            ++btiReg;
        }
    }

    // Phase C: font glyph sheets. Disabled: the Wii U sheets do not match the GC glyph grid
    // as-is (garbled text); kept until the sheet layout is decoded.
    constexpr bool kHdFontSheets = false;
    size_t bfnReg = 0;
    for (const auto& f : files) {
        if (!kHdFontSheets) break;
        if (f.compressed) continue;
        bfnReg += register_hd_bfn_sheets_for_buffer(pack, gcPack, f.path, arcBytes.data() + f.dataOffset, f.dataSize);
    }

    HdLog.debug("registerHdTextures[{}]: {} BMD-slot, {} standalone-BTI, {} font-sheet replacements, {} compressed deferred",
               arcLabel, bmdReg, btiReg, bfnReg, deferred);
}

// HD arcs whose Wii-U layouts don't match the GC UI pipeline.
constexpr std::string_view kHdSkipList[] = {
    "res/Layout/main2D.arc",
    "res/FieldMap/Field0.arc",
    // The Wii U res-f.arc declares region8 (the world map parchment) with its HD size (2764x2891)
    // and has Wii U map data, while the region textures / data come from the GC Field0.arc above:
    // the field map then computes the world bounds from the HD size and draws every region tiny.
    // Keep the GC arc (consistent sizes) and only take the HD texture from the pack.
    "res/FieldMap/res-f.arc",
};

std::filesystem::path hd_pack_path_for_arc(std::string_view resPath) {
    std::filesystem::path packPath = g_contentPath / std::string(resPath);
    packPath.replace_extension(".pack.gz");

    if (!resPath.starts_with("res/Layout/")) {
        return packPath;
    }

    const std::filesystem::path arcPath{std::string(resPath)};
    std::string revoStem = arcPath.stem().string();
    if (!revoStem.empty() && revoStem.back() != 'R') {
        revoStem += 'R';
    }

    const auto revoPackPath = g_contentPath / "res" / "LayoutRevo" /
                              (revoStem + ".pack.gz");
    if (path_exists(revoPackPath)) {
        return revoPackPath;
    }

    return packPath;
}

bool should_skip_hd_arc_mount(std::string_view resPath) {
    for (auto skip : kHdSkipList) {
        if (resPath == skip) return true;
    }
    if (hd_ui_gc_arc(resPath)) {
        return true;  // its screen uses the GC layout (a code mod hooks it, HdUi.hpp)
    }
    return false;
}

bool should_register_hd_pack_for_vanilla_arc(std::string_view resPath) {
    return resPath.starts_with("res/Layout/") || resPath.starts_with("res/LayoutRevo/") ||
           resPath == "res/FieldMap/Field0.arc" || resPath == "res/FieldMap/res-f.arc";
}

std::filesystem::path fallback_path_for_arc(std::string_view resPath,
                                              const std::filesystem::path& preferred) {
    if (!resPath.starts_with("res/Layout/")) return {};
    std::filesystem::path sibling = g_contentPath / std::string(resPath);
    sibling.replace_extension(".pack.gz");
    if (sibling == preferred || !path_exists(sibling)) return {};
    return sibling;
}

void* overlay_open(void* userData) {
    auto* entry = static_cast<HdOverlayEntry*>(userData);
    if (entry == nullptr) return nullptr;

    SDL_IOStream* stream = open_stream(entry->arcPath).release();
    if (stream == nullptr) {
        HdLog.warn("HD overlay open failed: {} ({})",
                   entry->arcPath.string(), SDL_GetError());
        return nullptr;
    }

    return stream;
}

void overlay_close(void* handle) {
    auto* stream = static_cast<SDL_IOStream*>(handle);
    if (stream == nullptr) return;
    SDL_CloseIO(stream);
}

int64_t overlay_read(void* handle, uint8_t* buf, size_t len) {
    auto* stream = static_cast<SDL_IOStream*>(handle);
    if (stream == nullptr || buf == nullptr) {
        return -1;
    }
    if (len == 0) {
        return 0;
    }
    const size_t got = SDL_ReadIO(stream, buf, len);
    if (got == 0 && SDL_GetIOStatus(stream) == SDL_IO_STATUS_ERROR) {
        return -1;
    }
    return static_cast<int64_t>(got);
}

int64_t overlay_seek(void* handle, int64_t offset, int32_t whence) {
    auto* stream = static_cast<SDL_IOStream*>(handle);
    if (stream == nullptr) {
        return -1;
    }
    const Sint64 pos = SDL_SeekIO(stream, offset, static_cast<SDL_IOWhence>(whence));
    return pos < 0 ? -1 : static_cast<int64_t>(pos);
}

void* mux_open(void* userData) {
    const auto* src = static_cast<const OverlaySource*>(userData);
    if (src != nullptr && src->buffer != nullptr) {
        return new OverlayHandle{false, nullptr, new BufferHandle{src->buffer, 0}};
    }
    if (src == nullptr || (src->mod && g_modOverlayCallbacks == nullptr)) return nullptr;
    void* handle = src->mod ? g_modOverlayCallbacks->open(src->userData) : overlay_open(src->userData);
    return handle != nullptr ? new OverlayHandle{src->mod, handle} : nullptr;
}

void mux_close(void* handle) {
    auto* h = static_cast<OverlayHandle*>(handle);
    if (h == nullptr) return;
    if (h->buffer != nullptr) {
        delete h->buffer;
    } else if (h->mod) {
        g_modOverlayCallbacks->close(h->handle);
    } else {
        overlay_close(h->handle);
    }
    delete h;
}

int64_t mux_read(void* handle, uint8_t* buf, size_t len) {
    auto* h = static_cast<OverlayHandle*>(handle);
    if (h == nullptr) return -1;
    if (BufferHandle* b = h->buffer) {
        const size_t n = std::min(len, b->data->size() - std::min(b->pos, b->data->size()));
        std::memcpy(buf, b->data->data() + b->pos, n);
        b->pos += n;
        return static_cast<int64_t>(n);
    }
    return h->mod ? g_modOverlayCallbacks->read(h->handle, buf, len) : overlay_read(h->handle, buf, len);
}

int64_t mux_seek(void* handle, int64_t offset, int32_t whence) {
    auto* h = static_cast<OverlayHandle*>(handle);
    if (h == nullptr) return -1;
    if (BufferHandle* b = h->buffer) {
        const int64_t base = whence == 1 ? int64_t(b->pos) : whence == 2 ? int64_t(b->data->size()) : 0;
        b->pos = size_t(std::clamp<int64_t>(base + offset, 0, int64_t(b->data->size())));
        return int64_t(b->pos);
    }
    return h->mod ? g_modOverlayCallbacks->seek(h->handle, offset, whence)
                  : overlay_seek(h->handle, offset, whence);
}

std::string lower_path(std::string_view s) {
    std::string out(s);
    for (auto& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

void ensure_overlay_callbacks_registered() {
    if (g_overlayCallbacksRegistered) {
        return;
    }
    static constexpr AuroraOverlayCallbacks callbacks{
        .open = mux_open,
        .close = mux_close,
        .read = mux_read,
        .seek = mux_seek,
    };
    aurora_dvd_overlay_callbacks(&callbacks);
    g_overlayCallbacksRegistered = true;
}

// Collects the HD arcs (and maps vanilla arcs to their HD texture packs). Paths a mod overlays
// are left to the mod.
namespace hybrid {
u32 be32(const u8* p) { return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | u32(p[3]); }
u16 be16(const u8* p) { return u16((p[0] << 8) | p[1]); }
void put32(u8* p, u32 v) { p[0] = u8(v >> 24); p[1] = u8(v >> 16); p[2] = u8(v >> 8); p[3] = u8(v); }

// TEX1 block of a BMD / BDL: offset and size, or {0, 0}.
std::pair<size_t, size_t> tex1_block(std::span<const u8> b) {
    if (b.size() < 0x20 || std::memcmp(b.data(), "J3D2", 4) != 0) return {0, 0};
    size_t pos = 0x20;
    for (u32 i = 0, n = be32(b.data() + 0x0C); i < n && pos + 8 <= b.size(); ++i) {
        const u32 size = be32(b.data() + pos + 4);
        if (size < 8 || pos + size > b.size()) break;
        if (std::memcmp(b.data() + pos, "TEX1", 4) == 0) return {pos, size};
        pos += size;
    }
    return {0, 0};
}

// Texture names of a TEX1 block, in slot order.
std::vector<std::string> tex1_names(std::span<const u8> b, size_t pos, size_t size) {
    std::vector<std::string> out;
    const u16 count = be16(b.data() + pos + 8);
    const size_t tab = pos + be32(b.data() + pos + 0x10);
    if (tab + 4 + size_t(count) * 4 > pos + size) return out;
    for (u16 i = 0; i < count; ++i) {
        const size_t str = tab + be16(b.data() + tab + 4 + i * 4 + 2);
        if (str >= pos + size) return {};
        const u8* e = static_cast<const u8*>(std::memchr(b.data() + str, 0, pos + size - str));
        if (e == nullptr) return {};
        out.emplace_back(reinterpret_cast<const char*>(b.data() + str), e - (b.data() + str));
    }
    return out;
}

// The Wii U model with the TEX1 block (headers and pixels) of the GC model, when both list the
// same textures in the same order (the materials index them).
// Bytes of a GC texture: every mip level (and its palette, see below).
size_t gx_texture_size(const u8* hdr) {
    const u32 fmt = hdr[0];
    const u32 w = be16(hdr + 2);
    const u32 h = be16(hdr + 4);
    const u32 mips = std::max<u32>(hdr[0x10] != 0 ? hdr[0x18] : 1, 1);
    size_t total = 0;
    for (u32 l = 0; l < mips; ++l) {
        total += gx_base_level_size(fmt, std::max<u32>(w >> l, 1), std::max<u32>(h >> l, 1));
    }
    return total;
}

// The Wii U model with a TEX1 block built for its own texture list (the materials index its
// slots) from the GC pixels: same textures in another order (al_swa / al_swb) or the GC model
// having more textures (demo37_pendt: O_gD_pendant + Hight, Wii U only O_gD_pendant).
std::vector<u8> hybrid_bmd(std::span<const u8> hd, std::span<const u8> gc) {
    const auto [hp, hs] = tex1_block(hd);
    const auto [gp, gs] = tex1_block(gc);
    if (hs == 0 || gs == 0) return {};
    const auto hn = tex1_names(hd, hp, hs);
    const auto gn = tex1_names(gc, gp, gs);
    if (hn.empty() || gn.empty()) return {};
    std::vector<size_t> from(hn.size());
    for (size_t i = 0; i < hn.size(); ++i) {
        // the k-th use of a name takes the k-th GC slot of that name (or its last one)
        size_t seen = 0, pick = gn.size();
        for (size_t k = 0; k < i; ++k) seen += hn[k] == hn[i];
        for (size_t j = 0, n = 0; j < gn.size(); ++j) {
            if (gn[j] != hn[i]) continue;
            pick = j;
            if (n++ == seen) break;
        }
        if (pick == gn.size()) return {};
        from[i] = pick;
    }
    const u8* g = gc.data() + gp;
    const size_t gHdrs = be32(g + 0x0C);
    const u8* h = hd.data() + hp;
    const size_t hTab = be32(h + 0x10);
    if (gHdrs + gn.size() * 0x20 > gs || hTab >= hs) return {};

    // TEX1: block header, the slot headers, the Wii U name table, then the pixels.
    const size_t n = hn.size();
    std::vector<u8> tex1(0x20 + n * 0x20, 0);
    std::memcpy(tex1.data(), "TEX1", 4);
    tex1[8] = u8(n >> 8);
    tex1[9] = u8(n);
    tex1[10] = 0xFF;
    tex1[11] = 0xFF;
    put32(tex1.data() + 0x0C, 0x20);
    put32(tex1.data() + 0x10, u32(tex1.size()));
    tex1.insert(tex1.end(), h + hTab, h + hs);
    for (size_t i = 0; i < n; ++i) {
        const u8* src = g + gHdrs + from[i] * 0x20;
        u8* dst = tex1.data() + 0x20 + i * 0x20;
        std::memcpy(dst, src, 0x20);
    }
    for (size_t i = 0; i < n; ++i) {
        const u8* src = g + gHdrs + from[i] * 0x20;
        const size_t hdrPos = 0x20 + i * 0x20;
        const s32 imgOff = s32(be32(src + 0x1C));
        const size_t imgAbs = gHdrs + from[i] * 0x20 + imgOff;
        const size_t imgSize = gx_texture_size(src);
        if (imgOff == 0 || imgSize == 0 || imgAbs + imgSize > gs) return {};
        tex1.resize((tex1.size() + 31) & ~size_t(31), 0);
        put32(tex1.data() + hdrPos + 0x1C, u32(tex1.size() - hdrPos));
        tex1.insert(tex1.end(), g + imgAbs, g + imgAbs + imgSize);
        const u16 colors = be16(src + 0x0A);
        const s32 palOff = s32(be32(src + 0x0C));
        if (colors != 0 && palOff != 0) {
            const size_t palAbs = gHdrs + from[i] * 0x20 + palOff;
            if (palAbs + size_t(colors) * 2 > gs) return {};
            tex1.resize((tex1.size() + 31) & ~size_t(31), 0);
            put32(tex1.data() + hdrPos + 0x0C, u32(tex1.size() - hdrPos));
            tex1.insert(tex1.end(), g + palAbs, g + palAbs + size_t(colors) * 2);
        }
    }
    tex1.resize((tex1.size() + 31) & ~size_t(31), 0);
    put32(tex1.data() + 4, u32(tex1.size()));

    std::vector<u8> out(hd.begin(), hd.begin() + hp);
    out.insert(out.end(), tex1.begin(), tex1.end());
    out.insert(out.end(), hd.begin() + hp + hs, hd.end());
    put32(out.data() + 8, u32(out.size()));
    return out;
}

// Files of a RARC by lowercased name (Yaz0 entries decoded).
std::unordered_map<std::string, std::vector<u8>> rarc_files(std::span<const u8> arc) {
    std::unordered_map<std::string, std::vector<u8>> out;
    for (const auto& f : parseRarcFiles(arc)) {
        if (size_t(f.dataOffset) + f.dataSize > arc.size()) continue;
        std::span<const u8> data(arc.data() + f.dataOffset, f.dataSize);
        std::vector<u8> bytes;
        if (auto d = tryDecodeYaz0(data)) {
            bytes = std::move(*d);
        } else if (f.compressed) {
            continue;
        } else {
            bytes.assign(data.begin(), data.end());
        }
        out.emplace(lower_path(f.path), std::move(bytes));
    }
    return out;
}
}  // namespace hybrid

// The GC disc image, opened a second time with nod (the library aurora reads it with): the DVD
// API sees the HD overlay, this reads the original files under it.
struct GcDisc {
    std::mutex mutex;
    std::string path;
    NodHandle* disc = nullptr;
    NodHandle* partition = nullptr;
    bool tried = false;
    std::unordered_map<std::string, u32> index;  // lowercased "res/..." path -> FST node
};
GcDisc& gc_disc() {
    static auto* d = new GcDisc{};
    return *d;
}

struct FstWalk {
    std::unordered_map<std::string, u32>* index;
    std::vector<std::pair<u32, std::string>> dirs;  // (end index, path prefix)
};

u32 gc_fst_visit(u32 idx, NodNodeKind kind, const char* name, u32 size, void* user) {
    auto* w = static_cast<FstWalk*>(user);
    while (!w->dirs.empty() && idx >= w->dirs.back().first) {
        w->dirs.pop_back();
    }
    const std::string prefix = w->dirs.empty() ? std::string{} : w->dirs.back().second;
    if (kind == NOD_NODE_KIND_DIRECTORY) {
        // The root (index 0) has no name.
        w->dirs.emplace_back(size, idx == 0 ? std::string{} : prefix + name + "/");
    } else {
        w->index->emplace(lower_path(prefix + name), idx);
    }
    return idx + 1;
}

// Opens the disc on first use (the caller holds the mutex).
bool gc_disc_open_locked(GcDisc& d) {
    if (d.partition != nullptr) return true;
    if (d.tried || d.path.empty()) return false;
    d.tried = true;
    if (nod_disc_open(d.path.c_str(), nullptr, &d.disc) != NOD_RESULT_OK || d.disc == nullptr) {
        HdLog.warn("GC disc: cannot open {}", d.path);
        d.disc = nullptr;
        return false;
    }
    if (nod_disc_open_partition_kind(d.disc, NOD_PARTITION_KIND_DATA, nullptr, &d.partition) != NOD_RESULT_OK ||
        d.partition == nullptr)
    {
        HdLog.warn("GC disc: no data partition in {}", d.path);
        nod_free(d.disc);
        d.disc = nullptr;
        d.partition = nullptr;
        return false;
    }
    FstWalk walk{&d.index, {}};
    nod_partition_iterate_fst(d.partition, gc_fst_visit, &walk);
    HdLog.info("GC disc: {} files indexed for the hybrid / text archives", d.index.size());
    return true;
}

// The GC version of a disc file (under the HD overlay), Yaz0 decoded.
std::optional<std::vector<u8>> read_gc_base_file(const std::string& dvdPath) {
    GcDisc& d = gc_disc();
    std::lock_guard lk{d.mutex};
    if (!gc_disc_open_locked(d)) {
        return std::nullopt;
    }
    std::string key = lower_path(dvdPath);
    while (!key.empty() && key.front() == '/') key.erase(key.begin());
    const auto it = d.index.find(key);
    if (it == d.index.end()) {
        HdLog.debug("GC base read {}: not on the GC disc", dvdPath);
        return std::nullopt;
    }
    NodHandle* file = nullptr;
    if (nod_partition_open_file(d.partition, it->second, &file) != NOD_RESULT_OK || file == nullptr) {
        HdLog.warn("GC base read {}: open failed", dvdPath);
        return std::nullopt;
    }
    std::vector<u8> bytes;
    u8 buf[0x10000];
    for (;;) {
        const int64_t n = nod_read(file, buf, sizeof(buf));
        if (n <= 0) break;
        bytes.insert(bytes.end(), buf, buf + n);
    }
    nod_free(file);
    if (bytes.empty()) {
        return std::nullopt;
    }
    if (auto dec = tryDecodeYaz0(bytes)) return std::move(*dec);
    return bytes;
}

// TPHD + a mod replacing textures of these models (HdUi Ui::Models): the Wii U archive with every
// model whose texture list matches the GC one rebuilt with the GC TEX1 (see hybrid_bmd). Empty
// when nothing could be combined.
std::vector<u8> build_hybrid_arc(const std::filesystem::path& hdArcPath, const std::string& dvdPath) {
    auto hd = read_file(hdArcPath);
    auto gc = read_gc_base_file(dvdPath);
    if (!hd || !gc) {
        HdLog.warn("{}: no hybrid model archive (hd {}, gc {})", dvdPath, hd.has_value(), gc.has_value());
        return {};
    }
    if (auto d = tryDecodeYaz0(*hd)) hd = std::move(*d);
    if (hd->size() < 0x40 || std::memcmp(hd->data(), "RARC", 4) != 0 || gc->size() < 0x40 ||
        std::memcmp(gc->data(), "RARC", 4) != 0)
    {
        return {};
    }
    const auto gcFiles = hybrid::rarc_files(*gc);
    const u8* hdr = hd->data();
    const u32 dataBase = 0x20 + hybrid::be32(hdr + 0x0C);
    const u8* info = hdr + 0x20;
    const u32 numFiles = hybrid::be32(info + 0x08);
    const u32 fileTbl = 0x20 + hybrid::be32(info + 0x0C);
    const u32 dirTbl = 0x20 + hybrid::be32(info + 0x04);
    const u32 numDirs = hybrid::be32(info + 0x00);
    const u32 strTbl = 0x20 + hybrid::be32(info + 0x14);
    if (dataBase > hd->size() || fileTbl + size_t(numFiles) * 0x14 > hd->size()) return {};

    // Directory of each file entry (for the "dir/name" path the GC files are keyed by).
    std::vector<std::string> dirOf(numFiles);
    for (u32 d = 0; d < numDirs && dirTbl + size_t(d + 1) * 0x10 <= hd->size(); ++d) {
        const u8* n = hdr + dirTbl + size_t(d) * 0x10;
        const std::string dirName = reinterpret_cast<const char*>(hdr + strTbl + hybrid::be32(n + 4));
        const u16 count = hybrid::be16(n + 0x0A);
        const u32 first = hybrid::be32(n + 0x0C);
        for (u32 k = 0; k < count && first + k < numFiles; ++k) {
            dirOf[first + k] = d == 0 ? std::string{} : dirName;
        }
    }

    std::vector<u8> out(hd->begin(), hd->begin() + dataBase);
    size_t combined = 0;
    for (u32 i = 0; i < numFiles; ++i) {
        u8* e = out.data() + fileTbl + size_t(i) * 0x14;
        const u32 flagsName = hybrid::be32(e + 4);
        if (((flagsName >> 24) & 0x03) != 0x01) continue;  // directories
        const u32 off = hybrid::be32(e + 8);
        const u32 size = hybrid::be32(e + 12);
        if (dataBase + size_t(off) + size > hd->size()) return {};
        std::vector<u8> data(hd->begin() + dataBase + off, hd->begin() + dataBase + off + size);
        if (auto d = tryDecodeYaz0(data)) {
            data = std::move(*d);
        } else if (((flagsName >> 24) & 0x04) != 0) {
            return {};
        }
        hybrid::put32(e + 4, flagsName & ~(0x84u << 24));
        const std::string name = reinterpret_cast<const char*>(hdr + strTbl + (flagsName & 0xFFFFFF));
        const std::string key = lower_path(dirOf[i].empty() ? name : dirOf[i] + "/" + name);
        if (endsWithSuffixCI(name, ".bmd") || endsWithSuffixCI(name, ".bdl")) {
            if (const auto it = gcFiles.find(key); it != gcFiles.end()) {
                if (auto h = hybrid::hybrid_bmd(data, it->second); !h.empty()) {
                    data = std::move(h);
                    ++combined;
                }
            }
        } else if (endsWithSuffixCI(name, ".bti")) {
            // Standalone textures (e.g. Horse.arc tazuna.bti): the Wii U file is a header with no
            // pixels, the GC one is served (same size and format; the HD texture is still
            // registered on it when it is loaded).
            if (const auto it = gcFiles.find(key); it != gcFiles.end() && it->second.size() >= 0x20 &&
                                                   it->second.size() > data.size())
            {
                data = it->second;
                ++combined;
            }
        }
        out.resize((out.size() + 31) & ~size_t(31), 0);
        e = out.data() + fileTbl + size_t(i) * 0x14;  // resize may have moved the buffer
        hybrid::put32(e + 8, u32(out.size() - dataBase));
        hybrid::put32(e + 12, u32(data.size()));
        out.insert(out.end(), data.begin(), data.end());
    }
    if (combined == 0) {
        HdLog.warn("{}: no Wii U model matches the GC texture list", dvdPath);
        return {};
    }
    out.resize((out.size() + 31) & ~size_t(31), 0);
    hybrid::put32(out.data() + 0x04, u32(out.size()));
    hybrid::put32(out.data() + 0x10, u32(out.size() - dataBase));
    hybrid::put32(out.data() + 0x14, u32(out.size() - dataBase));
    hybrid::put32(out.data() + 0x18, 0);
    hybrid::put32(out.data() + 0x1C, 0);
    HdLog.info("{}: {} Wii U model(s) with the GC textures (mod texture replacements)", dvdPath,
               combined);
    return out;
}

void collect_hd_overlay_files_locked(std::vector<AuroraOverlayFile>& overlayFiles,
                                     std::vector<HdOverlayEntry*>& overlayEntries,
                                     const std::unordered_set<std::string>& modPaths) {
    if (g_contentPath.empty()) {
        return;
    }

    std::error_code ec;
    const auto resRoot = g_contentPath;
    if (!std::filesystem::is_directory(resRoot, ec)) {
        HdLog.warn("HD content path has no res directory: {}", g_contentPath.string());
        return;
    }

    const s32 baseEntryCount = aurora_dvd_base_entry_count();
    if (baseEntryCount <= 0) {
        HdLog.warn("DVD overlay skipped because no base DVD FST is loaded yet");
        return;
    }

    size_t modOverridden = 0;
    for (std::filesystem::recursive_directory_iterator it(resRoot, ec), end;
         !ec && it != end; it.increment(ec)) {
        const bool regularFile = it->is_regular_file(ec);
        if (ec) {
            ec.clear();
            continue;
        }
        if (!regularFile) continue;

        const auto& arcPath = it->path();
        
        const auto rel = arcPath.lexically_relative(g_contentPath);
        const std::string resPath = rel.generic_string();
        if (resPath.empty()) continue;
        if (modPaths.contains(lower_path("/" + resPath))) {
            ++modOverridden;
            continue;
        }

        if (should_register_hd_pack_for_vanilla_arc(resPath) && !hd_ui_gc_textures(resPath)) {
            auto packPath = hd_pack_path_for_arc(resPath);
            if (path_exists(packPath)) {
                auto& entry = g_overlayEntries().emplace_back();
                entry.dvdPath = "/" + resPath;
                entry.arcPath = arcPath;
                entry.packPath = std::move(packPath);

                const s32 entryNum = DVDConvertPathToEntrynum(entry.dvdPath.c_str());
                if (entryNum >= 0) {
                    g_entryNumToOverlay()[entryNum] = &entry;
                    HdLog.info("HD texture pack registered for vanilla arc: {} -> {}",
                               entry.dvdPath, entry.packPath.string());
                } else {
                    HdLog.warn("HD texture pack skipped because DVD path was not found: {}",
                               entry.dvdPath);
                }
            }
        }

        if (should_skip_hd_arc_mount(resPath)) continue;

        const auto fileSize = get_file_size(arcPath);
        if (!fileSize.has_value()) {
            HdLog.warn("HD overlay file size failed: {} ({})",
                       arcPath.string(), SDL_GetError());
            continue;
        }

        auto& entry = g_overlayEntries().emplace_back();
        entry.dvdPath = "/" + resPath;
        entry.arcPath = arcPath;
        entry.packPath = hd_pack_path_for_arc(resPath);
        entry.gcPackPath = fallback_path_for_arc(resPath, entry.packPath);
        entry.size = *fileSize;

        const std::vector<u8>* hybridBuf = nullptr;
        if (hd_ui_hybrid_arc(resPath)) {
            if (auto h = build_hybrid_arc(arcPath, entry.dvdPath); !h.empty()) {
                hybridBuf = &g_mergedOverlayBuffers().emplace_back(std::move(h));
                entry.size = hybridBuf->size();
            }
        }

        overlayFiles.push_back({
            .fileName = entry.dvdPath.c_str(),
            .userData = &g_overlaySources().emplace_back(OverlaySource{false, &entry, hybridBuf}),
            .size = entry.size,
        });
        overlayEntries.push_back(&entry);
    }

    HdLog.info("HD DVD overlay: {} files (arcs, .jpc and Audiores) from {}, {} left to mods",
               overlayFiles.size(), g_contentPath.string(), modOverridden);
}

// ---------------------------------------------------------------------------------------------
// Text mods in TPHD mode. A mod made for the GameCube replaces the message archives
// (res/Msg*/bmgres*.arc) with ones that lack the Wii U only messages (stamps, Ghost Lantern...).
// Its archive is served merged: the HD archive is the base (message order, flows, attributes) and
// every message the mod has with a non-empty text takes the mod text; the others keep the HD one.
// ---------------------------------------------------------------------------------------------

u32 rd32(const u8* p) { return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | u32(p[3]); }
u16 rd16(const u8* p) { return u16((p[0] << 8) | p[1]); }
void wr32(u8* p, u32 v) { p[0] = u8(v >> 24); p[1] = u8(v >> 16); p[2] = u8(v >> 8); p[3] = u8(v); }

struct BmgView {
    std::span<const u8> bytes;
    const u8* inf = nullptr;  // INF1 section
    const u8* dat = nullptr;  // DAT1 section
    const u8* mid = nullptr;  // MID1 section
    u32 datSize = 0;
    u16 count = 0;
    u16 entrySize = 0;
};

std::optional<BmgView> parse_bmg(std::span<const u8> b) {
    // Single-byte (CP1252) message files only, like the GC and Wii U western bmgres.
    if (b.size() < 0x20 || std::memcmp(b.data(), "MESGbmg1", 8) != 0 || b[0x10] != 1) return std::nullopt;
    BmgView v{b};
    size_t pos = 0x20;
    for (u32 i = 0, n = rd32(b.data() + 0x0C); i < n && pos + 8 <= b.size(); ++i) {
        const u8* s = b.data() + pos;
        const u32 size = rd32(s + 4);
        if (size < 8) return std::nullopt;
        // The Wii U files declare their last section (FLI1) a few bytes longer than the file.
        if (pos + size > b.size()) break;
        if (std::memcmp(s, "INF1", 4) == 0) v.inf = s;
        if (std::memcmp(s, "DAT1", 4) == 0) { v.dat = s; v.datSize = size - 8; }
        if (std::memcmp(s, "MID1", 4) == 0) v.mid = s;
        pos += size;
    }
    if (v.inf == nullptr || v.dat == nullptr || v.mid == nullptr) return std::nullopt;
    v.count = std::min(rd16(v.inf + 8), rd16(v.mid + 8));
    v.entrySize = rd16(v.inf + 10);
    if (v.entrySize < 4 || 16 + size_t(rd16(v.inf + 8)) * v.entrySize > rd32(v.inf + 4)) return std::nullopt;
    return v;
}

// Text of message i (escape sequences 0x1A <len> ... may hold zero bytes), without terminator.
std::span<const u8> bmg_text(const BmgView& v, u32 i) {
    const u32 off = rd32(v.inf + 16 + size_t(i) * v.entrySize);
    if (off >= v.datSize) return {};
    const u8* t = v.dat + 8 + off;
    const u32 max = v.datSize - off;
    u32 p = 0;
    while (p < max) {
        if (t[p] == 0x1A) {
            const u32 len = p + 1 < max ? t[p + 1] : 0;
            if (len < 2) break;
            p += len;
            continue;
        }
        if (t[p] == 0) break;
        ++p;
    }
    return {t, std::min(p, max)};
}

// Kind of text mod file, against the Wii U file it applies to: a Wii U one has every message id
// of it, a GC one lacks the Wii U-only ids (amiibo, Cave of Shadows, ...).
bool bmg_is_wiiu_format(std::span<const u8> orig, std::span<const u8> mod) {
    const auto o = parse_bmg(orig);
    const auto m = parse_bmg(mod);
    if (!o || !m) return false;
    std::unordered_set<u32> ids;
    for (u32 i = 0; i < m->count; ++i) ids.insert(rd32(m->mid + 16 + size_t(i) * 4));
    for (u32 i = 0; i < o->count; ++i) {
        if (!ids.contains(rd32(o->mid + 16 + size_t(i) * 4))) return false;
    }
    return true;
}

// `hd` (the Wii U file, maybe already merged with other mods) with the messages of `mod`:
// - GC mod: every message of the mod replaces the one with the same id (the GC text then wins for
//   the messages both versions share; the Wii U-only ones are not in the file and stay).
// - Wii U mod (`orig` = the untouched Wii U file): only the messages the mod changed against it.
std::vector<u8> merge_bmg(std::span<const u8> hd, std::span<const u8> mod, std::span<const u8> orig,
                          bool wiiuMod) {
    const auto h = parse_bmg(hd);
    const auto m = parse_bmg(mod);
    if (!h || !m || h->count != rd16(h->inf + 8)) {
        if (h.has_value() || m.has_value()) {  // files without messages (zel_unit.bmg) are kept
            HdLog.warn("Text mod: unsupported message file (hd {}, mod {})", h.has_value(), m.has_value());
        }
        return {};
    }
    std::unordered_map<u32, u32> modIndex;
    for (u32 i = 0; i < m->count; ++i) modIndex.emplace(rd32(m->mid + 16 + size_t(i) * 4), i);
    std::unordered_map<u32, u32> origIndex;
    const auto o = parse_bmg(orig);
    if (wiiuMod && o) {
        for (u32 i = 0; i < o->count; ++i) origIndex.emplace(rd32(o->mid + 16 + size_t(i) * 4), i);
    }

    std::vector<u8> inf(h->inf, h->inf + rd32(h->inf + 4));
    std::vector<u8> dat(8, 0);
    std::memcpy(dat.data(), "DAT1", 4);
    dat.push_back(0);  // offset 0: empty string
    for (u32 i = 0; i < h->count; ++i) {
        std::span<const u8> text = bmg_text(*h, i);
        const u32 id = rd32(h->mid + 16 + size_t(i) * 4);
        if (const auto it = modIndex.find(id); it != modIndex.end()) {
            const auto modText = bmg_text(*m, it->second);
            bool take = !modText.empty();
            if (take && wiiuMod && o) {
                if (const auto oi = origIndex.find(id); oi != origIndex.end()) {
                    const auto origText = bmg_text(*o, oi->second);
                    take = !std::equal(modText.begin(), modText.end(), origText.begin(), origText.end());
                }
            }
            if (take) text = modText;
        }
        u32 off = 0;
        if (!text.empty()) {
            off = u32(dat.size() - 8);
            dat.insert(dat.end(), text.begin(), text.end());
            dat.push_back(0);
        }
        wr32(inf.data() + 16 + size_t(i) * h->entrySize, off);
    }
    dat.resize((dat.size() + 31) & ~size_t(31), 0);
    wr32(dat.data() + 4, u32(dat.size()));

    std::vector<u8> out(hd.begin(), hd.begin() + 0x20);
    size_t pos = 0x20;
    for (u32 i = 0, n = rd32(hd.data() + 0x0C); i < n && pos + 8 <= hd.size(); ++i) {
        const u8* s = hd.data() + pos;
        const u32 size = u32(std::min<size_t>(rd32(s + 4), hd.size() - pos));
        if (s == h->inf) out.insert(out.end(), inf.begin(), inf.end());
        else if (s == h->dat) out.insert(out.end(), dat.begin(), dat.end());
        else out.insert(out.end(), s, s + size);
        pos += size;
    }
    wr32(out.data() + 0x08, u32(out.size()));
    return out;
}

// Rebuilds the HD RARC with each .bmg merged with the files of the same name of the text mods
// (in mod order: the GC mods first, then the Wii U ones, see merge_bmg). Returns an empty vector
// when nothing could be merged.
std::vector<u8> merge_message_arc(std::vector<u8> hd, const std::vector<std::vector<u8>>& mods) {
    if (auto d = tryDecodeYaz0(hd)) hd = std::move(*d);
    if (hd.size() < 0x40 || std::memcmp(hd.data(), "RARC", 4) != 0) return {};

    // Files of each mod archive by name; Yaz0 compressed entries are decoded.
    std::vector<std::unordered_map<std::string, std::vector<u8>>> modFilesList;
    for (std::vector<u8> mod : mods) {
        if (auto d = tryDecodeYaz0(mod)) mod = std::move(*d);
        if (mod.size() < 0x40 || std::memcmp(mod.data(), "RARC", 4) != 0) continue;
        std::unordered_map<std::string, std::vector<u8>> modFiles;
        for (const auto& f : parseRarcFiles(mod)) {
            if (size_t(f.dataOffset) + f.dataSize > mod.size()) continue;
            std::span<const u8> data(mod.data() + f.dataOffset, f.dataSize);
            std::vector<u8> bytes;
            if (auto d = tryDecodeYaz0(data)) {
                bytes = std::move(*d);
            } else if (f.compressed) {
                continue;  // Yay0 or unknown
            } else {
                bytes.assign(data.begin(), data.end());
            }
            std::string name = lower_path(f.path);
            if (const auto slash = name.rfind('/'); slash != std::string::npos) name = name.substr(slash + 1);
            modFiles.emplace(std::move(name), std::move(bytes));
        }
        if (!modFiles.empty()) modFilesList.push_back(std::move(modFiles));
    }
    if (modFilesList.empty()) {
        HdLog.warn("Text mod: no readable file in the mod archives");
        return {};
    }

    const u8* hdr = hd.data();
    const u32 dataBase = 0x20 + rd32(hdr + 0x0C);
    const u8* info = hdr + 0x20;
    const u32 numFiles = rd32(info + 0x08);
    const u32 fileTbl = 0x20 + rd32(info + 0x0C);
    const u32 strTbl = 0x20 + rd32(info + 0x14);
    if (dataBase > hd.size() || fileTbl + size_t(numFiles) * 0x14 > hd.size()) return {};

    std::vector<u8> out(hd.begin(), hd.begin() + dataBase);
    bool merged = false;
    for (u32 i = 0; i < numFiles; ++i) {
        u8* e = out.data() + fileTbl + size_t(i) * 0x14;
        const u32 flagsName = rd32(e + 4);
        if (((flagsName >> 24) & 0x03) != 0x01) continue;  // directories
        const u32 off = rd32(e + 8);
        const u32 size = rd32(e + 12);
        if (dataBase + size_t(off) + size > hd.size()) return {};
        std::vector<u8> data(hd.begin() + dataBase + off, hd.begin() + dataBase + off + size);
        if (auto d = tryDecodeYaz0(data)) {  // per-file Yaz0
            data = std::move(*d);
        } else if (((flagsName >> 24) & 0x04) != 0) {
            return {};
        }
        wr32(e + 4, flagsName & ~(0x84u << 24));
        const char* name = reinterpret_cast<const char*>(hdr + strTbl + (flagsName & 0xFFFFFF));
        if (endsWithSuffixCI(name, ".bmg")) {
            const std::vector<u8> orig = data;
            for (const bool wiiuPass : {false, true}) {
                for (const auto& modFiles : modFilesList) {
                    const auto it = modFiles.find(lower_path(name));
                    if (it == modFiles.end() || bmg_is_wiiu_format(orig, it->second) != wiiuPass) {
                        continue;
                    }
                    auto m = merge_bmg(data, it->second, orig, wiiuPass);
                    if (!m.empty()) {
                        data = std::move(m);
                        merged = true;
                    }
                }
            }
        }
        out.resize((out.size() + 31) & ~size_t(31), 0);
        e = out.data() + fileTbl + size_t(i) * 0x14;  // resize may have moved the buffer
        wr32(e + 8, u32(out.size() - dataBase));
        wr32(e + 12, u32(data.size()));
        out.insert(out.end(), data.begin(), data.end());
    }
    if (!merged) return {};
    out.resize((out.size() + 31) & ~size_t(31), 0);
    wr32(out.data() + 0x04, u32(out.size()));
    wr32(out.data() + 0x10, u32(out.size() - dataBase));
    wr32(out.data() + 0x14, u32(out.size() - dataBase));
    wr32(out.data() + 0x18, 0);
    wr32(out.data() + 0x1C, 0);
    return out;
}

// A single message file of a message archive given by a mod on its own
// ("/res/Msguk/bmgres/bmgres/zel_00.bmg", read by JKRArchive as an overlay of that file): the path
// of its archive ("/res/Msguk/bmgres.arc") and the file name, or false for any other path.
bool split_message_file_path(std::string_view path, std::string& arcPath, std::string& fileName) {
    const std::string lower = lower_path(path);
    if (!lower.starts_with("/res/msg") || !lower.ends_with(".bmg")) return false;
    const size_t a = lower.find('/', 5);                                  // after "/res/Msgxx"
    const size_t b = a == std::string::npos ? a : lower.find('/', a + 1);  // after the archive name
    if (b == std::string::npos || lower.substr(a + 1, b - a - 1).find("bmgres") != 0) return false;
    arcPath = std::string(path.substr(0, b)) + ".arc";
    fileName = lower.substr(lower.rfind('/') + 1);
    return true;
}

// The HD message file `fileName` of the archive `arcPath`, Yaz0 decoded (empty if not found).
std::vector<u8> read_hd_message_file(const std::string& arcPath, const std::string& fileName) {
    auto arc = read_file(g_contentPath / arcPath.substr(1));
    if (!arc) return {};
    if (auto d = tryDecodeYaz0(*arc)) arc = std::move(*d);
    for (const auto& f : parseRarcFiles(*arc)) {
        std::string name = lower_path(f.path);
        if (const auto slash = name.rfind('/'); slash != std::string::npos) name = name.substr(slash + 1);
        if (name != fileName || size_t(f.dataOffset) + f.dataSize > arc->size()) continue;
        std::span<const u8> data(arc->data() + f.dataOffset, f.dataSize);
        if (auto d = tryDecodeYaz0(data)) return std::move(*d);
        if (f.compressed) return {};
        return std::vector<u8>(data.begin(), data.end());
    }
    return {};
}

bool is_message_arc(std::string_view lowerPath) {
    return lowerPath.starts_with("/res/msg") && lowerPath.find("/bmgres") != std::string_view::npos &&
           lowerPath.ends_with(".arc");
}

// A GC text mod made for one region still fixes the other region's folder of the Wii U content
// (US English / French / Spanish <-> UK English / PAL French / PAL Spanish).
std::string alias_message_path(std::string_view path) {
    static const std::pair<std::string_view, std::string_view> kAlias[] = {
        {"/res/msguk/", "/res/Msgus/"},   {"/res/msgus/", "/res/Msguk/"},
        {"/res/msgfr/", "/res/Msgusfr/"}, {"/res/msgusfr/", "/res/Msgfr/"},
        {"/res/msgsp/", "/res/Msgussp/"}, {"/res/msgussp/", "/res/Msgsp/"},
    };
    const std::string lower = lower_path(path);
    for (const auto& [from, to] : kAlias) {
        if (lower.starts_with(from)) {
            return std::string(to) + std::string(path.substr(from.size()));
        }
    }
    return {};
}

std::vector<u8> read_mod_overlay_file(void* userData, size_t size) {
    std::vector<u8> out;
    if (g_modOverlayCallbacks == nullptr) return out;
    void* h = g_modOverlayCallbacks->open(userData);
    if (h == nullptr) return out;
    out.resize(size);
    size_t got = 0;
    while (got < size) {
        const int64_t n = g_modOverlayCallbacks->read(h, out.data() + got, size - got);
        if (n <= 0) break;
        got += size_t(n);
    }
    g_modOverlayCallbacks->close(h);
    out.resize(got);
    return out;
}

void rebuild_hd_overlay_locked() {
    std::unordered_set<std::string> modPaths;
    for (const auto& f : g_modOverlayFiles) {
        modPaths.insert(lower_path(f.dvdPath));
    }

    // Message archives of text mods merged with the HD ones, also under the other region's folder
    // when the mod does not provide it.
    struct MergedMsg {
        std::string path;
        const std::vector<u8>* buffer;
    };
    std::vector<MergedMsg> extraMsgs;
    std::unordered_map<std::string, const std::vector<u8>*> mergedByPath;
    if (!g_contentPath.empty()) {
        // Every text mod of a message archive (also those made for the other region's folder),
        // in mod order, merged together over the HD file.
        struct Target {
            std::string path;
            std::vector<std::vector<u8>> mods;
            std::string from;  // the mod's own path when it reaches this one through the alias
        };
        std::vector<Target> targets;
        auto targetFor = [&](const std::string& path) -> Target& {
            for (Target& t : targets) {
                if (lower_path(t.path) == lower_path(path)) return t;
            }
            return targets.emplace_back(Target{path, {}, {}});
        };
        for (const auto& f : g_modOverlayFiles) {
            if (!is_message_arc(lower_path(f.dvdPath))) continue;
            auto modData = read_mod_overlay_file(f.userData, f.size);
            targetFor(f.dvdPath).mods.push_back(modData);
            const std::string alias = alias_message_path(f.dvdPath);
            if (!alias.empty() && !modPaths.contains(lower_path(alias))) {
                Target& t = targetFor(alias);
                t.mods.push_back(std::move(modData));
                t.from = f.dvdPath;
            }
        }
        // A mod changes messages at run time (HdUi Ui::Text): the GC texts of the disc come first,
        // as a GC text mod, for every message archive the GC disc also has.
        if (!hd_ui(Ui::Text)) {
            std::error_code ec;
            for (std::filesystem::recursive_directory_iterator it(g_contentPath / "res", ec), end;
                 !ec && it != end; it.increment(ec))
            {
                const std::string rel = "/" + it->path().lexically_relative(g_contentPath).generic_string();
                if (!is_message_arc(lower_path(rel))) continue;
                auto gc = read_gc_base_file(rel);
                if (!gc) continue;
                Target& t = targetFor(rel);
                t.mods.insert(t.mods.begin(), std::move(*gc));
            }
        }
        for (Target& t : targets) {
            auto hd = read_file(g_contentPath / t.path.substr(1));
            if (!hd) continue;
            auto m = merge_message_arc(std::move(*hd), t.mods);
            if (m.empty()) {
                HdLog.warn("Text mod {}: could not merge with the HD messages", t.path);
                continue;
            }
            const auto* buf = &g_mergedOverlayBuffers().emplace_back(std::move(m));
            HdLog.info("{} text mod(s) merged with the HD messages of {}{}", t.mods.size(), t.path,
                       !t.from.empty() ? fmt::format(" (from {})", t.from) : "");
            if (modPaths.contains(lower_path(t.path))) {
                mergedByPath[lower_path(t.path)] = buf;
            } else {
                extraMsgs.push_back({t.path, buf});
                modPaths.insert(lower_path(t.path));
            }
        }

        // Text mods giving single message files of an archive (e.g. the Linkle mod:
        // "/res/Msguk/bmgres/bmgres/zel_00.bmg"): such a file replaces the whole HD .bmg, so the
        // Wii U-only messages (stamps, D-pad captions, Cave of Shadows...) would be lost. Each one
        // is served merged with the HD file of the same name, like the whole archives above.
        for (const auto& f : g_modOverlayFiles) {
            std::string arcPath, fileName;
            if (!split_message_file_path(f.dvdPath, arcPath, fileName)) continue;
            const std::vector<u8> hdBmg = read_hd_message_file(arcPath, fileName);
            if (hdBmg.empty()) continue;
            std::vector<u8> modBmg = read_mod_overlay_file(f.userData, f.size);
            if (auto d = tryDecodeYaz0(modBmg)) modBmg = std::move(*d);
            const bool wiiuMod = bmg_is_wiiu_format(hdBmg, modBmg);
            auto merged = merge_bmg(hdBmg, modBmg, hdBmg, wiiuMod);
            if (merged.empty()) {
                HdLog.warn("Text mod {}: could not merge with the HD messages", f.dvdPath);
                continue;
            }
            mergedByPath[lower_path(f.dvdPath)] = &g_mergedOverlayBuffers().emplace_back(std::move(merged));
            HdLog.info("Text mod {} merged with the HD messages of {} ({} mod)", f.dvdPath, arcPath,
                       wiiuMod ? "Wii U" : "GC");
        }
    }

    std::vector<AuroraOverlayFile> overlayFiles;
    std::vector<HdOverlayEntry*> overlayEntries;  // nullptr for mod files
    g_entryNumToOverlay().clear();
    collect_hd_overlay_files_locked(overlayFiles, overlayEntries, modPaths);

    static std::list<std::string> s_extraPaths;  // stable c_str for aurora
    for (const auto& x : extraMsgs) {
        overlayFiles.push_back({
            .fileName = s_extraPaths.emplace_back(x.path).c_str(),
            .userData = &g_overlaySources().emplace_back(OverlaySource{false, nullptr, x.buffer}),
            .size = x.buffer->size(),
        });
        overlayEntries.push_back(nullptr);
    }

    // Old merged buffers stay alive: a file opened from another thread may still read them.
    for (const auto& f : g_modOverlayFiles) {
        const auto mergedIt = mergedByPath.find(lower_path(f.dvdPath));
        const std::vector<u8>* merged = mergedIt != mergedByPath.end() ? mergedIt->second : nullptr;
        overlayFiles.push_back({
            .fileName = f.dvdPath.c_str(),
            .userData = &g_overlaySources().emplace_back(OverlaySource{true, f.userData, merged}),
            .size = merged != nullptr ? merged->size() : f.size,
        });
        overlayEntries.push_back(nullptr);
    }

    if (overlayFiles.empty() && !g_overlayCallbacksRegistered) {
        return;
    }
    ensure_overlay_callbacks_registered();

    std::vector overlayEntryNums(overlayFiles.size(), -1);
    aurora_dvd_overlay_files(overlayFiles.data(), overlayFiles.size(), overlayEntryNums.data());

    for (size_t i = 0; i < overlayEntryNums.size() && i < overlayEntries.size(); ++i) {
        auto* entry = overlayEntries[i];
        if (entry == nullptr) continue;
        if (overlayEntryNums[i] < 0) {
            HdLog.warn("HD overlay entry was not accepted by DVD FST: {}", entry->dvdPath);
            continue;
        }
        g_entryNumToOverlay()[overlayEntryNums[i]] = entry;
    }
}

}

std::optional<HdDecodedTexture> decode_hd_surface(const GtxSurface& s) {
    const Gx2FormatMapping* m = s.baseData.empty() ? nullptr : findFormatMapping(s.format);
    if (m == nullptr) {
        return std::nullopt;
    }
    auto decoded = deswizzleAllMips(*m, s);
    if (decoded.bytes.empty()) {
        return std::nullopt;
    }
    return HdDecodedTexture{
        .bytes = std::move(decoded.bytes),
        .width = s.width,
        .height = s.height,
        .mipCount = std::max(decoded.mipCount, 1u),
        .gxFormat = m->newGxFormat,
    };
}

const std::filesystem::path& hd_content_path() { return g_contentPath; }

void refresh_hd_overlay() {
    std::lock_guard lk{g_cacheMutex};
    if (g_contentPath.empty()) {
        return;
    }
    rebuild_hd_overlay_locked();
}

void set_mod_overlay_files(std::span<const AuroraOverlayFile> files, const AuroraOverlayCallbacks* callbacks) {
    std::lock_guard lk{g_cacheMutex};
    g_modOverlayCallbacks = callbacks;
    g_modOverlayFiles.clear();
    for (const auto& f : files) {
        g_modOverlayFiles.push_back({f.fileName, f.userData, f.size});
    }
    rebuild_hd_overlay_locked();
    HdLog.info("DVD overlay: {} mod file(s) over the HD content", g_modOverlayFiles.size());
}

void register_hd_particle_textures(std::string_view jpcStem, void* jpcBuffer, size_t jpcSize) {
    if (g_contentPath.empty() || jpcBuffer == nullptr || jpcSize < 0x10) return;
    auto* jpc = static_cast<u8*>(jpcBuffer);
    if (std::memcmp(jpc, "JPAC2-10", 8) != 0) return;

    const std::filesystem::path sidecar =
        g_contentPath / "tex" / "Particle" / (std::string(jpcStem) + ".jpc.gtx.gz");
    auto gz = read_file(sidecar);
    if (!gz) return;
    auto gfx2 = decompressGzip(*gz);
    if (!gfx2) return;
    auto surfaces = parseGtx(*gfx2);
    if (surfaces.empty()) return;

    // JPAC2-10 header: texture count @ +0x0A (BE u16), texture table @ +0x0C (BE u32).
    const u32 texCnt = *reinterpret_cast<const BE(u16)*>(jpc + 0x0A);
    const u32 texTableOff = *reinterpret_cast<const BE(u32)*>(jpc + 0x0C);
    if (texCnt != surfaces.size()) {
        HdLog.warn("HD particle {}: jpc texCnt {} != sidecar surfaces {} -> skip",
                   jpcStem, texCnt, surfaces.size());
        return;
    }

    size_t reg = 0;
    u32 off = texTableOff;
    for (u32 i = 0; i < texCnt && off + 0x40 <= jpcSize; ++i) {
        const u32 entrySize = *reinterpret_cast<const BE(u32)*>(jpc + off + 4);
        const char* texName = reinterpret_cast<const char*>(jpc + off + 0x0C);
        const auto& s = surfaces[i];
        const Gx2FormatMapping* m = s.baseData.empty() ? nullptr : findFormatMapping(s.format);
        if (m != nullptr && std::strncmp(texName, "dummy", 5) != 0) {
            auto* timg = reinterpret_cast<ResTIMG*>(jpc + off + 0x20);
            const s32 stored = timg->imageOffset;    
            const s32 imgOff = stored ? stored : 0x20;
            applyTimgAttributes(timg, s, imgOff);
            const void* pixelPtr = reinterpret_cast<const u8*>(timg) + imgOff;
            registerHdSurface(*m, s, pixelPtr, jpcStem, i,  true);
            ++reg;
        }
        off += entrySize ? entrySize : 0x40;
    }
    HdLog.debug("registerHdParticle[{}]: {}/{} textures registered", jpcStem, reg, texCnt);
}

void set_hd_content_path(std::filesystem::path contentPath) {
    g_contentPath = std::move(contentPath);
    std::lock_guard lk{g_cacheMutex};
    clear_hd_texture_registrations_locked();
    g_mountBuffers().clear();
    g_packCache().clear();
    g_overlayEntries().clear();
    g_entryNumToOverlay().clear();
    g_arcRanges().clear();
    rebuild_hd_overlay_locked();
    reload_user_hd_textures();
    load_los_table(g_contentPath);
    HdLog.info("HD content path set to: {}",
               g_contentPath.empty() ? "(disabled)" : g_contentPath.string());
}

enum class ModArcOverlay { None, Whole, Files };

// How mod overlays touch an archive: replaced as a whole, or files inside it patched.
ModArcOverlay mod_overlays_arc(std::string_view resPath) {
    const std::string wantArc = lower_path("/" + std::string(resPath));
    std::string wantDir = wantArc;
    if (wantDir.ends_with(".arc")) {
        wantDir.resize(wantDir.size() - 4);
        wantDir.push_back('/');
    }
    ModArcOverlay result = ModArcOverlay::None;
    std::lock_guard lk{g_cacheMutex};
    for (const auto& f : g_modOverlayFiles) {
        const std::string p = lower_path(f.dvdPath);
        if (p == wantArc) {
            return ModArcOverlay::Whole;
        }
        if (wantDir.ends_with('/') && p.starts_with(wantDir)) {
            result = ModArcOverlay::Files;
        }
    }
    return result;
}

void register_patched_hd_archive(std::string_view gcPath, void* arcBytes, size_t arcSize) {
    if (g_contentPath.empty() || arcBytes == nullptr || arcSize == 0) return;
    const std::string_view resPath = extractResPath(gcPath);
    if (resPath.empty() || should_skip_hd_arc_mount(resPath) ||
        mod_overlays_arc(resPath) != ModArcOverlay::Files)
    {
        return;
    }
    const auto hdPackPath = hd_pack_path_for_arc(resPath);
    auto hdPack = load_pack_cached(hdPackPath);
    if (hdPack == nullptr) return;
    std::shared_ptr<const TphdPack> gcPack;
    if (auto gcPackPath = fallback_path_for_arc(resPath, hdPackPath); !gcPackPath.empty()) {
        gcPack = load_pack_cached(gcPackPath);
    }
    const std::string label = std::filesystem::path(std::string(resPath)).filename().string();
    auto arcSpan = std::span{static_cast<uint8_t*>(arcBytes), arcSize};
    {
        std::lock_guard lk{g_cacheMutex};
        register_hd_arc_range_locked(arcSpan.data(), arcSpan.size(), label);
    }
    auto hdFiles = parseRarcFiles(std::span<const u8>(arcSpan.data(), arcSpan.size()));
    register_hd_textures_for_arc(arcSpan, hdFiles, *hdPack, gcPack.get(), label);
}

std::optional<std::vector<u8>*> try_load_hd_archive(std::string_view gcPath) {
    if (g_contentPath.empty()) return std::nullopt;

    std::string_view resPath = extractResPath(gcPath);
    if (resPath.empty()) return std::nullopt;

    if (should_skip_hd_arc_mount(resPath)) return std::nullopt;

    // Mod overlays win over Wii U archives (whole-archive replacements and per-file patches): the
    // archive the DVD layer loaded is kept (register_patched_hd_archive registers its HD textures
    // when only files inside it are patched).
    if (mod_overlays_arc(resPath) != ModArcOverlay::None) {
        return std::nullopt;
    }

    std::filesystem::path hdArcPath = g_contentPath / std::string(resPath);
    ZoneScoped;
#ifdef TRACY_ENABLE
    {
        auto fn = hdArcPath.filename().string();
        ZoneText(fn.c_str(), fn.size());
    }
#endif

    auto hdBytesOpt = read_file(hdArcPath);
    if (!hdBytesOpt) {
        return std::nullopt;
    }

    if (auto inflated = tryDecodeYaz0(*hdBytesOpt)) {
        HdLog.debug("HD arc Yaz0-decompressed: {} -> {} bytes",
                   hdArcPath.filename().string(), inflated->size());
        hdBytesOpt = std::move(inflated);
    }

    auto hdFiles = parseRarcFiles(std::span<const u8>(
        hdBytesOpt->data(), hdBytesOpt->size()));

    // Sidecar pack.gz holds the HD textures; GC sibling pack as per-texture fallback.
    auto hdPackPath = hd_pack_path_for_arc(resPath);
    auto hdPack = load_pack_cached(hdPackPath);
    std::shared_ptr<const TphdPack> gcPack;
    if (auto gcPackPath = fallback_path_for_arc(resPath, hdPackPath); !gcPackPath.empty()) {
        gcPack = load_pack_cached(gcPackPath);
    }

    // std::list keeps element addresses stable for aurora's pointer map.
    std::vector<u8>* mountBytes;
    std::string filename = hdArcPath.filename().string();
    {
        std::lock_guard lk{g_cacheMutex};
        g_mountBuffers().emplace_back(std::move(*hdBytesOpt));
        mountBytes = &g_mountBuffers().back();
        register_hd_arc_range_locked(mountBytes->data(), mountBytes->size(), filename);
    }

    HdLog.debug("HD arc mount buffer allocated: {} at {} ({} bytes, pack.gz={})",
               filename, static_cast<const void*>(mountBytes->data()),
               mountBytes->size(), hdPack ? "yes" : "no");

    if (hdPack != nullptr) {
        register_hd_textures_for_arc(*mountBytes, hdFiles, *hdPack, gcPack.get(), filename);
    }

    return mountBytes;
}

void register_mounted_hd_archive(s32 entryNum, void* arcBytes, size_t arcSize) {
    if (g_contentPath.empty()) return;
    if (entryNum < 0 || arcBytes == nullptr || arcSize == 0) return;

    std::filesystem::path packPath;
    std::filesystem::path gcPackPath;
    std::string label;
    {
        std::lock_guard lk{g_cacheMutex};
        auto it = g_entryNumToOverlay().find(entryNum);
        if (it == g_entryNumToOverlay().end()) return;
        packPath = it->second->packPath;
        gcPackPath = it->second->gcPackPath;
        label = it->second->arcPath.filename().string();
    }

    auto arcSpan = std::span{static_cast<uint8_t*>(arcBytes), arcSize};
    {
        std::lock_guard lk{g_cacheMutex};
        register_hd_arc_range_locked(arcSpan.data(), arcSpan.size(), label);
    }

    auto hdPack = load_pack_cached(packPath);
    if (hdPack == nullptr) {
        return;
    }
    std::shared_ptr<const TphdPack> gcPack;
    if (!gcPackPath.empty()) {
        gcPack = load_pack_cached(gcPackPath);
    }

    auto hdFiles = parseRarcFiles(std::span<const u8>(arcSpan.data(), arcSpan.size()));
    register_hd_textures_for_arc(arcSpan, hdFiles, *hdPack, gcPack.get(), label);
}

void register_copied_hd_resource(s32 entryNum, std::string_view resourceName, void* buffer,
                            size_t resourceSize) {
    if (g_contentPath.empty()) return;
    if (entryNum < 0 || buffer == nullptr || resourceSize < 0x20) return;

    const bool isBti = endsWithSuffixCI(resourceName, ".bti");
    const bool isBmd = endsWithSuffixCI(resourceName, ".bmd") ||
                       endsWithSuffixCI(resourceName, ".bdl");
    if (!isBti && !isBmd) return;

    std::filesystem::path packPath;
    std::filesystem::path gcPackPath;
    {
        std::lock_guard lk{g_cacheMutex};
        auto it = g_entryNumToOverlay().find(entryNum);
        if (it == g_entryNumToOverlay().end()) {
            return;
        }
        packPath = it->second->packPath;
        gcPackPath = it->second->gcPackPath;
    }

    auto hdPack = load_pack_cached(packPath);
    if (hdPack == nullptr) {
        return;
    }
    std::shared_ptr<const TphdPack> gcPack;
    if (!gcPackPath.empty()) {
        gcPack = load_pack_cached(gcPackPath);
    }

    if (isBti) {
        register_hd_bti_replacement_for_buffer(*hdPack, gcPack.get(), resourceName, buffer, resourceSize, true);
    } else {
        register_hd_bmd_textures_for_buffer(*hdPack, gcPack.get(), resourceName, buffer, resourceSize, true);
    }
}

std::optional<size_t> find_registered_hd_archive_remaining(const void* ptr) {
    if (ptr == nullptr) return std::nullopt;

    const auto p = reinterpret_cast<uintptr_t>(ptr);
    std::lock_guard lk{g_cacheMutex};
    for (const auto& range : g_arcRanges()) {
        const auto begin = reinterpret_cast<uintptr_t>(range.begin);
        const auto end = begin + range.size;
        if (p >= begin && p < end) {
            return end - p;
        }
    }
    return std::nullopt;
}

std::optional<std::vector<u8>> read_hd_arc_file(std::string_view resPath, std::string_view filePath) {
    if (g_contentPath.empty()) return std::nullopt;

    // One decoded Wii U archive is kept (the field map reads every room of a region in a row).
    static std::mutex s_mutex;
    static std::string s_arcPath;
    static std::vector<u8> s_arcBytes;
    static std::vector<ArcFileInfo> s_files;

    std::lock_guard lk{s_mutex};
    if (s_arcPath != resPath) {
        s_arcPath = std::string(resPath);
        s_arcBytes.clear();
        s_files.clear();
        auto bytes = read_file(g_contentPath / std::string(resPath));
        if (bytes) {
            if (auto inflated = tryDecodeYaz0(*bytes)) {
                bytes = std::move(inflated);
            }
            s_arcBytes = std::move(*bytes);
            s_files = parseRarcFiles(std::span<const u8>(s_arcBytes.data(), s_arcBytes.size()));
        }
    }

    for (const auto& f : s_files) {
        if (f.path.size() != filePath.size()) continue;
        bool same = true;
        for (size_t i = 0; i < f.path.size() && same; i++) {
            same = std::tolower(static_cast<unsigned char>(f.path[i])) ==
                   std::tolower(static_cast<unsigned char>(filePath[i]));
        }
        if (!same) continue;
        if (static_cast<size_t>(f.dataOffset) + f.dataSize > s_arcBytes.size()) return std::nullopt;
        std::span<const u8> data(s_arcBytes.data() + f.dataOffset, f.dataSize);
        if (auto inflated = tryDecodeYaz0(data)) {
            return inflated;
        }
        return std::vector<u8>(data.begin(), data.end());
    }
    return std::nullopt;
}

std::pair<u16, u16> hd_timg_size(const void* timg) {
    const u8* t = static_cast<const u8*>(timg);
    const u16 w = u16((t[2] << 8) | t[3]);
    const u16 h = u16((t[4] << 8) | t[5]);
    const s32 off = s32((u32(t[0x1C]) << 24) | (u32(t[0x1D]) << 16) | (u32(t[0x1E]) << 8) | t[0x1F]);
    std::lock_guard dl{g_hdDimsMutex};
    if (const auto it = g_hdDims().find(t + off); it != g_hdDims().end()) {
        return it->second;
    }
    return {w, h};
}

u16 hd_timg_width(const void* timg) {
    return timg != nullptr ? hd_timg_size(timg).first : 0;
}

u16 hd_timg_height(const void* timg) {
    return timg != nullptr ? hd_timg_size(timg).second : 0;
}

void set_gc_disc_path(const char* i_path) {
    GcDisc& d = gc_disc();
    std::lock_guard lk{d.mutex};
    if (d.partition != nullptr) nod_free(d.partition);
    if (d.disc != nullptr) nod_free(d.disc);
    d.partition = nullptr;
    d.disc = nullptr;
    d.tried = false;
    d.index.clear();
    d.path = i_path != nullptr ? i_path : "";
}

void recheck_gc_texture_overrides() {
    std::lock_guard lk{g_gcOverrideMutex};
    for (auto& [pixels, o] : g_gcOverrides()) {
        gc_override_apply(pixels, o);
    }
}

std::unordered_map<std::string, std::vector<GcTextureKey>> gc_archive_texture_keys(const std::string& dvdPath) {
    std::unordered_map<std::string, std::vector<GcTextureKey>> out;
    auto arc = read_gc_base_file(dvdPath);
    if (!arc || arc->size() < 0x40 || std::memcmp(arc->data(), "RARC", 4) != 0) {
        return out;
    }
    const auto keyOf = [](const u8* hdr, const u8* hdrBase, std::span<const u8> file) -> std::optional<GcTextureKey> {
        const u8 fmt = hdr[0];
        const u16 w = hybrid::be16(hdr + 2);
        const u16 h = hybrid::be16(hdr + 4);
        const s32 off = s32(hybrid::be32(hdr + 0x1C));
        const u32 size = gx_base_level_size(fmt, w, h);
        const u8* pixels = hdrBase + off;
        if (size == 0 || off == 0 || pixels < file.data() || pixels + size > file.data() + file.size()) {
            return std::nullopt;
        }
        return GcTextureKey{XXH64(pixels, size, 0), w, h, fmt};
    };
    for (auto& [path, bytes] : hybrid::rarc_files(*arc)) {
        // "dir/name", as the Wii U texture packs name the files (tex/<...>/<dir>/<name>.gtx)
        std::string key = path;
        if (const size_t a = key.rfind('/'); a != std::string::npos && a > 0) {
            if (const size_t b = key.rfind('/', a - 1); b != std::string::npos) {
                key = key.substr(b + 1);
            }
        }
        std::span<const u8> file(bytes);
        std::vector<GcTextureKey> keys;
        if (endsWithSuffixCI(path, ".bti") && file.size() >= 0x20) {
            if (auto k = keyOf(file.data(), file.data(), file)) keys.push_back(*k);
        } else if (endsWithSuffixCI(path, ".bmd") || endsWithSuffixCI(path, ".bdl")) {
            const auto [pos, size] = hybrid::tex1_block(file);
            if (size != 0) {
                const u16 count = hybrid::be16(file.data() + pos + 8);
                const size_t hdrs = pos + hybrid::be32(file.data() + pos + 0x0C);
                for (u16 t = 0; t < count && hdrs + size_t(t + 1) * 0x20 <= file.size(); ++t) {
                    const u8* hdr = file.data() + hdrs + size_t(t) * 0x20;
                    auto k = keyOf(hdr, hdr, file);
                    keys.push_back(k.value_or(GcTextureKey{}));
                }
            }
        }
        if (!keys.empty()) {
            out.emplace(std::move(key), std::move(keys));
        }
    }
    return out;
}

}

