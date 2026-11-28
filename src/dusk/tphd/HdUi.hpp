#pragma once

#include <string_view>

// TPHD layouts vs code mods. A mod written for the GameCube UI hooks functions of the GC screens
// (dMeter2Draw_c, dMenu_Collect2D_c, ...). When a mod hooks a screen, that screen is built with the
// GC layout (the HD textures registered for the GC archives stay) so the mod applies on top of
// the UI it was written for; the screens no mod touches keep the Wii U layout.
namespace dusk::tphd {

enum class Ui : unsigned char {
    Hud,          // dMeter2*, dMeterButton_c, dMeterHakusha_c, dMeterMap_c, dKantera_icon_c
    Ring,         // dMenu_Ring_c (item wheel)
    Collect,      // dMenu_Collect*
    FieldMap,     // dMenu_Fmap*
    DungeonMap,   // dMenu_Dmap*
    Save,         // dMenu_save_c, dDlst_MenuSave_c
    FileSelect,   // dFile_select*, dFile_info_c, dDlst_FileSel*
    Insect,       // dMenu_Insect_c
    Fishing,      // dMenu_Fishing_c
    Skill,        // dMenu_Skill_c
    Letter,       // dMenu_Letter_c
    Option,       // dMenu_Option_c
    Message,      // dMsgScrn*
    GameOver,     // dGameover_c, dDlst_GameOverScrnDraw_c
    Name,         // dName_c, dDlst_NameIN_c
    ItemExplain,  // dMenu_ItemExplain_c
    Models,       // Link, his equipment, Epona: a mod replaces textures. The Wii U models are kept,
                  // served with the GC texture block (hd_ui_hybrid_arc) so the mods read and key the
                  // GC pixels; the HD textures stay unless a mod replaces that GC texture.
    Text,         // a mod changes messages at run time: the GC texts are the base of the messages
                  // both versions share (the Wii U-only ones keep the Wii U text)
    Count,
};

// TPHD mode is on and no code mod hooks this screen (as latched at the last scene change).
bool hd_ui(Ui ui);

// Hook service: a mod hooked the function `symbol` (display name, "Class::member").
void hd_ui_note_hook(std::string_view symbol, std::string_view modId);
// Texture service: a mod registered texture replacements (keyed by the GC texture data).
void hd_ui_note_textures(std::string_view modId);
// Message service: a mod overrides messages.
void hd_ui_note_text(std::string_view modId);
// A mod declares that its UI hooks are TPHD-aware and should keep the Wii U layouts instead of
// falling back to GC layouts.
void hd_ui_set_mod_ui_aware(std::string_view modId, bool aware);
// A mod was detached: its hooks are dropped at the next latch.
void hd_ui_forget_mod(std::string_view modId);
// Applies the hooks noted since the last call. Called when a scene starts, so a screen never
// switches layout while it exists. The field map, dungeon map and item explain archives are
// mounted once by the logo scene: those screens only switch there (`i_boot`).
void hd_ui_latch(bool i_boot = false);

// HD asset layer: the Wii U version of this archive (path relative to the content root, e.g.
// "res/Layout/saveres.arc") must not replace the GC one because its screen uses the GC layout.
// The HD textures registered for the GC archive stay.
bool hd_ui_gc_arc(std::string_view resPath);
// The GC archive of a screen a mod switched to the GC layout keeps its GC textures: no HD texture
// pack is registered for it (the mod sees and draws the GameCube UI it was written for).
bool hd_ui_gc_textures(std::string_view resPath);
// The Wii U version of this model archive is served with the GC texture blocks (Ui::Models).
bool hd_ui_hybrid_arc(std::string_view resPath);

}  // namespace dusk::tphd
