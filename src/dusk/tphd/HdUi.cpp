#include "HdUi.hpp"

#include "dusk/logging.h"
#include "dusk/settings.h"
#include "dusk/tphd/HdAssetLayer.hpp"

#include <algorithm>
#include <cctype>

#include <array>
#include <mutex>
#include <set>
#include <string>
#include <utility>

namespace dusk::tphd {
namespace {

struct Prefix {
    std::string_view cls;
    Ui ui;
};

// Class name -> screen. Exact class names (the part before "::").
constexpr Prefix kClasses[] = {
    {"dMeter2Draw_c", Ui::Hud},
    {"dMeter2_c", Ui::Hud},
    {"dMeterButton_c", Ui::Hud},
    {"dMeterHakusha_c", Ui::Hud},
    {"dMeterMap_c", Ui::Hud},
    {"dKantera_icon_c", Ui::Hud},
    {"dKantera_icon_meter_c", Ui::Hud},
    {"dMenu_Ring_c", Ui::Ring},
    {"dMenu_Collect_c", Ui::Collect},
    {"dMenu_Collect2D_c", Ui::Collect},
    {"dMenu_Collect2DTop_c", Ui::Collect},
    {"dMenu_Collect3D_c", Ui::Collect},
    {"dMenu_Fmap_c", Ui::FieldMap},
    {"dMenu_Fmap2DBack_c", Ui::FieldMap},
    {"dMenu_Fmap2DTop_c", Ui::FieldMap},
    {"dMenu_FmapMap_c", Ui::FieldMap},
    {"dMenu_Dmap_c", Ui::DungeonMap},
    {"dMenu_DmapBg_c", Ui::DungeonMap},
    {"dMenu_DmapMap_c", Ui::DungeonMap},
    {"dMenu_save_c", Ui::Save},
    {"dDlst_MenuSave_c", Ui::Save},
    {"dFile_select_c", Ui::FileSelect},
    {"dFile_select3D_c", Ui::FileSelect},
    {"dFile_info_c", Ui::FileSelect},
    {"dDlst_FileInfo_c", Ui::FileSelect},
    {"dDlst_FileSel_c", Ui::FileSelect},
    {"dDlst_FileSelYn_c", Ui::FileSelect},
    {"dDlst_FileSelFade_c", Ui::FileSelect},
    {"dDlst_FileSelDt_c", Ui::FileSelect},
    {"dDlst_FileSelCp_c", Ui::FileSelect},
    {"dDlst_FileSel3m_c", Ui::FileSelect},
    {"dMenu_Insect_c", Ui::Insect},
    {"dMenu_Fishing_c", Ui::Fishing},
    {"dMenu_Skill_c", Ui::Skill},
    {"dMenu_Letter_c", Ui::Letter},
    {"dMenu_Option_c", Ui::Option},
    {"dGameover_c", Ui::GameOver},
    {"dDlst_GameOverScrnDraw_c", Ui::GameOver},
    {"dName_c", Ui::Name},
    {"dDlst_NameIN_c", Ui::Name},
    {"dMenu_ItemExplain_c", Ui::ItemExplain},
};

struct Arc {
    std::string_view path;
    Ui ui;
};
// The GC-named archives the Wii U content replaces (Revo layouts live in other archives).
constexpr Arc kArcs[] = {
    {"res/Layout/button.arc", Ui::Hud},
    {"res/Layout/ringres.arc", Ui::Ring},
    {"res/Layout/clctres.arc", Ui::Collect},
    {"res/Layout/fmapres.arc", Ui::FieldMap},
    {"res/Layout/dmapres.arc", Ui::DungeonMap},
    {"res/Layout/saveres.arc", Ui::Save},
    {"res/Object/fileSel.arc", Ui::FileSelect},
    {"res/Layout/insectRes.arc", Ui::Insect},
    {"res/Layout/fishres.arc", Ui::Fishing},
    {"res/Layout/skillres.arc", Ui::Skill},
    {"res/Layout/letres.arc", Ui::Letter},
    {"res/Layout/optres.arc", Ui::Option},
    {"res/Object/Gover.arc", Ui::GameOver},
    {"res/Layout/playerName.arc", Ui::Name},
    {"res/Layout/itmInfRes.arc", Ui::ItemExplain},
    // Models whose textures the cosmetics mods recolor (mods/cosmetics texture_utils.cpp) and the
    // shields / equipment Twilit Essentials reads.
    {"res/Object/Alink.arc", Ui::Models},
    {"res/Object/Kmdl.arc", Ui::Models},
    {"res/Object/Zmdl.arc", Ui::Models},
    {"res/Object/Mmdl.arc", Ui::Models},
    {"res/Object/Bmdl.arc", Ui::Models},
    {"res/Object/Wmdl.arc", Ui::Models},
    {"res/Object/Horse.arc", Ui::Models},
    {"res/Object/E_mk.arc", Ui::Models},
    {"res/Object/O_gD_SP.arc", Ui::Models},
    {"res/Object/O_gD_SWA.arc", Ui::Models},
    {"res/Object/O_gD_SWB.arc", Ui::Models},
    {"res/Object/O_gD_boom.arc", Ui::Models},
    {"res/Object/O_gD_boot.arc", Ui::Models},
    {"res/Object/CWShd.arc", Ui::Models},
    {"res/Object/HyShd.arc", Ui::Models},
    {"res/Object/SWShd.arc", Ui::Models},
    // Equipment Twilit Essentials shows on Link (quivers, keys, the pendant, sumo Link).
    {"res/Object/O_gD_quL1.arc", Ui::Models},
    {"res/Object/O_gD_quL2.arc", Ui::Models},
    {"res/Object/O_gD_quL3.arc", Ui::Models},
    {"res/Object/T_gD_key.arc", Ui::Models},
    {"res/Object/T_gD_bkey.arc", Ui::Models},
    {"res/Object/Demo37_02.arc", Ui::Models},
    {"res/Object/alSumou.arc", Ui::Models},
};

bool boot_only(Ui ui) {
    // The message archives are resident from the logo scene on. The model archives switch at any
    // scene change: the ones mounted from then on are served with the GC textures (Alink.arc,
    // resident, only after a restart).
    return ui == Ui::FieldMap || ui == Ui::DungeonMap || ui == Ui::ItemExplain || ui == Ui::Text;
}

bool iequals(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower((unsigned char)x) == std::tolower((unsigned char)y);
           });
}

