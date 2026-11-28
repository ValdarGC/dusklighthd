#include "LosTable.hpp"

#include <cstring>
#include <fstream>
#include <vector>

#include <borealis/log.hpp>

#include "d/actor/d_a_player.h"
#include "d/d_com_inf_game.h"
#include "d/d_stage.h"
#include "dusk/mods/svc/save.hpp"
#include "f_op/f_op_actor_mng.h"
#include "helpers/endian.h"
#include "m_Do/m_Do_MemCard.h"
#include "m_Do/m_Do_MemCardRWmng.h"

constexpr borealis::Log LosLog{"dusk::tphd::los"};

namespace dusk::tphd {
void los_combo_reset();

namespace {

struct LosHeader {
    /* 0x00 */ BE(u32) count;
    /* 0x04 */ BE(u32) unk04;
    /* 0x08 */ BE(u32) unk08;
};

struct LosEntry {
    /* 0x00 */ BE(u32) roomNo;
    /* 0x04 */ BE(u32) id1;  
    /* 0x08 */ BE(u32) id2;  
    /* 0x0C */ BE(u32) id3;
    /* 0x10 */ BE(f32) x;
    /* 0x14 */ BE(f32) y;  
    /* 0x18 */ BE(f32) z;
    /* 0x1C */ BE(s16) unk1C;
    /* 0x1E */ BE(s16) angleY;
};

static_assert(sizeof(LosHeader) == 0x0C);
static_assert(sizeof(LosEntry) == 0x20);

std::vector<u8> g_data;
u32 g_count = 0;

const LosEntry* entries() {
    return reinterpret_cast<const LosEntry*>(g_data.data() + sizeof(LosHeader));
}

}  // namespace

void load_los_table(const std::filesystem::path& contentPath) {
    g_data.clear();
    g_count = 0;
    if (contentPath.empty()) {
        return;
    }

    const std::filesystem::path losPath = contentPath / "los.bin";
    std::ifstream in(losPath, std::ios::binary);
    if (!in) {
        LosLog.info("no los.bin at {}", losPath.string());
        return;
    }

    std::vector<u8> data((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());
    if (data.size() < sizeof(LosHeader)) {
        LosLog.warn("los.bin too small: {} bytes", data.size());
        return;
    }

    u32 count = reinterpret_cast<const LosHeader*>(data.data())->count;
    if (sizeof(LosHeader) + size_t(count) * sizeof(LosEntry) > data.size()) {
        LosLog.warn("los.bin truncated: count={} size={}", count, data.size());
        return;
    }

    g_data = std::move(data);
    g_count = count;
    LosLog.info("loaded los.bin: {} room transforms from {}", count, losPath.string());
}

// Mirrors HD FUN_02ababbc:
bool los_get_room_trans(int roomNo, f32* o_x, f32* o_y, f32* o_z, s16* o_angle) {    
    if (g_count == 0 || roomNo < 0 || u32(roomNo) >= g_count) {
        return false;
    }
    const LosEntry& src = entries()[roomNo];
    *o_x = src.x;
    *o_y = src.y;
    *o_z = src.z;
    *o_angle = src.angleY;
    return true;
}

bool los_loaded() {
    return g_count != 0;
}

int los_room_count() {
    return int(g_count);
}

int los_next_floor(int roomNo) {
    if (g_count == 0 || roomNo < 0 || u32(roomNo) >= g_count) {
        return -1;
    }
    return s32(u32(entries()[roomNo].id1));
}

int los_prev_floor(int roomNo) {
    if (g_count == 0 || roomNo < 0 || u32(roomNo) >= g_count) {
        return -1;
    }
    return s32(u32(entries()[roomNo].id2));
}

int los_floor_index(int roomNo) {
    if (g_count == 0 || roomNo < 0 || u32(roomNo) >= g_count) {
        return 0;
    }
    return s32(u32(entries()[roomNo].id3));
}

// D_SB11 (Cave of Shadows, HD): true when the los table is loaded and we are in D_SB11.
// Mirrors HD's `g_dComIfG_gameInfo.field4_0x1e448 != 0` gate (set once in phase_1 for D_SB11).
bool is_los_active() {
    return tphd_active() &&
           los_loaded() &&
           std::strcmp(dComIfGp_getStartStageName(), "D_SB11") == 0;
}

// HD FUN_02a02028 (called by the save menu 0x02a0a780 after the Wolf Link amiibo was read on the
// collection): room FUN_02abac38(1) = the los.bin room of floor 1 (R19), start point 0.
void set_los_next_stage() {
    set_los_next_stage_room(19);
}

void set_los_next_stage_room(int roomNo) {
    dComIfGp_setNextStage("D_SB11", 0, roomNo, -1, 0.0f, 0, 1, 0, 0, 1, 0);
    g_dComIfG_gameInfo.info.getRestart().setLastSceneInfo(20.0f, 0, 0);
    dComIfGs_setTurnRestart(dComIfGs_getTurnRestartPos(), 0, 0, daPy_py_c::setParamData(0, 1, 0xCA, 0));
    dComIfGs_setLife(dComIfGs_getMaxLife());
}

namespace {
bool g_stateActive = false;
LosState g_state;
}  // namespace

LosState* los_state() {
    return g_stateActive ? &g_state : nullptr;
}

// HD FUN_0290ad0c (+ ctor 0x0290a6d0).
void los_scene_start() {
    if (!tphd_active() || std::strcmp(dComIfGp_getStartStageName(), "D_SB11") != 0) {
        g_stateActive = false;  // HD FUN_0290a74c
        return;
    }
    if (g_stateActive) {
        return;
    }
    g_stateActive = true;
    g_state.entryLife = dComIfGs_getLife();
    g_state.entryRupee = dComIfGs_getRupee();
    g_state.section = 0;
    g_state.wolfLinkUsed = -1;
    g_state.ganonUsed = -1;
    for (s8& z : g_state.zeldaUsed) {
        z = -1;
    }
    g_state.maxCombo = 0;
    g_state.damage = 0;
    // RPX 0x0290a6d0 / 0x02ac81e0: persisted effective start time for hidden dTimer mode 0xb.
    g_state.startTime = 0;
    los_combo_reset();
    LosLog.debug("scene start: 0610={} 7010={} 7020={} 7040={} 7080={} 7001={} 7002={}",
                dComIfGs_isEventBit(0x0610), dComIfGs_isEventBit(0x7010), dComIfGs_isEventBit(0x7020),
                dComIfGs_isEventBit(0x7040), dComIfGs_isEventBit(0x7080), dComIfGs_isEventBit(0x7001),
                dComIfGs_isEventBit(0x7002));

    // Section notices for the Collection amiibo button (0x7080 = "new area available").
    if (dComIfGs_isEventBit(0x7002) && dComIfGs_isEventBit(0x7101) && !dComIfGs_isEventBit(0x7040)) {
        dComIfGs_onEventBit(0x7040);
        dComIfGs_onEventBit(0x7020);
        dComIfGs_onEventBit(0x7010);
        dComIfGs_onEventBit(0x7080);
        return;
    }
    if (dComIfGs_isEventBit(0x7001) && dComIfGs_isEventBit(0x5420) && !dComIfGs_isEventBit(0x7020)) {
        dComIfGs_onEventBit(0x7020);
        dComIfGs_onEventBit(0x7010);
        dComIfGs_onEventBit(0x7080);
        return;
    }
    if (!dComIfGs_isEventBit(0x0610) || dComIfGs_isEventBit(0x7010)) {
        dComIfGs_offEventBit(0x7080);
        return;
    }
    dComIfGs_onEventBit(0x7010);
    dComIfGs_onEventBit(0x7080);
}

namespace {
LosEntryAmiibo g_entryAmiibo;
bool g_comboActive = false;    // DAT_100d5710
int g_comboCount = 0;          // DAT_100d570c
const void* g_comboHit[0x80];  // DAT_101340ec
}  // namespace

void los_combo_reset() {
    g_comboActive = true;
    g_comboCount = 0;
}

bool los_combo_active() {
    return g_stateActive && g_comboActive;
}

void los_combo_hit(const void* enemy) {
    if (!los_combo_active() || enemy == nullptr) {
        return;
    }
    for (int i = 0; i < g_comboCount; i++) {
        if (g_comboHit[i] == enemy) {
            return;
        }
    }
    if (g_comboCount < 0x80) {
        g_comboHit[g_comboCount++] = enemy;
    }
}

void los_combo_damage() {
    if (!los_combo_active()) {
        return;
    }
    g_comboActive = false;
    if (g_comboCount > g_state.maxCombo) {
        g_state.maxCombo = (s8)(g_comboCount > 127 ? 127 : g_comboCount);
    }
}

namespace {
bool g_recordRequest = false;
}

void los_request_record() {
    g_recordRequest = true;
}

bool los_take_record_request() {
    const bool r = g_recordRequest;
    g_recordRequest = false;
    return r;
}

u32 los_time_ms() {
    if (!g_stateActive) {
        return 0;
    }
    // RPX 0x029a2da4 (0x0290a698): read elapsed milliseconds from the hidden dTimer mode 0xb.
    const s32 ms = dComIfG_getTimerNowTimeMs();
    return ms > 0 ? (u32)ms : 0u;
}

const LosEntryAmiibo& los_entry_amiibo() {
    return g_entryAmiibo;
}

void los_set_entry_amiibo(const u8* tagInfo, const u8* area) {
    g_entryAmiibo.valid = tagInfo != nullptr && area != nullptr;
    if (!g_entryAmiibo.valid) {
        return;
    }
    std::memcpy(g_entryAmiibo.tag, tagInfo, sizeof(g_entryAmiibo.tag));
    std::memcpy(g_entryAmiibo.data, area + 0x11, sizeof(g_entryAmiibo.data));
    std::memcpy(g_entryAmiibo.area, area, sizeof(g_entryAmiibo.area));
}

bool los_same_tag(const u8* a, const u8* b) {
    if (a[0] == 0 || a[0] != b[0]) {
        return false;
    }
    const int n = a[0] > 10 ? 10 : a[0];
    return std::memcmp(a + 1, b + 1, n) == 0;
}

bool los_enemy_counts(const void* enemy) {
    const fopAc_ac_c* a = static_cast<const fopAc_ac_c*>(enemy);
    return !(a->speed.y <= -10.0f || a->current.pos.y <= a->home.pos.y - 5000.0f);
}

void los_return_to_save_place() {
    dSv_player_return_place_c& rp = g_dComIfG_gameInfo.info.getPlayer().getPlayerReturnPlace();
    dComIfGp_setNextStage(rp.getName(), rp.getPlayerStatus(), rp.getRoomNo(), -1, 0.0f, 0, 1, 0, 0, 0, 0);
}

namespace {
int g_saveStep = 0;
u8 g_saveBuf[QUEST_LOG_SIZE * 3];
}  // namespace

void los_section_save_reset() {
    g_saveStep = 0;
}

bool los_section_save_tick() {
    switch (g_saveStep) {
    case 0: {
        const u32 status = g_mDoMemCd_control.getStatus(0);
        if (status == 14 || status == 3 || status == 4 || status == 5) {
            return false;  // card busy
        }
        if (status != 2) {
            LosLog.warn("section save skipped: memory card status {}", status);
            g_saveStep = 3;
            return true;
        }
        g_mDoMemCd_control.load();
        g_saveStep = 1;
        return false;
    }
    case 1: {
        const s32 r = g_mDoMemCd_control.LoadSync(g_saveBuf, sizeof(g_saveBuf), 0);
        if (r == 0) {
            return false;
        }
        if (r != 1) {
            LosLog.warn("section save skipped: load failed ({})", r);
            g_saveStep = 3;
            return true;
        }
        const int file = dComIfGs_getDataNum();
        dComIfGs_putSave(dStage_stagInfo_GetSaveTbl(dComIfGp_getStageStagInfo()));
        dComIfGs_setMemoryToCard(g_saveBuf, file);
        mDoMemCdRWm_SetCheckSumGameData(g_saveBuf, file);
        g_mDoMemCd_control.save(g_saveBuf, sizeof(g_saveBuf), 0);
        g_saveStep = 2;
        return false;
    }
    case 2: {
        const s32 r = g_mDoMemCd_control.SaveSync();
        if (r == 0) {
            return false;
        }
        if (r == 1) {
            dusk::mods::svc::save_slot_written(dComIfGs_getDataNum());
        }
        LosLog.info("section save to file {} -> {}", dComIfGs_getDataNum(), r);
        g_saveStep = 3;
        return true;
    }
    default:
        return true;
    }
}

}  // namespace dusk::tphd
