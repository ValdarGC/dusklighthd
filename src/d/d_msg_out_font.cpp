#include "d/dolzel.h" // IWYU pragma: keep
#include <unordered_map>

#include "JSystem/J2DGraph/J2DTextBox.h"
#include "JSystem/JUtility/JUTTexture.h"
#include "d/d_meter2_info.h"
#include "d/d_msg_object.h"
#include "d/d_msg_out_font.h"
#include "f_op/f_op_msg_mng.h"

#if TARGET_PC
#include "dusk/interp/user_interface.h"
#include "dusk/version.hpp"
#endif
#include "dusk/interp/frame_interpolation.h"
#include "dusk/settings.h"
extern JKRArchive* g_tphdMain2DRevoArchive;

COutFontSet_c::COutFontSet_c() {
    initialize();
}

COutFontSet_c::~COutFontSet_c() {}

void COutFontSet_c::initialize() {
    mpTextBoxPtr = NULL;
    mPosX = 0.0f;
    mPosY = 0.0f;
    mSizeX = 1.0f;
    mSizeY = 1.0f;
    mAlpha = 255;
    mType = OUTFONT_TYPE_NONE;
}

void COutFontSet_c::drawFont(J2DTextBox* i_textbox, u8 i_type, f32 i_posX, f32 i_posY, f32 i_sizeX,
                             f32 i_sizeY, u32 i_color, u8 i_alpha) {
    mpTextBoxPtr = i_textbox;
    mPosX = i_posX;
    mPosY = i_posY;
    mSizeX = i_sizeX;
    mSizeY = i_sizeY;
    mAlpha = i_alpha;
    mColor = i_color;
    mType = i_type;
}

#if TARGET_PC
namespace {
struct OutFontExtra {
    J2DPicture* pane[OUTFONT_PANE_NUM - 70] = {};
    f32 blend[OUTFONT_PANE_NUM - 70] = {};
};
std::unordered_map<const COutFont_c*, OutFontExtra>& outFontExtras() {
    static std::unordered_map<const COutFont_c*, OutFontExtra> s_map;
    return s_map;
}
}  // namespace

J2DPicture*& COutFont_c::paneRef(int i_no) {
    return i_no < 70 ? mpPane[i_no] : outFontExtras()[this].pane[i_no - 70];
}

f32& COutFont_c::blendRef(int i_no) {
    return i_no < 70 ? field_0x1b4[i_no] : outFontExtras()[this].blend[i_no - 70];
}
#endif

COutFont_c::COutFont_c(u8 param_0) {
    field_0x242 = param_0;

    for (int i = 0; i < 35; i++) {
        mpOfs[i] = JKR_NEW COutFontSet_c();
    }

    for (int i = 0; i < OUTFONT_PANE_NUM; i++) {
        DUSK_IF_ELSE(paneRef(i), mpPane[i]) = NULL;
        DUSK_IF_ELSE(blendRef(i), field_0x1b4[i]) = 0;
    }

    mAlphaRatio = 0.0f;
    field_0x1b0 = 1.0f;
    field_0x1ac = 1.0f;
    field_0x240 = 0;
    mRupeeColor = 0;
}

COutFont_c::~COutFont_c() {
    for (int i = 0; i < 35; i++) {
        JKR_DELETE(mpOfs[i]);
        mpOfs[i] = NULL;
    }

    if (field_0x240) {
        field_0x240 = 0;

        for (int i = 0; i < OUTFONT_PANE_NUM; i++) {
            if (DUSK_IF_ELSE(paneRef(i), mpPane[i]) != NULL) {
                JKR_DELETE(DUSK_IF_ELSE(paneRef(i), mpPane[i]));
                DUSK_IF_ELSE(paneRef(i), mpPane[i]) = NULL;
            }
        }
    }
#if TARGET_PC
    outFontExtras().erase(this);
#endif

    if (dComIfGp_getExpHeap2D() == NULL) {
        dComIfGp_getItemIconArchive()->removeResourceAll();
    }
}

void COutFont_c::setPane(J2DPicture* i_pic) {
    for (int i = 0; i < OUTFONT_PANE_NUM; i++) {
        DUSK_IF_ELSE(paneRef(i), mpPane[i]) = i_pic;
        i_pic++;
    }

    field_0x240 = false;
}