std::mutex s_mutex;
bool s_booted = false;
// A code mod is active (a hooked screen; textures and texts alone do not count), latched at the logo: the icon archives below are
// resident from then on.
bool s_codeMods = false;
// Icon archives code mods read themselves (Twilit Essentials' own menus and HUD draw the item,
// insect, fish and skill icons): served with the GC pixels in the Wii U textures (the game keeps
// drawing the HD ones), see build_hybrid_arc.
constexpr std::string_view kIconArcs[] = {
    "res/Layout/itemicon.arc", "res/Layout/clctres.arc",   "res/Layout/fishres.arc",
    "res/Layout/insectRes.arc", "res/Layout/skillres.arc", "res/Layout/letres.arc",
    "res/Layout/dmapres.arc",  "res/Layout/fmapres.arc",   "res/Layout/ringres.arc",
    "res/Layout/button.arc",
};
std::set<std::pair<std::string, int>> s_pending;  // (mod id, screen)
std::set<std::string> s_uiAwareMods;              // mods whose UI hooks keep Wii U layouts
std::array<bool, (size_t)Ui::Count> s_gc{};       // latched

bool screen_for(std::string_view symbol, Ui& out) {
    const size_t sep = symbol.find("::");
    if (sep == std::string_view::npos) {
        return false;
    }
    const std::string_view cls = symbol.substr(0, sep);
    // The message screens: every dMsgScrn* class (talk, explain, item, 3select, place, ...).
    if (cls.starts_with("dMsgScrn")) {
        out = Ui::Message;
        return true;
    }
    for (const Prefix& p : kClasses) {
        if (p.cls == cls) {
            out = p.ui;
            return true;
        }
    }
    return false;
}

