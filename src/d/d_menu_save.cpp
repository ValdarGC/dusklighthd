#include <cstdarg>
#include "d/dolzel.h" // IWYU pragma: keep
#include "dusk/tphd/HdUi.hpp"

#include <cstdio>
#include <cstring>
#include <algorithm>
#include <cmath>
#include "JSystem/J2DGraph/J2DAnmLoader.h"
#include "JSystem/JKernel/JKRExpHeap.h"
#include "JSystem/JKernel/JKRMemArchive.h"
#include "d/d_com_inf_game.h"
#include "d/d_file_sel_info.h"
#include "d/d_file_sel_warning.h"
#include "d/d_lib.h"
#include "d/d_menu_save.h"
#include "JSystem/J2DGraph/J2DOrthoGraph.h"
#include "d/d_meter2_info.h"
#include "d/d_msg_scrn_explain.h"
#include "d/d_msg_string.h"
#include "d/d_select_cursor.h"
#include "f_op/f_op_msg_mng.h"
#include "m_Do/m_Do_MemCard.h"
#include "m_Do/m_Do_MemCardRWmng.h"
#include "m_Do/m_Do_Reset.h"
#include "m_Do/m_Do_controller_pad.h"
#include "m_Do/m_Do_graphic.h"

#if TARGET_PC
#include "dusk/game_clock.h"
#include "dusk/interp/user_interface.h"
#include "dusk/interp/frame_interpolation.h"
#include "dusk/tphd/HdSubscreen.hpp"
#include "dusk/tphd/Amiibo.hpp"
#include "d/d_amiibo.h"
#include "dusk/tphd/LosTable.hpp"
#include "dusk/menu_pointer.h"
#include "dusk/mods/svc/save.hpp"
#include "dusk/settings.h"
#include "dusk/version.hpp"

#if TARGET_PC
namespace {
// TPHD A / B captions (zelda_file_select_icon_parts_revo.blo of saveres.arc, Wii U
// dDlst_MenuSaveIc_c).
struct dDlst_MenuSaveTphdIcon_c : public dDlst_base_c {
    J2DScreen* mpScr = NULL;
    virtual void draw() { dusk::tphd::drawRevoIconScreen(mpScr, dComIfGp_getCurrentGrafPort()); }
};
dDlst_MenuSaveTphdIcon_c s_tphdSaveIcon;
u16 s_tphdSaveIconA = 0xFFFF;
u16 s_tphdSaveIconB = 0xFFFF;
// Wii U save select: 5 entries (3 logs, 3 = Manual (not ported, hidden), 4 = Return to Title).
bool s_tphdExitSel = false;
bool s_tphdExitConfirm = false;
u8 s_tphdExitPhase = 0;  // 1 opening the yes / no, 2 closing it
CPaneMgr* s_tphdExitPane = NULL;
void tphdSaveRelease();
}  // namespace
static void tphdExitVisible(bool visible, bool tick);
static bool tphdCursorOn(dSelect_cursor_c* cur, J2DScreen* scr, int kind, int idx);
namespace {
// Wii U: w_go_g00..04 (selected glow) fade 0 <-> 255 (FUN_02a967f8), the others stay dark.
f32 s_tphdGlow[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
}  // namespace

namespace {
// J2DTextBox::setString(len, fmt, ...) only copies fmt (the varargs are ignored, as in JSystem),
// so the TPHD panels format here.
void tphdSetf(J2DTextBox* i_tb, s16 i_len, const char* i_fmt, ...) {
    char buf[0x200];
    va_list args;
    va_start(args, i_fmt);
    vsnprintf(buf, sizeof(buf), i_fmt, args);
    va_end(args);
    i_tb->setString(i_len, buf);
}

// TPHD Wolf Link hearts panel (Wii U class 0x0294a5d4 on zelda_file_select_info_amiibo.blo, set
// 0x0294ab58, hearts 0x0294a718, levels 0x0294aa8c, drawn by 0x0294a108 inside amiibo_n).
u64 tphdTag(const char* s) {
    u64 v = 0;
    for (int i = 0; s[i] != 0 && i < 8; i++) {
        v = (v << 8) | (u8)s[i];
    }
    return v;
}

struct TphdAmiiboHearts {
    J2DScreen* scr = NULL;
    J2DPane* frame = NULL;  // amiibo_n of the save screen
    J2DPane* nm02 = NULL;
    J2DPane* datI1 = NULL;
    J2DTextBox* levelV = NULL;
    bool visible = false;

    J2DTextBox* text(u64 tag) {
        J2DTextBox* t = (J2DTextBox*)scr->search(tag);
        if (t != NULL) {
            t->setFont(mDoExt_getMesgFont());
            t->setString(0x40, "");
        }
        return t;
    }

    void create(JKRArchive* arc, J2DPane* amiiboN) {
        if (scr != NULL) {
            return;
        }
        scr = JKR_NEW J2DScreen();
        if (!scr->setPriority("zelda_file_select_info_amiibo.blo", 0x1100000, arc)) {
            JKR_DELETE(scr);
            scr = NULL;
            return;
        }
        frame = amiiboN;
        nm02 = scr->search(MULTI_CHAR('Nm_02'));
        datI1 = scr->search(MULTI_CHAR('w_dat_i1'));
        char buf[64];
        if (J2DTextBox* t = text(MULTI_CHAR('level_l'))) {
            dMeter2Info_getString(0x4EC, buf, NULL);  // "Levels completed:"
            tphdSetf(t, 0x40, "%s", buf);
        }
        levelV = text(MULTI_CHAR('level_v'));
        text(MULTI_CHAR('w_htdiff'));
        text(MULTI_CHAR('t_newrec'));
        text(MULTI_CHAR('w_htdif1'));
        if (J2DTextBox* t = text(MULTI_CHAR('w_hm'))) {
            dMeter2Info_getString(0x144, buf, NULL);
            tphdSetf(t, 0x40, "%s", buf);
        }
        static const u64 hide[] = {MULTI_CHAR('t_w_02'), MULTI_CHAR('t_w_01'), MULTI_CHAR('w_hm'),
                                   MULTI_CHAR('hear_01'), MULTI_CHAR('hear_02'), MULTI_CHAR('heab_02'),
                                   MULTI_CHAR('t_w_04')};
        for (u64 tag : hide) {
            if (J2DPane* p = scr->search(tag)) {
                p->hide();
            }
        }
    }

    // 0x0294a718: life in quarters, max life in fifths (as in the save), 20 heart slots.
    void setHearts(int life, int maxLife) {
        static const char* tex[4] = {"tt_heart_00.bti", "tt_heart_01.bti", "tt_heart_02.bti",
                                     "tt_heart_03.bti"};
        const int shown = life / 4 + (life % 4 > 0 ? 1 : 0);
        const int rest = life % 4;
        const int containers = maxLife / 5;
        for (int i = 0; i < 20; i++) {
            char tag[8];
            snprintf(tag, sizeof(tag), "hear_%02d", 20 + i);
            if (J2DPicture* p = (J2DPicture*)scr->search(tphdTag(tag))) {
                if (i < shown) {
                    p->show();
                    p->changeTexture(tex[(rest != 0 && i == shown - 1) ? rest : 0], 0);
                } else {
                    p->hide();
                }
            }
            snprintf(tag, sizeof(tag), "heab_%02d", 20 + i);
            if (J2DPane* p = scr->search(tphdTag(tag))) {
                if (i < containers) {
                    p->show();
                } else {
                    p->hide();
                }
            }
        }
    }

    // 0x0294aa8c: "Levels completed:" + the floor of the record (msg 0x357 "%d").
    void setLevel(int level) {
        if (J2DPane* p = scr->search(MULTI_CHAR('level_l'))) {
            if (level < 1) {
                p->hide();
            } else {
                p->show();
            }
        }
        if (levelV != NULL) {
            if (level < 1) {
                levelV->setString(0x40, "");
            } else {
                char fmt[32];
                dMeter2Info_getString(0x357, fmt, NULL);
                tphdSetf(levelV, 0x40, fmt, level);
            }
        }
    }

    // 0x0294ab58 (mode 0): false when the amiibo has no hearts saved.
    bool set(const u8* area) {
        if (scr == NULL || area == NULL || (s8)area[0x12] < 1) {
            return false;
        }
        setHearts((s8)area[0x12], (s8)area[0x13]);
        setLevel((s8)area[0x11]);
        return true;
    }

    // ---- record screen extras (Wii U 0x0294abfc / 0x0294b028 / 0x0294b3ec / 0x0294b450) ----
    int life = 0;   // +0x44 (quarters)
    int maxLife = 0; // +0x48 (fifths)

    void setLifeMax(int i_life, int i_max) {
        life = i_life;
        maxLife = i_max;
        setHearts(life, maxLife);
    }

    // 0x0294abfc: one heart per call from `life` to i_life (sound 0x17), containers follow.
    // True once both are reached.
    bool animTo(int i_life, int i_max, bool i_instant) {
        if (scr == NULL) {
            return true;
        }
        if (!i_instant) {
            const int shown = (int)std::ceil(life * 0.25f);
            bool changed = false;
            if (shown == maxLife / 5) {
                if (i_life < life) {
                    int v = (life & 3) == 0 ? life - 4 : (life & ~3);
                    life = v < i_life ? i_life : v;
                    if ((int)std::ceil(life * 0.25f) != maxLife / 5) {
                        maxLife = (int)std::ceil(life * 0.25f) * 5;
                    }
                    changed = true;
                } else if (life < i_life) {
                    int v = (life & ~3) + 4;
                    life = v > i_life ? i_life : v;
                    if ((int)std::ceil(life * 0.25f) != maxLife / 5) {
                        maxLife = (int)std::ceil(life * 0.25f) * 5;
                    }
                    changed = true;
                } else if (maxLife / 5 != i_max / 5) {
                    maxLife = i_max;
                    changed = true;
                }
            } else {
                maxLife = shown * 5;
                changed = true;
            }
            if (changed) {
                setHearts(life, maxLife);
                mDoAud_seStart(Z2SE_HEART_PIECE_GET, NULL, 0, 0);
            }
        } else {
            life = i_life;
            maxLife = i_max;
            setHearts(life, maxLife);
        }
        return life == i_life && maxLife / 5 == i_max / 5;
    }

    // 0x0294b028: "+ heart x N" (or "-") next to the hearts, with the quarter heart.
    void setDiff(int diff) {
        J2DTextBox* sign = (J2DTextBox*)scr->search(MULTI_CHAR('w_htdif1'));
        J2DTextBox* num = (J2DTextBox*)scr->search(MULTI_CHAR('w_htdiff'));
        if (sign == NULL || num == NULL) {
            return;
        }
        sign->setString(0x40, diff < 0 ? "-" : "+");
        if (J2DPane* p = scr->search(MULTI_CHAR('hear_01'))) {
            p->show();
        }
        char fmt[32];
        dMeter2Info_getString(0x356, fmt, NULL);  // "x%d"
        const int whole = std::abs(diff / 4);
        tphdSetf(num, 0x40, fmt, whole);
        J2DPicture* part = (J2DPicture*)scr->search(MULTI_CHAR('hear_02'));
        J2DPane* partBack = scr->search(MULTI_CHAR('heab_02'));
        static f32 s_partX = 0.0f;
        static bool s_partXSet = false;
        if (part != NULL && !s_partXSet) {
            s_partX = part->getTranslateX();
            s_partXSet = true;
        }
        const int rest = std::abs(diff % 4);
        if (part != NULL && partBack != NULL) {
            if (rest == 0) {
                part->hide();
                partBack->hide();
            } else {
                static const char* tex[4] = {"tt_heart_00.bti", "tt_heart_01.bti", "tt_heart_02.bti",
                                             "tt_heart_03.bti"};
                char tmp[64];
                std::snprintf(tmp, sizeof(tmp), fmt, whole);  // getStringPtr() is a span here
                tphdSetf(num, 0x40, "%s +", tmp);
                part->changeTexture(tex[rest], 0);
                const f32 x = s_partX + (whole < 10 ? -12.0f : 0.0f);
                part->translate(x, part->getTranslateY());
                partBack->translate(x, partBack->getTranslateY());
                part->show();
                partBack->show();
            }
        }
        if (diff > 0) {
            num->setWhite(JUtility::TColor(0xff, 0xe0, 0x61, 0xff));  // vt +0x14c
            sign->setWhite(JUtility::TColor(0xff, 0xe0, 0x61, 0xff));  // vt +0x14c
        }
    }

    // 0x0294b3ec: "New Record!" (0x4eb) on the panel.
    void setNewRecord(bool on) {
        if (!on) {
            return;
        }
        if (J2DTextBox* t = (J2DTextBox*)scr->search(MULTI_CHAR('t_newrec'))) {
            char buf[64];
            dMeter2Info_getString(0x4EB, buf, NULL);
            tphdSetf(t, 0x40, "%s", buf);
        }
        if (J2DPane* p = scr->search(MULTI_CHAR('t_w_04'))) {
            p->show();
        }
    }

    // 0x0294a108: Nm_02 = amiibo_n global matrix scaled by amiibo_n / w_dat_i1.
    void draw() {
        if (!visible || scr == NULL || frame == NULL || nm02 == NULL || datI1 == NULL) {
            return;
        }
        const f32 sx = frame->getWidth() / datI1->getWidth();
        const f32 sy = frame->getHeight() / datI1->getHeight();
        Mtx scale;
        Mtx m;
        MTXScale(scale, sx, sy, 1.0f);
        MTXConcat(frame->getGlbMtx(), scale, m);
        nm02->setMtx(m);
        scr->draw(0.0f, 0.0f, dComIfGp_getCurrentGrafPort());
    }

    void destroy() {
        if (scr != NULL) {
            JKR_DELETE(scr);
        }
        scr = NULL;
        frame = NULL;
        nm02 = NULL;
        datI1 = NULL;
        levelV = NULL;
        visible = false;
    }
};
TphdAmiiboHearts s_tphdHearts;
struct dDlst_TphdHearts_c : public dDlst_base_c {
    virtual void draw() { s_tphdHearts.draw(); }
};
dDlst_TphdHearts_c s_tphdHeartsDlst;
}  // namespace

namespace {
bool s_tphdCapOverride = false;
u16 s_tphdCapA = 0;
u16 s_tphdCapB = 0;
// Save menu mode 3 (the game over, 0x02a05e68): drawn over zelda_game_over.blo, so no black
// canvas fill under it, and a caption without text greys its badge (0x02a0556c / 0x02a0575c).
bool s_tphdGameOverMode = false;
}  // namespace

namespace {
// TPHD "Cave of Shadows Record" panel (Wii U class 0x029a1ea8, screen 0x029a17d8 on
// zelda_file_select_los_record.blo, drawn by 0x029a16e8 inside losrpt_n, count-up 0x029a29d8).
// The record of the previous run is in the file (Wii U 0x10145de0..0x10145dec, here
// dSv_reserve_c::tphdLosRecord()).
const JUtility::TColor kTphdRecColor(0xff, 0xe0, 0x61, 0xff);  // 0x029a32f0

struct TphdLosRecord {
    J2DScreen* scr = NULL;
    J2DPane* frame = NULL;  // losrpt_n of the save screen
    J2DPane* nm02 = NULL;
    J2DPane* submenu = NULL;
    J2DTextBox* prompt = NULL;
    J2DTextBox* timeV = NULL;
    J2DTextBox* comboV = NULL;
    J2DTextBox* dmgV = NULL;
    J2DPane* amLabel[3] = {};
    J2DPicture* amIcon[3] = {};
    J2DTextBox* amValue[3] = {};
    bool visible = false;
    bool done = false;     // +0x22
    u8 step = 0;           // +0x23
    u8 sub = 0;            // +0x24
    s16 wait = 0;          // +0x20
    s32 prevTime = -1;     // +0x34
    int prevCombo = 0;     // +0x38
    int prevDamage = 0;    // +0x3c
    int entryHearts = 0;   // +0x28
    int entryMax = 0;      // +0x2c
    int from = 0, to = 0, cur = 0, total = 0;  // +0x94 .. +0xa0
    int dmgTick = 8;       // 0x10122f64

    J2DTextBox* text(u64 tag, u32 msg) {
        J2DTextBox* t = (J2DTextBox*)scr->search(tag);
        if (t != NULL) {
            t->setFont(mDoExt_getMesgFont());
            t->setString(0x80, "");
            if (msg != 0) {
                char buf[128];
                dMeter2Info_getString(msg, buf, NULL);
                tphdSetf(t, 0x80, "%s", buf);
            }
        }
        return t;
    }

    void hide(u64 tag) {
        if (J2DPane* p = scr->search(tag)) {
            p->hide();
        }
    }

    void create(JKRArchive* arc, J2DPane* losrpt) {
        if (scr != NULL) {
            return;
        }
        scr = JKR_NEW J2DScreen();
        if (!scr->setPriority("zelda_file_select_los_record.blo", 0x1100000, arc)) {
            JKR_DELETE(scr);
            scr = NULL;
            return;
        }
        frame = losrpt;
        nm02 = scr->search(MULTI_CHAR('Nm_02'));
        submenu = scr->search(MULTI_CHAR('submenu'));
        text(MULTI_CHAR('amused_t'), 0x4E6);  // "amiibo used:"
        text(MULTI_CHAR('cmtime_t'), 0x4E7);  // "Completion time:"
        text(MULTI_CHAR('mxcomb_t'), 0x4E8);  // "Max combo:"
        text(MULTI_CHAR('dmgrec_t'), 0x4E9);  // "Damage taken:"
        text(MULTI_CHAR('amwolf_l'), 0x4EC);
        text(MULTI_CHAR('amganf_l'), 0x4EC);
        prompt = text(MULTI_CHAR('prompt_t'), 0);
        text(MULTI_CHAR('cl_bt_tx'), 0x4EF);  // "Close"
        hide(MULTI_CHAR('promp_i1'));
        hide(MULTI_CHAR('promp_i2'));
        timeV = text(MULTI_CHAR('cmtime_v'), 0);
        comboV = text(MULTI_CHAR('mxcomb_v'), 0);
        dmgV = text(MULTI_CHAR('dmgrec_v'), 0);
        static const u64 lab[3] = {MULTI_CHAR('amwolf_l'), MULTI_CHAR('amganf_l'), 0};
        static const u64 ico[3] = {MULTI_CHAR('amwolf_i'), MULTI_CHAR('amganf_i'), MULTI_CHAR('amzeld_i')};
        static const u64 val[3] = {MULTI_CHAR('amwolf_v'), MULTI_CHAR('amganf_v'), MULTI_CHAR('amzeld_v')};
        for (int i = 0; i < 3; i++) {
            amLabel[i] = lab[i] != 0 ? scr->search(lab[i]) : NULL;
            amIcon[i] = (J2DPicture*)scr->search(ico[i]);
            amValue[i] = text(val[i], 0);
            if (amIcon[i] != NULL) {
                amIcon[i]->setAlpha(0x40);  // DAT_10122f68
            }
            if (amLabel[i] != NULL) {
                amLabel[i]->hide();
            }
        }
        hide(MULTI_CHAR('cl_bt_tx'));
        hide(MULTI_CHAR('cl_bt_im'));
        hide(MULTI_CHAR('dmghea_1'));
        hide(MULTI_CHAR('dmghea_2'));
        hide(MULTI_CHAR('dmghea_3'));
    }

    // 0x029a2224: amiibo slot 0 Wolf Link / 1 Ganondorf ("%d", floor) / 2 Link-Zelda ("x%d").
    void setAmiibo(int slot, int n) {
        if (amIcon[slot] != NULL) {
            amIcon[slot]->setAlpha(n < 1 ? 0x40 : 0xff);
        }
        if (amLabel[slot] != NULL) {
            if (n < 1) {
                amLabel[slot]->hide();
            } else {
                amLabel[slot]->show();
            }
        }
        if (amValue[slot] == NULL) {
            return;
        }
        if (n < 1) {
            amValue[slot]->setString(0x80, "");
            return;
        }
        char fmt[32];
        dMeter2Info_getString(slot == 2 ? 0x356 : 0x357, fmt, NULL);
        tphdSetf(amValue[slot], 0x80, fmt, n);
    }

    // 0x029a2370
    void setTime(u32 ms) {
        if (timeV == NULL) {
            return;
        }
        if (ms >= 360000000) {
            timeV->setString(0x80, "99:59:59.99");
            return;
        }
        const u32 s = ms / 1000;
        tphdSetf(timeV, 0x80, "%d:%02d:%05.2f", s / 3600, (s % 3600) / 60,
                         (f32)(s % 60) + (f32)(ms % 1000) / 1000.0f);
    }

    void setCombo(int v) {
        if (comboV != NULL) {
            tphdSetf(comboV, 0x80, "%d", v);
        }
    }

    // 0x029a24a0: "heart x N" + the quarter heart when the count ended.
    void setDamage(int v, bool counting) {
        if (dmgV == NULL) {
            return;
        }
        if (J2DPane* p = scr->search(MULTI_CHAR('dmghea_1'))) {
            p->show();
        }
        char fmt[32];
        dMeter2Info_getString(0x356, fmt, NULL);
        const int whole = std::abs(v / 4);
        tphdSetf(dmgV, 0x80, fmt, whole);
        J2DPicture* part = (J2DPicture*)scr->search(MULTI_CHAR('dmghea_2'));
        J2DPane* back = scr->search(MULTI_CHAR('dmghea_3'));
        if (part == NULL || back == NULL) {
            return;
        }
        static f32 s_x = 0.0f;
        static bool s_xSet = false;
        if (!s_xSet) {
            s_x = part->getTranslateX();
            s_xSet = true;
        }
        const int rest = std::abs(v % 4);
        if (rest == 0 || counting) {
            part->hide();
            back->hide();
            return;
        }
        static const char* tex[4] = {"tt_heart_00.bti", "tt_heart_01.bti", "tt_heart_02.bti",
                                     "tt_heart_03.bti"};
        char tmp[64];
        std::snprintf(tmp, sizeof(tmp), fmt, whole);  // getStringPtr() is a span here
        tphdSetf(dmgV, 0x80, "%s +", tmp);
        part->changeTexture(tex[rest], 0);
        const f32 x = s_x + (whole > 99 ? 12.0f : 0.0f);
        part->translate(x, part->getTranslateY());
        back->translate(x, back->getTranslateY());
        part->show();
        back->show();
    }

    // 0x029a2048 / 0x029a20e0
    void showPrompt(u32 msg) {
        if (prompt != NULL) {
            char buf[256];
            dMeter2Info_getString(msg, buf, NULL);
            tphdSetf(prompt, 0x100, "%s", buf);
        }
        if (J2DPane* p = scr->search(MULTI_CHAR('promp_i1'))) {
            p->show();
        }
        if (J2DPane* p = scr->search(MULTI_CHAR('promp_i2'))) {
            p->show();
        }
    }
    void hidePrompt() {
        if (prompt != NULL) {
            prompt->setString(0x100, "");
        }
        hide(MULTI_CHAR('promp_i1'));
        hide(MULTI_CHAR('promp_i2'));
    }
    // 0x029a217c: the "Close" button.
    void showClose() {
        if (J2DPane* p = scr->search(MULTI_CHAR('cl_bt_tx'))) {
            p->show();
        }
        if (J2DPane* p = scr->search(MULTI_CHAR('cl_bt_im'))) {
            p->show();
        }
    }

    // 0x029a28e0
    bool lerp(int* o_v) {
        cur++;
        if (cur >= total) {
            *o_v = to;
            return true;
        }
        const f64 t = (f64)cur / (f64)total;
        *o_v = (int)(t * to + (1.0 - t) * from);
        return false;
    }

    void draw() {
        if (!visible || scr == NULL || frame == NULL || nm02 == NULL || submenu == NULL) {
            return;
        }
        Mtx scale;
        Mtx m;
        MTXScale(scale, frame->getWidth() / submenu->getWidth(), frame->getHeight() / submenu->getHeight(),
                 1.0f);
        MTXConcat(frame->getGlbMtx(), scale, m);
        // Calibrated on a Wii U capture of this screen (not found in 0x029a16e8, which matches the
        // code above): there the prompt box (data_n x = -52) is centred under the table, i.e. the
        // whole los_record layout sits 28 Nm_02 units more to the right than with the plain matrix.
        Mtx shift;
        MTXTrans(shift, 28.0f, 0.0f, 0.0f);
        MTXConcat(m, shift, m);
        nm02->setMtx(m);
        scr->draw(0.0f, 0.0f, dComIfGp_getCurrentGrafPort());
    }