void COutFont_c::createPane() {
    ResTIMG* img;

    for (int i = 0; i < OUTFONT_PANE_NUM; i++) {
#if TARGET_PC
        // The Wii U icons 70..77 only exist in the TPHD main2DR archive.
        if (i >= 70 && !dusk::tphd_active()) {
            DUSK_IF_ELSE(paneRef(i), mpPane[i]) = NULL;
            continue;
        }
#endif
        const char* btiName = getBtiName(i);
        if (i == 41) {
            img = (ResTIMG*)dComIfGp_getItemIconArchive()->getResource('TIMG', btiName);
        } else {
            img = NULL;
            if (dusk::tphd_active() && g_tphdMain2DRevoArchive != NULL) {
                img = (ResTIMG*)g_tphdMain2DRevoArchive->getResource('TIMG', btiName);
            }
            if (img == NULL) {
                img = (ResTIMG*)dComIfGp_getMain2DArchive()->getResource('TIMG', btiName);
            }
        }

        DUSK_IF_ELSE(paneRef(i), mpPane[i]) = JKR_NEW J2DPicture(img);
        switch (i) {
        case 0:
            if (!dusk::tphd_active()) {
                DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(255, 255, 255, 0),
                                         JUtility::TColor(98, 163, 46, 255));
            }
            break;
        case 1:
            if (!dusk::tphd_active()) {
                DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(255, 255, 255, 0),
                                         JUtility::TColor(200, 39, 39, 255));
            }
            break;
        case 2:
            if (!dusk::tphd_active()) {
                DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                         JUtility::TColor(255, 200, 50, 255));
            }
            break;
        case 3:
        case 4:
        case 5:
        case 6:
        case 8:
            if (!dusk::tphd_active()) {
                if (field_0x242 == 0x1) {
                    DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(255, 255, 255, 0),
                                             JUtility::TColor(120, 120, 120, 255));
                } else {
                    DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                             JUtility::TColor(200, 200, 200, 255));
                }
            }
            break;
        case 7:
            if (!dusk::tphd_active()) {
                DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(255, 255, 255, 0),
                                         JUtility::TColor(80, 70, 165, 255));
            }
            break;
        case 9:
        case 0xe:
        case 0xf:
        case 0x10:
        case 0x11:
        case 0x12:
        case 0x13:
            if (dusk::tphd_active()) {
                img = NULL;
                if (g_tphdMain2DRevoArchive != NULL) {
                    img = (ResTIMG*)g_tphdMain2DRevoArchive->getResource('TIMG', "font_48_02.bti");
                }
                if (img == NULL) {
                    img = (ResTIMG*)dComIfGp_getMain2DArchive()->getResource('TIMG', "font_48_02.bti");
                }
                if (img != NULL) {
                    DUSK_IF_ELSE(paneRef(i), mpPane[i])->append(img, 1.0f);
                    DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlendRatio(1.0f, 0.0f);
                }
            } else {
                img = (ResTIMG*)dComIfGp_getMain2DArchive()->getResource('TIMG', "font_07_02.bti");
                DUSK_IF_ELSE(paneRef(i), mpPane[i])->append(img, 1.0f);
                DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlendRatio(1.0f, 0.0f);
                DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                         JUtility::TColor(200, 200, 200, 255));
            }
            break;
        case 0x14:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(220, 50, 50, 255));
            break;
        case 0x15:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 200, 50, 255));
            break;
        case 0x16:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 100, 0, 255));
            break;
        case 0x17:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(0, 255, 180, 255));
            break;
        case 0x18:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 255, 255, 255));
            break;
        case 0x19:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(170, 255, 255, 255));
            break;
        case 0x1a:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 255, 0),
                                     JUtility::TColor(30, 50, 120, 255));
            break;
        case 0x1b:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 50, 50, 255));
            break;
        case 0x1c:
        case 0x2b:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 255, 255, 255));
            break;
        case 0x2a:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0), JUtility::TColor(0, 0, 0, 255));
            break;
        case 0x1d:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 80, 80, 255));
            break;
        case 0x1e:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 255, 255, 255));
            field_0x1ac = (f32)img->width / (f32)img->height;
            field_0x1b0 = 1.0f;
            break;
        case 0x1f:
        case 0x20:
        case 0x21:
        case 0x22:
        case 0x23:
        case 0x24:
        case 0x25:
        case 0x26:
        case 0x27:
        case 0x28:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 255, 255, 255));
            break;
        case 0x29:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 255, 255, 255));
            break;
        case 0x2c:
        case 0x2d:
        case 0x2e:
        case 0x2f:
        case 0x37:
        case 0x38:
        case 0x39:
        case 0x3a:
        case 0x3d:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 255, 255, 255));
            break;
        case 0x30:
            img = (ResTIMG*)dComIfGp_getMain2DArchive()->getResource('TIMG', "font_20.bti");
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->append(img, 1.0f);
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlendRatio(1.0f, 0.0f);
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 255, 255, 255));
            break;
        case 0x31:
        case 0x32:
        case 0x41:
        case 0x42:
        case 0x43:
        case 0x44:
            img = (ResTIMG*)dComIfGp_getMain2DArchive()->getResource('TIMG', "font_21.bti");
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->append(img, 1.0f);
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlendRatio(1.0f, 0.0f);
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 255, 255, 255));
            break;
        case 0x33:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(190, 190, 190, 255));
            break;
        case 0x34:
        case 0x35:
        case 0x36:
        case 0x3f:
        case 0x40:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 255, 255, 255));
            break;
        case 0x3b:
            img = (ResTIMG*)dComIfGp_getMain2DArchive()->getResource('TIMG', "font_30.bti");
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->append(img, 1.0f);
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlendRatio(1.0f, 0.0f);
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 255, 255, 255));
            break;
        case 0x3c:
            img = (ResTIMG*)dComIfGp_getMain2DArchive()->getResource('TIMG', "font_31.bti");
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->append(img, 1.0f);
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlendRatio(1.0f, 0.0f);
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 255, 255, 255));
            break;
        case 0x3e:
            img = (ResTIMG*)dComIfGp_getMain2DArchive()->getResource('TIMG', "font_34.bti");
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->append(img, 1.0f);
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlendRatio(1.0f, 0.0f);
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                     JUtility::TColor(255, 255, 255, 255));
            break;
        case 0x45:
            DUSK_IF_ELSE(paneRef(i), mpPane[i])->setBlackWhite(JUtility::TColor(166, 12, 0, 0),
                                     JUtility::TColor(255, 255, 255, 255));
            break;
        }
    }

    field_0x240 = true;
}

