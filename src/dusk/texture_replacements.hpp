#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace dusk::texture_replacements {

// Mod replacements are prioritized *over* user replacements (<data folder>/texture_replacements/)
inline constexpr int32_t kUserTextureReplacementPriority = -1'000'000;

// texture_replacements/<folder>: a folder named after a mod (its id or name, case-insensitive) only
// applies while that mod is active, over that mod's own textures (priority of the mod + 1; mod
// bundles use even priorities). Other folders and loose files always apply, below every mod.
// Returns nullopt for a folder of an inactive mod (skip it).
std::optional<int32_t> folder_priority(std::string_view topFolder);

void reload();
void shutdown();

}