    void destroy() {
        if (scr != NULL) {
            JKR_DELETE(scr);
        }
        *this = TphdLosRecord();
    }
};
TphdLosRecord s_tphdRecord;
struct dDlst_TphdRecord_c : public dDlst_base_c {
    virtual void draw() { s_tphdRecord.draw(); }
};
dDlst_TphdRecord_c s_tphdRecordDlst;

// The amiibo window of the save menu (Wii U +0x4c, created by the screen set): the hearts write.
dAmiiboSession_c* s_tphdRecSession = NULL;
struct dDlst_TphdRecSession_c : public dDlst_base_c {
    virtual void draw() {
        if (s_tphdRecSession != NULL) {
            dComIfGp_getCurrentGrafPort()->setup2D();
            s_tphdRecSession->draw();
        }
    }
};
dDlst_TphdRecSession_c s_tphdRecSessionDlst;
}  // namespace

#endif
#endif

static int SelStartFrameTbl[3] = {
    59,
    99,
    139,
};

static int SelEndFrameTbl[3] = {
    69,
    109,
    149,
};

static int SelOpenStartFrameTbl[3] = {
    249,
    448,
    648,
};

static int SelOpenEndFrameTbl[3] = {
    259,
    460,
    659,
};

static int YnSelStartFrameTbl[2][2] = {
    {2150, 3181},
    {2139, 3171},
};

static int YnSelEndFrameTbl[2][2] = {{2138, 3171}, {2150, 3181}};

#if TARGET_PC
namespace {
constexpr u8 pointer_target(u8 group, u8 index) noexcept {
    return static_cast<u8>((group << 4) | (index & 0x0F));
}

constexpr u8 s_pointerSaveSelectTarget = 0;
constexpr u8 s_pointerYesNoSelectTarget = 1;
}  // namespace
#endif

static dMs_HIO_c g_msHIO;

dMs_HIO_c::dMs_HIO_c() {
    mDisplayWaitFrames = 15;
    mCardWaitFrames = 90;
    mEffectDispFrames = 5;
    mCharSwitchFrames = 5;
    mSelectIcon = 5;
    mSelectFrames = 5;
    mFadeOutTimer = 15;
    mTitleMsgCheck = false;
    field_0xd = 0;
    mErrorMsgCheck = false;
    field_0xf = 0;
}

dMenu_save_c::dMenu_save_c() {
    mpScrnExplain = NULL;
    mWarning = NULL;
    mSelIcon = NULL;

    for (int i = 0; i < 3; i++) {
        mpSelWakuMoyo[i] = NULL;
        mpSelWakuGold[i] = NULL;
        mpSelWakuGold2[i] = NULL;
        mpBookWaku[i] = NULL;
        mpSelData[i] = NULL;
        mFileInfo[i] = NULL;
    }
    mpSelectMoveBase = NULL;

    IF_DUSK(mYesNoSelAnmCol = 0);

    for (int i = 0; i < 2; i++) {
        mpNoYes[i] = NULL;
        mNoYesBase[i] = NULL;
        mNoYesGold[i] = NULL;
        mNoYesGold2[i] = NULL;
        mpHeaderTxtPane[i] = NULL;
        mpErrTxtPane[i] = NULL;
        mpNoYesTxt[i] = NULL;
    }

    field_0x40 = NULL;
    field_0x44 = NULL;
    field_0x48 = NULL;
    mpFileWakuAnm = NULL;
    mpFileWakuRotAnm = NULL;
    field_0x150 = NULL;
    field_0x158 = NULL;
    field_0x160 = NULL;
    field_0x4c = NULL;
    mpBBtnIcon = NULL;
    mpABtnIcon = NULL;
    mpBackTxt = NULL;
    mpConfirmTxt = NULL;
    mpArchive = NULL;

    mDisplayMenu = false;
    mpMount = NULL;
    field_0x21a2 = 0;
#if TARGET_PC
    mTphdCave = false;
    mTphdCaveSaved = false;
    mTphdCaveYes = false;
    mTphdAmiAnm = NULL;
    mTphdAmiFrame = 0;
    mTphdAmiEnd = 0;
    mTphdOpenCnt = 0;
    mTphdMgY = 0.0f;
    mTphdHasHearts = false;
    mTphdTitleShown = false;
    mTphdRecord = false;
    mTphdRecQuit = false;
    mTphdRecYes = false;
#endif
    field_0x21a1 = 0;
}

void dMenu_save_c::_create() {
    stick = JKR_NEW STControl(2, 2, 1, 1, 0.9f, 0.5f, 0, 0x2000);

    if (mUseType == TYPE_DEFAULT || mUseType == TYPE_WHITE_EVENT || mUseType == TYPE_BLACK_EVENT
        IF_DUSK(|| tphdGameOver()))
    {
        mpMount =
            mDoDvdThd_mountArchive_c::create("/res/Layout/saveres.arc", 0, mDoExt_getJ2dHeap());
    }

    // TPHD 0x02a0256c: the game over (Wii U mode 3) mounts saveres.arc and asks on the save screen,
    // it has no explain window.
    if ((mUseType == 2 IF_DUSK(&& !tphdGameOver())) || mUseType == TYPE_WHITE_EVENT ||
        mUseType == TYPE_BLACK_EVENT)
    {
        u8 var_r31;
        switch (mUseType) {
        case 2:
            var_r31 = 2;
            break;
        case TYPE_BLACK_EVENT:
            var_r31 = 3;
            break;
        default:
        case TYPE_WHITE_EVENT:
            var_r31 = 1;
            break;
        }

        mpScrnExplain = JKR_NEW dMsgScrnExplain_c(stick, var_r31, false, 0);
        field_0x219d = 0;
        field_0x2190 = 0;
        field_0x2192 = 0;
        field_0x2194 = 0;
        mMenuSaveExplain.setScrnExplain(mpScrnExplain);
    }

    displayInit();
    g_msHIO.field_0x4 = -1;
}

void dMenu_save_c::screenSet() {
    static u64 l_tagName0[3] = {MULTI_CHAR('w_sel_00'), MULTI_CHAR('w_sel_01'), MULTI_CHAR('w_sel_02')};
    static u64 l_tagName000[2] = {MULTI_CHAR('w_no_t'), MULTI_CHAR('w_yes_t')};
    static u64 l_tagName000U[2] = {MULTI_CHAR('f_no_t'), MULTI_CHAR('f_yes_t')};
    static u64 l_tagName00[2] = {MULTI_CHAR('w_modo'), MULTI_CHAR('w_kete')};
    static u64 l_tagName00U[2] = {MULTI_CHAR('f_modo'), MULTI_CHAR('f_kete')};
    static u64 l_tagName3[3] = {MULTI_CHAR('w_moyo00'), MULTI_CHAR('w_moyo01'), MULTI_CHAR('w_moyo02')};
    static u64 l_tagName4[3] = {MULTI_CHAR('w_gold00'), MULTI_CHAR('w_gold01'), MULTI_CHAR('w_gold02')};
    static u64 l_tagName5[3] = {MULTI_CHAR('w_go2_00'), MULTI_CHAR('w_go2_01'), MULTI_CHAR('w_go2_02')};
    static u64 l_tagName9[2] = {MULTI_CHAR('w_no_m'), MULTI_CHAR('w_yes_m')};
    static u64 l_tagName10[2] = {MULTI_CHAR('w_no_g'), MULTI_CHAR('w_yes_g')};
    static u64 l_tagName11[2] = {MULTI_CHAR('w_no_gr'), MULTI_CHAR('w_yes_gr')};
    static u64 l_tagName12[3] = {MULTI_CHAR('w_bk_l00'), MULTI_CHAR('w_bk_l01'), MULTI_CHAR('w_bk_l02')};

#if TARGET_PC
    static u64 l_tagName21_jpn[2] = {MULTI_CHAR('w_tabi_s'), MULTI_CHAR('w_tabi_x')};
    static u64 l_tagName20_jpn[2] = {MULTI_CHAR('w_er_msg'), MULTI_CHAR('w_er_msR')};
    static u64 l_tagName21[2] = {MULTI_CHAR('t_for'), MULTI_CHAR('t_for1')};
    static u64 l_tagName211[10] = {MULTI_CHAR('tmoyou00'), MULTI_CHAR('tmoyou01'), MULTI_CHAR('tmoyou02'), MULTI_CHAR('tmoyou03'), MULTI_CHAR('tmoyou04'),
                                MULTI_CHAR('tmoyou05'), MULTI_CHAR('tmoyou06'), MULTI_CHAR('tmoyou07'), MULTI_CHAR('tmoyou08'), MULTI_CHAR('tmoyou09')};
    static u64 l_tagName20[2] = {MULTI_CHAR('er_for0'), MULTI_CHAR('er_for1')};
#elif VERSION == VERSION_GCN_JPN
    static u64 l_tagName21[2] = {MULTI_CHAR('w_tabi_s'), MULTI_CHAR('w_tabi_x')};
    static u64 l_tagName20[2] = {MULTI_CHAR('w_er_msg'), MULTI_CHAR('w_er_msR')};
#else
    static u64 l_tagName21[2] = {MULTI_CHAR('t_for'), MULTI_CHAR('t_for1')};
    static u64 l_tagName211[10] = {MULTI_CHAR('tmoyou00'), MULTI_CHAR('tmoyou01'), MULTI_CHAR('tmoyou02'), MULTI_CHAR('tmoyou03'), MULTI_CHAR('tmoyou04'),
                                MULTI_CHAR('tmoyou05'), MULTI_CHAR('tmoyou06'), MULTI_CHAR('tmoyou07'), MULTI_CHAR('tmoyou08'), MULTI_CHAR('tmoyou09')};
    static u64 l_tagName20[2] = {MULTI_CHAR('er_for0'), MULTI_CHAR('er_for1')};
#endif

    static u64 l_tagName13[3] = {MULTI_CHAR('w_dat_i0'), MULTI_CHAR('w_dat_i1'), MULTI_CHAR('w_dat_i2')};
    static u8 l_msgNum0[2] = {0x08, 0x07};
    static u8 l_msgNum[2] = {0x54, 0x55};

    mSaveSel.Scr = JKR_NEW J2DScreen();
    mSaveSel.Scr->setPriority("zelda_file_select2.blo", 0x1100000, mpArchive);
    dPaneClass_showNullPane(mSaveSel.Scr);

    mSaveSel.font[0] = mDoExt_getMesgFont();
    mSaveSel.font[1] = mDoExt_getSubFont();
    mSaveSel.mMsgString = JKR_NEW dMsgString_c();

    void* bck = JKRGetNameResource("zelda_file_select2.bck", mpArchive);
    field_0x40 = (J2DAnmTransformKey*)J2DAnmLoaderDataBase::load(bck);
    field_0x44 = (J2DAnmTransformKey*)J2DAnmLoaderDataBase::load(bck);
    field_0x48 = (J2DAnmTransformKey*)J2DAnmLoaderDataBase::load(bck);
    field_0x4c = (J2DAnmTransformKey*)J2DAnmLoaderDataBase::load(bck);
    field_0x40->searchUpdateMaterialID(mSaveSel.Scr);
    field_0x44->searchUpdateMaterialID(mSaveSel.Scr);
    field_0x48->searchUpdateMaterialID(mSaveSel.Scr);
    field_0x4c->searchUpdateMaterialID(mSaveSel.Scr);

    mpSelectMoveBase = JKR_NEW CPaneMgr(mSaveSel.Scr, MULTI_CHAR('w_move_n'), 0, NULL);
    field_0xa0 = mSaveSel.Scr->search(MULTI_CHAR('wmenu_n'));

    for (int i = 0; i < 3; i++) {
        mpSelData[i] = JKR_NEW CPaneMgr(mSaveSel.Scr, l_tagName0[i], 0, NULL);
    }

    mpNoYes[0] = JKR_NEW CPaneMgr(mSaveSel.Scr, MULTI_CHAR('w_no_n'), 0, NULL);
    mpNoYes[1] = JKR_NEW CPaneMgr(mSaveSel.Scr, MULTI_CHAR('w_yes_n'), 0, NULL);

    for (int i = 0; i < 2; i++) {
#if TARGET_PC
        // Wii U screen set 0x02a033b4: DAT_1014b6af is the language (0 = Japanese, set at boot by
        // 0x029096ec), Japanese -> w_no_t / w_yes_t (23 pt, char 3), others f_no_t / f_yes_t
        // (21 pt, char 1): the same sets as the GC.
        if (dusk::version::isRegionJpn()) {
            mpNoYesTxt[i] = JKR_NEW CPaneMgr(mSaveSel.Scr, l_tagName000[i], 0, NULL);
            mSaveSel.Scr->search(l_tagName000U[i])->hide();
        } else {
            mpNoYesTxt[i] = JKR_NEW CPaneMgr(mSaveSel.Scr, l_tagName000U[i], 0, NULL);
            mSaveSel.Scr->search(l_tagName000[i])->hide();
        }
#elif VERSION == VERSION_GCN_JPN
        mpNoYesTxt[i] = JKR_NEW CPaneMgr(mSaveSel.Scr, l_tagName000[i], 0, NULL);
        mSaveSel.Scr->search(l_tagName000U[i])->hide();
#else
        mpNoYesTxt[i] = JKR_NEW CPaneMgr(mSaveSel.Scr, l_tagName000U[i], 0, NULL);
        mSaveSel.Scr->search(l_tagName000[i])->hide();
#endif
        ((J2DTextBox*)mpNoYesTxt[i]->getPanePtr())->setFont(mSaveSel.font[0]);

        char message[32];
        fopMsgM_messageGet(message, l_msgNum0[i]);
        ((J2DTextBox*)mpNoYesTxt[i]->getPanePtr())->setString(message);
    }

    mSaveSel.Scr->search(MULTI_CHAR('Wi_btn_n'))->hide();
    mSaveSel.Scr->search(MULTI_CHAR('GC_btn_n'))->show();

    mpBBtnIcon = JKR_NEW CPaneMgrAlpha(mSaveSel.Scr, MULTI_CHAR('w_nbbtn'), 2, NULL);
    mpABtnIcon = JKR_NEW CPaneMgrAlpha(mSaveSel.Scr, MULTI_CHAR('w_nabtn'), 2, NULL);
#if TARGET_PC
    if (dusk::version::isRegionJpn()) {
        mpBackTxt = JKR_NEW CPaneMgrAlpha(mSaveSel.Scr, MULTI_CHAR('w_modo'), 2, NULL);
        mpConfirmTxt = JKR_NEW CPaneMgrAlpha(mSaveSel.Scr, MULTI_CHAR('w_kete'), 2, NULL);
    } else {
        mpBackTxt = JKR_NEW CPaneMgrAlpha(mSaveSel.Scr, MULTI_CHAR('f_modo'), 2, NULL);
        mpConfirmTxt = JKR_NEW CPaneMgrAlpha(mSaveSel.Scr, MULTI_CHAR('f_kete'), 2, NULL);
    }
#elif VERSION == VERSION_GCN_JPN
    mpBackTxt = JKR_NEW CPaneMgrAlpha(mSaveSel.Scr, MULTI_CHAR('w_modo'), 2, NULL);
    mpConfirmTxt = JKR_NEW CPaneMgrAlpha(mSaveSel.Scr, MULTI_CHAR('w_kete'), 2, NULL);
#else
    mpBackTxt = JKR_NEW CPaneMgrAlpha(mSaveSel.Scr, MULTI_CHAR('f_modo'), 2, NULL);
    mpConfirmTxt = JKR_NEW CPaneMgrAlpha(mSaveSel.Scr, MULTI_CHAR('f_kete'), 2, NULL);
#endif

    mpBackTxt->setAlpha(0);
    mpConfirmTxt->setAlpha(0);
    mpBBtnIcon->setAlpha(128);
    mpABtnIcon->setAlpha(128);

    for (int i = 0; i < 2; i++) {
        J2DTextBox* tbox[2];
#if TARGET_PC
        if (dusk::version::isRegionJpn()) {
            tbox[i] = (J2DTextBox*)mSaveSel.Scr->search(l_tagName00[i]);
            mSaveSel.Scr->search(l_tagName00U[i])->hide();
        } else {
            tbox[i] = (J2DTextBox*)mSaveSel.Scr->search(l_tagName00U[i]);
            mSaveSel.Scr->search(l_tagName00[i])->hide();
        }
#elif VERSION == VERSION_GCN_JPN
        tbox[i] = (J2DTextBox*)mSaveSel.Scr->search(l_tagName00[i]);
        mSaveSel.Scr->search(l_tagName00U[i])->hide();
#else
        tbox[i] = (J2DTextBox*)mSaveSel.Scr->search(l_tagName00U[i]);
        mSaveSel.Scr->search(l_tagName00[i])->hide();
#endif
        tbox[i]->setFont(mSaveSel.font[0]);

        char message[32];
        fopMsgM_messageGet(message, l_msgNum[i]);
        tbox[i]->setString(message);
    }

    const void* bpk = JKRFileLoader::getGlbResource("zelda_file_select2.bpk", mpArchive);
    mpFileWakuAnm = (J2DAnmColorKey*)J2DAnmLoaderDataBase::load(bpk);
    mpFileWakuAnm->searchUpdateMaterialID(mSaveSel.Scr);
    mFileWakuAnmFrame = 0;

    const void* btk = JKRFileLoader::getGlbResource("zelda_file_select2_02.btk", mpArchive);
    mpFileWakuRotAnm = (J2DAnmTextureSRTKey*)J2DAnmLoaderDataBase::load(btk);
    mpFileWakuRotAnm->searchUpdateMaterialID(mSaveSel.Scr);
    mFileWakuRotAnmFrame = 0;

    for (int i = 0; i < 3; i++) {
        mpSelWakuMoyo[i] = JKR_NEW CPaneMgr(mSaveSel.Scr, l_tagName3[i], 0, NULL);
        mpSelWakuGold[i] = JKR_NEW CPaneMgr(mSaveSel.Scr, l_tagName4[i], 0, NULL);
        mpSelWakuGold2[i] = JKR_NEW CPaneMgr(mSaveSel.Scr, l_tagName5[i], 0, NULL);

        mpSelWakuMoyo[i]->getPanePtr()->setAnimation(mpFileWakuAnm);
        mpSelWakuGold[i]->getPanePtr()->setAnimation(mpFileWakuAnm);
        mpSelWakuGold2[i]->getPanePtr()->setAnimation(mpFileWakuAnm);
        mpSelWakuGold[i]->getPanePtr()->setAnimation(mpFileWakuRotAnm);
        mpSelWakuGold2[i]->getPanePtr()->setAnimation(mpFileWakuRotAnm);
    }

    for (int i = 0; i < 2; i++) {
        mNoYesBase[i] = JKR_NEW CPaneMgr(mSaveSel.Scr, l_tagName9[i], 0, NULL);
        mNoYesGold[i] = JKR_NEW CPaneMgr(mSaveSel.Scr, l_tagName10[i], 0, NULL);
        mNoYesGold2[i] = JKR_NEW CPaneMgr(mSaveSel.Scr, l_tagName11[i], 0, NULL);

        mNoYesBase[i]->getPanePtr()->setAnimation(mpFileWakuAnm);
        mNoYesGold[i]->getPanePtr()->setAnimation(mpFileWakuAnm);
        mNoYesGold2[i]->getPanePtr()->setAnimation(mpFileWakuAnm);
        mNoYesGold[i]->getPanePtr()->setAnimation(mpFileWakuRotAnm);
        mNoYesGold2[i]->getPanePtr()->setAnimation(mpFileWakuRotAnm);
        mNoYesBase[i]->setAlpha(0);
        mNoYesGold[i]->setAlpha(0);
        mNoYesGold2[i]->setAlpha(0);
    }

    field_0x150 = (J2DAnmColorKey*)J2DAnmLoaderDataBase::load(bpk);
    field_0x150->searchUpdateMaterialID(mSaveSel.Scr);

    const void* btk2 = JKRFileLoader::getGlbResource("zelda_file_select2.btk", mpArchive);
    field_0x158 = (J2DAnmTextureSRTKey*)J2DAnmLoaderDataBase::load(btk2);
    field_0x158->searchUpdateMaterialID(mSaveSel.Scr);

    const void* brk = JKRFileLoader::getGlbResource("zelda_file_select2.brk", mpArchive);
    field_0x160 = (J2DAnmTevRegKey*)J2DAnmLoaderDataBase::load(brk);
    field_0x160->searchUpdateMaterialID(mSaveSel.Scr);

    field_0x154 = 0;
    field_0x15c = 0;
    field_0x164 = 0;

    for (int i = 0; i < 3; i++) {
        mpBookWaku[i] = JKR_NEW CPaneMgr(mSaveSel.Scr, l_tagName12[i], 0, NULL);

        mpBookWaku[i]->getPanePtr()->setAnimation(field_0x150);
        mpBookWaku[i]->getPanePtr()->setAnimation(field_0x158);
        mpBookWaku[i]->getPanePtr()->setAnimation(field_0x160);
        mpBookWaku[i]->setAlpha(0);
    }

#if TARGET_PC
    // TPHD (Wii U dMenu_save screen set 0x02a033b4): non-Japanese uses w_tabi_s / w_tabi_x with
    // the sub font (27 pt), Japanese t_for / t_for1; the tmoyou ornaments stay for non-Japanese.
    // Wii U 0x02a033b4: Japanese -> w_tabi_s / w_tabi_x (char 2), others t_for / t_for1 (char 0)
    // with tmoyou00..09 hidden; both with the sub font (FUN_02addfbc) 27 / 27, line 20.
    const bool tabiHeader = dusk::version::isRegionJpn();
    const bool jpErrTags = tabiHeader;
    if (dusk::tphd::hd_ui(dusk::tphd::Ui::Save) && tabiHeader) {
        mSaveSel.Scr->search(MULTI_CHAR('t_for'))->hide();
        mSaveSel.Scr->search(MULTI_CHAR('t_for1'))->hide();
        if (J2DPane* p = mSaveSel.Scr->search(MULTI_CHAR('w_tabi_1'))) {
            p->hide();
        }
    } else if (dusk::tphd::hd_ui(dusk::tphd::Ui::Save)) {
        mSaveSel.Scr->search(MULTI_CHAR('w_tabi_s'))->hide();
        mSaveSel.Scr->search(MULTI_CHAR('w_tabi_x'))->hide();
        for (int i = 0; i < 10; i++) {
            mSaveSel.Scr->search(l_tagName211[i])->hide();
        }
    } else if (dusk::version::isRegionJpn()) {
        mSaveSel.Scr->search(MULTI_CHAR('t_for'))->hide();
        mSaveSel.Scr->search(MULTI_CHAR('t_for1'))->hide();
    } else {
        mSaveSel.Scr->search(MULTI_CHAR('w_tabi_s'))->hide();
        mSaveSel.Scr->search(MULTI_CHAR('w_tabi_x'))->hide();

        for (int i = 0; i < 10; i++) {
            mSaveSel.Scr->search(l_tagName211[i])->hide();
        }
    }
#elif VERSION == VERSION_GCN_JPN
    mSaveSel.Scr->search(MULTI_CHAR('t_for'))->hide();
    mSaveSel.Scr->search(MULTI_CHAR('t_for1'))->hide();
#else
    mSaveSel.Scr->search(MULTI_CHAR('w_tabi_s'))->hide();
    mSaveSel.Scr->search(MULTI_CHAR('w_tabi_x'))->hide();

    for (int i = 0; i < 10; i++) {
        mSaveSel.Scr->search(l_tagName211[i])->hide();
    }
#endif

    for (int i = 0; i < 2; i++) {
        mpHeaderTxtPane[i] = JKR_NEW CPaneMgrAlpha(mSaveSel.Scr, DUSK_IF_ELSE(tabiHeader ? l_tagName21_jpn[i] : l_tagName21[i], l_tagName21[i]), 0, NULL);

        ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->setFont(mSaveSel.font[0]);
        ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->setString(0x100, "");
#if TARGET_PC
        if (dusk::tphd::hd_ui(dusk::tphd::Ui::Save)) {
            J2DTextBox* tb = (J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr();
            tb->setFont(mSaveSel.font[1]);
            tb->setFontSize(27.0f, 27.0f);
            tb->setLineSpace(20.0f);
            tb->setCharSpace(tabiHeader ? 2.0f : 0.0f);
        } else if (dusk::version::isRegionJpn()) {
            ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->setFontSize(21.0f, 21.0f);
            ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->setLineSpace(22.0f);
            ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->setCharSpace(2.0f);
        } else {
            ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->setFontSize(19.0f, 19.0f);
            ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->setLineSpace(20.0f);
            ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->setCharSpace(0.0f);
        }
#elif VERSION == VERSION_GCN_JPN
        ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->setFontSize(21.0f, 21.0f);
        ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->setLineSpace(22.0f);
        ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->setCharSpace(2.0f);
#else
        ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->setFontSize(19.0f, 19.0f);
        ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->setLineSpace(20.0f);
        ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->setCharSpace(0.0f);
#endif
        mpHeaderTxt[i] = ((J2DTextBox*)mpHeaderTxtPane[i]->getPanePtr())->getStringPtr();
    }

    mpHeaderTxtPane[0]->setAlpha(255);
    mpHeaderTxtPane[1]->setAlpha(0);
    mHeaderTxtType = 0;

    field_0xb4 = mSaveSel.Scr->search(MULTI_CHAR('w_er_n'));
#if TARGET_PC
    if (jpErrTags) {
        mSaveSel.Scr->search(MULTI_CHAR('er_for0'))->hide();
        mSaveSel.Scr->search(MULTI_CHAR('er_for1'))->hide();
    } else {
        mSaveSel.Scr->search(MULTI_CHAR('w_er_msg'))->hide();
        mSaveSel.Scr->search(MULTI_CHAR('w_er_msR'))->hide();
    }
#elif VERSION == VERSION_GCN_JPN
    mSaveSel.Scr->search(MULTI_CHAR('er_for0'))->hide();
    mSaveSel.Scr->search(MULTI_CHAR('er_for1'))->hide();
#else
    mSaveSel.Scr->search(MULTI_CHAR('w_er_msg'))->hide();
    mSaveSel.Scr->search(MULTI_CHAR('w_er_msR'))->hide();
#endif

    for (int i = 0; i < 2; i++) {
#if TARGET_PC
        mpErrTxtPane[i] = JKR_NEW CPaneMgrAlpha(mSaveSel.Scr, DUSK_IF_ELSE(jpErrTags ? l_tagName20_jpn[i] : l_tagName20[i], l_tagName20[i]), 0, NULL);
#elif VERSION == VERSION_GCN_JPN
        mpErrTxtPane[i] = JKR_NEW CPaneMgrAlpha(mSaveSel.Scr, l_tagName20[i], 0, NULL);
#else
        mpErrTxtPane[i] = JKR_NEW CPaneMgrAlpha(mSaveSel.Scr, l_tagName20[i], 0, NULL);
#endif

        ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->setFont(mSaveSel.font[0]);
        ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->setString(0x200, "");
#if TARGET_PC
        if (dusk::version::isRegionJpn()) {
            // Wii U 0x02a033b4 = GC: Japanese w_er_msg / w_er_msR 21 pt, line 22, char 2; others
            // er_for0 / er_for1 resized 440 x 198, 21 pt, line 21, char 1.
            ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->setFontSize(21.0f, 21.0f);
            ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->setLineSpace(22.0f);
            ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->setCharSpace(2.0f);
        } else {
            ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->resize(440.0f, 198.0f);
            ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->setFontSize(21.0f, 21.0f);
            ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->setLineSpace(21.0f);
            ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->setCharSpace(1.0f);
        }
#elif VERSION == VERSION_GCN_JPN
        ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->setFontSize(21.0f, 21.0f);
        ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->setLineSpace(22.0f);
        ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->setCharSpace(2.0f);
#else
        ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->resize(440.0f, 198.0f);
        ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->setFontSize(21.0f, 21.0f);
        ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->setLineSpace(21.0f);
        ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->setCharSpace(1.0f);
#endif
        mpErrTxt[i] = ((J2DTextBox*)mpErrTxtPane[i]->getPanePtr())->getStringPtr();
        mpErrTxtPane[i]->show();
    }

    mErrTxtType = 0;
    mpErrTxtPane[mErrTxtType]->setAlpha(255);
    mpErrTxtPane[mErrTxtType ^ 1]->setAlpha(0);

    mSelectedFile = dComIfGs_getDataNum();
    mSelIcon = JKR_NEW dSelect_cursor_c(0, 1.0f, NULL);

    mSelIcon->setParam(0.96f, 0.94f, 0.03f, 0.7f, 0.7f);

    Vec pos;
    pos = mpSelData[mSelectedFile]->getGlobalVtxCenter(false, 0);
    mSelIcon->setPos(pos.x, pos.y, mpSelData[mSelectedFile]->getPanePtr(), true);
    mSelIcon->setAlphaRate(0.0f);
#if TARGET_PC
    tphdCursorOn(mSelIcon, mSaveSel.Scr, 0, mSelectedFile);
#endif

    J2DPane* pane = mSaveSel.Scr->search(MULTI_CHAR('Nm_02'));
    pane->setAnimation(field_0x40);
    field_0x64 = 0;
    field_0x50 = 1;
    field_0x40->setFrame(field_0x50);
    pane->animationTransform();
    pane->setAnimation((J2DAnmTransformKey*)NULL);

    mpHeaderTxtPane[0]->getPanePtr()->scale(1.0f, 1.0f);
    mpHeaderTxtPane[1]->getPanePtr()->scale(1.0f, 1.0f);

    for (int i = 0; i < 3; i++) {
        mFileInfo[i] = JKR_NEW dFile_info_c(mpArchive, 1);
        mFileInfo[i]->setBasePane(mSaveSel.Scr->search(l_tagName13[i]));
        mpDataBase[i] = mFileInfo[i]->getDatBase();
        mpNoDataBase[i] = mFileInfo[i]->getNoDatBase();
    }

    mWarning = JKR_NEW dFile_warning_c(mpArchive, 0);
#if TARGET_PC
    tphdSaveScreenSet();
#endif
}


void dMenu_save_c::initialize() {
    displayInit();
}

void dMenu_save_c::displayInit() {
    field_0x1bf = 1;
    field_0x1c0 = 0;
    field_0x64 = 0;
    field_0xd2 = 0;
    field_0x9c = 0;
    field_0x17a = 0;
    field_0x65 = 0;
    field_0x9d = 0;
    field_0xd3 = 0;
    field_0x19c = 0;
    field_0x19d = 0;
    field_0x1a8 = 0;
    field_0x1a9 = 0;
    mMenuProc = PROC_SAVE_WAIT;
    mSaveStatus = 1;
    mEndStatus = 2;
}

bool dMenu_save_c::_open() {
    field_0x1bf = 1;

    if (mUseType == TYPE_DEFAULT || mUseType == TYPE_WHITE_EVENT || mUseType == TYPE_BLACK_EVENT
        IF_DUSK(|| tphdGameOver()))
    {
        if (!mpMount->sync()) {
            return false;
        }

        if (mpArchive == NULL) {
            mpArchive = mpMount->getArchive();
            screenSet();

            if (mUseType == TYPE_DEFAULT IF_DUSK(|| tphdGameOver())) {
                mDisplayMenu = true;
                field_0x1bf = 0;
            }

            g_mDoMemCd_control.command_attach();
            mpMount->destroy();
            mpMount = NULL;
        }
    }

    mYesNoCursor = CURSOR_NO;
    field_0x2190 = 1;

    switch (mUseType) {
    case TYPE_DEFAULT:
#if TARGET_PC
        if (mTphdRecord) {
            tphdRecordOpen();
            break;
        }
        if (mTphdCave) {
            // TPHD save mode 6 open (0x02a05xxx): title 0x19d "Cave of Shadows" in the header and
            // in a_title, buttons 0x19e "Save and begin" / 0x19f "Cancel", and the Wolf Link
            // hearts panel when the amiibo of the run has hearts saved (app area +0x12 > 0).
            headerTxtSet(0x19D);
            tphdCaveTitle(0x19D);
            tphdCaveYesNoText(true);
            mYesNoCursor = CURSOR_YES;
            mYesNoPrevCursor = CURSOR_NO;
            const u8* area = dusk::tphd::amiibo::app_area();
            mTphdHasHearts = area != NULL && (s8)area[0x12] >= 1;
            J2DPane* amiiboN = mSaveSel.Scr->search(MULTI_CHAR('amiibo_n'));
            J2DPane* aTitle = mSaveSel.Scr->search(MULTI_CHAR('a_title'));
            J2DPane* mgN = mSaveSel.Scr->search(MULTI_CHAR('w_mg_n'));
            if (amiiboN != NULL) {
                amiiboN->hide();
            }
            s_tphdHearts.visible = false;
            mTphdOpenCnt = 50;
            mTphdMgY = mgN != NULL ? mgN->getTranslateY() : 0.0f;
            if (!mTphdHasHearts) {
                tphdAmiAnmSet(4000, 4010);
                if (mgN != NULL) {
                    mgN->hide();
                }
                if (aTitle != NULL) {
                    aTitle->show();
                }
                mTphdTitleShown = true;
            } else {
                if (aTitle != NULL) {
                    aTitle->hide();
                }
                mTphdTitleShown = false;
            }
            mMenuProc = PROC_TPHD_CAVE_OPEN;
            break;
        }
#endif
        mMenuProc = PROC_MEMCARD_CHECK;
        break;
    case TYPE_WHITE_EVENT:
    case TYPE_BLACK_EVENT:
        mYesNoCursor = CURSOR_YES;
        msgTxtSet(0x3CE, true);  // "Do you want to save?"
        mMenuProc = PROC_SAVE_QUESTION;
        break;
    case 2:
#if TARGET_PC
        if (tphdGameOver()) {
            tphdGameOverOpen();
        }
#endif
        mMenuProc = PROC_RETRY_QUESTION0;
        break;
    }

    mSaveStatus = 2;

    if (dMeter2Info_getMiniGameItemSetFlag() != 0) {
        dMeter2Info_resetMiniGameItem(true);
    }

    return true;
}

#if TARGET_PC
bool dMenu_save_c::tphdGameOver() const {
    return mUseType == 2 && dusk::tphd::hd_ui(dusk::tphd::Ui::Save) && dusk::tphd::hd_ui(dusk::tphd::Ui::GameOver);
}

// TPHD 0x02a05e68 (mode 3, the game over): the save screen without its background (w_mg_n,
// w_dmbas0, w_dmhibi hidden), wmenu_n at (-511, 355), the buttons "Title Screen" (0x154, yes) /
// "Retry" (0x155, no) with the cursor on Retry, the "Confirm" caption (0x02a056a0(1)) and the
// buttons coming in (0x829 -> 0x833).
void dMenu_save_c::tphdGameOverOpen() {
    for (u64 tag : {MULTI_CHAR('w_mg_n'), MULTI_CHAR('w_dmbas0'), MULTI_CHAR('w_dmhibi')}) {
        if (J2DPane* p = mSaveSel.Scr->search(tag)) {
            p->hide();
        }
    }
    if (J2DPane* p = mSaveSel.Scr->search(MULTI_CHAR('wmenu_n'))) {
        p->translate(-511.0f, 355.0f);
    }
    static const u16 msg[2] = {0x155, 0x154};  // [0] = no pane, [1] = yes pane
    for (int i = 0; i < 2; i++) {
        char message[64];
        fopMsgM_messageGet(message, msg[i]);
        ((J2DTextBox*)mpNoYesTxt[i]->getPanePtr())->setString(64, message);
    }
    mYesNoCursor = CURSOR_NO;
    mYesNoPrevCursor = CURSOR_YES;
    s_tphdCapOverride = true;
    s_tphdCapA = 0x40C;
    s_tphdCapB = 0;
    s_tphdGameOverMode = true;
    s_tphdSaveIconA = 0xFFFF;  // re-apply the captions with the greyed badge
    s_tphdSaveIconB = 0xFFFF;
    ketteiTxtDispAnmInit(1);
    yesnoMenuMoveAnmInitSet(0x829, 0x833, 1);
}

void dMenu_save_c::tphdCaveYesNoText(bool i_cave) {
    static const u16 caveMsg[2] = {0x19F, 0x19E};  // [0] = no pane, [1] = yes pane
    static const u16 defMsg[2] = {0x08, 0x07};     // screenSet l_msgNum0
    for (int i = 0; i < 2; i++) {
        char message[64];
        fopMsgM_messageGet(message, i_cave ? caveMsg[i] : defMsg[i]);
        ((J2DTextBox*)mpNoYesTxt[i]->getPanePtr())->setString(64, message);
    }
}

// FUN_02a05d20: zelda_file_select2.bck on amiibo_n and a_title (4000 -> 4010 grows them in).
void dMenu_save_c::tphdAmiAnmSet(int i_from, int i_to) {
    if (mTphdAmiAnm == NULL) {
        void* bck = JKRGetNameResource("zelda_file_select2.bck", mpArchive);
        if (bck == NULL) {
            return;
        }
        mTphdAmiAnm = (J2DAnmTransformKey*)J2DAnmLoaderDataBase::load(bck);
    }
    mTphdAmiFrame = i_from;
    mTphdAmiEnd = i_to;
    mTphdAmiAnm->setFrame(i_from);
    static const u64 tags[3] = {MULTI_CHAR('amiibo_n'), MULTI_CHAR('a_title'), MULTI_CHAR('losrpt_n')};
    for (u64 tag : tags) {
        if (tag == MULTI_CHAR('losrpt_n') && !mTphdRecord) {
            continue;
        }
        if (J2DPane* p = mSaveSel.Scr->search(tag)) {
            p->setAnimation(mTphdAmiAnm);
            p->animationTransform();
        }
    }
}

// FUN_02a07b50: 2 frames per step.
bool dMenu_save_c::tphdAmiAnmStep() {
    if (mTphdAmiAnm == NULL || mTphdAmiFrame == mTphdAmiEnd) {
        return true;
    }
    if (mTphdAmiFrame < mTphdAmiEnd) {
        mTphdAmiFrame = std::min(mTphdAmiFrame + 2, mTphdAmiEnd);
    } else {
        mTphdAmiFrame = std::max(mTphdAmiFrame - 2, mTphdAmiEnd);
    }
    mTphdAmiAnm->setFrame(mTphdAmiFrame);
    static const u64 tags[3] = {MULTI_CHAR('amiibo_n'), MULTI_CHAR('a_title'), MULTI_CHAR('losrpt_n')};
    for (u64 tag : tags) {
        if (tag == MULTI_CHAR('losrpt_n') && !mTphdRecord) {
            continue;
        }
        if (J2DPane* p = mSaveSel.Scr->search(tag)) {
            p->animationTransform();
        }
    }
    return false;
}

// FUN_02a05bec also writes the title into the a_title box (t_for2, w_tabi_1 in Japanese).
void dMenu_save_c::tphdCaveTitle(u16 i_msg) {
    const bool jpn = dusk::version::isRegionJpn();
    J2DTextBox* on = (J2DTextBox*)mSaveSel.Scr->search(jpn ? MULTI_CHAR('w_tabi_1') : MULTI_CHAR('t_for2'));
    J2DTextBox* off = (J2DTextBox*)mSaveSel.Scr->search(jpn ? MULTI_CHAR('t_for2') : MULTI_CHAR('w_tabi_1'));
    if (off != NULL) {
        off->hide();
    }
    if (on != NULL) {
        // Wii U screen set: t_for2 uses param_1[6], the sub font (0x02addfbc).
        on->setFont(mSaveSel.font[1]);
        mSaveSel.mMsgString->getString(i_msg, on, NULL, mSaveSel.font[1], NULL, 0);
        on->show();
    }
}

// The title of the a_title box (t_for2, 25 x 25 in the blo) is grown by zelda_file_select2.bck to
// 1.25 and a_title is 'n_43' (squeezed back to 1:1 on the stretched screen), so it came out taller
// and narrower than the same text in the header. Its font size is set so that, once the bck ends,
// it is drawn exactly like the header text (same size and aspect, as in the Wii U captures).
void dMenu_save_c::tphdFitCaveTitle() {
    if (!mTphdTitleShown) {
        return;
    }
    J2DPane* aTitle = mSaveSel.Scr->search(MULTI_CHAR('a_title'));
    J2DTextBox* t = (J2DTextBox*)mSaveSel.Scr->search(
        dusk::version::isRegionJpn() ? MULTI_CHAR('w_tabi_1') : MULTI_CHAR('t_for2'));
    J2DTextBox* hdr = (J2DTextBox*)mpHeaderTxtPane[0]->getPanePtr();
    if (aTitle == NULL || t == NULL || hdr == NULL || aTitle->getScaleX() < 0.05f ||
        aTitle->getScaleY() < 0.05f) {
        return;
    }
    const f32 kFinal = 1.25f;  // a_title scale at frame 4010 of zelda_file_select2.bck
    const f32 tx = std::fabs(t->getGlbMtx()[0][0]) / aTitle->getScaleX();
    const f32 ty = std::fabs(t->getGlbMtx()[1][1]) / aTitle->getScaleY();
    const f32 rx = std::fabs(mSaveSel.Scr->getGlbMtx()[0][0]);
    const f32 ry = std::fabs(mSaveSel.Scr->getGlbMtx()[1][1]);
    if (tx < 0.001f || ty < 0.001f || rx < 0.001f || ry < 0.001f) {
        return;
    }
    J2DTextBox::TFontSize size;
    hdr->getFontSize(size);
    t->setFontSize(size.mSizeX * rx / (tx * kFinal), size.mSizeY * ry / (ty * kFinal));
    t->setCharSpace(hdr->getCharSpace() * rx / (tx * kFinal));
}

// TPHD 0x02a0c7d0 (state 0x3d): 50 frames (with hearts the header slides up during the last 20),
// then the A / B captions, the buttons (0x83d -> 0x847) and the hearts panel grow in; selection
// starts once everything is still.
void dMenu_save_c::tphdCaveOpen() {
    // 0x02a0c7d0 runs the header text fade (0x02a06378) and the amiibo_n / a_title bck
    // (0x02a07b50) every frame, also during the 50 frame wait.
    tphdFitCaveTitle();  // before the bck step: the matrices are those of the last drawn frame
    const bool headerTxtChanged = headerTxtChangeAnm();
    const bool amiAnm = tphdAmiAnmStep();
    if (mTphdOpenCnt != 0) {
        if (mTphdHasHearts) {
            if (J2DPane* mgN = mSaveSel.Scr->search(MULTI_CHAR('w_mg_n'))) {
                const int i = std::min(mTphdOpenCnt - 1, 20);
                mgN->translate(mgN->getTranslateX(), mTphdMgY + (f32)((i * 190) / 20));
            }
        }
        if (mTphdOpenCnt-- != 1) {
            return;
        }
        ketteiTxtDispAnmInit(1);
        modoruTxtDispAnmInit(1);
        s_tphdCapOverride = true;  // 0x02a056a0(1) / 0x02a05890(1): "Confirm" / "Back"
        s_tphdCapA = 0x40C;
        s_tphdCapB = 0x3F9;
        yesnoMenuMoveAnmInitSet(0x83D, 0x847, 1);
        J2DPane* amiiboN = mSaveSel.Scr->search(MULTI_CHAR('amiibo_n'));
        s_tphdHearts.create(mpArchive, amiiboN);
        if (s_tphdHearts.set(dusk::tphd::amiibo::app_area())) {
            tphdAmiAnmSet(4000, 4010);
            if (amiiboN != NULL) {
                amiiboN->show();
            }
            s_tphdHearts.visible = true;
        }
    }
    bool moveAnm = yesnoMenuMoveAnm();
    bool kettei = ketteiTxtDispAnm();
    bool modoru = modoruTxtDispAnm();
    if (moveAnm && headerTxtChanged && kettei && modoru && amiAnm) {
        yesnoCursorShow();
        mMenuProc = PROC_TPHD_CAVE_SELECT;
    }
}

// TPHD 0x02a0c9a0 (state 0x3e): A on "Save and begin" -> 0x3f (the normal save), "Cancel" or B
// -> 0x40 (close). Both close the buttons (0x833 -> 0x829) and shrink the title / hearts.
void dMenu_save_c::tphdCaveSelect() {
    tphdFitCaveTitle();  // the glyph scale of the last drawn frame, now with the bck at its end
    bool selected = false;
    if (mDoCPd_c::getTrigB(PAD_1)) {
        mDoAud_seStart(Z2SE_SY_CURSOR_CANCEL, NULL, 0, 0);
        mSelIcon->setAlphaRate(0.0f);
        mYesNoCursor = CURSOR_NO;
        selected = true;
    } else {
        selected = errYesNoSelect(0, 0);
    }
    if (!selected) {
        return;
    }
    mTphdCaveYes = mYesNoCursor == CURSOR_YES;
    yesnoMenuMoveAnmInitSet(0x833, 0x829, 1);
    tphdAmiAnmSet(4010, 4000);
    mMenuProc = PROC_TPHD_CAVE_CLOSE;
}

// TPHD 0x02a0cab4 (state 0x3f) / 0x02a0cb64 (state 0x40).
void dMenu_save_c::tphdCaveClose() {
    bool moveAnm = yesnoMenuMoveAnm();
    bool amiAnm = tphdAmiAnmStep();
    if (!moveAnm || !amiAnm) {
        return;
    }
    tphdCaveYesNoText(false);
    s_tphdCapOverride = false;
    s_tphdHearts.visible = false;
    if (J2DPane* p = mSaveSel.Scr->search(MULTI_CHAR('amiibo_n'))) {
        p->hide();
    }
    if (mTphdTitleShown) {
        if (J2DPane* p = mSaveSel.Scr->search(MULTI_CHAR('a_title'))) {
            p->hide();
        }
        mTphdTitleShown = false;
    }
    if (J2DPane* mgN = mSaveSel.Scr->search(MULTI_CHAR('w_mg_n'))) {
        mgN->translate(mgN->getTranslateX(), mTphdMgY);
        mgN->show();
    }
    if (mTphdCaveYes) {
        mMenuProc = PROC_MEMCARD_CHECK;
    } else {
        mEndStatus = 1;
        mSaveStatus = 3;
        mMenuProc = PROC_SAVE_WAIT;
    }
}

// ---- TPHD save mode 7: "Cave of Shadows Record" (opened by the section-end Midna warp) ----------

// _open mode 7 (0x02a05xxx) + record init 0x029a275c.
void dMenu_save_c::tphdRecordOpen() {
    headerTxtSet(0x4EA);  // "Cave of Shadows Record"
    s_tphdCapOverride = true;
    s_tphdCapA = 0x425;   // "Skip" while counting (0x02a0556c)
    s_tphdCapB = 0;
    J2DPane* amiiboN = mSaveSel.Scr->search(MULTI_CHAR('amiibo_n'));
    J2DPane* losrpt = mSaveSel.Scr->search(MULTI_CHAR('losrpt_n'));
    if (J2DPane* p = mSaveSel.Scr->search(MULTI_CHAR('a_title'))) {
        p->hide();
    }
    s_tphdHearts.create(mpArchive, amiiboN);
    s_tphdRecord.create(mpArchive, losrpt);
    TphdLosRecord& rec = s_tphdRecord;
    dusk::tphd::LosState* los = dusk::tphd::los_state();
    const dusk::tphd::LosEntryAmiibo& entry = dusk::tphd::los_entry_amiibo();
    const u8* r = dComIfGs_getSaveData()->getReserve().tphdLosRecord();
    if ((s8)r[7] < 1) {
        rec.prevTime = -1;
        rec.prevCombo = 0;
        rec.prevDamage = 0;
    } else {
        rec.setAmiibo(0, (s8)r[9]);
        rec.setAmiibo(1, (s8)r[10]);
        rec.setAmiibo(2, (s8)r[11]);
        rec.prevTime = (s32)((r[0] << 24) | (r[1] << 16) | (r[2] << 8) | r[3]);
        rec.prevDamage = (s16)((r[4] << 8) | r[5]);
        rec.prevCombo = (s8)r[8];
        rec.setTime((u32)rec.prevTime);
        rec.setCombo(rec.prevCombo);
        rec.setDamage(rec.prevDamage, false);
    }
    rec.entryHearts = entry.valid && (s8)entry.data[1] > 0 ? (s8)entry.data[1] : 0;
    rec.entryMax = entry.valid && (s8)entry.data[2] > 0 ? (s8)entry.data[2] : 0;
    s_tphdHearts.setLifeMax(rec.entryHearts, rec.entryMax);
    s_tphdHearts.setLevel(dusk::tphd::los_floor_index(dComIfGp_roomControl_getStayNo()));
    (void)los;
    rec.done = false;
    rec.step = 0;
    rec.wait = 0;
    if (amiiboN != NULL) {
        amiiboN->show();
    }
    if (losrpt != NULL) {
        losrpt->show();
    }
    s_tphdHearts.visible = true;
    rec.visible = true;
    tphdAmiAnmSet(4020, 4030);  // amiibo_n up + losrpt_n in (0x02a05d20 / 0x02a05dd4)
    mMenuProc = PROC_TPHD_REC_OPEN;
}

// 0x02a0cbcc (state 0x41)
void dMenu_save_c::tphdRecOpen() {
    bool header = headerTxtChangeAnm();
    bool anm = tphdAmiAnmStep();
    if (header && anm) {
        mMenuProc = PROC_TPHD_REC_COUNT;
    }
}

// 0x029a29d8: the count-up, A skips it (every step in the same frame).
void dMenu_save_c::tphdRecCountStep() {
    TphdLosRecord& rec = s_tphdRecord;
    dusk::tphd::LosState* los = dusk::tphd::los_state();
    const bool skip = mDoCPd_c::getTrigA(PAD_1);
    if (!skip && rec.wait != 0) {
        rec.wait--;
        return;
    }
    const bool hasPrev = rec.prevTime >= 0;
    const int life = dComIfGs_getLife();
    const int maxLife = dComIfGs_getMaxLife();
    const s8 wolf = los != NULL ? los->wolfLinkUsed : -1;
    const s8 ganon = los != NULL ? los->ganonUsed : -1;
    int zelda = 0;
    if (los != NULL) {
        while (zelda < 10 && los->zeldaUsed[zelda] >= 0) {
            zelda++;
        }
    }
    const int combo = los != NULL ? los->maxCombo : 0;
    const int damage = los != NULL ? los->damage : 0;
    const u32 timeMs = dusk::tphd::los_time_ms();
    auto playSe = [&](u32 id) {
        mDoAud_seStart(id, NULL, 0, 0);
    };
    do {
        switch (rec.step) {
        case 0:
            rec.step = 1;
            rec.wait = 10;
            break;
        case 1: {
            const bool done = s_tphdHearts.animTo(life, maxLife, skip);
            s_tphdHearts.setDiff(s_tphdHearts.life - rec.entryHearts);
            if (!done) {
                rec.wait = 3;
            } else {
                rec.sub = 0;
                rec.step = 2;
                rec.setAmiibo(0, 0);
                rec.setAmiibo(1, 0);
                rec.setAmiibo(2, 0);
                rec.wait = 10;
                s_tphdHearts.setNewRecord(rec.entryHearts < life);  // 0x029a202c
            }
            break;
        }
        case 2: {
            bool shown = false;
            while (rec.sub < 3 && !shown) {
                if (rec.sub == 0 && wolf > 0) {
                    rec.setAmiibo(0, wolf);
                    shown = true;
                } else if (rec.sub == 1 && ganon > 0) {
                    rec.setAmiibo(1, ganon);
                    shown = true;
                } else if (rec.sub == 2 && los != NULL && los->zeldaUsed[0] >= 0) {
                    rec.setAmiibo(2, zelda);
                    shown = true;
                }
                rec.sub++;
            }
            if (shown) {
                playSe(Z2SE_ITEM_RING_IN);
                if (rec.sub <= 2) {
                    rec.wait = 10;
                    break;
                }
            }
            rec.from = hasPrev ? rec.prevTime : 0;
            rec.to = (int)timeMs;
            rec.cur = 0;
            rec.total = 45;
            rec.step = 3;
            rec.wait = 10;
            break;
        }
        case 3: {
            int v;
            const bool done = rec.lerp(&v);
            rec.setTime((u32)v);
            if (!done) {
                if (rec.cur > 0 && (rec.cur & 1) == 0) {
                    playSe(Z2SE_CONSUM_INC_CNT_1);
                }
                break;
            }
            if (!hasPrev || (s32)timeMs < rec.prevTime) {
                rec.timeV->setWhite(kTphdRecColor);  // vt +0x14c
            }
            rec.from = rec.prevCombo;
            rec.to = combo;
            rec.cur = 0;
            rec.total = combo == rec.prevCombo ? 1 : 4 * std::abs(combo - rec.prevCombo);
            rec.step = 4;
            rec.wait = 10;
            playSe(Z2SE_CONSUM_INC_CNT_2);
            break;
        }
        case 4: {
            int v;
            const bool done = rec.lerp(&v);
            rec.setCombo(v);
            if (!done) {
                if (rec.cur > 0 && rec.cur % 4 == 0) {
                    playSe(Z2SE_SY_TALK_CURSOR);
                }
                break;
            }
            if (!hasPrev || rec.prevCombo < combo) {
                rec.comboV->setWhite(kTphdRecColor);  // vt +0x14c
            }
            rec.from = rec.prevDamage;
            rec.to = damage;
            rec.cur = 0;
            rec.dmgTick = 8;
            int n = damage == rec.prevDamage ? 1 : std::abs(damage - rec.prevDamage) * 2;
            if (n > 45) {
                rec.dmgTick = std::max(2, (45 << 3) / n);
                n = 45;
            }
            rec.total = n;
            rec.step = 5;
            rec.wait = 10;
            playSe(Z2SE_SY_TALK_CURSOR_OK);
            break;
        }
        case 5: {
            int v;
            const bool done = rec.lerp(&v);
            rec.setDamage(v, !done);
            if (!done) {
                if (rec.cur > 0 && rec.cur % rec.dmgTick == 0) {
                    playSe(Z2SE_LUPY_DEC_CNT_1);
                }
                break;
            }
            if (!hasPrev || damage < rec.prevDamage) {
                rec.dmgV->setWhite(kTphdRecColor);  // vt +0x14c
            }
            rec.step = 6;
            rec.wait = 10;
            playSe(Z2SE_LUPY_DEC_CNT_2);
            break;
        }
        case 6:
            // Hero Mode mark (0x0294b450) only without a previous record.
            rec.step = 7;
            break;
        default:
            rec.done = true;
            break;
        }
    } while (skip && !rec.done);
}

// 0x02a0cc40 (state 0x42): count; then store the run as the file's record and ask for the hearts.
void dMenu_save_c::tphdRecCount() {
    tphdRecCountStep();
    TphdLosRecord& rec = s_tphdRecord;
    if (!rec.done) {
        return;
    }
    s_tphdCapA = 0x40C;  // "Confirm"
    dusk::tphd::LosState* los = dusk::tphd::los_state();
    u8* r = dComIfGs_getSaveData()->getReserve().tphdLosRecord();
    const u32 t = dusk::tphd::los_time_ms();
    const s16 dmg = los != NULL ? los->damage : 0;
    r[0] = (u8)(t >> 24);
    r[1] = (u8)(t >> 16);
    r[2] = (u8)(t >> 8);
    r[3] = (u8)t;
    r[4] = (u8)(dmg >> 8);
    r[5] = (u8)dmg;
    r[6] = (u8)dusk::tphd::los_floor_index(dComIfGp_roomControl_getStayNo());
    r[7] = (u8)dComIfGs_getLife();
    r[12] = (u8)dComIfGs_getMaxLife();
    r[8] = (u8)(los != NULL ? los->maxCombo : 0);
    r[9] = (u8)(los != NULL ? los->wolfLinkUsed : -1);
    r[10] = (u8)(los != NULL ? los->ganonUsed : -1);
    u8 n = 0;
    while (los != NULL && n < 10 && los->zeldaUsed[n] >= 0) {
        n++;
    }
    r[11] = n;
    if (rec.entryHearts < dComIfGs_getLife() && dusk::tphd::los_entry_amiibo().valid) {
        // 0x4ed "Save the new number of hearts to your Wolf Link amiibo?", the cursor on No.
        rec.showPrompt(0x4ED);
        mYesNoCursor = CURSOR_NO;
        mYesNoPrevCursor = CURSOR_YES;
        yesnoMenuMoveAnmInitSet(0x829, 0x833, 1);
        mMenuProc = PROC_TPHD_REC_YN_OPEN;
    } else {
        rec.showClose();
        mMenuProc = PROC_TPHD_REC_CLOSE_WAIT;
    }
}

// 0x02a0cdf4 (state 0x43): "Close", A or B -> write the file and warp to its return place.
void dMenu_save_c::tphdRecCloseWait() {
    // 0x02a0cdf4 puts the select cursor on cl_bt_im every frame (offset -1.5, scale 1.0, params
    // 0.82 / 0.7 / 0.03 / 0.7 / 0.7).
    if (s_tphdRecord.scr != NULL) {
        if (J2DPane* p = s_tphdRecord.scr->search(MULTI_CHAR('cl_bt_im'))) {
            const Vec v0 = p->getGlbVtx(0);
            const Vec v3 = p->getGlbVtx(3);
            mSelIcon->setPos((v0.x + v3.x) * 0.5f, (v0.y + v3.y) * 0.5f, p, true);
            mSelIcon->setTrackOffset(-1.5f, -1.5f);
            mSelIcon->setScale(1.0f);
            mSelIcon->setParam(0.82f, 0.7f, 0.03f, 0.7f, 0.7f);
            mSelIcon->setAlphaRate(1.0f);
        }
    }
    if (mDoCPd_c::getTrigA(PAD_1) || mDoCPd_c::getTrigB(PAD_1)) {
        mDoAud_seStart(Z2SE_SY_CONTINUE_OK, NULL, 0, 0);
        tphdRecSaveStart();
    }
}

// 0x02a0cf80 / 0x02a0d61c (states 0x44 / 0x49): wait for the buttons.
void dMenu_save_c::tphdRecYnOpen() {
    if (yesnoMenuMoveAnm()) {
        yesnoCursorShow();
        mMenuProc = mTphdRecQuit ? PROC_TPHD_REC_QUIT_SEL : PROC_TPHD_REC_YN_SEL;
    }
}

// 0x02a0cfc4 (state 0x45): Yes -> 0x47 amiibo write, No -> 0x46 "Leave without saving hearts?".
void dMenu_save_c::tphdRecYnSel() {
    if (!errYesNoSelect(0, 1)) {
        return;
    }
    const bool yes = mYesNoCursor == CURSOR_YES;
    mDoAud_seStart(yes ? Z2SE_SY_CURSOR_OK : Z2SE_SY_CURSOR_CANCEL, NULL, 0, 0);
    yesnoMenuMoveAnmInitSet(0x833, 0x829, 1);
    s_tphdRecord.hidePrompt();
    mTphdRecYes = yes;
    mMenuProc = PROC_TPHD_REC_YN_CLOSE;
}

// 0x02a0d0dc (0x46) / 0x02a0d53c (0x47) / 0x02a0d794 (0x4b): after the buttons closed.
void dMenu_save_c::tphdRecYnClose() {
    if (!yesnoMenuMoveAnm()) {
        return;
    }
    if (mTphdRecQuit) {
        // 0x4b: back to the hearts question.
        mTphdRecQuit = false;
        s_tphdCapB = 0;
        s_tphdRecord.showPrompt(0x4ED);
        mYesNoCursor = CURSOR_NO;
        mYesNoPrevCursor = CURSOR_YES;
        yesnoMenuMoveAnmInitSet(0x829, 0x833, 1);
        mMenuProc = PROC_TPHD_REC_YN_OPEN;
        return;
    }
    if (!mTphdRecYes) {
        // 0x46: "Leave the cave without saving the hearts to the amiibo?" (B caption "Back").
        tphdRecQuitAsk();
        return;
    }
    // 0x47: write +0x11 floor, +0x12 life, +0x13 max life to the amiibo of the run.
    const dusk::tphd::LosEntryAmiibo& entry = dusk::tphd::los_entry_amiibo();
    const u8* r = dComIfGs_getSaveData()->getReserve().tphdLosRecord();
    u8* area = dusk::tphd::amiibo::app_area();
    std::memcpy(area, entry.area, 0x34);
    area[0x11] = r[6];
    area[0x12] = r[7];
    area[0x13] = r[12];
    if (s_tphdRecSession == NULL) {
        s_tphdRecSession = JKR_NEW dAmiiboSession_c(0);
    }
    s_tphdRecSession->setHandler(&dMenu_save_c::tphdRecAmiiboHandler, this);
    s_tphdRecSession->setMode(dusk::tphd::amiibo::MODE_WRITE);
    s_tphdRecSession->setWrite(2, entry.tag);
    dAmiiboSession_c::sound(5);
    s_tphdRecSession->setMessage(0x61F);  // hold the Wolf Link amiibo
    s_tphdRecSession->setButtons(0x5f3, 0x5f3, 0x5f3, -1);
    s_tphdRecSession->setShowWindow(true);
    mMenuProc = PROC_TPHD_REC_WRITE;
}

void dMenu_save_c::tphdRecQuitAsk() {
    mTphdRecQuit = true;
    s_tphdRecord.showPrompt(0x4EE);
    s_tphdCapB = 0x3F9;
    mYesNoCursor = CURSOR_NO;
    mYesNoPrevCursor = CURSOR_YES;
    yesnoMenuMoveAnmInitSet(0x829, 0x833, 1);
    mMenuProc = PROC_TPHD_REC_YN_OPEN;
}

// 0x02a0d660 (state 0x4a): Yes -> write the file and warp; No or B -> 0x4b.
void dMenu_save_c::tphdRecQuitSel() {
    bool sel = false;
    if (mDoCPd_c::getTrigB(PAD_1)) {
        mYesNoCursor = CURSOR_NO;
        mSelIcon->setAlphaRate(0.0f);
        sel = true;
    } else {
        sel = errYesNoSelect(0, 1);
    }
    if (!sel) {
        return;
    }
    if (mYesNoCursor == CURSOR_YES) {
        mDoAud_seStart(Z2SE_SY_CURSOR_OK, NULL, 0, 0);
        tphdRecSaveStart();
        return;
    }
    mDoAud_seStart(Z2SE_SY_CURSOR_CANCEL, NULL, 0, 0);
    yesnoMenuMoveAnmInitSet(0x833, 0x829, 1);
    s_tphdRecord.hidePrompt();
    mMenuProc = PROC_TPHD_REC_YN_CLOSE;
}

// 0x02a0d144: the amiibo window handler of the hearts write.
int dMenu_save_c::tphdRecAmiiboHandler(dAmiiboSession_c* s, void* user) {
    dMenu_save_c* self = static_cast<dMenu_save_c*>(user);
    const u32 msg = s->getMessage();
    const u32 result = s->getResult();
    if ((result & 0x80000000) == 0) {
        if (msg == 0x620 || msg == 0x621) {
            self->tphdRecSaveStart();
            return 0;
        }
        dAmiiboSession_c::sound(9);
        u8& shown = dComIfGs_getSaveData()->getReserve().tphdAmiiboFlag(3);  // DAT_10145e03
        s->setMessage(shown == 0 ? 0x620 : 0x621);
        shown = 1;
        s->setButtons(0x5f3, 0x5f3, 0x5f3, -1);
        return 1;
    }
    if (result == dusk::tphd::amiibo::kResultWrongTag) {
        if (msg == 0x622) {
            s->setMessage(0x61F);
            s->setButtons(0x5f3, 0x5f3, 0x5f3, -1);
            s->restart();
            return 1;
        }
        dAmiiboSession_c::sound(1);
        s->setMessage(0x622);
        s->setButtons(0x5f3, 0x5f3, 0x5f3, -1);
        return 1;
    }
    if (result != 0xa7e00003 && dAmiiboSession_c::defaultHandler(s, user) != 0) {
        return 1;
    }
    // Cancelled: 0x4ee with the buttons (state 0x49).
    dAmiiboSession_c::sound(7);
    s->setMode(0);
    self->tphdRecQuitAsk();
    return 0;
}

void dMenu_save_c::tphdRecWrite() {
    // State 0x48: the amiibo window works (updated in _move).
}

// 0x02a08494 (write the current file) + 0x029076e4 (warp to its return place). The menu stays
// on screen until the scene changes.
void dMenu_save_c::tphdRecSaveStart() {
    s_tphdCapA = 0;
    s_tphdCapB = 0;
    dusk::tphd::los_section_save_reset();
    mMenuProc = PROC_TPHD_REC_SAVE;
}

void dMenu_save_c::tphdRecSave() {
    if (dusk::tphd::los_section_save_tick()) {
        dusk::tphd::los_return_to_save_place();
        mEndStatus = 2;
        mMenuProc = PROC_SAVE_WAIT;
    }
}
#endif

int dMenu_save_c::_close() {
    mMenuProc = PROC_SAVE_WAIT;
    mSaveStatus = 0;
    return 1;
}

void dMenu_save_c::_delete() {
    JKR_DELETE(stick);
#if TARGET_PC
    s_tphdRecord.destroy();
    if (s_tphdRecSession != NULL) {
        JKR_DELETE(s_tphdRecSession);
        s_tphdRecSession = NULL;
    }
    s_tphdCapOverride = false;
    s_tphdHearts.destroy();
    if (mTphdAmiAnm != NULL) {
        JKR_DELETE(mTphdAmiAnm);
        mTphdAmiAnm = NULL;
    }
#endif

    if (mpScrnExplain != NULL) {
        JKR_DELETE(mpScrnExplain);
        mpScrnExplain = NULL;
    }

    if (mSaveSel.mMsgString != NULL) {
        JKR_DELETE(mSaveSel.mMsgString);
    }

    if (mSaveSel.Scr != NULL) {
        JKR_DELETE(mSaveSel.Scr);
    }

    for (int i = 0; i < 3; i++) {
        if (mpSelWakuMoyo[i] != NULL) {
            JKR_DELETE(mpSelWakuMoyo[i]);
        }

        if (mpSelWakuGold[i] != NULL) {
            JKR_DELETE(mpSelWakuGold[i]);
        }

        if (mpSelWakuGold2[i] != NULL) {
            JKR_DELETE(mpSelWakuGold2[i]);
        }

        if (mpBookWaku[i] != NULL) {
            JKR_DELETE(mpBookWaku[i]);
        }

        if (mpSelData[i] != NULL) {
            JKR_DELETE(mpSelData[i]);
        }

        if (mFileInfo[i] != NULL) {
            JKR_DELETE(mFileInfo[i]);
        }
    }

    if (mpSelectMoveBase != NULL) {
        JKR_DELETE(mpSelectMoveBase);
    }

    for (int i = 0; i < 2; i++) {
        if (mpNoYes[i] != NULL) {
            JKR_DELETE(mpNoYes[i]);
        }

        if (mNoYesBase[i] != NULL) {
            JKR_DELETE(mNoYesBase[i]);
        }

        if (mNoYesGold[i] != NULL) {
            JKR_DELETE(mNoYesGold[i]);
        }

        if (mNoYesGold2[i] != NULL) {
            JKR_DELETE(mNoYesGold2[i]);
        }

        if (mpHeaderTxtPane[i] != NULL) {
            JKR_DELETE(mpHeaderTxtPane[i]);
        }

        if (mpErrTxtPane[i] != NULL) {
            JKR_DELETE(mpErrTxtPane[i]);
        }

        if (mpNoYesTxt[i] != NULL) {
            JKR_DELETE(mpNoYesTxt[i]);
        }
    }

    if (field_0x40 != NULL) {
        JKR_DELETE(field_0x40);
    }

    if (field_0x44 != NULL) {
        JKR_DELETE(field_0x44);
    }

    if (field_0x48 != NULL) {
        JKR_DELETE(field_0x48);
    }

    if (mpFileWakuAnm != NULL) {
        JKR_DELETE(mpFileWakuAnm);
    }

    if (mpFileWakuRotAnm != NULL) {
        JKR_DELETE(mpFileWakuRotAnm);
    }

    if (field_0x150 != NULL) {
        JKR_DELETE(field_0x150);
    }

    if (field_0x158 != NULL) {
        JKR_DELETE(field_0x158);
    }

    if (field_0x160 != NULL) {
        JKR_DELETE(field_0x160);
    }

    if (field_0x4c != NULL) {
        JKR_DELETE(field_0x4c);
    }

    if (mpBBtnIcon != NULL) {
        JKR_DELETE(mpBBtnIcon);
    }

    if (mpABtnIcon != NULL) {
        JKR_DELETE(mpABtnIcon);
    }

    if (mpBackTxt != NULL) {
        JKR_DELETE(mpBackTxt);
    }

    if (mpConfirmTxt != NULL) {
        JKR_DELETE(mpConfirmTxt);
    }

    if (mSelIcon != NULL) {
        JKR_DELETE(mSelIcon);
    }
#if TARGET_PC
    if (s_tphdSaveIcon.mpScr != NULL) {
        JKR_DELETE(s_tphdSaveIcon.mpScr);
        s_tphdSaveIcon.mpScr = NULL;
    }
    tphdSaveRelease();
#endif

    if (mWarning != NULL) {
        JKR_DELETE(mWarning);
    }

    mDoExt_removeMesgFont();
    mDoExt_removeSubFont();

    if (mpArchive != NULL) {
        mpArchive->removeResourceAll();
        mpArchive->unmount();
    }
}

typedef void (dMenu_save_c::*menuProcFunc)();
DUSK_GAME_DATA menuProcFunc MenuSaveProc[DUSK_IF_ELSE(74, 62)] = {
    &dMenu_save_c::saveQuestion,
    &dMenu_save_c::saveQuestion2,
    &dMenu_save_c::saveQuestion21,
    &dMenu_save_c::saveQuestion3,
    &dMenu_save_c::saveQuestion4,
    &dMenu_save_c::saveGuide,
    &dMenu_save_c::memCardCheck,
    &dMenu_save_c::backSaveQuestion,
    &dMenu_save_c::backSaveQuestion2,
    &dMenu_save_c::memCardErrMsgWaitKey,
    &dMenu_save_c::IPLSelectDisp1,
    &dMenu_save_c::IPLSelectDisp2,
    &dMenu_save_c::memCardErrGoIPLSel,
    &dMenu_save_c::IPLSelect2Disp,
    &dMenu_save_c::memCardErrGoIPLSel2,
    &dMenu_save_c::memCardErrGotoIPL,
    &dMenu_save_c::memCardErrMsgWaitFormatSel,
    &dMenu_save_c::cardFormatYesSelDisp,
    &dMenu_save_c::cardFormatNoSelDisp,
    &dMenu_save_c::memCardErrMsgWaitFormatSel2,
    &dMenu_save_c::cardFormatYesSel2Disp,
    &dMenu_save_c::memCardFormat,
    &dMenu_save_c::memCardFormatWait,
    &dMenu_save_c::makeGameFileSelDisp,
    &dMenu_save_c::memCardMakeGameFileSel,
    &dMenu_save_c::makeGameFileDisp,
    &dMenu_save_c::memCardMakeGameFile,
    &dMenu_save_c::memCardMakeGameFileWait,
    &dMenu_save_c::memCardCommandEnd,
    &dMenu_save_c::memCardCommandEnd2,
    &dMenu_save_c::memCardDataLoadWait,
    &dMenu_save_c::memCardDataSaveWait,
    &dMenu_save_c::memCardDataSaveWait2,
    &dMenu_save_c::gameContinueDisp,
    &dMenu_save_c::gameContinue,
    &dMenu_save_c::gameContinue2,
    &dMenu_save_c::gameContinue3,
    &dMenu_save_c::saveEnd,
    &dMenu_save_c::endingNoSave,
    &dMenu_save_c::endingNoSave2,
    &dMenu_save_c::endingDataCheck,
    &dMenu_save_c::saveWait,
    &dMenu_save_c::messageChange,
    &dMenu_save_c::retryQuestion0,
    &dMenu_save_c::retryQuestion1,
    &dMenu_save_c::retryQuestion2,
    &dMenu_save_c::openSaveSelect,
    &dMenu_save_c::openSaveSelect2,
    &dMenu_save_c::openSaveSelect3,
    &dMenu_save_c::saveSelect,
    &dMenu_save_c::saveSelectMoveAnime,
    &dMenu_save_c::selectDataOpenMove,
    &dMenu_save_c::saveYesNoSelect,
    &dMenu_save_c::yesNoCursorMoveAnm,
    &dMenu_save_c::saveYesNoCancelMove,
    &dMenu_save_c::saveMoveDisp,
    &dMenu_save_c::saveMoveDisp2,
    &dMenu_save_c::msgWindowInitOpen,
    &dMenu_save_c::msgWindowOpen,
    &dMenu_save_c::msgWindowClose,
    &dMenu_save_c::errYesNoCursorMoveAnm,
#if TARGET_PC
    &dMenu_save_c::tphdCaveOpen,
    &dMenu_save_c::tphdCaveSelect,
    &dMenu_save_c::tphdCaveClose,
    &dMenu_save_c::tphdRecOpen,
    &dMenu_save_c::tphdRecCount,
    &dMenu_save_c::tphdRecCloseWait,
    &dMenu_save_c::tphdRecYnOpen,
    &dMenu_save_c::tphdRecYnSel,
    &dMenu_save_c::tphdRecYnClose,
    &dMenu_save_c::tphdRecQuitSel,
    &dMenu_save_c::tphdRecWrite,
    &dMenu_save_c::tphdRecSave,
#endif
};

void dMenu_save_c::_move() {
    if (!mDoRst::isReset() || field_0x21a0 != 0) {
        memCardWatch();
        if (mMenuProc != PROC_MESSAGE_CHANGE && mpScrnExplain != NULL) {
            field_0x219d = mpScrnExplain->getStatus();
            if (mpScrnExplain->getStatus() != 0) {
                mpScrnExplain->move();
            }
        }

        (this->*MenuSaveProc[mMenuProc])();
#if TARGET_PC
        if (s_tphdRecSession != NULL) {
            s_tphdRecSession->update(mMenuProc == PROC_TPHD_REC_WRITE);
        }
#endif
        IF_NOT_DUSK(saveSelAnm());

        if (mWarning != NULL) {
            mWarning->_move();
        }
    }
}

void dMenu_save_c::saveSelAnm() {
    if (mDisplayMenu) {
        selFileWakuAnm();
        bookIconAnm();
        mSaveSel.Scr->animation();
    }
}

void dMenu_save_c::selFileWakuAnm() {
#if TARGET_PC
    dusk::vdt::present_looping(mFileWakuAnmFrame, mpFileWakuAnm, 2.0f);
    dusk::vdt::present_looping(mFileWakuRotAnmFrame, mpFileWakuRotAnm, 2.0f);
#else
    mFileWakuAnmFrame += 2;
    if (mFileWakuAnmFrame >= mpFileWakuAnm->getFrameMax()) {
        mFileWakuAnmFrame -= mpFileWakuAnm->getFrameMax();
    }

    mFileWakuRotAnmFrame += 2;
    if (mFileWakuRotAnmFrame >= mpFileWakuRotAnm->getFrameMax()) {
        mFileWakuRotAnmFrame -= mpFileWakuRotAnm->getFrameMax();
    }
    mpFileWakuAnm->setFrame(mFileWakuAnmFrame);
    mpFileWakuRotAnm->setFrame(mFileWakuRotAnmFrame);
#endif
}

void dMenu_save_c::bookIconAnm() {
#if TARGET_PC
    dusk::vdt::present_looping(field_0x154, field_0x150, 2.0f);
    dusk::vdt::present_looping(field_0x15c, field_0x158, 2.0f);
    dusk::vdt::present_looping(field_0x164, field_0x160, 2.0f);
#else
    field_0x154 += 2;
    if (field_0x154 >= field_0x150->getFrameMax()) {
        field_0x154 -= field_0x150->getFrameMax();
    }

    field_0x15c += 2;
    if (field_0x15c >= field_0x158->getFrameMax()) {
        field_0x15c -= field_0x158->getFrameMax();
    }

    field_0x164 += 2;
    if (field_0x164 >= field_0x160->getFrameMax()) {
        field_0x164 -= field_0x160->getFrameMax();
    }
    field_0x150->setFrame(field_0x154);
    field_0x158->setFrame(field_0x15c);
    field_0x160->setFrame(field_0x164);
#endif
}

void dMenu_save_c::memCardWatch() {
    if (mUseType == 2) {
        return;
    }

    if (g_mDoMemCd_control.mProbeStat != 0 && g_mDoMemCd_control.mProbeStat != 1) {
        return;
    }

    if (mDoRst::isReset()) {
        return;
    }

    if (field_0x1bf == 0) {
        if (mpScrnExplain != NULL) {
            u8 status = mpScrnExplain->getStatus();
            if (status != 0 && (status == 3 || status == 4)) {
                mpScrnExplain->onForceSelect();
            }
        }
        mMenuProc = PROC_MEMCARD_CHECK;
    }

    g_mDoMemCd_control.mProbeStat = 2;
}

void dMenu_save_c::saveQuestion() {
    if (YesNoSelect()) {

        if (mYesNoCursor == CURSOR_YES) {
            field_0x1c0 = 1;

            J2DPane* pane = mSaveSel.Scr->search(MULTI_CHAR('Nm_02'));
            pane->setAnimation(field_0x40);

            field_0xd2 = 0;
            field_0x9c = 0;
            field_0x17a = 0;

            SAFE_STRCPY(mpHeaderTxt[mHeaderTxtType], "");
            SAFE_STRCPY(mpHeaderTxt[mHeaderTxtType ^ 1], "");
            field_0x64 = 0;
            field_0x50 = 1;
            field_0x40->setFrame(field_0x50);
            pane->animationTransform();
            pane->setAnimation((J2DAnmTransformKey*)NULL);
            mpHeaderTxtPane[0]->getPanePtr()->scale(1.0f, 1.0f);
            mpHeaderTxtPane[1]->getPanePtr()->scale(1.0f, 1.0f);
            mMenuProc = PROC_SAVE_QUESTION2;
        } else {
            switch (mUseType) {
            case TYPE_WHITE_EVENT:
                mEndStatus = 1;
                mSaveStatus = 3;
                mMenuProc = PROC_SAVE_WAIT;
                break;
            case TYPE_BLACK_EVENT:
                field_0x2190 = 0;
                msgTxtSet(0x4E4, true);  // To save your progress, press START then choose Save
                mMenuProc = PROC_SAVE_GUIDE;
                break;
            }
        }
    }
}

void dMenu_save_c::saveQuestion2() {
    if (mpScrnExplain != NULL && mpScrnExplain->getStatus() == 0) {
        if (mUseType == TYPE_BLACK_EVENT) {
            mWaitTimer = g_msHIO.mFadeOutTimer;
            mDoGph_gInf_c::startFadeOut(mWaitTimer);
            field_0x21a0 = 1;
            mMenuProc = PROC_SAVE_QUESTION21;
        } else {
            mDoGph_gInf_c::startFadeOut(1);
            field_0x21a0 = 1;
            mMenuProc = PROC_SAVE_QUESTION3;
        }
    }
}

void dMenu_save_c::saveQuestion21() {
    if (mWaitTimer != 0) {
        mWaitTimer--;
        return;
    }

    mMenuProc = PROC_SAVE_QUESTION3;
}

void dMenu_save_c::saveQuestion3() {
    mDisplayMenu = true;
    mWaitTimer = g_msHIO.mFadeOutTimer;
    mDoGph_gInf_c::startFadeIn(mWaitTimer);
    field_0x21a0 = 0;
    mMenuProc = PROC_SAVE_QUESTION4;
}

void dMenu_save_c::saveQuestion4() {
    if (mDoRst::isReset()) {
        return;
    }

    if (mWaitTimer != 0) {
        mWaitTimer--;
        return;
    }

    field_0x1bf = 0;
    mMenuProc = PROC_MEMCARD_CHECK;
}

void dMenu_save_c::saveGuide() {
    if (mpScrnExplain->getStatus() == 0) {
        mEndStatus = 1;
        mSaveStatus = 3;
        mMenuProc = PROC_SAVE_WAIT;
    }
}

void dMenu_save_c::memCardCheck() {
    u32 cardStatus = g_mDoMemCd_control.getStatus(0);

    if (cardStatus != 14) {
        switch (cardStatus) {
        case 0:
            field_0x1c0 = 0;
            errDispInitSet(0x3AB);  // There is no Memory Card in Slot A.
            field_0x9e = 0;
            field_0x1b4 = 9;
            mErrProc = 0x3D;
            break;
        case 8:
            field_0x1c0 = 0;
            errDispInitSet(0x3AC);  // The Memory Card in Slot A is damaged
            field_0x9e = 0;
            field_0x1b4 = 9;
            mErrProc = 0x3D;
            break;
        case 9:
            field_0x1c0 = 0;
            errDispInitSet(0x3AD);  // Wrong Device in Slot A.
            field_0x9e = 0;
            field_0x1b4 = 9;
            mErrProc = 0x3D;
            break;
        case 10:
            field_0x1c0 = 0;
            errDispInitSet(0x3AE);  // The Memory Card in Slot A is not compatible.
            field_0x9e = 0;
            field_0x1b4 = 9;
            mErrProc = 0x3D;
            break;
        case 6:
        case 7:
            field_0x1c0 = 0;
            errDispInitSet(0x3B0);  // The Memory Card in Slot A is corrupted
            field_0x9e = 1;
            field_0x1b4 = 0x10;
            break;
        case 11:
        case 12:
            field_0x1c0 = 0;
            errDispInitSet(0x3B4);  // There is Insufficient space on the Memory Card in Slot A.
            field_0x9e = 0;
            mpErrFunc = &dMenu_save_c::iplSelMsgInitSet;
            mErrProc = PROC_IPL_SELECT_DISP1;
            field_0x1b4 = 9;
            break;
        case 2:
            g_mDoMemCd_control.load();
            mMenuProc = PROC_MEMCARD_DATA_LOAD_WAIT;
            break;
        case 1:
            field_0x1c0 = 0;
            errDispInitSet(0x3C4);  // There is no save for this game on the Memory Card in Slot A.
            field_0x9e = 0;
            mpErrFunc = &dMenu_save_c::gameFileMakeSelInitSet;
            mErrProc = PROC_MAKE_GAME_FILE_SEL_DISP;
            field_0x1b4 = 9;
            break;
        case 3:
        case 4:
        case 5:
            break;
        }
    }
}

void dMenu_save_c::memCardErrMsgWaitKey() {
    if (cAPICPad_ANY_BUTTON(PAD_1) && dMeter2Info_getMsgKeyWaitTimer() == 0) {
        if (mErrProc == 0x3D) {
            closeSelect();
        } else {
            if (mpErrFunc != NULL) {
                (this->*mpErrFunc)();
            }
            mMenuProc = mErrProc;
        }
    }
}

void dMenu_save_c::backSaveQuestionInitSet() {
    field_0x2190 = 1;
    mYesNoCursor = CURSOR_YES;
    msgTxtSet(0x3CE, true);  // Do you want to save?
}

void dMenu_save_c::backSaveQuestion() {
    mWaitTimer = g_msHIO.mFadeOutTimer;
    mDoGph_gInf_c::startFadeOut(mWaitTimer);
    field_0x21a0 = 1;
    mMenuProc = PROC_BACK_SAVE_QUESTION2;
}

void dMenu_save_c::backSaveQuestion2() {
    if (mWaitTimer != 0) {
        mWaitTimer--;
        return;
    }

    if (mUseType == TYPE_BLACK_EVENT) {
        if (field_0x21a2 == 1) {
            field_0x2190 = 0;
            mYesNoCursor = CURSOR_YES;
            msgTxtSet(0x4E4, true);  // To save your progress, press START then choose Save
        } else {
            backSaveQuestionInitSet();
        }
    } else {
        backSaveQuestionInitSet();
    }

    mDoGph_gInf_c::startFadeIn(1);
    field_0x21a0 = 0;
    field_0x1c0 = 0;
    field_0x1bf = 1;
    mDisplayMenu = false;

    if (mUseType == TYPE_BLACK_EVENT) {
        if (field_0x21a2 == 1) {
            mMenuProc = PROC_SAVE_GUIDE;
        } else {
            mMenuProc = PROC_SAVE_QUESTION;
        }
    } else {
        mMenuProc = PROC_SAVE_QUESTION;
    }
}

void dMenu_save_c::closeSelect() {
    mDoAud_seStart(Z2SE_SY_MENU_BACK, NULL, 0, 0);
    mSelIcon->setAlphaRate(0.0f);

    if (mUseType != TYPE_WHITE_EVENT && mUseType != TYPE_BLACK_EVENT) {
        mSaveStatus = 3;
        if (dMeter2Info_getMiniGameItemSetFlag() != 0) {
            dMeter2Info_setMiniGameItem(dMeter2Info_getMiniGameItemSetFlag());
        }
        mMenuProc = PROC_SAVE_WAIT;
    } else {
        field_0x1bf = 1;
        field_0x21a2 = 0;
        mMenuProc = PROC_BACK_SAVE_QUESTION;
    }
}

void dMenu_save_c::closeSelect2() {
    mDoAud_seStart(Z2SE_SY_CURSOR_OK, NULL, 0, 0);
    mSelIcon->setAlphaRate(0.0f);
    field_0x21a2 = 1;
    mMenuProc = PROC_BACK_SAVE_QUESTION;
}

void dMenu_save_c::iplSelMsgInitSet() {
    errorTxtSet(0x3B5);  // Either insert a MemCard with free space or manage card contents
}

void dMenu_save_c::iplSelInitSet() {
    errorTxtSet(0x3C0);  // Would you like to manage the contents of your Memory Card?
    mYesNoCursor = CURSOR_NO;
    ketteiTxtDispAnmInit(1);
    yesnoMenuMoveAnmInitSet(2999, 3009, 0);
}

void dMenu_save_c::IPLSelectDisp1() {
    if (errorTxtChangeAnm() == true) {
        mpErrFunc = &dMenu_save_c::iplSelInitSet;
        mErrProc = PROC_IPL_SELECT_DISP2;
        mMenuProc = PROC_MEMCARD_ERRMSG_WAIT_KEY;
    }
}

void dMenu_save_c::IPLSelectDisp2() {
    bool txtAnmComplete = errorTxtChangeAnm();
    bool moveAnmComplete = yesnoMenuMoveAnm();
    bool ketteiAnmComplete = ketteiTxtDispAnm();

    if (txtAnmComplete == true && moveAnmComplete == true && ketteiAnmComplete == true) {
        yesnoCursorShow();
        mMenuProc = PROC_MEMCARD_ERR_GO_IPL_SEL;
    }
}

void dMenu_save_c::memCardErrGoIPLSel() {
    if (errYesNoSelect(1, 0)) {
        if (mYesNoCursor != CURSOR_NO) {
            errorTxtSet(0x3BD);  // The current game data will not be saved
            mYesNoPrevCursor = mYesNoCursor;
            mYesNoCursor = CURSOR_NO;
            yesnoSelectAnmSet(1);
            mMenuProc = PROC_IPL_SELECT2_DISP;
        } else {
            closeSelect();
        }
    }
}

void dMenu_save_c::IPLSelect2Disp() {
    bool txtAnmComplete = errorTxtChangeAnm();
    bool moveAnmComplete = yesnoSelectMoveAnm(1);
    bool wakuAnmComplete = yesnoWakuAlpahAnm(mYesNoPrevCursor);

    if (txtAnmComplete == true && moveAnmComplete == true && wakuAnmComplete == true) {
        yesnoCursorShow();
        mMenuProc = PROC_MEMCARD_ERR_GO_IPL_SEL2;
    }
}

void dMenu_save_c::memCardErrGoIPLSel2() {
    if (errYesNoSelect(1, 0)) {
        if (mYesNoCursor != CURSOR_NO) {
            field_0x1bf = 1;
            mWaitTimer = g_msHIO.mFadeOutTimer;
            mDoGph_gInf_c::startFadeOut(mWaitTimer);
            field_0x21a0 = 1;
            mMenuProc = PROC_MEMCARD_ERR_GOTO_IPL;
        } else {
            closeSelect();
        }
    }
}

void dMenu_save_c::memCardErrGotoIPL() {
    if (mWaitTimer != 0) {
        mWaitTimer--;
        return;
    }

    field_0x21a1 = 1;
    mDoGph_gInf_c::startFadeIn(0);
    field_0x21a0 = 0;
    mDoRst::onShutdown();
}

void dMenu_save_c::memCardErrMsgWaitFormatSel() {
    if (errYesNoSelect(1, 0)) {
        if (mYesNoCursor != CURSOR_NO) {
            errorTxtSet(0x3B9);  // Formatting the Card in Slot A will erase all save data
            mYesNoPrevCursor = mYesNoCursor;
            mYesNoCursor = CURSOR_NO;
            yesnoSelectAnmSet(1);
            mMenuProc = PROC_CARD_FORMAT_YES_SEL_DISP;
        } else {
            errorTxtSet(0x3BC);  // Unable to save. The Card in Slot A cannot be used
            field_0x9e = 0;
            yesnoMenuMoveAnmInitSet(3009, 2999, 0);
            mMenuProc = PROC_CARD_FORMAT_NO_SEL_DISP;
        }
    }
}

void dMenu_save_c::cardFormatYesSelDisp() {
    bool txtChangeAnm = errorTxtChangeAnm();
    bool moveAnm = yesnoSelectMoveAnm(1);
    bool wakuAlphaAnm = yesnoWakuAlpahAnm(mYesNoPrevCursor);

    if (txtChangeAnm == true && moveAnm == true && wakuAlphaAnm == true) {
        yesnoCursorShow();
        mMenuProc = PROC_MEMCARD_ERRMSG_WAIT_FORMAT_SEL2;
    }
}

void dMenu_save_c::cardFormatNoSelDisp() {
    bool txtChangeAnm = errorTxtChangeAnm();
    bool moveAnm = yesnoMenuMoveAnm();

    if (txtChangeAnm == true && moveAnm == true) {
        mMenuProc = PROC_MEMCARD_ERRMSG_WAIT_KEY;
        mErrProc = 0x3D;
    }
}

void dMenu_save_c::memCardErrMsgWaitFormatSel2() {
    if (errYesNoSelect(1, 0)) {
        if (mYesNoCursor != CURSOR_NO) {
            field_0x1bf = 1;
            errorTxtSet(0x3B8);  // Formatting...
            field_0x9e = 0;
            yesnoMenuMoveAnmInitSet(3009, 2999, 0);
            mMenuProc = PROC_CARD_FORMAT_YES_SEL2_DISP;
        } else {
            errorTxtSet(0x3BC);  // Unable to save. The Card in Slot A cannot be used
            field_0x9e = 0;
            yesnoMenuMoveAnmInitSet(3009, 2999, 0);
            mMenuProc = PROC_CARD_FORMAT_NO_SEL_DISP;
        }
    }
}

void dMenu_save_c::cardFormatYesSel2Disp() {
    bool txtChangeAnm = errorTxtChangeAnm();
    bool moveAnm = yesnoMenuMoveAnm();

    if (txtChangeAnm == true && moveAnm == true) {
        mWaitTimer = dusk::getSettings().game.instantSaves ? 0 : g_msHIO.mCardWaitFrames;
        g_mDoMemCd_control.command_format();
        mMenuProc = PROC_MEMCARD_FORMAT;
    }
}

void dMenu_save_c::memCardFormat() {
    if (mWaitTimer != 0) {
        mWaitTimer--;
    }

    mCmdState = g_mDoMemCd_control.FormatSync();

    if (mCmdState != 0) {
        mMenuProc = PROC_MEMCARD_FORMAT_WAIT;
    }
}

void dMenu_save_c::memCardFormatWait() {
    if (mWaitTimer != 0) {
        mWaitTimer--;
        return;
    }

    if (mCmdState == 2) {
        errorTxtSet(0x399);  // An error might have occurred in formatting.
        mMenuProc = PROC_MEMCARD_COMMAND_END;
    } else if (mCmdState == 1) {
        errorTxtSet(0x39A);  // Formatted.
        mMenuProc = PROC_MEMCARD_COMMAND_END;
    }
}

void dMenu_save_c::gameFileMakeSelInitSet() {
    errorTxtSet(0x3C1);  // Create a save file on the Memory Card in Slot A?
    ketteiTxtDispAnmInit(1);
    mYesNoCursor = CURSOR_NO;
    yesnoMenuMoveAnmInitSet(2999, 3009, 0);
}

void dMenu_save_c::makeGameFileSelDisp() {
    bool txtChangeAnm = errorTxtChangeAnm();
    bool moveAnm = yesnoMenuMoveAnm();
    bool ketteiDispAnm = ketteiTxtDispAnm();

    if (txtChangeAnm == true && moveAnm == true && ketteiDispAnm == true) {
        yesnoCursorShow();
        mMenuProc = PROC_MEMCARD_MAKE_GAME_FILE_SEL;
    }
}

void dMenu_save_c::memCardMakeGameFileSel() {
    if (errYesNoSelect(1, 0)) {
        if (mYesNoCursor != CURSOR_NO) {
            field_0x1bf = 1;
            errorTxtSet(0x3C5);  // Creating a file...
            ketteiTxtDispAnmInit(0);
            field_0x9e = 0;
            yesnoMenuMoveAnmInitSet(3009, 2999, 0);
            mMenuProc = PROC_MAKE_GAME_FILE_DISP;
        } else {
            closeSelect();
        }
    }
}

void dMenu_save_c::makeGameFileDisp() {
    bool txtChangeAnm = errorTxtChangeAnm();
    bool moveAnm = yesnoMenuMoveAnm();
    bool ketteiDispAnm = ketteiTxtDispAnm();

    if (txtChangeAnm == true && moveAnm == true && ketteiDispAnm == true) {
        mWaitTimer = dusk::getSettings().game.instantSaves ? 0 : g_msHIO.mCardWaitFrames;
        setInitSaveData();
        dataSave();
        mMenuProc = PROC_MEMCARD_MAKE_GAME_FILE;
    }
}

void dMenu_save_c::memCardMakeGameFile() {
    if (mWaitTimer != 0) {
        mWaitTimer--;
    }

    mCmdState = g_mDoMemCd_control.SaveSync();

    if (mCmdState != 0) {
        mMenuProc = PROC_MEMCARD_MAKE_GAME_FILE_WAIT;
    }
}

void dMenu_save_c::memCardMakeGameFileWait() {
    if (mWaitTimer != 0) {
        mWaitTimer--;
        return;
    }

    if (mCmdState == 2) {
        errorTxtSet(0x3C6);  // An error might have occurred when creating a save file.
        mMenuProc = PROC_MEMCARD_COMMAND_END;
    } else if (mCmdState == 1) {
        dComIfGs_setNewFile(dComIfGs_getNewFile() | 1);
        errorTxtSet(0x3C7);  // A save file has been created.
        mMenuProc = PROC_MEMCARD_COMMAND_END;
    }
}

void dMenu_save_c::memCardCommandEnd() {
    if (errorTxtChangeAnm() == true) {
        mpErrFunc = NULL;
        mErrProc = PROC_MEMCARD_CHECK;
        mMenuProc = PROC_MEMCARD_ERRMSG_WAIT_KEY;
        field_0x1bf = 0;
    }
}

void dMenu_save_c::memCardCommandEnd2() {
    bool headerTxtChanged = headerTxtChangeAnm();
    bool ketteiDispAnm = ketteiTxtDispAnm();
    bool modoruDispAnm = modoruTxtDispAnm();
    u32 check = mWarning->getStatus();

    if (headerTxtChanged == true && ketteiDispAnm == true && modoruDispAnm == true && check == 1) {
        mpErrFunc = NULL;
        mErrProc = PROC_MEMCARD_CHECK;
        mMenuProc = PROC_MEMCARD_ERRMSG_WAIT_KEY;
        field_0x1bf = 0;
    }
}

void dMenu_save_c::memCardDataLoadWait() {
    int cardState = g_mDoMemCd_control.LoadSync(mSaveBuffer, sizeof(mSaveBuffer), 0);
    if (cardState != 0) {
        if (cardState == 2) {
            field_0x1c0 = 0;
            mMenuProc = PROC_MEMCARD_CHECK;
        } else if (cardState == 1) {
            saveSelectOpenInit();
        }
    }
}

void dMenu_save_c::dataWrite() {
    int stageNo = dStage_stagInfo_GetSaveTbl(dComIfGp_getStageStagInfo());

    dComIfGs_putSave(stageNo);
    dComIfGs_setMemoryToCard(mSaveBuffer, mSelectedFile);
    mDoMemCdRWm_SetCheckSumGameData(mSaveBuffer, mSelectedFile);

    u8* save = mSaveBuffer;
    for (int i = 0; i < 3; i++) {
        mDoMemCdRWm_TestCheckSumGameData(save);
        save += QUEST_LOG_SIZE;
    }

    dataSave();
}

void dMenu_save_c::memCardDataSaveWait() {
    mDoAud_seStartLevel(Z2SE_SY_FILE_SAVE_LEVEL, NULL, 0, 0);

    if (mWaitTimer != 0) {
        mWaitTimer--;
    }

    mCmdState = g_mDoMemCd_control.SaveSync();
    if (mCmdState != 0) {
#if TARGET_PC
        if (mCmdState == 1) {
            dusk::mods::svc::save_slot_written(mSelectedFile);
        }
#endif
        printf("save cmdState %d\n", mCmdState);
        mMenuProc = PROC_MEMCARD_DATA_SAVE_WAIT2;
    }
}

void dMenu_save_c::memCardDataSaveWait2() {
    if (mWaitTimer != 0) {
        mDoAud_seStartLevel(Z2SE_SY_FILE_SAVE_LEVEL, NULL, 0, 0);
        mWaitTimer--;
        return;
    }

    if (mCmdState == 1) {
        mDoAud_seStart(Z2SE_SY_FILE_SAVE_OK, NULL, 0, 0);
        dComIfGs_setDataNum(mSelectedFile);
        dComIfGs_setNoFile(0);

#if TARGET_PC
        if (mTphdCave) {
            mTphdCaveSaved = true;
        }
#endif
        if (mUseType == TYPE_WHITE_EVENT || mUseType == TYPE_BLACK_EVENT IF_DUSK(|| mTphdCave)) {
            headerTxtSet(0x530);  // Saved.
            mWarning->closeInit();
            ketteiTxtDispAnmInit(1);
            mMenuProc = PROC_SAVE_END;
        } else {
            headerTxtSet(0x3CA);  // Saved. Continue Playing?
            mWarning->closeInit();
            mYesNoCursor = CURSOR_YES;
            yesnoMenuMoveAnmInitSet(2259, 2249, 1);
            ketteiTxtDispAnmInit(1);
            mMenuProc = PROC_GAME_CONTINUE_DISP;
        }
        setSaveData();
    } else if (mCmdState == 2) {
        mDoAud_seStart(Z2SE_SY_FILE_ERROR, NULL, 0, 0);
        headerTxtSet(0x3CD);  // An error might have occurred when saving.
        mWarning->closeInit();
        ketteiTxtDispAnmInit(1);
        modoruTxtDispAnmInit(1);
        mMenuProc = PROC_MEMCARD_COMMAND_END2;
    }
}

void dMenu_save_c::gameContinueDisp() {
    bool headerTxtChanged = headerTxtChangeAnm();
    bool moveAnm = yesnoMenuMoveAnm();
    bool ketteiDispAnm = ketteiTxtDispAnm();
    u32 check = mWarning->getStatus();

    if (headerTxtChanged == true && moveAnm == true && ketteiDispAnm == true && check == 1) {
        yesnoCursorShow();
        mMenuProc = PROC_GAME_CONTINUE;
    }
}

void dMenu_save_c::gameContinue() {
    if (errYesNoSelect(0, 1)) {
        if (mYesNoCursor == CURSOR_YES) {
            mDoAud_seStart(Z2SE_SY_CONTINUE_OK, NULL, 0, 0);

            switch (mUseType) {
            case TYPE_WHITE_EVENT:
                break;
            case TYPE_DEFAULT:
            case 2:
            case TYPE_BLACK_EVENT:
                mEndStatus = 1;
                if (dMeter2Info_getMiniGameItemSetFlag()) {
                    dMeter2Info_setMiniGameItem(dMeter2Info_getMiniGameItemSetFlag());
                }
                break;
            }
            mSelIcon->setAlphaRate(0.0f);
            mSaveStatus = 4;

            if (mUseType == TYPE_BLACK_EVENT) {
                closeSelect2();
            } else {
                mMenuProc = PROC_SAVE_WAIT;
            }
            return;
        }

        mDoAud_seStart(Z2SE_QUIT_GAME, NULL, 0, 0);

        if (mUseType == 2 || mUseType == TYPE_WHITE_EVENT) {
            mWaitTimer = 15;
            mMenuProc = PROC_GAME_CONTINUE3;
            return;
        }

        if (mUseType == TYPE_BLACK_EVENT) {
            mSaveStatus = 4;
            closeSelect2();
            return;
        }

        mWaitTimer = 30;
        mMenuProc = PROC_GAME_CONTINUE2;
    }
}

void dMenu_save_c::gameContinue2() {
    if (mWaitTimer != 0) {
        mWaitTimer--;
        return;
    }

    mDoRst::onReset();
}

void dMenu_save_c::gameContinue3() {
    if (mWaitTimer != 0) {
        mWaitTimer--;
        return;
    }

    mMenuProc = PROC_SAVE_WAIT;
    mSaveStatus = 3;
    mEndStatus = 0;
}

void dMenu_save_c::saveEnd() {
    bool headerTxtChanged = headerTxtChangeAnm();
    bool ketteiDispAnm = ketteiTxtDispAnm();
    u32 check = mWarning->getStatus();

    if (headerTxtChanged == true && ketteiDispAnm == true && check == 1) {
#if TARGET_PC
        if (mTphdCave) {
            // TPHD 0x02a0a780 (mode 6): end status 2 and the warp 0x02a02028 from inside the menu;
            // dMw (0x02a1a1dc) only goes back to the game for end status 1, so the save screen
            // stays until the scene change fades out.
            mEndStatus = 2;
            mMenuProc = PROC_SAVE_WAIT;
            if (!mTphdCaveSaved) {
                mTphdCaveSaved = true;
            }
            dusk::tphd::set_los_next_stage();
            return;
        }
#endif
        if (mUseType == TYPE_BLACK_EVENT) {
            mSaveStatus = 4;
            closeSelect2();
        } else {
            mEndStatus = 1;
            restartInit();
            mSaveStatus = 3;
            mMenuProc = PROC_SAVE_WAIT;
        }
    }
}

void dMenu_save_c::endingNoSave() {
    if (YesNoSelect()) {
        if (mYesNoCursor != CURSOR_NO) {
            mEndStatus = 0;
            mMenuProc = PROC_SAVE_WAIT;
            mSaveStatus = 3;
        } else {
            field_0x2190 = 1;
            mYesNoCursor = CURSOR_YES;
            msgTxtSet(0x3CF, false);  // Do you want to continue playing?
            mMenuProc = PROC_ENDING_NO_SAVE2;
        }
    }
}

void dMenu_save_c::endingNoSave2() {
    if (mpScrnExplain != NULL && mpScrnExplain->getStatus() == 0) {
        field_0x2190 = 0;
    }

    mYesNoCursor = CURSOR_NO;
    mMenuProc = PROC_SAVE_QUESTION;
}

void dMenu_save_c::endingDataCheck() {
    mMenuProc = PROC_SAVE_WAIT;
    mSaveStatus = 3;
}

void dMenu_save_c::retryQuestion0() {
#if TARGET_PC
    if (tphdGameOver()) {
        // TPHD 0x02a0a924: once the game over music ended and the buttons are in, the cursor.
        const bool moveAnm = yesnoMenuMoveAnm();
        const bool kettei = ketteiTxtDispAnm();
        if (Z2GetAudioMgr()->checkBgmIDPlaying(Z2BGM_GAME_OVER) != true && moveAnm && kettei) {
            yesnoCursorShow();
            mMenuProc = PROC_RETRY_QUESTION1;
        }
        return;
    }
#endif
    if (Z2GetAudioMgr()->checkBgmIDPlaying(Z2BGM_GAME_OVER) != true) {
        mYesNoCursor = CURSOR_YES;
        msgTxtSet(0x4BC, false);  // Retry?
        mMenuProc = PROC_RETRY_QUESTION1;
    }
}

void dMenu_save_c::retryQuestion1() {
#if TARGET_PC
    if (tphdGameOver()) {
        // TPHD 0x02a0a98c: "Retry" (the no button, cursor 0) restarts, "Title Screen" (the yes
        // button) goes back to the title without the second question of the GC.
        if (!errYesNoSelect(0, 1)) {
            return;
        }
        mDoAud_seStart(Z2SE_SY_CURSOR_OK, NULL, 0, 0);
        if (mYesNoCursor == CURSOR_NO) {
            mEndStatus = 1;
            restartInit();
            mSaveStatus = 3;
            mMenuProc = PROC_SAVE_WAIT;
        } else {
            mWaitTimer = 15;
            mMenuProc = PROC_GAME_CONTINUE3;
        }
        return;
    }
#endif
    if (YesNoSelect()) {
        if (mYesNoCursor == CURSOR_YES) {
            mEndStatus = 1;
            restartInit();
            mSaveStatus = 3;
            mMenuProc = PROC_SAVE_WAIT;
        } else {
            field_0x2190 = 1;
            mYesNoCursor = CURSOR_NO;
            msgTxtSet(0x4BF, false);  // Return to the title screen?
            mMenuProc = PROC_RETRY_QUESTION2;
        }
    }
}

void dMenu_save_c::retryQuestion2() {
    if (YesNoSelect()) {
        if (mYesNoCursor == CURSOR_YES) {
            mWaitTimer = 15;
            mMenuProc = PROC_GAME_CONTINUE3;
        } else {
            field_0x2190 = 1;
            mYesNoCursor = CURSOR_YES;
            msgTxtSet(0x4BC, false);  // Retry?
            mMenuProc = PROC_RETRY_QUESTION1;
        }
    }
}

void dMenu_save_c::restartInit() {
    // if monkey lantern sequence not completed
    if (!dComIfGs_isEventBit(dSv_event_flag_c::saveBitLabels[226])) {
        dComIfGs_offEventBit(dSv_event_flag_c::saveBitLabels[224]);  // Lantern stolen
        dComIfGs_offEventBit(dSv_event_flag_c::saveBitLabels[225]);  // Monkey dropped lantern
    }

    if (dComIfGs_isItemFirstBit(dItemNo_KANTERA_e) && dComIfGs_getItem(SLOT_1, true) == dItemNo_NONE_e) {
        dComIfGs_setItem(SLOT_1, dItemNo_KANTERA_e);
        dComIfGs_setOil(dMeter2Info_getOilGaugeBackUp());
    }

    if (dMeter2Info_getMiniGameItemSetFlag()) {
        dMeter2Info_setMiniGameItem(dMeter2Info_getMiniGameItemSetFlag());
    }
}

void dMenu_save_c::saveWait() {
    /* empty function */
}

void dMenu_save_c::messageChange() {
    if (mpScrnExplain != NULL) {
        field_0x219d = mpScrnExplain->getStatus();

        u8 explainStatus = mpScrnExplain->getStatus();
        if (explainStatus != 0) {
            if (explainStatus == 3 || explainStatus == 4) {
                mpScrnExplain->onForceSelect();
            }
            mpScrnExplain->move();
            return;
        }

        bool var_r3;
        if (field_0x2190 == 1) {
            var_r3 = mpScrnExplain->openExplain(field_0x2192, 1, mYesNoCursor == CURSOR_NO, -1,
                                                field_0x219c);
            mpScrnExplain->setKeyWaitTimer(30);
        } else {
            var_r3 = mpScrnExplain->openExplain(field_0x2192, 0, 0, -1, true);
        }

        if (var_r3 == true) {
            mMenuProc = field_0x2194;
        }
    }
}

int dMenu_save_c::YesNoSelect() {
    int ret = 0;

    if (mDoRst::isReset()) {
        return 0;
    }

    if (mpScrnExplain == NULL) {
        return 0;
    }

    if (field_0x219d != 5 && mpScrnExplain->getStatus() == 5) {
        switch (mpScrnExplain->getSelectCursor()) {
        case 0:
            if (mMenuProc == PROC_RETRY_QUESTION2) {
                mDoAud_seStart(Z2SE_QUIT_GAME, NULL, 0, 0);
            } else if (mMenuProc == PROC_RETRY_QUESTION1) {
                mDoAud_seStart(Z2SE_SY_CONTINUE_OK, NULL, 0, 0);
            } else {
                mDoAud_seStart(Z2SE_SY_CURSOR_OK, NULL, 0, 0);
            }
            break;
        case 1:
            Z2GetAudioMgr()->seStart(Z2SE_SY_CURSOR_CANCEL, NULL, 0, 0, 1.0f, 1.0f, -1.0f,
                                            -1.0f, 0);
            break;
        case 255:
            Z2GetAudioMgr()->seStart(Z2SE_SY_CURSOR_CANCEL, NULL, 0, 0, 1.0f, 1.0f, -1.0f,
                                            -1.0f, 0);
            break;
        }
    }

    if (mpScrnExplain->getStatus() == 0) {
        field_0x2190 = 0;
        switch (mpScrnExplain->getSelectCursor()) {
        case 0:
            mYesNoCursor = CURSOR_YES;
            break;
        case 1:
            mYesNoCursor = CURSOR_NO;
            break;
        case 255:
            mYesNoCursor = 2;
            break;
        }
        ret = 1;
    }

    return ret;
}

void dMenu_save_c::msgTxtSet(u16 msgID, bool param_1) {
    if (msgID != 0xFFFF) {
        bool check;

        if (mpScrnExplain == NULL) {
            check = false;
        } else if (field_0x2190 == 1) {
            check = mpScrnExplain->openExplain(msgID, 1, mYesNoCursor == CURSOR_NO, 0xFF, param_1);
            mpScrnExplain->setKeyWaitTimer(30);
        } else {
            check = mpScrnExplain->openExplain(msgID, 0, 0, 0xFF, true);
        }

        if (!check) {
            field_0x219c = param_1;
            field_0x2192 = msgID;
            field_0x2194 = mMenuProc;
            mMenuProc = PROC_MESSAGE_CHANGE;
        }
    }

    field_0x1b9 = 0;
}

void dMenu_save_c::openSaveSelect() {
    bool headerTxtChanged = headerTxtChangeAnm();

    bool dataMoveAnmComplete = true;
    if (field_0x64 != 0 || field_0x65 != 0) {
        dataMoveAnmComplete = selectDataBaseMoveAnm();
    }

    bool errMoveAnmComplete = true;
    if (field_0xd2 != 0 || field_0xd3 != 0) {
        errMoveAnmComplete = errorMoveAnm();
    }

    bool yesnoMoveAnmComplete = true;
    if (field_0x9c != 0 || field_0x9d != 0) {
        yesnoMoveAnmComplete = yesnoMenuMoveAnm();
    }

    if (headerTxtChanged == true && dataMoveAnmComplete == true && errMoveAnmComplete == true &&
        yesnoMoveAnmComplete == true) {
        headerTxtSet(0x4CA);  // Save to which log?
        saveSelectOpenAnmSet();
        mDoAud_seStart(Z2SE_SY_FILE_MENU_SLIDE_IN, NULL, 0, 0);
        mMenuProc = PROC_OPEN_SAVE_SELECT2;
    }
}

void dMenu_save_c::openSaveSelect2() {
    bool headerTxtChanged = headerTxtChangeAnm();
    bool dataMoveAnm = selectDataBaseMoveAnm();

    if (headerTxtChanged == true && dataMoveAnm == true) {
        modoruTxtDispAnmInit(1);
        mSelectedFile = dComIfGs_getDataNum();
        mLastSelFile = mSelectedFile;
        mpBookWaku[mSelectedFile]->alphaAnimeStart(0);
        mpSelData[mSelectedFile]->getPanePtr()->setAnimation(field_0x40);
        field_0x74[mSelectedFile] = SelStartFrameTbl[mSelectedFile];
        ketteiTxtDispAnmInit(1);
        mMenuProc = PROC_OPEN_SAVE_SELECT3;
    }
}

void dMenu_save_c::openSaveSelect3() {
    bool modoruTxtDisp = modoruTxtDispAnm();
    bool var_r30 = true;
    bool var_r29 = true;
    bool var_r28 = true;

    if (mSelectedFile != 0xFF) {
        var_r30 = mpBookWaku[mSelectedFile]->alphaAnime(g_msHIO.mEffectDispFrames, 0, 0xFF, 1);
        var_r29 = ketteiTxtDispAnm();

        if (field_0x74[mSelectedFile] != SelEndFrameTbl[mSelectedFile]) {
#if !TARGET_PC
            field_0x74[mSelectedFile] += 2;

            if (field_0x74[mSelectedFile] > SelEndFrameTbl[mSelectedFile]) {
                field_0x74[mSelectedFile] = SelEndFrameTbl[mSelectedFile];
            }

            field_0x40->setFrame(field_0x74[mSelectedFile]);
            mpSelData[mSelectedFile]->getPanePtr()->animationTransform();
#endif
            var_r28 = false;
        }
    }

    if (modoruTxtDisp == true && var_r30 == true && var_r29 == true && var_r28 == true) {
        if (mSelectedFile != 0xFF) {
            mpSelData[mSelectedFile]->getPanePtr()->setAnimation((J2DAnmTransformKey*)NULL);
            selFileCursorShow();
        }
        mMenuProc = PROC_SAVE_SELECT;
    }
}

void dMenu_save_c::saveSelect() {
    if (!mDoRst::isReset()) {
#if TARGET_PC
        if (tphdSaveSelect()) {
            return;
        }
        if (pointerSaveSelect()) {
            return;
        }
#endif

        stick->checkTrigger();

        if (mDoCPd_c::getTrigA(PAD_1)) {
            saveSelectStart();
        } else if (mDoCPd_c::getTrigB(PAD_1)) {
            closeSelect();
        } else if (stick->checkUpTrigger()) {
            if (mSelectedFile != 0) {
                mDoAud_seStart(Z2SE_FILE_SELECT_CURSOR, NULL, 0, 0);
                mLastSelFile = mSelectedFile;
                mSelectedFile--;
                dataSelectAnmSet();
                mMenuProc = PROC_SAVE_SELECT_MOVE_ANM;
            }
        } else if (stick->checkDownTrigger()) {
            if (mSelectedFile != 2) {
                mDoAud_seStart(Z2SE_FILE_SELECT_CURSOR, NULL, 0, 0);
                mLastSelFile = mSelectedFile;
                mSelectedFile++;
                dataSelectAnmSet();
                mMenuProc = PROC_SAVE_SELECT_MOVE_ANM;
#if TARGET_PC
            } else if (dusk::tphd::hd_ui(dusk::tphd::Ui::Save) && s_tphdExitPane != NULL) {
                // Wii U: below the last log is "Return to Title" (entry 4).
                mDoAud_seStart(Z2SE_FILE_SELECT_CURSOR, NULL, 0, 0);
                mLastSelFile = mSelectedFile;
                mSelectedFile = 0xFF;
                dataSelectAnmSet();
                s_tphdExitSel = true;
                mMenuProc = PROC_SAVE_SELECT_MOVE_ANM;
#endif
            }
        }
    }
}

#if TARGET_PC
bool dMenu_save_c::pointerSaveSelect() {
    dusk::menu_pointer::begin_context(dusk::menu_pointer::Context::Save);
    for (u8 i = 0; i < 3; ++i) {
        if (!dusk::menu_pointer::hit_pane(mpSelData[i], 8.0f)) {
            continue;
        }
        dusk::menu_pointer::set_hover_target(pointer_target(s_pointerSaveSelectTarget, i));
        const bool clicked = dusk::menu_pointer::consume_click();
        if (mSelectedFile != i) {
            mDoAud_seStart(Z2SE_FILE_SELECT_CURSOR, NULL, 0, 0);
            mLastSelFile = mSelectedFile;
            mSelectedFile = i;
            if (clicked) {
                dusk::menu_pointer::defer_activation(
                    dusk::menu_pointer::Context::Save,
                    pointer_target(s_pointerSaveSelectTarget, i));
            }
            dataSelectAnmSet();
            mMenuProc = PROC_SAVE_SELECT_MOVE_ANM;
            return true;
        }
        if (clicked) {
            saveSelectStart();
            return true;
        }
    }
    return false;
}

bool dMenu_save_c::pointerYesNoSelect(bool errorSelect, u8 errParam, u8 soundParam) {
    dusk::menu_pointer::begin_context(dusk::menu_pointer::Context::Save);
    for (u8 i = 0; i < 2; ++i) {
        if (!dusk::menu_pointer::hit_pane(mpNoYes[i], 8.0f)) {
            continue;
        }
        dusk::menu_pointer::set_hover_target(pointer_target(s_pointerYesNoSelectTarget, i));
        const bool clicked =
            (!errorSelect || mYesNoCursor == i) && dusk::menu_pointer::consume_click();
        if (mYesNoCursor != i) {
            if (errorSelect) {
                errCurMove(errParam, soundParam);
                return false;
            }
            mDoAud_seStart(Z2SE_SY_MENU_CURSOR_COMMON, NULL, 0, 0);
            mYesNoPrevCursor = mYesNoCursor;
            mYesNoCursor = i;
            if (clicked) {
                dusk::menu_pointer::defer_activation(
                    dusk::menu_pointer::Context::Save,
                    pointer_target(s_pointerYesNoSelectTarget, i));
            }
            yesnoSelectAnmSet(0);
            mMenuProc = PROC_YES_NO_CURSOR_MOVE_ANM;
            return true;
        }
        if (clicked) {
            if (errorSelect) {
                if (mYesNoCursor != CURSOR_NO) {
                    if (soundParam == 0) {
                        mDoAud_seStart(Z2SE_SY_CURSOR_OK, NULL, 0, 0);
                    }
                } else if (soundParam == 0) {
                    mDoAud_seStart(Z2SE_SY_CURSOR_CANCEL, NULL, 0, 0);
                }
                mSelIcon->setAlphaRate(0.0f);
            } else {
                yesnoSelectStart();
            }
            return true;
        }
    }
    return false;
}
#endif

void dMenu_save_c::saveSelectStart() {
#if TARGET_PC
    dusk::menu_pointer::clear_deferred_activation(dusk::menu_pointer::Context::Save);
#endif
    mDoAud_seStart(Z2SE_SY_CURSOR_OK, NULL, 0, 0);
    selectDataMoveAnmInitSet(SelOpenStartFrameTbl[mSelectedFile],
                             SelOpenEndFrameTbl[mSelectedFile]);
    mSelIcon->setAlphaRate(0.0f);
    selectWakuAlpahAnmInit(mSelectedFile, 255, 0, g_msHIO.mSelectFrames);

    if (field_0x1aa[mSelectedFile] != 0) {
        u8* saveData = mSaveBuffer;
        for (int i = 0; i < 3; i++) {
            mDoMemCdRWm_TestCheckSumGameData(saveData);
            saveData += QUEST_LOG_SIZE;
        }
        headerTxtSet(0x3A);  // Saving...
        mWarning->openInit();
        ketteiTxtDispAnmInit(0);
        modoruTxtDispAnmInit(0);
        mMenuProc = PROC_SAVE_MOVE_DISP2;
    } else {
        yesnoMenuMoveAnmInitSet(2089, 2099, 0);
        headerTxtSet(0x4CB);  // Overwrite this log?
        mMenuProc = PROC_SELECT_DATA_OPEN_MOVE;
    }
}

void dMenu_save_c::selectDataOpenMove() {
    bool headerTxtChanged = headerTxtChangeAnm();
    bool selDataAnmComplete = selectDataMoveAnm();
    bool yesnoAnmComplete = yesnoMenuMoveAnm();
    bool wakuAnmComplete = selectWakuAlpahAnm(mSelectedFile);

    if (headerTxtChanged == true && selDataAnmComplete == true && yesnoAnmComplete == true &&
        wakuAnmComplete == true) {
        yesnoCursorShow();
        mMenuProc = PROC_SAVE_YES_NO_SELECT;
    }
}

void dMenu_save_c::dataSelectAnmSet() {
    if (mSelectedFile != 0xFF) {
        mpSelData[mSelectedFile]->getPanePtr()->setAnimation(field_0x40);
        field_0x74[mSelectedFile] = SelStartFrameTbl[mSelectedFile];
        field_0x40->setFrame(field_0x74[mSelectedFile]);
        mpSelData[mSelectedFile]->getPanePtr()->animationTransform();
        mpBookWaku[mSelectedFile]->alphaAnimeStart(0);
    }

    if (mLastSelFile != 0xFF) {
        selectWakuAlpahAnmInit(mLastSelFile, 255, 0, g_msHIO.mSelectFrames);
        mpSelData[mLastSelFile]->getPanePtr()->setAnimation(field_0x44);
        field_0x74[mLastSelFile] = SelEndFrameTbl[mLastSelFile];
        field_0x44->setFrame(field_0x74[mLastSelFile]);
        mpSelData[mLastSelFile]->getPanePtr()->animationTransform();
        mpBookWaku[mLastSelFile]->alphaAnimeStart(0);
        mSelIcon->setAlphaRate(0.0f);
    }
}

void dMenu_save_c::saveSelectMoveAnime() {
#if TARGET_PC
    dusk::menu_pointer::begin_context(dusk::menu_pointer::Context::Save);
    if (mSelectedFile != 0xFF &&
        dusk::menu_pointer::hit_pane(mpSelData[mSelectedFile], 8.0f))
    {
        dusk::menu_pointer::set_hover_target(pointer_target(s_pointerSaveSelectTarget, mSelectedFile));
        if (dusk::menu_pointer::consume_click()) {
            dusk::menu_pointer::defer_activation(
                dusk::menu_pointer::Context::Save,
                pointer_target(s_pointerSaveSelectTarget, mSelectedFile));
        }
    }
#endif
    bool bookWakuAnmComplete = true;
    bool selWakuAnmComplete = true;
    bool var_r29 = true;

    if (mLastSelFile != 0xFF) {
        bookWakuAnmComplete = mpBookWaku[mLastSelFile]->alphaAnime(g_msHIO.mEffectDispFrames, 255, 0, 1);
        selWakuAnmComplete = selectWakuAlpahAnm(mLastSelFile);

        if (field_0x74[mLastSelFile] != SelStartFrameTbl[mLastSelFile]) {
#if !TARGET_PC
            field_0x74[mLastSelFile] -= 2;

            if (field_0x74[mLastSelFile] < SelStartFrameTbl[mLastSelFile]) {
                field_0x74[mLastSelFile] = SelStartFrameTbl[mLastSelFile];
            }

            field_0x44->setFrame(field_0x74[mLastSelFile]);
            mpSelData[mLastSelFile]->getPanePtr()->animationTransform();
#endif
            var_r29 = false;
        }
    }

    bool var_r28 = true;
    bool var_r27 = true;
    if (mSelectedFile != 0xFF) {
        var_r28 = mpBookWaku[mSelectedFile]->alphaAnime(g_msHIO.mEffectDispFrames, 0, 0xFF, 1);

        if (field_0x74[mSelectedFile] != SelEndFrameTbl[mSelectedFile]) {
#if !TARGET_PC
            field_0x74[mSelectedFile] += 2;

            if (field_0x74[mSelectedFile] > SelEndFrameTbl[mSelectedFile]) {
                field_0x74[mSelectedFile] = SelEndFrameTbl[mSelectedFile];
            }

            field_0x40->setFrame(field_0x74[mSelectedFile]);
            mpSelData[mSelectedFile]->getPanePtr()->animationTransform();
#endif
            var_r27 = false;
        }
    }

    if (bookWakuAnmComplete == true && selWakuAnmComplete == true && var_r29 == true && var_r28 == true &&
        var_r27 == true) {
        if (mSelectedFile != 0xFF) {
            mpSelData[mSelectedFile]->getPanePtr()->setAnimation((J2DAnmTransformKey*)NULL);
            selFileCursorShow();
        }

        if (mLastSelFile != 0xFF) {
            mpSelData[mLastSelFile]->getPanePtr()->setAnimation((J2DAnmTransformKey*)NULL);
        }
#if TARGET_PC
        if (dusk::menu_pointer::consume_deferred_activation(
                dusk::menu_pointer::Context::Save,
                pointer_target(s_pointerSaveSelectTarget, mSelectedFile))) {
            saveSelectStart();
            return;
        }
#endif
        mMenuProc = PROC_SAVE_SELECT;
    }
}

void dMenu_save_c::saveYesNoSelect() {
    if (!mDoRst::isReset()) {
#if TARGET_PC
        if (pointerYesNoSelect(false)) {
            return;
        }
#endif

        stick->checkTrigger();

        if (mDoCPd_c::getTrigA(PAD_1)) {
            yesnoSelectStart();
        } else if (mDoCPd_c::getTrigB(PAD_1)) {
            yesnoCancelAnmSet();
        } else if (stick->checkRightTrigger()) {
            if (mYesNoCursor != CURSOR_NO) {
                mDoAud_seStart(Z2SE_SY_MENU_CURSOR_COMMON, NULL, 0, 0);
                mYesNoPrevCursor = mYesNoCursor;
                mYesNoCursor = CURSOR_NO;
                yesnoSelectAnmSet(0);
                mMenuProc = PROC_YES_NO_CURSOR_MOVE_ANM;
            }
        } else if (stick->checkLeftTrigger()) {
            if (mYesNoCursor != CURSOR_YES) {
                mDoAud_seStart(Z2SE_SY_MENU_CURSOR_COMMON, NULL, 0, 0);
                mYesNoPrevCursor = mYesNoCursor;
                mYesNoCursor = CURSOR_YES;
                yesnoSelectAnmSet(0);
                mMenuProc = PROC_YES_NO_CURSOR_MOVE_ANM;
            }
        }
    }
}

void dMenu_save_c::yesnoSelectStart() {
#if TARGET_PC
    dusk::menu_pointer::clear_deferred_activation(dusk::menu_pointer::Context::Save);
    if (s_tphdExitConfirm) {
        if (mYesNoCursor != CURSOR_NO) {
            // "Return to title" confirmed: same ending as "Quit" after saving (gameContinue).
            mDoAud_seStart(Z2SE_QUIT_GAME, NULL, 0, 0);
            mSelIcon->setAlphaRate(0.0f);
            s_tphdExitConfirm = false;
            mWaitTimer = 30;
            mMenuProc = PROC_GAME_CONTINUE2;
        } else {
            yesnoCancelAnmSet();
        }
        return;
    }
#endif
    if (mYesNoCursor != CURSOR_NO) {
        mDoAud_seStart(Z2SE_SY_CURSOR_OK, NULL, 0, 0);
        mSelIcon->setAlphaRate(0.0f);
        yesnoMenuMoveAnmInitSet(2099, 2089, 0);
        headerTxtSet(0x3A);  // Saving...
        mWarning->openInit();
        ketteiTxtDispAnmInit(0);
        modoruTxtDispAnmInit(0);
        mMenuProc = PROC_SAVE_MOVE_DISP;
    } else {
        yesnoCancelAnmSet();
    }
}

void dMenu_save_c::saveMoveDisp() {
    mDoAud_seStartLevel(Z2SE_SY_FILE_SAVE_LEVEL, NULL, 0, 0);

    bool headerTxtChanged = headerTxtChangeAnm();
    bool yesnoAnmComplete = yesnoMenuMoveAnm();
    bool ketteiAnmComplete = ketteiTxtDispAnm();
    bool modoruAnmComplete = modoruTxtDispAnm();
    u32 check = mWarning->getStatus();

    if (headerTxtChanged == true && yesnoAnmComplete == true && ketteiAnmComplete == true &&
        modoruAnmComplete == 1 && check == 1) {
        mWaitTimer = dusk::getSettings().game.instantSaves ? 0 : g_msHIO.mCardWaitFrames;
        dataWrite();
        mMenuProc = PROC_MEMCARD_DATA_SAVE_WAIT;
    }
}

void dMenu_save_c::saveMoveDisp2() {
    mDoAud_seStartLevel(Z2SE_SY_FILE_SAVE_LEVEL, NULL, 0, 0);

    bool headerTxtChanged = headerTxtChangeAnm();
    bool dataMoveAnm = selectDataMoveAnm();
    bool wakuAnmComplete = selectWakuAlpahAnm(mSelectedFile);
    bool ketteiAnmComplete = ketteiTxtDispAnm();
    bool modoruAnmComplete = modoruTxtDispAnm();
    u32 check = mWarning->getStatus();

    if (headerTxtChanged == true && dataMoveAnm == true && wakuAnmComplete == true &&
        ketteiAnmComplete == true && modoruAnmComplete == 1 && check == 1) {
        mWaitTimer = dusk::getSettings().game.instantSaves ? 0 : g_msHIO.mCardWaitFrames;
        dataWrite();
        mMenuProc = PROC_MEMCARD_DATA_SAVE_WAIT;
    }
}

void dMenu_save_c::yesnoSelectAnmSet(u8 param_0) {
    IF_DUSK(mYesNoSelAnmCol = param_0);

    if (mYesNoPrevCursor != 0xFF) {
        yesnoWakuAlpahAnmInit(mYesNoPrevCursor, 255, 0, g_msHIO.mSelectFrames);
        mpNoYes[mYesNoPrevCursor]->getPanePtr()->setAnimation(field_0x40);
        field_0x8c[mYesNoPrevCursor] = YnSelEndFrameTbl[mYesNoPrevCursor][param_0];
        field_0x40->setFrame(field_0x8c[mYesNoPrevCursor]);
        mpNoYes[mYesNoPrevCursor]->getPanePtr()->animationTransform();
        mSelIcon->setAlphaRate(0.0f);
    }

    if (mYesNoCursor != 0xFF) {
        mpNoYes[mYesNoCursor]->getPanePtr()->setAnimation(field_0x44);
        field_0x8c[mYesNoCursor] = YnSelStartFrameTbl[mYesNoCursor][param_0];
        field_0x44->setFrame(field_0x8c[mYesNoCursor]);
        mpNoYes[mYesNoCursor]->getPanePtr()->animationTransform();
    }
}

void dMenu_save_c::yesNoCursorMoveAnm() {
#if TARGET_PC
    dusk::menu_pointer::begin_context(dusk::menu_pointer::Context::Save);
    if (mYesNoCursor != 0xFF &&
        dusk::menu_pointer::hit_pane(mpNoYes[mYesNoCursor], 8.0f))
    {
        dusk::menu_pointer::set_hover_target(pointer_target(s_pointerYesNoSelectTarget, mYesNoCursor));
        if (dusk::menu_pointer::consume_click()) {
            dusk::menu_pointer::defer_activation(
                dusk::menu_pointer::Context::Save,
                pointer_target(s_pointerYesNoSelectTarget, mYesNoCursor));
        }
    }
#endif
    bool selAnmComplete = yesnoSelectMoveAnm(0);
    bool wakuAnmComplete = yesnoWakuAlpahAnm(mYesNoPrevCursor);

    if (selAnmComplete == true && wakuAnmComplete == true) {
        yesnoCursorShow();
#if TARGET_PC
        if (dusk::menu_pointer::consume_deferred_activation(
                dusk::menu_pointer::Context::Save,
                pointer_target(s_pointerYesNoSelectTarget, mYesNoCursor))) {
            yesnoSelectStart();
            return;
        }
#endif
        mMenuProc = PROC_SAVE_YES_NO_SELECT;
    }
}

void dMenu_save_c::yesnoCancelAnmSet() {
#if TARGET_PC
    if (s_tphdExitConfirm) {
        tphdExitCancel();
        return;
    }
#endif
    mDoAud_seStart(Z2SE_SY_CURSOR_CANCEL, NULL, 0, 0);
    mSelIcon->setAlphaRate(0.0f);
    headerTxtSet(0x4CA);
    selectDataMoveAnmInitSet(SelOpenEndFrameTbl[mSelectedFile],
                             SelOpenStartFrameTbl[mSelectedFile]);
    yesnoMenuMoveAnmInitSet(2099, 2089, 0);
    mMenuProc = PROC_SAVE_YES_NO_CANCEL_MOVE;
}

void dMenu_save_c::saveYesNoCancelMove() {
    bool headerTxtChanged = headerTxtChangeAnm();
    bool yesnoAnmComplete = yesnoMenuMoveAnm();
    bool dataAnmComplete = selectDataMoveAnm();

    if (headerTxtChanged == true && yesnoAnmComplete == true && dataAnmComplete == true) {
        selFileCursorShow();
        mMenuProc = PROC_SAVE_SELECT;
    }
}

void dMenu_save_c::headerTxtSet(u16 msgID) {
    if (msgID == 0xFFFF) {
        SAFE_STRCPY(mpHeaderTxt[mHeaderTxtType ^ 1], "");
    } else {
        mSaveSel.mMsgString->getString(
            msgID, (J2DTextBox*)mpHeaderTxtPane[mHeaderTxtType ^ 1]->getPanePtr(), NULL,
            mSaveSel.font[0], NULL, 0);
    }

    mpHeaderTxtPane[mHeaderTxtType]->alphaAnimeStart(0);
    mpHeaderTxtPane[mHeaderTxtType ^ 1]->alphaAnimeStart(0);
    mHeaderAnmComplete = false;
}

bool dMenu_save_c::headerTxtChangeAnm() {
    if (mHeaderAnmComplete) {
        return true;
    }

    bool changed = false;
    bool curHeaderAnmComplete =
        mpHeaderTxtPane[mHeaderTxtType]->alphaAnime(g_msHIO.mCharSwitchFrames, 255, 0, 0);
    bool newHeaderAnmComplete =
        mpHeaderTxtPane[mHeaderTxtType ^ 1]->alphaAnime(g_msHIO.mCharSwitchFrames, 0, 255, 0);
    int msgWaitTimer = dMeter2Info_getMsgKeyWaitTimer();

    if (curHeaderAnmComplete == true && newHeaderAnmComplete == true && msgWaitTimer == 0) {
        mHeaderTxtType ^= 1;
        mHeaderAnmComplete = true;
        changed = true;
    }

    return changed;
}

void dMenu_save_c::errDispInitSet(int param_0) {
    headerTxtSet(1);
    mpErrTxtPane[mErrTxtType]->setAlpha(255);
    mpErrTxtPane[mErrTxtType ^ 1]->setAlpha(0);

    mSaveSel.mMsgString->getString(param_0, (J2DTextBox*)mpErrTxtPane[mErrTxtType]->getPanePtr(),
                                   NULL, mSaveSel.font[0], NULL, 0);

    if (field_0xd2 != 0 || field_0xd3 != 0) {
        errorMoveAnmInitSet(2859, 2849);
    }

    if (field_0x64 != 0 || field_0x65 != 0) {
        selectDataBaseMoveAnmInitSet(33, 1);
    }

    if (field_0x9c != 0 || field_0x9d != 0) {
        yesnoMenuMoveAnmInitSet(2099, 2089, 0);
    }

    modoruTxtDispAnmInit(0);
    ketteiTxtDispAnmInit(0);
    mWarning->init();
    mSelIcon->setAlphaRate(0.0f);
    mMenuProc = PROC_MSG_WINDOW_INIT_OPEN;
}

void dMenu_save_c::msgWindowInitOpen() {
    bool headerTxtChanged = true;

    if (field_0x17a == 0) {
        headerTxtChanged = headerTxtChangeAnm();
    }

    bool dataAnmComplete = true;
    bool yesnoAnmComplete = true;
    bool errorAnmComplete = true;

    if (field_0x64 != 0 || field_0x65 != 0) {
        dataAnmComplete = selectDataBaseMoveAnm();
    }

    if (field_0x9c != 0 || field_0x9d != 0) {
        yesnoAnmComplete = yesnoMenuMoveAnm();
    }

    if (field_0xd2 != 0 || field_0xd3 != 0) {
        errorAnmComplete = errorMoveAnm();
    }

    bool modoruAnmComplete = modoruTxtDispAnm();
    bool ketteiAnmComplete = ketteiTxtDispAnm();

    if (headerTxtChanged == true && dataAnmComplete == true && yesnoAnmComplete == true && errorAnmComplete == true &&
        modoruAnmComplete == true && ketteiAnmComplete == true) {
        mSaveSel.Scr->clearAnmTransform();
        errorMoveAnmInitSet(2849, 2859);

        if (field_0x9e != 0) {
            yesnoMenuMoveAnmInitSet(2999, 3009, 0);
            ketteiTxtDispAnmInit(1);
        } else {
            ketteiTxtDispAnmInit(0);
        }

        field_0x17a = 1;
        mMenuProc = PROC_MSG_WINDOW_OPEN;
    }
}

void dMenu_save_c::msgWindowOpen() {
    bool errorAnmComplete = errorMoveAnm();
    bool yesnoAnmComplete = true;

    if (field_0x9e != 0) {
        yesnoAnmComplete = yesnoMenuMoveAnm();
    }

    bool ketteiAnmComplete = ketteiTxtDispAnm();

    if (errorAnmComplete == true && yesnoAnmComplete == true && ketteiAnmComplete == true) {
        if (field_0x9e != 0) {
            yesnoCursorShow();
        }

        mMenuProc = field_0x1b4;
    }
}

void dMenu_save_c::msgWindowClose() {
    bool errorAnmComplete = errorMoveAnm();
    bool yenoAnmComplete = true;

    if (field_0x9c != 0) {
        yenoAnmComplete = yesnoMenuMoveAnm();
    }

    if (errorAnmComplete == true && yenoAnmComplete == true) {
        field_0x9e = 0;

        if (mpErrFunc != NULL) {
            (this->*mpErrFunc)();
        } else {
            mMenuProc = field_0x1b4;
        }
    }
}

bool dMenu_save_c::errYesNoSelect(u8 param_0, u8 param_1) {
    bool yesnoSelected = false;

    if (mDoRst::isReset()) {
        return false;
    }

#if TARGET_PC
    if (pointerYesNoSelect(true, param_0, param_1)) {
        return true;
    }
#endif

    stick->checkTrigger();

    if (mDoCPd_c::getTrigA(PAD_1)) {
        if (mYesNoCursor != CURSOR_NO) {
            if (param_1 == 0) {
                mDoAud_seStart(Z2SE_SY_CURSOR_OK, NULL, 0, 0);
            }
        } else if (param_1 == 0) {
            mDoAud_seStart(Z2SE_SY_CURSOR_CANCEL, NULL, 0, 0);
        }

        mSelIcon->setAlphaRate(0.0f);
        yesnoSelected = true;
    } else if (stick->checkRightTrigger()) {
        if (mYesNoCursor != CURSOR_NO) {
            errCurMove(param_0, 0);
        }
    } else if (stick->checkLeftTrigger()) {
        if (mYesNoCursor != CURSOR_YES) {
            errCurMove(param_0, 0);
        }
    }

    return yesnoSelected;
}

void dMenu_save_c::errCurMove(u8 param_0, u8 param_1) {
    mYesNoPrevCursor = mYesNoCursor;
    mYesNoCursor ^= 1;
    field_0x2195 = param_0;

    mDoAud_seStart(Z2SE_SY_MENU_CURSOR_COMMON, NULL, param_1, 0);
    yesnoSelectAnmSet(param_0);
    field_0x1b3 = mMenuProc;
    mMenuProc = PROC_ERR_YES_NO_CURSOR_MOVE_ANM;
}

void dMenu_save_c::errYesNoCursorMoveAnm() {
    bool moveAnmComplete = yesnoSelectMoveAnm(field_0x2195);
    bool wakuAnmComplete = yesnoWakuAlpahAnm(mYesNoPrevCursor);

    if (moveAnmComplete == true && wakuAnmComplete == true) {
        yesnoCursorShow();
        mMenuProc = field_0x1b3;
    }
}

void dMenu_save_c::errorTxtSet(u16 msgID) {
    if (msgID == 0xFFFF) {
        SAFE_STRCPY(mpErrTxt[mErrTxtType ^ 1], "");
    } else {
        J2DTextBox* tbox = (J2DTextBox*)mpErrTxtPane[mErrTxtType ^ 1]->getPanePtr();
        mSaveSel.mMsgString->getString(msgID, tbox, NULL, mSaveSel.font[0], NULL, 0);
    }

    mpErrTxtPane[mErrTxtType]->alphaAnimeStart(0);
    mpErrTxtPane[mErrTxtType ^ 1]->alphaAnimeStart(0);
    mErrTxtAnmComplete = false;
}

bool dMenu_save_c::errorTxtChangeAnm() {
    if (mErrTxtAnmComplete) {
        return true;
    }

    bool anmComplete = false;
    bool errTxtAnm1Complete =
        mpErrTxtPane[mErrTxtType]->alphaAnime(g_msHIO.mCharSwitchFrames, 255, 0, 0);
    bool errTxtAnm2Complete =
        mpErrTxtPane[mErrTxtType ^ 1]->alphaAnime(g_msHIO.mCharSwitchFrames, 0, 255, 0);
    int msgWaitTimer = dMeter2Info_getMsgKeyWaitTimer();

    if (errTxtAnm1Complete == true && errTxtAnm2Complete == true && msgWaitTimer == 0) {
        mErrTxtType ^= 1;
        mErrTxtAnmComplete = true;
        anmComplete = true;
    }

    return anmComplete;
}

void dMenu_save_c::saveSelectOpenInit() {
    if (field_0x64 != 0 || field_0x65 != 0) {
        selectDataBaseMoveAnmInitSet(0x21, 1);
    }

    if (field_0xd2 != 0 || field_0xd3 != 0) {
        errorMoveAnmInitSet(0xB2B, 0xB21);
    }

    if (field_0x9c != 0 || field_0x9c != 0) {
        yesnoMenuMoveAnmInitSet(2099, 2089, 0);
    }

    mWarning->init();
    headerTxtSet(0xFFFF);
    field_0x17a = 0;
    mMenuProc = PROC_OPEN_SAVE_SELECT;
}

void dMenu_save_c::selectDataBaseMoveAnmInitSet(int param_0, int param_1) {
    mpSelectMoveBase->getPanePtr()->setAnimation(field_0x40);
    mDataBaseMoveAnmFrame = param_0;
    mDataBaseMoveFrameMax = param_1;

    field_0x40->setFrame(mDataBaseMoveAnmFrame);
    mpSelectMoveBase->getPanePtr()->animationTransform();
    field_0x65 = 1;
}

bool dMenu_save_c::selectDataBaseMoveAnm() {
    if (mDataBaseMoveAnmFrame != mDataBaseMoveFrameMax) {
#if !TARGET_PC
        if (mDataBaseMoveAnmFrame < mDataBaseMoveFrameMax) {
            mDataBaseMoveAnmFrame += 2;

            if (mDataBaseMoveAnmFrame > mDataBaseMoveFrameMax) {
                mDataBaseMoveAnmFrame = mDataBaseMoveFrameMax;
            }
        } else {
            mDataBaseMoveAnmFrame -= 2;

            if (mDataBaseMoveAnmFrame < mDataBaseMoveFrameMax) {
                mDataBaseMoveAnmFrame = mDataBaseMoveFrameMax;
            }
        }

        field_0x40->setFrame(mDataBaseMoveAnmFrame);
        mpSelectMoveBase->getPanePtr()->animationTransform();
#endif
        return false;
    } else {
#if TARGET_PC
        if (dusk::version::isRegionJpn()) {
            if (mDataBaseMoveAnmFrame == 33) {
                field_0x64 = 1;
            } else {
                field_0x64 = 0;
            }
            field_0x65 = 0;
        } else {
            if (mDataBaseMoveAnmFrame == 33) {
                field_0x64 = 1;
                field_0x65 = 0;
            } else {
                field_0x64 = 0;
            }
        }
#elif VERSION == VERSION_GCN_JPN
        if (mDataBaseMoveAnmFrame == 33) {
            field_0x64 = 1;
        } else {
            field_0x64 = 0;
        }
        field_0x65 = 0;
#else
        if (mDataBaseMoveAnmFrame == 33) {
            field_0x64 = 1;
            field_0x65 = 0;
        } else {
            field_0x64 = 0;
        }
#endif

        mpSelectMoveBase->getPanePtr()->setAnimation((J2DAnmTransformKey*)NULL);
        return true;
    }
}

void dMenu_save_c::saveSelectOpenAnmSet() {
    setSaveData();

    if (field_0x64 == 0) {
        selectDataBaseMoveAnmInitSet(1, 0x21);
    }
}

void dMenu_save_c::selectDataMoveAnmInitSet(int param_0, int param_1) {
    mpSelData[0]->getPanePtr()->setAnimation(field_0x40);
    mpSelData[1]->getPanePtr()->setAnimation(field_0x40);
    mpSelData[2]->getPanePtr()->setAnimation(field_0x40);

    field_0x74[mSelectedFile] = param_0;
    field_0x80 = param_1;
    field_0x40->setFrame(field_0x74[mSelectedFile]);

    mpSelData[0]->getPanePtr()->animationTransform();
    mpSelData[1]->getPanePtr()->animationTransform();
    mpSelData[2]->getPanePtr()->animationTransform();
}

bool dMenu_save_c::selectDataMoveAnm() {
    if (field_0x74[mSelectedFile] != field_0x80) {
#if !TARGET_PC
        if (field_0x74[mSelectedFile] < field_0x80) {
            field_0x74[mSelectedFile] += 2;

            if (field_0x74[mSelectedFile] > field_0x80) {
                field_0x74[mSelectedFile] = field_0x80;
            }
        } else {
            field_0x74[mSelectedFile] -= 2;

            if (field_0x74[mSelectedFile] < field_0x80) {
                field_0x74[mSelectedFile] = field_0x80;
            }
        }

        field_0x40->setFrame(field_0x74[mSelectedFile]);
        for (int i = 0; i < 3; i++) {
            mpSelData[i]->getPanePtr()->animationTransform();
        }
#endif

        return false;
    } else {
        for (int i = 0; i < 3; i++) {
            mpSelData[i]->getPanePtr()->setAnimation((J2DAnmTransformKey*)NULL);
        }
        return true;
    }
}

void dMenu_save_c::yesnoMenuMoveAnmInitSet(int anmFrame, int frameMax, u8 param_2) {
    if (param_2 == 0 && field_0x9c == 0) {
        mYesNoCursor = CURSOR_NO;
        mYesNoPrevCursor = 1;
    }

    if (anmFrame == 2089) {
        ((J2DTextBox*)mpNoYesTxt[mYesNoCursor]->getPanePtr())
            ->setWhite(JUtility::TColor(255, 255, 255, 255));
        ((J2DTextBox*)mpNoYesTxt[mYesNoPrevCursor]->getPanePtr())
            ->setWhite(JUtility::TColor(150, 150, 150, 255));
    }

    mSelIcon->setAlphaRate(0.0f);
    mpNoYes[0]->getPanePtr()->setAnimation(field_0x48);
    mpNoYes[1]->getPanePtr()->setAnimation(field_0x48);
    mYesNoMoveAnmFrame = anmFrame;
    mYesNoMoveAnmMax = frameMax;

    field_0x48->setFrame(mYesNoMoveAnmFrame);
    mpNoYes[0]->getPanePtr()->animationTransform();
    mpNoYes[1]->getPanePtr()->animationTransform();
    field_0x9d = 1;
}

bool dMenu_save_c::yesnoMenuMoveAnm() {
    if (mYesNoMoveAnmFrame != mYesNoMoveAnmMax) {
#if !TARGET_PC
        if (mYesNoMoveAnmFrame < mYesNoMoveAnmMax) {
            mYesNoMoveAnmFrame += 2;

            if (mYesNoMoveAnmFrame > mYesNoMoveAnmMax) {
                mYesNoMoveAnmFrame = mYesNoMoveAnmMax;
            }
        } else {
            mYesNoMoveAnmFrame -= 2;

            if (mYesNoMoveAnmFrame < mYesNoMoveAnmMax) {
                mYesNoMoveAnmFrame = mYesNoMoveAnmMax;
            }
        }

        field_0x48->setFrame(mYesNoMoveAnmFrame);
        mpNoYes[0]->getPanePtr()->animationTransform();
        mpNoYes[1]->getPanePtr()->animationTransform();
#endif
        return false;
    } else {
        mpNoYes[0]->getPanePtr()->setAnimation((J2DAnmTransformKey*)NULL);
        mpNoYes[1]->getPanePtr()->setAnimation((J2DAnmTransformKey*)NULL);

        if (mYesNoMoveAnmFrame == 0x833 || mYesNoMoveAnmFrame == 0x8C9 IF_DUSK(|| mYesNoMoveAnmFrame == 0x847) ||
            mYesNoMoveAnmFrame == 0xBC1) {
            field_0x9c = 1;

            if (mYesNoCursor != 0xFF) {
                mNoYesBase[mYesNoCursor]->setAlpha(255);
                mNoYesGold[mYesNoCursor]->setAlpha(255);
                mNoYesGold2[mYesNoCursor]->setAlpha(255);
            }
        } else {
            field_0x9c = 0;

            if (mYesNoCursor != 0xFF) {
                mNoYesBase[mYesNoCursor]->setAlpha(0);
                mNoYesGold[mYesNoCursor]->setAlpha(0);
                mNoYesGold2[mYesNoCursor]->setAlpha(0);
            }
        }
        field_0x9d = 0;

        return true;
    }
}

bool dMenu_save_c::yesnoSelectMoveAnm(u8 param_0) {
    bool ret = false;
    bool var_r30 = true;
    if (mYesNoPrevCursor != 0xFF) {
        if (field_0x8c[mYesNoPrevCursor] != YnSelStartFrameTbl[mYesNoPrevCursor][param_0]) {
#if !TARGET_PC
            if (field_0x8c[mYesNoPrevCursor] < YnSelStartFrameTbl[mYesNoPrevCursor][param_0]) {
                field_0x8c[mYesNoPrevCursor] += 2;

                if (field_0x8c[mYesNoPrevCursor] > YnSelStartFrameTbl[mYesNoPrevCursor][param_0]) {
                    field_0x8c[mYesNoPrevCursor] = YnSelStartFrameTbl[mYesNoPrevCursor][param_0];
                }
            } else {
                field_0x8c[mYesNoPrevCursor] -= 2;

                if (field_0x8c[mYesNoPrevCursor] < YnSelStartFrameTbl[mYesNoPrevCursor][param_0]) {
                    field_0x8c[mYesNoPrevCursor] = YnSelStartFrameTbl[mYesNoPrevCursor][param_0];
                }
            }

            field_0x40->setFrame(field_0x8c[mYesNoPrevCursor]);
            mpNoYes[mYesNoPrevCursor]->getPanePtr()->animationTransform();
#endif
            var_r30 = false;
        }
    }

    bool var_r7 = true;
    if (mYesNoCursor != 0xFF) {
        if (field_0x8c[mYesNoCursor] != YnSelEndFrameTbl[mYesNoCursor][param_0]) {
#if !TARGET_PC
            if (field_0x8c[mYesNoCursor] < YnSelEndFrameTbl[mYesNoCursor][param_0]) {
                field_0x8c[mYesNoCursor] += 2;

                if (field_0x8c[mYesNoCursor] > YnSelEndFrameTbl[mYesNoCursor][param_0]) {
                    field_0x8c[mYesNoCursor] = YnSelEndFrameTbl[mYesNoCursor][param_0];
                }
            } else {
                field_0x8c[mYesNoCursor] -= 2;

                if (field_0x8c[mYesNoCursor] < YnSelEndFrameTbl[mYesNoCursor][param_0]) {
                    field_0x8c[mYesNoCursor] = YnSelEndFrameTbl[mYesNoCursor][param_0];
                }
            }

            field_0x44->setFrame(field_0x8c[mYesNoCursor]);
            mpNoYes[mYesNoCursor]->getPanePtr()->animationTransform();
#endif
            var_r7 = false;
        }
    }

    if (var_r30 == true && var_r7 == true) {
        if (mYesNoPrevCursor != 0xFF) {
            mpNoYes[mYesNoPrevCursor]->getPanePtr()->setAnimation((J2DAnmTransformKey*)NULL);
        }

        if (mYesNoCursor != 0xFF) {
            mpNoYes[mYesNoCursor]->getPanePtr()->setAnimation((J2DAnmTransformKey*)NULL);
        }
        ret = true;
    }

    return ret;
}

void dMenu_save_c::yesnoCursorShow() {
    if (mYesNoCursor != 0xFF) {
        ((J2DTextBox*)mpNoYesTxt[mYesNoCursor]->getPanePtr())
            ->setWhite(JUtility::TColor(255, 255, 255, 255));

        mNoYesBase[mYesNoCursor]->setAlpha(255);
        mNoYesGold[mYesNoCursor]->setAlpha(255);
        mNoYesGold2[mYesNoCursor]->setAlpha(255);

        Vec pos = mpNoYes[mYesNoCursor]->getGlobalVtxCenter(false, 0);
        mSelIcon->setPos(pos.x, pos.y, mpNoYes[mYesNoCursor]->getPanePtr(), true);
        mSelIcon->setAlphaRate(1.0f);

        mSelIcon->setParam(0.96f, 0.84f, 0.06f, 0.5f, 0.5f);
#if TARGET_PC
        tphdCursorOn(mSelIcon, mSaveSel.Scr, 2, mYesNoCursor);
#endif
    }
}

void dMenu_save_c::errorMoveAnmInitSet(int param_0, int param_1) {
    field_0xb4->setAnimation(field_0x4c);
    field_0xb8 = param_0;
    field_0xbc = param_1;
    field_0x4c->setFrame(field_0xb8);
    field_0xb4->animationTransform();
    field_0xd3 = 1;
}

bool dMenu_save_c::errorMoveAnm() {
    if (field_0xb8 != field_0xbc) {
#if !TARGET_PC
        if (field_0xb8 < field_0xbc) {
            field_0xb8 += 2;

            if (field_0xb8 > field_0xbc) {
                field_0xb8 = field_0xbc;
            }
        } else {
            field_0xb8 -= 2;

            if (field_0xb8 < field_0xbc) {
                field_0xb8 = field_0xbc;
            }
        }

        field_0x4c->setFrame(field_0xb8);
        field_0xb4->animationTransform();
#endif
        return 0;
    } else {
        field_0x4c->setFrame(field_0xbc);
        field_0xb4->animationTransform();
        field_0xb4->setAnimation((J2DAnmTransformKey*)NULL);

        if (field_0xbc == 2859) {
            field_0xd2 = 1;
        } else {
            field_0xd2 = 0;
        }
        field_0xd3 = 0;
        return 1;
    }
}

void dMenu_save_c::modoruTxtDispAnmInit(u8 param_0) {
    field_0x1a8 = param_0;
    if ((param_0 != 0 || mpBackTxt->getAlpha() != 0) &&
        (param_0 != 1 || mpBackTxt->getAlpha() != 255)) {
        mpBackTxt->alphaAnimeStart(0);
        mpBBtnIcon->alphaAnimeStart(0);
        return;
    }

    mpBackTxt->alphaAnimeStart(g_msHIO.mCharSwitchFrames);
    mpBBtnIcon->alphaAnimeStart(g_msHIO.mCharSwitchFrames);
}

bool dMenu_save_c::modoruTxtDispAnm() {
    bool txtAnmComplete;
    bool btnAnmComplete;

    if (field_0x1a8 != 0) {
        txtAnmComplete = mpBackTxt->alphaAnime(g_msHIO.mCharSwitchFrames, 0, 255, 0);
        btnAnmComplete = mpBBtnIcon->alphaAnime(g_msHIO.mCharSwitchFrames, 128, 255, 0);
    } else {
        txtAnmComplete = mpBackTxt->alphaAnime(g_msHIO.mCharSwitchFrames, 255, 0, 0);
        btnAnmComplete = mpBBtnIcon->alphaAnime(g_msHIO.mCharSwitchFrames, 255, 128, 0);
    }

    if (txtAnmComplete == true && btnAnmComplete == true) {
        return true;
    }

    return false;
}

void dMenu_save_c::ketteiTxtDispAnmInit(u8 param_0) {
    field_0x1a9 = param_0;
    if ((param_0 != 0 || mpConfirmTxt->getAlpha() != 0) &&
        (param_0 != 1 || mpConfirmTxt->getAlpha() != 255)) {
        mpConfirmTxt->alphaAnimeStart(0);
        mpABtnIcon->alphaAnimeStart(0);
        return;
    }

    mpConfirmTxt->alphaAnimeStart(g_msHIO.mCharSwitchFrames);
    mpABtnIcon->alphaAnimeStart(g_msHIO.mCharSwitchFrames);
}

bool dMenu_save_c::ketteiTxtDispAnm() {
    bool txtAnmComplete;
    bool btnAnmComplete;

    if (field_0x1a9 != 0) {
        txtAnmComplete = mpConfirmTxt->alphaAnime(g_msHIO.mCharSwitchFrames, 0, 255, 0);
        btnAnmComplete = mpABtnIcon->alphaAnime(g_msHIO.mCharSwitchFrames, 128, 255, 0);
    } else {
        txtAnmComplete = mpConfirmTxt->alphaAnime(g_msHIO.mCharSwitchFrames, 255, 0, 0);
        btnAnmComplete = mpABtnIcon->alphaAnime(g_msHIO.mCharSwitchFrames, 255, 128, 0);
    }

    if (txtAnmComplete == true && btnAnmComplete == true) {
        return true;
    }

    return false;
}

void dMenu_save_c::selectWakuAlpahAnmInit(u8 param_0, u8 param_1, u8 param_2, u8 param_3) {
    mpSelWakuMoyo[param_0]->alphaAnimeStart(0);
    mpSelWakuGold[param_0]->alphaAnimeStart(0);
    mpSelWakuGold2[param_0]->alphaAnimeStart(0);
    field_0x104[param_0] = param_1;
    field_0x107[param_0] = param_2;
    field_0x10a[param_0] = param_3;
}

bool dMenu_save_c::selectWakuAlpahAnm(u8 param_0) {
    bool anmComplete = false;
    bool moyoAnmComplete = mpSelWakuMoyo[param_0]->alphaAnime(
        field_0x10a[param_0], field_0x104[param_0], field_0x107[param_0], 0);
    bool goldAnmComplete = mpSelWakuGold[param_0]->alphaAnime(
        field_0x10a[param_0], field_0x104[param_0], field_0x107[param_0], 0);
    bool gold2AnmComplete = mpSelWakuGold2[param_0]->alphaAnime(
        field_0x10a[param_0], field_0x104[param_0], field_0x107[param_0], 0);

    if (moyoAnmComplete == true && goldAnmComplete == true && gold2AnmComplete == true) {
        anmComplete = true;
    }

    return anmComplete;
}

void dMenu_save_c::selFileCursorShow() {
    mpSelWakuMoyo[mSelectedFile]->getPanePtr()->scale(1.0f, 1.0f);
    mpSelWakuGold[mSelectedFile]->getPanePtr()->scale(1.0f, 1.0f);
    mpSelWakuGold2[mSelectedFile]->getPanePtr()->scale(1.0f, 1.0f);

    mpSelWakuMoyo[mSelectedFile]->setAlpha(255);
    mpSelWakuGold[mSelectedFile]->setAlpha(255);
    mpSelWakuGold2[mSelectedFile]->setAlpha(255);

    Vec pos = mpSelData[mSelectedFile]->getGlobalVtxCenter(false, 0);
    mSelIcon->setPos(pos.x, pos.y, mpSelData[mSelectedFile]->getPanePtr(), true);
    mSelIcon->setAlphaRate(1.0f);

    mSelIcon->setParam(0.96f, 0.94f, 0.03f, 0.7f, 0.7f);
#if TARGET_PC
    tphdCursorOn(mSelIcon, mSaveSel.Scr, 0, mSelectedFile);
#endif
}

void dMenu_save_c::yesnoWakuAlpahAnmInit(u8 yesnoIdx, u8 startAlpha, u8 endAlpha, u8 anmTimer) {
    if (yesnoIdx != 0xFF) {
        mNoYesBase[yesnoIdx]->alphaAnimeStart(0);
        mNoYesGold[yesnoIdx]->alphaAnimeStart(0);
        mNoYesGold2[yesnoIdx]->alphaAnimeStart(0);
        mNoYesWakuStartAlpha[yesnoIdx] = startAlpha;
        mNoYesWakuEndAlpha[yesnoIdx] = endAlpha;
        mNoYesWakuAnmTimer[yesnoIdx] = anmTimer;
        mpNoYesTxt[yesnoIdx]->colorAnimeStart(0);
    }
}

bool dMenu_save_c::yesnoWakuAlpahAnm(u8 yesnoIdx) {
    if (yesnoIdx == 0xFF) {
        return true;
    }

    bool anmComplete = false;
    bool baseAnmComplete = mNoYesBase[yesnoIdx]->alphaAnime(mNoYesWakuAnmTimer[yesnoIdx],
                                                            mNoYesWakuStartAlpha[yesnoIdx],
                                                            mNoYesWakuEndAlpha[yesnoIdx], 0);

    bool goldAnmComplete = mNoYesGold[yesnoIdx]->alphaAnime(mNoYesWakuAnmTimer[yesnoIdx],
                                                            mNoYesWakuStartAlpha[yesnoIdx],
                                                            mNoYesWakuEndAlpha[yesnoIdx], 0);

    bool gold2AnmComplete = mNoYesGold2[yesnoIdx]->alphaAnime(mNoYesWakuAnmTimer[yesnoIdx],
                                                              mNoYesWakuStartAlpha[yesnoIdx],
                                                              mNoYesWakuEndAlpha[yesnoIdx], 0);

    bool txtAnmComplete = mpNoYesTxt[yesnoIdx]->colorAnime(
        mNoYesWakuAnmTimer[yesnoIdx], mpNoYesTxt[yesnoIdx]->getInitBlack(),
        mpNoYesTxt[yesnoIdx]->getInitBlack(), JUtility::TColor(255, 255, 255, 255),
        JUtility::TColor(150, 150, 150, 255), 0);

    if (baseAnmComplete == true && goldAnmComplete == true && gold2AnmComplete == true &&
        txtAnmComplete == true) {
        anmComplete = true;
    }

    return anmComplete;
}

void dMenu_save_c::dataSave() {
    g_mDoMemCd_control.save(mSaveBuffer, sizeof(mSaveBuffer), 0);
}

void dMenu_save_c::setSaveData() {
    u8* save = mSaveBuffer;

    for (int i = 0; i < 3; i++) {
        BOOL checksumTest = mDoMemCdRWm_TestCheckSumGameData(save);

        int saveStatus = mFileInfo[i]->setSaveData((dSv_save_c*)save, checksumTest, i);
        if (saveStatus == -1) {
            field_0x1ad[i] = 1;
            field_0x1aa[i] = 0;
        } else {
            field_0x1aa[i] = saveStatus;
            field_0x1ad[i] = 0;

            if ((dComIfGs_getNewFile() & 1 || !(dComIfGs_getNewFile() & 0x80)) &&
                field_0x1aa[i] == 2) {
                field_0x1aa[i] = 1;
            }
        }

        if (field_0x1ad[i] != 0 || field_0x1aa[i] == 1) {
            mpDataBase[i]->setAlpha(0);
            mpNoDataBase[i]->setAlpha(255);
        } else {
            mpDataBase[i]->setAlpha(255);
            mpNoDataBase[i]->setAlpha(0);
        }

        if (field_0x1aa[i] == 2) {
            field_0x1aa[i] = 1;
        }

        save += QUEST_LOG_SIZE;
    }
}

void dMenu_save_c::setInitSaveData() {
    for (int i = 0; i < 3; i++) {
        dComIfGs_setInitDataToCard(mSaveBuffer, i);
        mDoMemCdRWm_SetCheckSumGameData(mSaveBuffer, i);
    }
}

void dMenu_save_c::_draw() {
    if (field_0x21a1 == 0 && mpScrnExplain != NULL) {
        mpScrnExplain->draw((J2DOrthoGraph*)dComIfGp_getCurrentGrafPort());
    }
}

#if TARGET_PC
void dMenu_save_c::menuSaveWide() {
    if (dusk::tphd::hd_ui(dusk::tphd::Ui::Save)) {
        menuSaveRevo();
        return;
    }
    mSaveSel.Scr->scale(mDoGph_gInf_c::hudAspectScaleUp, 1.0f);
    mSaveSel.Scr->translate(mDoGph_gInf_c::getSafeMinXF(), 0.0f);

    mSaveSel.Scr->search(MULTI_CHAR('t_for'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('t_for1'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);

    mSaveSel.Scr->search(MULTI_CHAR('w_btn_n'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);

    mSaveSel.Scr->search(MULTI_CHAR('w_n_bk00'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('w_n_bk01'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('w_n_bk02'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);

    mSaveSel.Scr->search(MULTI_CHAR('w_dat_i0'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('w_dat_i1'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('w_dat_i2'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);

    mSaveSel.Scr->search(MULTI_CHAR('w_no_t'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('f_no_t'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('w_yes_t'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('f_yes_t'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);

    // Spirals
    mSaveSel.Scr->search(MULTI_CHAR('w_uzu00'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('w_uzu01'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('w_uzu02'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('w_uzu03'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('w_uzu04'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('w_uzu05'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('w_uzu06'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('w_uzu07'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('w_uzu08'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    mSaveSel.Scr->search(MULTI_CHAR('w_uzu09'))->scale(mDoGph_gInf_c::hudAspectScaleDown, 1.0f);
    
    if (mSelIcon) {
        mSelIcon->refreshAspectScale(mDoGph_gInf_c::hudAspectScaleUp);
    }

    if (dusk::tphd::hd_ui(dusk::tphd::Ui::Save)) {
        mSaveSel.Scr->search(MULTI_CHAR('w_sel_03'))->hide();
        mSaveSel.Scr->search(MULTI_CHAR('w_sel_04'))->hide();
        mSaveSel.Scr->search(MULTI_CHAR('w_btn_n'))->hide();
    }
}

void dMenu_save_c::presentLayoutAnims() {
    if (mWarning != NULL) {
        mWarning->presentAnims();
    }

    dusk::vdt::present_toward(mDataBaseMoveAnmFrame, (f32)mDataBaseMoveFrameMax, field_0x40, mpSelectMoveBase != NULL ? mpSelectMoveBase->getPanePtr() : NULL);

    bool sharedSel = true;
    for (int i = 0; i < 3; i++) {
        J2DPane* pane = mpSelData[i] != NULL ? mpSelData[i]->getPanePtr() : NULL;
        if (pane == NULL || pane->mTransform != field_0x40) {
            sharedSel = false;
            break;
        }
    }
    if (sharedSel && mSelectedFile != 0xFF) {
        dusk::vdt::present_toward(field_0x74[mSelectedFile], (f32)field_0x80, field_0x40);
        for (int i = 0; i < 3; i++) {
            mpSelData[i]->getPanePtr()->animationTransform();
        }
    } else {
        for (int i = 0; i < 3; i++) {
            J2DPane* pane = mpSelData[i] != NULL ? mpSelData[i]->getPanePtr() : NULL;
            dusk::vdt::present_selected(field_0x74[i], pane, field_0x40, (f32)SelEndFrameTbl[i],
                                        field_0x44, (f32)SelStartFrameTbl[i]);
        }
    }

    if (mYesNoMoveAnmFrame != mYesNoMoveAnmMax) {
        dusk::vdt::present_shared(mYesNoMoveAnmFrame, (f32)mYesNoMoveAnmMax, field_0x48,
                                  {mpNoYes[0] != NULL ? mpNoYes[0]->getPanePtr() : NULL,
                                   mpNoYes[1] != NULL ? mpNoYes[1]->getPanePtr() : NULL});
    }

    for (int i = 0; i < 2; i++) {
        J2DPane* pane = mpNoYes[i] != NULL ? mpNoYes[i]->getPanePtr() : NULL;
        dusk::vdt::present_selected(field_0x8c[i], pane, field_0x40, (f32)YnSelStartFrameTbl[i][mYesNoSelAnmCol],
                                    field_0x44, (f32)YnSelEndFrameTbl[i][mYesNoSelAnmCol]);
    }

    dusk::vdt::present_toward(field_0xb8, (f32)field_0xbc, field_0x4c, field_0xb4);

    for (int i = 0; i < 3; ++i) {
        mpBookWaku[i]->presentAnime();
        mpSelWakuMoyo[i]->presentAnime();
        mpSelWakuGold[i]->presentAnime();
        mpSelWakuGold2[i]->presentAnime();
    }
    for (int i = 0; i < 2; ++i) {
        mNoYesBase[i]->presentAnime();
        mNoYesGold[i]->presentAnime();
        mNoYesGold2[i]->presentAnime();
        mpNoYesTxt[i]->presentAnime();
        mpErrTxtPane[i]->presentAlphaAnime();
        mpHeaderTxtPane[i]->presentAlphaAnime();
    }
    mpBBtnIcon->presentAlphaAnime();
    mpABtnIcon->presentAlphaAnime();
    mpBackTxt->presentAlphaAnime();
    mpConfirmTxt->presentAlphaAnime();
}
#endif

void dMenu_save_c::_draw2() {
#if TARGET_PC
    if (mDisplayMenu && dusk::game_clock::is_presentation_frame()) {
        saveSelAnm();
        presentLayoutAnims();
        menuSaveWide();
    }
#endif

    if (field_0x21a1 == 0) {
        if (mpScrnExplain != NULL) {
            dComIfGd_set2DOpa(&mMenuSaveExplain);
        }

        if (mDisplayMenu) {
            dComIfGd_set2DOpa(&mSaveSel);
#if TARGET_PC
            if (s_tphdHearts.visible) {
                dComIfGd_set2DOpa(&s_tphdHeartsDlst);
            }
            if (s_tphdRecord.visible) {
                dComIfGd_set2DOpa(&s_tphdRecordDlst);
            }
            if (s_tphdRecSession != NULL) {
                dComIfGd_set2DOpa(&s_tphdRecSessionDlst);
            }
#endif

            for (int i = 0; i < 3; i++) {
                mFileInfo[i]->_draw();
            }
            dComIfGd_set2DOpa(mSelIcon);
#if TARGET_PC
            tphdSaveUpdate();
#endif
        }

        if (mWarning != NULL) {
            mWarning->_draw();
        }
    }
}

void dDlst_MenuSaveExplain_c::draw() {
    mpScrn->draw((J2DOrthoGraph*)dComIfGp_getCurrentGrafPort());
}


void dDlst_MenuSave_c::draw() {
#if TARGET_PC
    if (dusk::tphd::hd_ui(dusk::tphd::Ui::Save) && !s_tphdGameOverMode) {
        // The Wii U save select fills its 16:9 box; the window margins around it stay black.
        // Not in the game over (mode 3): the Wii U draws it on top of the "GAME OVER" screen
        // (0x0294e8b0 draws dgo_screen_c, then the save menu), whose w_mg_n / w_dmbas0 / w_dmhibi
        // backgrounds 0x02a05e68 hides.
        dusk::tphd::fillCanvasBox(mDoGph_gInf_c::getMinXF(), mDoGph_gInf_c::getMinYF(), mDoGph_gInf_c::getWidthF(),
                   mDoGph_gInf_c::getHeightF(), JUtility::TColor(0, 0, 0, 255));
    }
#endif
    Scr->draw(0.0f, 0.0f, dComIfGp_getCurrentGrafPort());
}

#if TARGET_PC
// ---- TPHD (Wii U) save select ---------------------------------------------------------------
// RPX dMenu_save_c: screen set 0x02a033b4, save select 0x02a0afb0 / move 0x02a0b75c. The Wii U
// keeps the GC flow for the three quest logs and adds "Manual" (w_sel_03, electronic manual, not
// ported: hidden) and "Return to Title" (w_sel_04, centred here since Manual is gone), the A / B
// captions of zelda_file_select_icon_parts_revo.blo and the selected glow (w_go_g00..04).
namespace {
void tphdSaveRelease() {
    if (s_tphdExitPane != NULL) {
        JKR_DELETE(s_tphdExitPane);
        s_tphdExitPane = NULL;
    }
    s_tphdExitSel = false;
    s_tphdExitConfirm = false;
    s_tphdExitPhase = 0;
}
}  // namespace

void dMenu_save_c::tphdSaveScreenSet() {
    s_tphdGameOverMode = false;
    s_tphdExitSel = false;
    s_tphdExitConfirm = false;
    s_tphdExitPhase = 0;
    for (int i = 0; i < 5; i++) {
        s_tphdGlow[i] = 0.0f;
    }
    if (!dusk::tphd::hd_ui(dusk::tphd::Ui::Save)) {
        return;
    }
    if (s_tphdExitPane != NULL) {
        JKR_DELETE(s_tphdExitPane);
        s_tphdExitPane = NULL;
    }
    if (mSaveSel.Scr->search(MULTI_CHAR('w_sel_04')) != NULL) {
        s_tphdExitPane = JKR_NEW CPaneMgr(mSaveSel.Scr, MULTI_CHAR('w_sel_04'), 0, NULL);
    }
    // "Return to Title" caption (Wii U 0x02a033b4): w_exit_t (Japanese, 23 pt char 3) / f_exit_t
    // (others, 21 pt char 1), message font, message 0x154.
    const bool jp = dusk::version::isRegionJpn();
    J2DPane* exitTxt = mSaveSel.Scr->search(jp ? MULTI_CHAR('w_exit_t') : MULTI_CHAR('f_exit_t'));
    if (J2DPane* other = mSaveSel.Scr->search(jp ? MULTI_CHAR('f_exit_t') : MULTI_CHAR('w_exit_t'))) {
        other->hide();
    }
    if (exitTxt != NULL && exitTxt->getTypeID() == 19) {
        J2DTextBox* tb = static_cast<J2DTextBox*>(exitTxt);
        tb->setFont(mSaveSel.font[0]);
        char buf[64];
        fopMsgM_messageGet(buf, 0x154);
        tb->setString(64, "");
        tb->setString(buf);
    }
    // Wii U: GC_btn_n hidden, the A / B bar of the GC layout is replaced by the icon parts.
    for (u64 tag : {MULTI_CHAR('GC_btn_n'), MULTI_CHAR('w_btn_n')}) {
        if (J2DPane* p = mSaveSel.Scr->search(tag)) {
            p->hide();
        }
    }
    if (s_tphdSaveIcon.mpScr == NULL &&
        JKRGetNameResource("zelda_file_select_icon_parts_revo.blo", mpArchive) != NULL)
    {
        J2DScreen* scr = JKR_NEW J2DScreen();
        scr->setPriority("zelda_file_select_icon_parts_revo.blo", 0x20000, mpArchive);
        dusk::tphd::setupRevoButtonText(scr);
        s_tphdSaveIcon.mpScr = scr;
        s_tphdSaveIconA = 0xFFFF;
        s_tphdSaveIconB = 0xFFFF;
    }
}

void dMenu_save_c::menuSaveRevo() {
    const f32 sx = dusk::tphd::subscreenScaleX();
    const f32 invSx = dusk::tphd::wiiuTvN43();
    const f32 minX = dusk::tphd::revoMinX();
    mSaveSel.Scr->scale(sx, 1.0f);
    mSaveSel.Scr->translate(minX, 0.0f);
    dusk::tphd::applyN43(mSaveSel.Scr, invSx, false, true);
    if (J2DPane* p = mSaveSel.Scr->search(MULTI_CHAR('w_sel_03'))) {
        p->hide();
    }
    if (J2DPane* p = mSaveSel.Scr->search(MULTI_CHAR('w_btn_n'))) {
        p->hide();
    }
    // Yes / No / Return to Title / Manual texts are 'n_43' in the HD blo: the Wii U J2DPane::draw
    // keeps them 1:1 under the stretched screen (Wii U capture: "Return to Title" is 188 px wide
    // at 1080p, 1 / sx of the stretched text). A pane scale does not reach the glyphs of these
    // boxes here, so the glyph width and the character spacing are squeezed instead (once, from
    // the blo values).
    static const u64 l_n43Text[8] = {MULTI_CHAR('f_no_t'),   MULTI_CHAR('f_yes_t'),
                                     MULTI_CHAR('w_no_t'),   MULTI_CHAR('w_yes_t'),
                                     MULTI_CHAR('f_exit_t'), MULTI_CHAR('w_exit_t'),
                                     MULTI_CHAR('f_eman_t'), MULTI_CHAR('w_eman_t')};
    // The yes / no buttons (w_no_n / w_yes_n) are also scaled by their bck; the Wii U 'n_43' rule
    // keeps the text 1:1 whatever the parents do, so their X scale is compensated too (per frame).
    static J2DTextBox* s_squeezed[8] = {};
    static f32 s_origW[8];
    static f32 s_origSpace[8];
    for (int i = 0; i < 8; i++) {
        J2DPane* p = mSaveSel.Scr->search(l_n43Text[i]);
        if (p == NULL || p->getTypeID() != 19) {
            continue;
        }
        J2DTextBox* tb = static_cast<J2DTextBox*>(p);
        tb->scale(1.0f, tb->getScaleY());
        J2DTextBox::TFontSize size;
        tb->getFontSize(size);
        if (s_squeezed[i] != tb) {
            s_squeezed[i] = tb;
            s_origW[i] = size.mSizeX;
            s_origSpace[i] = tb->getCharSpace();
        }
        // Glyph aspect on screen = fontW * glbScaleX / (fontH * glbScaleY). The Wii U keeps it at
        // the layout aspect times invSx * sx (TV 'n_43' squeeze), whatever the parents and the
        // root stretch do; the global matrix of the previous draw gives our current scales.
        MtxP m = tb->getGlbMtx();
        const f32 glbSx = std::sqrt(m[0][0] * m[0][0] + m[1][0] * m[1][0]);
        const f32 glbSy = std::sqrt(m[0][1] * m[0][1] + m[1][1] * m[1][1]);
        f32 k = invSx;  // first frame: only the root stretch is known
        if (glbSx > 0.0001f && glbSy > 0.0001f) {
            k = (invSx * sx) * glbSy / glbSx;
        }
        tb->setFontSize(s_origW[i] * k, size.mSizeY);
        tb->setCharSpace(s_origSpace[i] * k);
    }
    // Only "Return to Title" is left on the bottom row (the electronic manual w_sel_03 is not
    // ported). Its button art w_go_g04 (b=0, -66..104 around the 145 wide w_sel_04 in the HD blo)
    // is not centred on the pane: the RPX places w_sel_04 only through the shared bck
    // (0x02a06fb0), whose tracks we cannot read reliably. Estimate: centre the art horizontally
    // on the layout centre (304), like the quest logs, from the vertices of the last draw.
    J2DPane* exitBtn = mSaveSel.Scr->search(MULTI_CHAR('w_sel_04'));
    J2DPane* exitArt = mSaveSel.Scr->search(MULTI_CHAR('w_go_g04'));
    if (exitBtn != NULL && exitArt != NULL) {
        exitBtn->show();
        const Vec v0 = exitArt->getGlbVtx(0);
        const Vec v3 = exitArt->getGlbVtx(3);
        const f32 drawnCentre = (v0.x + v3.x) * 0.5f;
        const f32 target = dusk::tphd::revoMinX() + 304.0f * sx;
        if (v3.x > v0.x && std::fabs(drawnCentre - target) > 0.01f) {
            exitBtn->translate(exitBtn->getTranslateX() + (target - drawnCentre) / sx,
                               exitBtn->getTranslateY());
        }
    }
    if (mSelIcon != NULL) {
        mSelIcon->refreshAspectScale(1.0f);
        mSelIcon->setRevoTrack(sx, minX);
    }
}

void dMenu_save_c::tphdSaveUpdate() {
    if (!dusk::tphd::hd_ui(dusk::tphd::Ui::Save)) {
        return;
    }
    const bool selecting = mMenuProc == PROC_SAVE_SELECT || mMenuProc == PROC_SAVE_SELECT_MOVE_ANM;
    const bool yesNo = mMenuProc == PROC_SAVE_YES_NO_SELECT;
    // Selected glow (w_go_g00..04): the current entry fades in, the others out.
    int target = s_tphdExitSel ? 4 : (mSelectedFile < 3 ? mSelectedFile : -1);
    static const u64 kGlow[5] = {MULTI_CHAR('w_go_g00'), MULTI_CHAR('w_go_g01'),
                                 MULTI_CHAR('w_go_g02'), MULTI_CHAR('w_go_g03'),
                                 MULTI_CHAR('w_go_g04')};
    const bool tick = dusk::game_clock::is_sim_frame();
    for (int i = 0; i < 5; i++) {
        J2DPane* g = mSaveSel.Scr->search(kGlow[i]);
        if (g == NULL) {
            continue;
        }
        const f32 want = (i == target) ? 255.0f : 0.0f;
        if (tick) {
            const f32 step = 255.0f / 5.0f;
            if (s_tphdGlow[i] < want) {
                s_tphdGlow[i] = std::min(want, s_tphdGlow[i] + step);
            } else if (s_tphdGlow[i] > want) {
                s_tphdGlow[i] = std::max(want, s_tphdGlow[i] - step);
            }
        }
        g->setAlpha(static_cast<u8>(s_tphdGlow[i]));
    }
    tphdExitVisible((mMenuProc == PROC_SAVE_SELECT || mMenuProc == PROC_SAVE_SELECT_MOVE_ANM ||
                     mMenuProc == PROC_OPEN_SAVE_SELECT3) && !s_tphdExitConfirm &&
                        s_tphdExitPhase != 1,
                    tick);
    // A / B captions (top right).
    if (s_tphdSaveIcon.mpScr != NULL) {
        // RPX: A / B captions (0x02a056a0, 0x02a0575c) are switched on with the log list and off
        // only when the save starts (0x02a0c490) or an error box opens (0x02a0da24): moving
        // between the logs or the yes / no buttons keeps them (no flicker).
        const bool captions = selecting || yesNo || mMenuProc == PROC_OPEN_SAVE_SELECT3 ||
                              mMenuProc == PROC_SELECT_DATA_OPEN_MOVE ||
                              mMenuProc == PROC_YES_NO_CURSOR_MOVE_ANM ||
                              mMenuProc == PROC_SAVE_YES_NO_CANCEL_MOVE;
        u16 aMsg = captions ? 0x40C : 0;
        u16 bMsg = captions ? 0x3F9 : 0;
        if (s_tphdCapOverride) {
            aMsg = s_tphdCapA;
            bMsg = s_tphdCapB;
        }
        // Game over: 0x02a05e68 calls 0x02a05890(0) -> 0x02a0575c(0), which empties the B text and
        // sets the B badge white colour to 0x808080 (greyed), as in the Wii U capture.
        const bool keepLit = !s_tphdGameOverMode;
        if (aMsg != s_tphdSaveIconA) {
            dusk::tphd::setRevoButtonText(s_tphdSaveIcon.mpScr, aMsg, true, keepLit);
            s_tphdSaveIconA = aMsg;
        }
        if (bMsg != s_tphdSaveIconB) {
            dusk::tphd::setRevoButtonText(s_tphdSaveIcon.mpScr, bMsg, false, keepLit);
            s_tphdSaveIconB = bMsg;
        }
        dComIfGd_set2DOpaTop(&s_tphdSaveIcon);
    }
}

// Wii U (0x02a06fb0 and friends) animates the five entries w_sel_00..04 with the same bck, so
// "Return to Title" leaves together with the quest logs whenever the yes / no windows or the
// open log are shown. Here it fades (the bck of that pane is not reproduced).
static void tphdExitVisible(bool visible, bool tick) {
    static f32 s_alpha = 0.0f;
    if (s_tphdExitPane == NULL) {
        return;
    }
    const f32 want = visible ? 255.0f : 0.0f;
    if (tick) {
        const f32 step = 255.0f / 5.0f;
        if (s_alpha < want) {
            s_alpha = std::min(want, s_alpha + step);
        } else if (s_alpha > want) {
            s_alpha = std::max(want, s_alpha - step);
        }
    }
    J2DPane* pane = s_tphdExitPane->getPanePtr();
    pane->setAlpha(static_cast<u8>(s_alpha));
    // The children of w_sel_04 do not all inherit the alpha: hide the button once faded out.
    if (s_alpha <= 0.0f) {
        pane->hide();
    } else {
        pane->show();
    }
}

// Wii U save cursor (0x02a07fbc slots / Return to Title, 0x02a07950 yes / no, screen set
// 0x02a033b4): the corner box is put on the glow picture w_go_g00..04 (slots, Return to Title) or
// on w_no_n / w_yes_n, at the pane centre + (-1.5, -1.5), with setParam
//   slots  0.82 0.70 0.03 0.70 0.70   (DAT_10098104 / 10097fd0 / 10097fcc)
//   exit   0.78 0.53 0.07 0.70 0.70   (DAT_10098108 / 1009810c / 10098100)
//   yes/no 0.98 0.84 0.07 0.70 0.70   (DAT_100980f8 / 100980fc / 10098100)
static bool tphdCursorOn(dSelect_cursor_c* cur, J2DScreen* scr, int kind, int idx) {
    if (!dusk::tphd::hd_ui(dusk::tphd::Ui::Save) || cur == NULL || scr == NULL || idx < 0) {
        return false;
    }
    static const u64 kGlowTag[5] = {MULTI_CHAR('w_go_g00'), MULTI_CHAR('w_go_g01'),
                                    MULTI_CHAR('w_go_g02'), MULTI_CHAR('w_go_g03'),
                                    MULTI_CHAR('w_go_g04')};
    J2DPane* pane = NULL;
    if (kind == 2) {
        if (idx > 1) {
            return false;
        }
        pane = scr->search(idx == 0 ? MULTI_CHAR('w_no_n') : MULTI_CHAR('w_yes_n'));
    } else if (idx < 5) {
        pane = scr->search(kGlowTag[idx]);
    }
    if (pane == NULL) {
        return false;
    }
    const Vec v0 = pane->getGlbVtx(0);
    const Vec v3 = pane->getGlbVtx(3);
    cur->setPos((v0.x + v3.x) * 0.5f, (v0.y + v3.y) * 0.5f, pane, true);
    cur->setTrackOffset(-1.5f, -1.5f);
    if (kind == 2) {
        cur->setParam(0.98f, 0.84f, 0.07f, 0.70f, 0.70f);
    } else if (kind == 1) {
        cur->setParam(0.78f, 0.53f, 0.07f, 0.70f, 0.70f);
    } else {
        cur->setParam(0.82f, 0.70f, 0.03f, 0.70f, 0.70f);
    }
    return true;
}

static void tphdExitCursor(dSelect_cursor_c* cur, J2DScreen* scr) {
    if (s_tphdExitPane == NULL || cur == NULL) {
        return;
    }
    if (!tphdCursorOn(cur, scr, 1, 4)) {
        Vec pos = s_tphdExitPane->getGlobalVtxCenter(false, 0);
        cur->setPos(pos.x, pos.y, s_tphdExitPane->getPanePtr(), true);
        cur->setParam(1.02f, 0.94f, 0.06f, 0.5f, 0.5f);
    }
    cur->setAlphaRate(1.0f);
}

// Wii U save select input (0x02a0afb0): down from the last log goes to "Return to Title", up
// comes back; A there asks the question 0x494 with the yes / no window.
bool dMenu_save_c::tphdSaveSelect() {
    if (!dusk::tphd::hd_ui(dusk::tphd::Ui::Save)) {
        return false;
    }
    if (s_tphdExitPhase == 1) {
        const bool hdr = headerTxtChangeAnm();
        const bool yn = yesnoMenuMoveAnm();
        if (hdr && yn) {
            s_tphdExitPhase = 0;
            yesnoCursorShow();
            mMenuProc = PROC_SAVE_YES_NO_SELECT;
        }
        return true;
    }
    if (s_tphdExitPhase == 2) {
        const bool hdr = headerTxtChangeAnm();
        const bool yn = yesnoMenuMoveAnm();
        if (hdr && yn) {
            s_tphdExitPhase = 0;
            tphdExitCursor(mSelIcon, mSaveSel.Scr);
        }
        return true;
    }
    if (!s_tphdExitSel) {
        return false;  // the logs use the GC input (saveSelect), which also leads here
    }
    stick->checkTrigger();
    tphdExitCursor(mSelIcon, mSaveSel.Scr);
    if (mDoCPd_c::getTrigA(PAD_1)) {
        mDoAud_seStart(Z2SE_SY_CURSOR_OK, NULL, 0, 0);
        mSelIcon->setAlphaRate(0.0f);
        s_tphdExitConfirm = true;
        headerTxtSet(0x494);
        yesnoMenuMoveAnmInitSet(2089, 2099, 0);
        s_tphdExitPhase = 1;
    } else if (mDoCPd_c::getTrigB(PAD_1)) {
        s_tphdExitSel = false;
        mSelectedFile = 2;
        closeSelect();
    } else if (stick->checkUpTrigger()) {
        mDoAud_seStart(Z2SE_FILE_SELECT_CURSOR, NULL, 0, 0);
        s_tphdExitSel = false;
        mLastSelFile = 0xFF;
        mSelectedFile = 2;
        mSelIcon->setAlphaRate(0.0f);
        dataSelectAnmSet();
        mMenuProc = PROC_SAVE_SELECT_MOVE_ANM;
    }
    return true;
}

void dMenu_save_c::tphdExitCancel() {
    mDoAud_seStart(Z2SE_SY_CURSOR_CANCEL, NULL, 0, 0);
    mSelIcon->setAlphaRate(0.0f);
    s_tphdExitConfirm = false;
    headerTxtSet(0x4CA);  // Save to which quest log?
    yesnoMenuMoveAnmInitSet(2099, 2089, 0);
    s_tphdExitPhase = 2;
    mMenuProc = PROC_SAVE_SELECT;
}
#endif
