#include "d/dolzel.h" // IWYU pragma: keep
#include "dusk/tphd/HdUi.hpp"

#include "d/d_kantera_icon_meter.h"
#include "JSystem/J2DGraph/J2DGrafContext.h"
#include "JSystem/J2DGraph/J2DScreen.h"
#include "d/d_com_inf_game.h"
#include "d/d_meter_HIO.h"
#include "d/d_pane_class.h"
#include "dusk/settings.h"

#if TARGET_PC
extern JKRArchive* g_tphdMain2DRevoArchive;
#endif

dKantera_icon_c::dKantera_icon_c() {
    initiate();
}

dKantera_icon_c::~dKantera_icon_c() {
    JKR_DELETE(mpKanteraIcon->getScreen());
    JKR_DELETE(mpKanteraIcon);
    mpKanteraIcon = NULL;

    JKR_DELETE(mpParent);
    mpParent = NULL;

    JKR_DELETE(mpGauge);
    mpGauge = NULL;
}

void dKantera_icon_c::initiate() {
    mpKanteraIcon = JKR_NEW dDlst_KanteraIcon_c();

    J2DScreen* scrn = JKR_NEW J2DScreen();
    JKRArchive* arc = dComIfGp_getMain2DArchive();
#if TARGET_PC
    // Wii U ctor 0x0299e30c loads the gauge from DAT_1014b534 (main2DR, HD textures).
    if (dusk::tphd::hd_ui(dusk::tphd::Ui::Hud) && g_tphdMain2DRevoArchive != NULL &&
        JKRGetNameResource("zelda_kantera_icon_mater.blo", g_tphdMain2DRevoArchive) != NULL)
    {
        arc = g_tphdMain2DRevoArchive;
    }
#endif
    scrn->setPriority("zelda_kantera_icon_mater.blo", 0x20000, arc);
    dPaneClass_showNullPane(scrn);
    mpKanteraIcon->setScreen(scrn);

    mpParent = JKR_NEW CPaneMgr(scrn, MULTI_CHAR('kan_m_n'), 2, NULL);

    mpGauge = JKR_NEW CPaneMgr(scrn, MULTI_CHAR('yellow_m'), 0, NULL);
}

void dKantera_icon_c::setAlphaRate(f32 alphaRate) {
    mpParent->setAlphaRate(alphaRate);
}

void dKantera_icon_c::setPos(f32 x, f32 y) {
    mpParent->translate(x + g_drawHIO.mLanternIconMeterPosX, y + g_drawHIO.mLanternIconMeterPosY);
}

void dKantera_icon_c::setScale(f32 h, f32 v) {
    mpParent->scale(h * g_drawHIO.mLanternIconMeterSize, v * g_drawHIO.mLanternIconMeterSize);
}

void dKantera_icon_c::setNowGauge(u16 h, u16 v) {
    mpGauge->scale((f32)v / (f32)h, 1.0f);
}

void dDlst_KanteraIcon_c::draw() {
    J2DGrafContext* curGraf = dComIfGp_getCurrentGrafPort();
    curGraf->setup2D();
    mp_scrn->draw(0.0f, 0.0f, curGraf);
}

dDlst_KanteraIcon_c::~dDlst_KanteraIcon_c() {}
