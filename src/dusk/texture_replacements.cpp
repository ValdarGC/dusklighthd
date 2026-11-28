#include "dusk/texture_replacements.hpp"

#include <aurora/texture.hpp>
#include <borealis/io.hpp>

#include <filesystem>
#include <system_error>

#include "dusk/logging.h"
#include "dusk/main.h"
#include "dusk/settings.h"
#include "dusk/tphd/HdTextureExport.hpp"

namespace dusk::texture_replacements {
namespace {
aurora::texture::ReplacementGroup s_directoryGroup;
}

void reload() {
    aurora::texture::unregister_replacements(s_directoryGroup);
    s_directoryGroup.registrations.clear();
    tphd::reload_user_hd_textures();

    // TPHD mode only takes packs made for the HD textures (tphd_*, see HdTextureExport.hpp).
    if (!getSettings().game.enableTextureReplacements || tphd_active()) {
        return;
    }

    const auto root = ConfigPath / "texture_replacements";
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    for (std::filesystem::recursive_directory_iterator it(
             root, std::filesystem::directory_options::skip_permission_denied |
                       std::filesystem::directory_options::follow_directory_symlink,
             ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
    {
        if (!it->is_regular_file(ec)) {
            continue;
        }
        const auto filename = borealis::io::fs_path_to_string(it->path().filename());
        const auto key = aurora::texture::parse_replacement_filename(filename);
        if (!key.has_value()) {
            continue;  // not a replacement (or a "_mipN" sidecar, picked up with its texture)
        }
        const auto rel = it->path().lexically_relative(root);
        const std::string top =
            std::distance(rel.begin(), rel.end()) > 1 ? borealis::io::fs_path_to_string(*rel.begin()) : std::string{};
        const auto priority = folder_priority(top);
        if (!priority.has_value()) {
            continue;
        }
        auto registration = aurora::texture::register_file_replacement(
            aurora::texture::ReplacementKey{*key}, it->path(), {.priority = *priority, .synchronous = true});
        if (registration.id != 0) {
            s_directoryGroup.registrations.push_back(std::move(registration));
        }
    }
    DuskLog.info("Texture replacement directory loaded: {} registration(s)",
                 s_directoryGroup.registrations.size());
}

void shutdown() {
    aurora::texture::unregister_replacements(s_directoryGroup);
    s_directoryGroup.registrations.clear();
}

}