const char* screen_name(Ui ui) {
    static const char* const kNames[] = {"HUD", "item wheel", "collection", "field map",
                                         "dungeon map", "save", "file select", "insects",
                                         "fishing", "skills", "letters", "options", "messages",
                                         "game over", "name entry", "item explain",
                                         "Link / equipment models", "texts"};
    return kNames[(size_t)ui];
}

}  // namespace

bool hd_ui(Ui ui) {
    return tphd_active() && !s_gc[(size_t)ui];
}

std::set<std::pair<std::string, int>> s_hdTargets;  // (mod id, screen) hooked on TPHD members

// Member functions that only exist for the Wii U screens.
bool is_tphd_member(std::string_view symbol) {
    const size_t sep = symbol.rfind("::");
    const std::string_view member = sep == std::string_view::npos ? symbol : symbol.substr(sep + 2);
    return member.starts_with("hd") || member.starts_with("Hd") || member.starts_with("tphd") ||
           member.starts_with("Tphd") || member.find("Revo") != std::string_view::npos ||
           member.find("revo") != std::string_view::npos || member.find("Tphd") != std::string_view::npos;
}

void hd_ui_note_hook(std::string_view symbol, std::string_view modId) {
    Ui ui;
    if (!screen_for(symbol, ui)) {
        return;
    }
    // Hooks that leave the screen as it is: the official cosmetics mod only recolours the A / B /
    // Z button icons (when a colour is set; the icons are searched by name, a Wii U screen just
    // keeps its own), and the button icon setups of any mod do the same.
    if (modId == "dev.twilitrealm.cosmetics" || symbol.ends_with("::screenSetDoIcon") ||
        symbol.ends_with("::buttonIconScreenInit"))
    {
        return;
    }
    std::lock_guard lk{s_mutex};
    if (s_uiAwareMods.contains(std::string(modId))) {
        return;
    }
    // A hook on a TPHD-only member (hdDraw, tphdSaveUpdate, screenInitButtonRevo, ...) targets the
    // Wii U layout: that mod keeps the screen Wii U, whatever else it hooks on it.
    const std::pair<std::string, int> key{std::string(modId), (int)ui};
    if (is_tphd_member(symbol)) {
        if (s_hdTargets.insert(key).second) {
            DuskLog.info("TPHD: mod {} hooks {} ({}): it modifies the Wii U layout", modId, symbol,
                         screen_name(ui));
        }
        s_pending.erase(key);
        return;
    }
    if (s_hdTargets.contains(key)) {
        return;
    }
    if (s_pending.emplace(std::string(modId), (int)ui).second) {
        DuskLog.info("TPHD: mod {} hooks {} ({}): GC layout from the next scene", modId, symbol,
                     screen_name(ui));
    }
}

void hd_ui_set_mod_ui_aware(std::string_view modId, bool aware) {
    std::lock_guard lk{s_mutex};
    std::string key(modId);
    if (aware) {
        s_uiAwareMods.insert(key);
        // Drop any UI screen fallbacks already queued by this mod (keep Models/Text if any).
        std::erase_if(s_pending, [&](const auto& e) {
            return e.first == key && e.second != (int)Ui::Models && e.second != (int)Ui::Text;
        });
    } else {
        s_uiAwareMods.erase(key);
    }
}

void hd_ui_note_textures(std::string_view modId) {
    std::lock_guard lk{s_mutex};
    if (s_pending.emplace(std::string(modId), (int)Ui::Models).second) {
        DuskLog.info("TPHD: mod {} replaces textures: the Link / equipment models get the GC textures from the next scene",
                     modId);
    }
}

