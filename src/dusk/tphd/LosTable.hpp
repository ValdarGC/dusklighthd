#ifndef DUSK_TPHD_LOS_TABLE_HPP
#define DUSK_TPHD_LOS_TABLE_HPP

#include <filesystem>

#include <dolphin/types.h>

namespace dusk::tphd {

// Loads `<contentPath>/los.bin` — the TP HD per-room transform table 
void load_los_table(const std::filesystem::path& contentPath);

// HD room map transform (mirrors HD `getMapTrans`/FUN_02905328 ) which
// fills world X/Y/Z translation and Y-rotation for `roomNo` from los.bin.
bool los_get_room_trans(int roomNo, f32* o_x, f32* o_y, f32* o_z, s16* o_angle);

bool los_loaded();

// Number of room entries in the los table 
int los_room_count();

int los_next_floor(int roomNo);
int los_prev_floor(int roomNo);

int los_floor_index(int roomNo);

bool is_los_active();
void set_los_next_stage();
// Same warp to another room of D_SB11 (start point 0 of that room).
void set_los_next_stage_room(int roomNo);

// HD Cave of Shadows run state (DAT_10163790, a 0x28 byte struct created by FUN_0290ad0c when
// D_SB11 loads and cleared by FUN_0290a74c).
struct LosState {
    int entryLife;   // +0x08: life when entering; the save writes it instead of the cave life
    int entryRupee;  // +0x0C: rupees when entering; the section-end warp stores the current ones
    s8 section;      // +0x1E: section of the last ALLdie cleared (1..3)
    s8 wolfLinkUsed; // +0x11: floor where the Wolf Link amiibo restored the hearts (-1 = not yet)
    s8 ganonUsed;    // +0x12: Ganondorf amiibo (1 when entering with the 0x0290511c flag, else -1)
    s8 zeldaUsed[10];// +0x13..+0x1c: floors where the Link / Zelda amiibo were used (-1 = free)
    s8 maxCombo;     // +0x1d: combo when Link was hit first (0x02029af4 / 0x020beec8)
    s16 damage;      // +0x20: life lost in the run, quarters (0x0201a290)
    s64 startTime;   // OSTime when the run started (Wii U: hidden dTimer type 0xb, play + 0x5024)
};
// Combo (0x020c761c / 0x0201668c / 0x02029830): distinct enemies hit by Link's attacks until the
// first time he is hurt in the run.
void los_combo_hit(const void* enemy);
// Called when Link is hurt: stores the combo in maxCombo (if still counting) and stops counting.
void los_combo_damage();
bool los_combo_active();
// Completion time of the run in ms.
u32 los_time_ms();
// Section end: the bosswarp asks dMw for the record save menu (dMw + 0x166, state 0x2f).
void los_request_record();
bool los_take_record_request();

// HD 0x02904894: the Wolf Link amiibo that opened the cave (tag 0x20 bytes, app area +0x11..+0x13
// = floor record, hearts in quarters, max life in fifths).
struct LosEntryAmiibo {
    bool valid = false;
    u8 tag[0x20] = {};
    u8 data[3] = {};
    u8 area[0x34] = {};  // whole area, the base of the hearts write (PC: the read buffer may hold
                         // another amiibo by the end of the run)
};
const LosEntryAmiibo& los_entry_amiibo();
void los_set_entry_amiibo(const u8* tagInfo, const u8* area);
// HD 0x0200248c: same id size and id bytes (up to 10).
bool los_same_tag(const u8* a, const u8* b);
LosState* los_state();
// dScnPly phase_1 (HD 0x02ac1108): creates the state on D_SB11, drops it on any other stage.
void los_scene_start();
// HD 0x02ad19ec: in the cave an enemy only blocks ALLdie while it is not falling into a pit.
bool los_enemy_counts(const void* enemy);
// HD 0x029076e4: warp to the save file's return place.
void los_return_to_save_place();
// Section end (HD save menu mode 7 + 0x02a08494, without the record screen): writes the current
// file to the memory card. Call every frame until it returns true.
bool los_section_save_tick();
void los_section_save_reset();

}

#endif