void COutFont_c::initialize() {
    for (int i = 0; i < 35; i++) {
        mpOfs[i]->initialize();
    }
}

void COutFont_c::drawFont(J2DTextBox* i_textbox, u8 i_type, f32 i_posX, f32 i_posY, f32 i_sizeX,
                          f32 i_sizeY, u32 i_color, u8 i_alpha) {
#if TARGET_PC || VERSION != VERSION_GCN_JPN
    IF_DUSK_BLOCK(!dusk::version::isRegionJpn())
    i_posY += 1.0f;
    IF_DUSK_BLOCK_END;
#endif
    for (int i = 0; i < 35; i++) {
        if (mpOfs[i]->getType() == OUTFONT_TYPE_NONE) {
            mpOfs[i]->drawFont(i_textbox, i_type, i_posX, i_posY, i_sizeX, i_sizeY, i_color,
                               i_alpha);
            return;
        }
    }
}

void COutFont_c::setAlphaRatio(f32 i_ratio) {
    mAlphaRatio = i_ratio;
}

void COutFont_c::draw(J2DTextBox* i_textbox, f32 param_1, f32 param_2, f32 param_3) {
    DUSK_IF_ELSE(f32, s16) sp256[OUTFONT_PANE_NUM];

    for (int i = 0; i < OUTFONT_PANE_NUM; i++) {
        sp256[i] = DUSK_IF_ELSE(blendRef(i), field_0x1b4[i]);
    }

    for (int i = 0; i < 35; i++) {
        u8 type = mpOfs[i]->getType();
        J2DTextBox* tbox = mpOfs[i]->getTextBoxPtr();

        if (i_textbox == tbox && type != OUTFONT_TYPE_NONE && DUSK_IF_ELSE(paneRef(type), mpPane[type]) != NULL) {
            f32 scale_x = 1.0f;
            f32 scale_y = 1.0f;

            if (i_textbox != NULL) {
                for (J2DPane* pane = i_textbox; pane != NULL; pane = pane->getParentPane()) {
                    scale_x *= pane->getScaleX();
                    scale_y *= pane->getScaleY();
                }
            }

            f32 posX = param_1 + param_3 * (scale_x * mpOfs[i]->getPosX());
            f32 posY = param_2 + (scale_y * mpOfs[i]->getPosY());
            f32 sizeX = scale_x * mpOfs[i]->getSizeX();
            f32 sizeY = scale_y * mpOfs[i]->getSizeY();

            if (DUSK_IF_ELSE(paneRef(type), mpPane[type]) != NULL) {
                DUSK_IF_ELSE(paneRef(type), mpPane[type])->setAlpha(mAlphaRatio * mpOfs[i]->getAlpha());

                switch (type) {
                case 10:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                                JUtility::TColor(0, 0, 0, 255));
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(2.0f + posX, 2.0f + posY, sizeX, sizeY, false, false, true);

                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0), mpOfs[i]->getColor());
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, true);
                    break;
                case 11:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                                JUtility::TColor(0, 0, 0, 255));
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(2.0f + posX, 2.0f + posY, sizeX, sizeY, false, true, true);

                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0), mpOfs[i]->getColor());
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, true, true);
                    break;
                case 29:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                                JUtility::TColor(0, 0, 0, 255));
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(2.0f + posX, 2.0f + posY, sizeX, sizeY, false, true, true);

                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                                JUtility::TColor(255, 80, 80, 255));
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, true, true);
                    break;
                case 12:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                                JUtility::TColor(0, 0, 0, 255));
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(2.0f + posX, 2.0f + posY, sizeX, sizeY, false, true, false);

                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0), mpOfs[i]->getColor());
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, true, false);
                    break;
                case 5:
                case 6: {
#if TARGET_PC
                    if (dusk::version::isRegionJpn()) {
                        posY -= 2.0f;
                        sizeY -= 2.0f;
                    } else {
                        posY += 1.0f;
                        sizeY -= 3.0f;
                    }
#elif VERSION == VERSION_GCN_JPN
                    posY -= 2.0f;
                    sizeY -= 2.0f;
#else
                    posY += 1.0f;
                    sizeY -= 3.0f;
#endif
                    JUtility::TColor black = DUSK_IF_ELSE(paneRef(type), mpPane[type])->getBlack();
                    JUtility::TColor white = DUSK_IF_ELSE(paneRef(type), mpPane[type])->getWhite();

                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                                JUtility::TColor(0, 0, 0, 255));
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(2.0f + posX, 2.0f + posY, sizeX, sizeY, false, false, false);

                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(black, white);
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                }
                case 9:
                    if (sp256[type] == DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])) {
#if TARGET_PC
                        dusk::vdt::advance_looping_frame(DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]), 1.0f, 80.0f);