void hd_ui_note_text(std::string_view modId) {
    std::lock_guard lk{s_mutex};
    if (s_pending.emplace(std::string(modId), (int)Ui::Text).second) {
        DuskLog.info("TPHD: mod {} changes messages: GC texts for the shared messages from the next start",
                     modId);
    }
}

void hd_ui_forget_mod(std::string_view modId) {
    std::lock_guard lk{s_mutex};
    std::erase_if(s_hdTargets, [&](const auto& e) { return e.first == modId; });
    s_uiAwareMods.erase(std::string(modId));
    std::erase_if(s_pending, [&](const auto& e) { return e.first == modId; });
}

void hd_ui_latch(bool i_boot) {
    bool changed = false;
    {
        std::lock_guard lk{s_mutex};
        std::array<bool, (size_t)Ui::Count> gc{};
        for (const auto& e : s_pending) {
            gc[(size_t)e.second] = true;
        }
        for (size_t i = 0; i < gc.size(); i++) {
            if (boot_only((Ui)i) && s_booted && !i_boot) {
                continue;
            }
            if (gc[i] != s_gc[i]) {
                if ((Ui)i == Ui::Models) {
                    DuskLog.info("TPHD: Wii U Link / equipment models {} the GC textures",
                                 gc[i] ? "with" : "without");
                } else {
                    DuskLog.info("TPHD: {} uses the {} layout", screen_name((Ui)i), gc[i] ? "GC" : "Wii U");
                }
                s_gc[i] = gc[i];
                changed = true;
            }
        }
        if (i_boot) {
            s_booted = true;
            // Only mods hooking game code: a texture or text mod alone keeps the Wii U icons.
            const bool mods = std::any_of(s_pending.begin(), s_pending.end(), [](const auto& e) {
                return e.second != (int)Ui::Models && e.second != (int)Ui::Text;
            });
            if (mods != s_codeMods) {
                DuskLog.info("TPHD: icon archives {} the GC pixels (code mods)", mods ? "with" : "without");
                s_codeMods = mods;
                changed = true;
            }
        }
    }
    if (changed && tphd_active()) {
        refresh_hd_overlay();
    }
}

bool hd_ui_gc_arc(std::string_view resPath) {
    while (!resPath.empty() && resPath.front() == '/') {
        resPath.remove_prefix(1);
    }
    for (const Arc& a : kArcs) {
        if (iequals(a.path, resPath)) {
            return a.ui != Ui::Models && s_gc[(size_t)a.ui];
        }
    }
    return false;
}

bool hd_ui_gc_textures(std::string_view resPath) {
    // Shared GC archives whose textures belong to one screen: the HUD art (A/B/X/Y/Z, Midna,
    // hearts) lives in main2D.arc, the message windows in msgres00..05.
    static constexpr Arc kTextureArcs[] = {
        {"res/Layout/main2D.arc", Ui::Hud},      {"res/Layout/msgres00.arc", Ui::Message},
        {"res/Layout/msgres01.arc", Ui::Message}, {"res/Layout/msgres02.arc", Ui::Message},
        {"res/Layout/msgres03.arc", Ui::Message}, {"res/Layout/msgres04.arc", Ui::Message},
        {"res/Layout/msgres05.arc", Ui::Message},
    };
    if (hd_ui_gc_arc(resPath)) {
        return true;
    }
    while (!resPath.empty() && resPath.front() == '/') {
        resPath.remove_prefix(1);
    }
    for (const Arc& a : kTextureArcs) {
        if (iequals(a.path, resPath)) {
            return s_gc[(size_t)a.ui];
        }
    }
    return false;
}

bool hd_ui_hybrid_arc(std::string_view resPath) {
    while (!resPath.empty() && resPath.front() == '/') {
        resPath.remove_prefix(1);
    }
    for (const Arc& a : kArcs) {
        if (a.ui == Ui::Models && iequals(a.path, resPath)) {
            return s_gc[(size_t)Ui::Models];
        }
    }
    if (s_codeMods) {
        for (std::string_view arc : kIconArcs) {
            if (iequals(arc, resPath)) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace dusk::tphd
