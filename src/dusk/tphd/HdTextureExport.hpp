#ifndef DUSK_TPHD_HD_TEXTURE_EXPORT_HPP
#define DUSK_TPHD_HD_TEXTURE_EXPORT_HPP

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include <aurora/texture.hpp>
#include <dolphin/types.h>

namespace dusk::tphd {

struct GtxSurface;

// TPHD texture packs.
//
// Every Wii U texture is named after the XXH64 hash of its GTX base level:
//   tphd_{width}x{height}_{hash:016x}.dds|.png   (+ "_mipN" sidecars for PNG)
// Files with that name anywhere under <data folder>/texture_replacements/ replace the HD texture
// with the same hash. They are loaded synchronously the first time the texture is drawn.

std::string hd_texture_name(const GtxSurface& s);

// Rescans <data folder>/texture_replacements/ for "tphd_" files. Textures already registered keep
// their current replacement until their archive is loaded again.
void reload_user_hd_textures();
struct UserHdTexture {
    std::filesystem::path path;
    int32_t priority = 0;  // see texture_replacements::folder_priority
};
std::optional<UserHdTexture> find_user_hd_texture(const GtxSurface& s);

// Parses "tphd_{w}x{h}_{hash:016x}.dds|.png" (rejecting "_mipN" sidecars) and returns the hash.
std::optional<u64> parse_hd_texture_filename(std::string_view filename);

// Virtual tphd_* texture replacements provided by active .dusk mod bundles (win over user packs).
struct ModHdTexture {
    std::string path;
    aurora::texture::VirtualFileSource source;
    std::shared_ptr<void> keepalive;
    int32_t priority = 0;
};
void register_mod_hd_texture(const void* owner, u64 hash, ModHdTexture tex);
void clear_mod_hd_textures(const void* owner);
std::optional<ModHdTexture> find_mod_hd_texture(const GtxSurface& s);
// The file of a mod bundle texture (extracted once to the cache folder) to register it from.
std::optional<std::filesystem::path> mod_hd_texture_file(const ModHdTexture& tex);
// Export target: the base game (empty, texture_dumps/tphd) or a mod id
// (texture_replacements/<mod id>, loaded while that mod is active).
void set_hd_texture_export_mod(std::string_view modId);
const std::string& hd_texture_export_mod();

struct HdTextureExportOptions {
    bool stages = true;
    bool objects = true;
    bool ui = true;
    bool particles = true;
    bool other = true;
    bool png = false;  // DDS (with mipmaps) otherwise
};

struct HdTextureExportProgress {
    bool running = false;
    bool finished = false;
    u32 packsDone = 0;
    u32 packsTotal = 0;
    u32 texturesWritten = 0;
    u64 bytesWritten = 0;
    std::string current;
    std::string error;
};

std::filesystem::path hd_texture_export_root();
void start_hd_texture_export(const HdTextureExportOptions& options);
void cancel_hd_texture_export();
HdTextureExportProgress hd_texture_export_progress();

}

#endif