#else
                        DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])++;
                        if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) >= 80) {
                            DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) = 0;
                        }
#endif
                        setBlendAnime(DUSK_IF_ELSE(paneRef(type), mpPane[type]), DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]));
                    }

                    if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) < 20) {
                        DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, true);
                    } else if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) < 40) {
                        DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    } else if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) < 60) {
                        DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, true, true, true);
                    } else {
                        DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, true, true, false);
                    }
                    break;
                case 14:
                    if (sp256[type] == DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])) {
#if TARGET_PC
                        dusk::vdt::advance_looping_frame(DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]), 1.0f, 20.0f);
#else
                        DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])++;
                        if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) >= 20) {
                            DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) = 0;
                        }
#endif
                        setBlendAnime(DUSK_IF_ELSE(paneRef(type), mpPane[type]), DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]));
                    }
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, true);
                    break;
                case 15:
                    if (sp256[type] == DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])) {
#if TARGET_PC
                        dusk::vdt::advance_looping_frame(DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]), 1.0f, 20.0f);
#else
                        DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])++;
                        if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) >= 20) {
                            DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) = 0;
                        }
#endif
                        setBlendAnime(DUSK_IF_ELSE(paneRef(type), mpPane[type]), DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]));
                    }
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, true, true, true);
                    break;
                case 16:
                    if (sp256[type] == DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])) {
#if TARGET_PC
                        dusk::vdt::advance_looping_frame(DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]), 1.0f, 20.0f);
#else
                        DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])++;
                        if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) >= 20) {
                            DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) = 0;
                        }
#endif
                        setBlendAnime(DUSK_IF_ELSE(paneRef(type), mpPane[type]), DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]));
                    }
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                case 17:
                    if (sp256[type] == DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])) {
#if TARGET_PC
                        dusk::vdt::advance_looping_frame(DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]), 1.0f, 20.0f);
#else
                        DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])++;
                        if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) >= 20) {
                            DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) = 0;
                        }
#endif
                        setBlendAnime(DUSK_IF_ELSE(paneRef(type), mpPane[type]), DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]));
                    }
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, true, true, false);
                    break;
                case 18:
                    if (sp256[type] == DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])) {
#if TARGET_PC
                        dusk::vdt::advance_looping_frame(DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]), 1.0f, 40.0f);
#else
                        DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])++;
                        if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) >= 40) {
                            DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) = 0;
                        }
#endif
                        setBlendAnime(DUSK_IF_ELSE(paneRef(type), mpPane[type]), DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]));
                    }

                    if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) < 20) {
                        DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, true);
                    } else {
                        DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, true, true, true);
                    }
                    break;
                case 19:
                    if (sp256[type] == DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])) {
#if TARGET_PC
                        dusk::vdt::advance_looping_frame(DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]), 1.0f, 40.0f);
#else
                        DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])++;
                        if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) >= 40) {
                            DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) = 0;
                        }
#endif
                        setBlendAnime(DUSK_IF_ELSE(paneRef(type), mpPane[type]), DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]));
                    }

                    if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) < 20) {
                        DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    } else {
                        DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, true, true, false);
                    }
                    break;
                case 13:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                                JUtility::TColor(0, 0, 0, 255));
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(2.0f + posX, 2.0f + posY, sizeX, sizeY, false, false, false);

                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0), mpOfs[i]->getColor());
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                case 24:
                case 27:
                case 28:
                case 43:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0), mpOfs[i]->getColor());
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                case 42:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                case 20:
                case 21:
                case 22:
#if TARGET_PC
                    dusk::vdt::advance_looping_frame(DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]), 1.0f, 28.0f);
#else
                    DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])++;
                    if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) >= 28) {
                        DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) = 0;
                    }
#endif
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->rotate(0.5f * sizeX, 0.5f * sizeY, ROTATE_Z,
                                         (360.0f * (f32)DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])) / 28.0f);
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                case 25:  // some issues in here, 2020
                    if (sp256[type] == DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])) {
#if TARGET_PC
                        dusk::vdt::advance_looping_frame(DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]), 1.0f, 18.0f);
#else
                        DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])++;
                        if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) >= 18) {
                            DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) -= 18;
                        }
#endif
                    }

                    f32 alpha;
                    if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) < 9) {
                        alpha = 50.0f + 205.0f * (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) / 9.0f);
                    } else {
                        alpha = 50.0f + 205.0f * ((18.0f - DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])) / 9.0f);
                    }

                    DUSK_IF_ELSE(paneRef(26), mpPane[26])->setAlpha(alpha * mAlphaRatio);
                    DUSK_IF_ELSE(paneRef(26), mpPane[26])->draw(
                        posX - 0.5f * ((g_MsgObject_HIO_c.mPortalIconScale - 1.0f) * sizeX),
                        posY - 0.5f * ((g_MsgObject_HIO_c.mPortalIconScale - 1.0f) * sizeY),
                        sizeX * g_MsgObject_HIO_c.mPortalIconScale,
                        sizeY * g_MsgObject_HIO_c.mPortalIconScale, false, false, false);
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                case 26:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                case 30:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                                JUtility::TColor(255, 255, 255, 255));
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX + (0.5f * (sizeX * (1.0f - field_0x1ac))),
                                       posY + (0.5f * (sizeY * (1.0f - field_0x1b0))),
                                       sizeX * field_0x1ac, sizeY * field_0x1b0, false, false,
                                       false);
                    break;
                case 31:
                case 32:
                case 33:
                case 34:
                case 35:
                case 36:
                case 37:
                case 38:
                case 39:
                case 40:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0), mpOfs[i]->getColor());
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                case 41:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                case 44:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                                JUtility::TColor(0, 0, 0, 255));
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(2.0f + posX, 2.0f + ((posY + -3.0f) - 4.0f), sizeX,
                                       sizeY * 1.25f, false, false, false);

                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                                JUtility::TColor(255, 255, 255, 255));
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, (posY + -3.0f) - 4.0f, sizeX, sizeY * 1.25f, false,
                                       false, false);
                    break;
                case 45:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, (posY + -3.0f) - 4.0f, sizeX, sizeY * 1.25f, false,
                                       false, false);
                    break;
                case 46:
                case 47:
                case 55:
                case 56:
                case 57:
                case 58:
                case 61:
                case 69:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                case 49:
                case 50:
                case 65:
                case 66:
                case 67:
                case 68:
                    if (sp256[type] == DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])) {
#if TARGET_PC
                        dusk::vdt::advance_looping_frame(DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]), 1.0f, 40.0f);
#else
                        DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])++;
                        if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) >= 40) {
                            DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) = 0;
                        }
#endif
                        setBlendAnime(DUSK_IF_ELSE(paneRef(type), mpPane[type]), DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]));
                    }

                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                                JUtility::TColor(0, 0, 0, 255));
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(2.0f + posX, 2.0f + posY, sizeX, sizeY, false, false, false);

                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                                JUtility::TColor(255, 255, 255, 255));
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                case 48:
                case 59:
                case 60:
                    if (sp256[type] == DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])) {
#if TARGET_PC
                        dusk::vdt::advance_looping_frame(DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]), 1.0f, 40.0f);
#else
                        DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])++;
                        if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) >= 40) {
                            DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) = 0;
                        }
#endif
                        setBlendAnime(DUSK_IF_ELSE(paneRef(type), mpPane[type]), DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]));
                    }
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                case 62:
                    if (sp256[type] == DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])) {
#if TARGET_PC
                        dusk::vdt::advance_looping_frame(DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]), 1.0f, 10.0f);
#else
                        DUSK_IF_ELSE(blendRef(type), field_0x1b4[type])++;
                        if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) >= 10) {
                            DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) = 0;
                        }
#endif
                        if (DUSK_IF_ELSE(blendRef(type), field_0x1b4[type]) < 5) {
                            DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlendRatio(1.0f, 0.0f);
                        } else {
                            DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlendRatio(0.0f, 1.0f);
                        }
                    }

                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, -3.0f + posY, sizeX, 1.25f * sizeY, false, false,
                                       false);
                    break;
#if TARGET_PC
                case 76:
                    // Wii U draw 0x02a6da9c: font_nfc takes the colours of the text box.
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(
                        JUtility::TColor(i_textbox->getGradColor().r, i_textbox->getGradColor().g,
                                         i_textbox->getGradColor().b, 0),
                        i_textbox->getCharColor());
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                case 77:
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
#endif
                default:
                    JUtility::TColor black = DUSK_IF_ELSE(paneRef(type), mpPane[type])->getBlack();
                    JUtility::TColor white = DUSK_IF_ELSE(paneRef(type), mpPane[type])->getWhite();

                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(JUtility::TColor(0, 0, 0, 0),
                                                JUtility::TColor(0, 0, 0, 255));
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(2.0f + posX, 2.0f + posY, sizeX, sizeY, false, false, false);

                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->setBlackWhite(black, white);
                    DUSK_IF_ELSE(paneRef(type), mpPane[type])->draw(posX, posY, sizeX, sizeY, false, false, false);
                    break;
                }
            }
        }
    }
}

void COutFont_c::reset(J2DTextBox* i_textbox) {
    if (i_textbox != NULL) {
        for (int i = 0; i < 35; i++) {
            if (i_textbox == mpOfs[i]->getTextBoxPtr()) {
                mpOfs[i]->setTextBoxPtr(NULL);
                mpOfs[i]->resetType();
            }
        }
    }
}

void COutFont_c::setBlendAnime(J2DPicture* i_pic, DUSK_IF_ELSE(f32, s16) param_1) {
#if TARGET_PC
    f32 i = fmodf(param_1, 20.0f);
    if (i < 0.0f) {
        i += 20.0f;
    }
#else
    int i = param_1 % 20;
#endif

    if (i < 10) {
        f32 dVar6 = DUSK_IF_ELSE((i / 10.0f) * (i / 10.0f), fopMsgM_valueIncrease(10, i, 0));
        i_pic->setBlendRatio(1.0f - dVar6, dVar6);
    } else {
        f32 dVar6 = DUSK_IF_ELSE(((i - 10.0f) / 10.0f) * ((i - 10.0f) / 10.0f),
                                  fopMsgM_valueIncrease(10, i - 10, 0));
        i_pic->setBlendRatio(dVar6, 1.0f - dVar6);
    }
}

const char* COutFont_c::getBtiName(int i_nameIdx) {
    if (dusk::tphd_active()) {
        static const char* mpIconNameHD[] = {
            "font_00.bti",
            "font_01.bti",
            "font_38.bti",
            "font_04.bti",
            "font_05.bti",
            "font_02.bti",
            "font_03.bti",
            "font_37.bti",
            "font_08.bti",
            "font_48_01.bti",
            "font_10.bti",
            "font_10.bti",
            "font_10.bti",
            "font_10.bti",
            "font_48_01.bti",
            "font_48_01.bti",
            "font_48_01.bti",
            "font_48_01.bti",
            "font_48_01.bti",
            "font_48_01.bti",
            "font_15.bti",
            "font_15.bti",
            "font_15.bti",
            "font_12.bti",
            "font_15.bti",
            "im_map_icon_portal_4ia_40_05.bti",
            "font_16_backlight.bti",
            "font_13.bti",
            "font_14.bti",
            "font_10.bti",
            "im_zelda_item_icon_rupy_13.bti",
            "",
            "",
            "",
            "",
            "",
            "",
            "",
            "",
            "",
            "",
            "st_bompoach_lv1.bti",
            "font_46.bti",
            "font_47.bti",
            "font_35.bti",
            "font_36.bti",
            "font_19.bti",
            "font_20.bti",
            "font_19.bti",
            "font_22.bti",
            "font_23.bti",
            "font_24.bti",
            "font_25.bti",
            "font_40.bti",
            "font_39.bti",
            "font_29.bti",
            "font_28.bti",
            "font_30.bti",
            "font_31.bti",
            "font_29.bti",
            "font_28.bti",
            "font_32.bti",
            "font_33.bti",
            "font_41.bti",
            "font_42.bti",
            "font_50.bti",
            "font_49.bti",
            "font_51.bti",
            "font_52.bti",
            "font_53.bti",
            // Wii U 0x10124d98[70..77] (group 7 message tags, do_tag 0x02a5c674 / 0x02a60498)
            "font_54.bti",
            "font_55.bti",
            "font_56.bti",
            "font_58.bti",
            "font_57.bti",
            "font_59.bti",
            "font_nfc.bti",
            "font_amiibo.bti",
        };

        if (i_nameIdx >= 31 && i_nameIdx <= 40) {
            return dMeter2Info_getNumberTextureName(i_nameIdx - 31);
        }

        return mpIconNameHD[i_nameIdx];
    }

    static const char* mpIconName[] = {
        "font_00.bti",
        "font_01.bti",
        "font_09.bti",
        "font_04.bti",
        "font_05.bti",
        "font_02.bti",
        "font_03.bti",
        "font_06.bti",
        "font_08.bti",
        "font_07_01.bti",
        "font_10.bti",
        "font_10.bti",
        "font_10.bti",
        "font_10.bti",
        "font_07_01.bti",
        "font_07_01.bti",
        "font_07_01.bti",
        "font_07_01.bti",
        "font_07_01.bti",
        "font_07_01.bti",
        "font_15.bti",
        "font_15.bti",
        "font_15.bti",
        "font_12.bti",
        "font_15.bti",
        "im_map_icon_portal_4ia_40_05.bti",
        "font_16_backlight.bti",
        "font_13.bti",
        "font_14.bti",
        "font_10.bti",
        "im_zelda_item_icon_rupy_13.bti",
        "",
        "",
        "",
        "",
        "",
        "",
        "",
        "",
        "",
        "",
        "st_bompoach_lv1.bti",
        "font_46.bti",
        "font_47.bti",
        "font_35.bti",
        "font_36.bti",
        "font_19.bti",
        "font_20.bti",
        "font_19.bti",
        "font_22.bti",
        "font_23.bti",
        "font_24.bti",
        "font_25.bti",
        "font_40.bti",
        "font_39.bti",
        "font_29.bti",
        "font_28.bti",
        "font_30.bti",
        "font_31.bti",
        "font_29.bti",
        "font_28.bti",
        "font_32.bti",
        "font_33.bti",
        "font_41.bti",
        "font_42.bti",
        "font_50.bti",
        "font_49.bti",
        "font_51.bti",
        "font_52.bti",
        "font_53.bti",
    };

    if (i_nameIdx >= 31 && i_nameIdx <= 40) {
        return dMeter2Info_getNumberTextureName(i_nameIdx - 31);
    }

    return mpIconName[i_nameIdx];
}
