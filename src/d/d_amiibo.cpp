// TPHD amiibo window and session, from the Wii U executable (see d_amiibo.h for the addresses).

#include "d/dolzel.h"  // IWYU pragma: keep

#include "d/d_amiibo.h"

#include "JSystem/J2DGraph/J2DPicture.h"
#include "JSystem/J2DGraph/J2DScreen.h"
#include "JSystem/J2DGraph/J2DTextBox.h"
#include "JSystem/JKernel/JKRMemArchive.h"
#include "Z2AudioLib/Z2SeMgr.h"
#include "d/d_com_inf_game.h"
#include "d/d_msg_string.h"
#include "d/d_pane_class.h"
#include "d/d_select_cursor.h"
#include "dusk/tphd/Amiibo.hpp"
#include "dusk/tphd/HdSubscreen.hpp"
#include "m_Do/m_Do_audio.h"
#include "m_Do/m_Do_controller_pad.h"
#include "m_Do/m_Do_dvd_thread.h"
#include "m_Do/m_Do_ext.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace amiibo = dusk::tphd::amiibo;

namespace {

constexpr u32 kMsgNone = 0x5f3;

// RPX 0x02003bc0 / 0x02003ed8: the amiibo sounds go through a small queue. A sound (or a GamePad
// rumble) keeps it busy for some frames (0x100d3b54); the ones asked meanwhile wait (up to 4,
// 0x100d3b5c..68) and play when it gets free. 0x02003fe8 tells whether it is busy.
int s_soundBusy = 0;
int s_soundQueue[4] = {-1, -1, -1, -1};

void amiiboSoundPlay(int i_kind) {
    switch (i_kind) {
    case 0:
    case 1:
        s_soundBusy = 0x14;  // GamePad rumbles 0 / 1 (not ported)
        break;
    case 2:
        s_soundBusy = 0x32;  // rumble 2
        break;
    case 3:
        s_soundBusy = 0x50;  // rumble 4
        break;
    case 4:
        s_soundBusy = 0x5a;  // rumble 5
        break;
    case 5:
        mDoAud_seStart(Z2SE_SY_EXP_WIN_OPEN, NULL, 0, 0);
        s_soundBusy = 10;
        break;
    case 6:
        mDoAud_seStart(Z2SE_SY_CURSOR_OK, NULL, 0, 0);
        s_soundBusy = 0x14;
        break;
    case 7:
        mDoAud_seStart(Z2SE_SY_CURSOR_CANCEL, NULL, 0, 0);
        s_soundBusy = 0x14;
        break;
    case 9:
        mDoAud_seStart(Z2SE_SY_FILE_COPY_OK, NULL, 0, 0);
        s_soundBusy = 0x14;
        break;
    default:
        s_soundBusy = 1;
        break;
    }
}

void amiiboSound(int i_kind) {
    if (s_soundBusy == 0) {
        amiiboSoundPlay(i_kind);
        return;
    }
    for (int& q : s_soundQueue) {
        if (q < 0) {
            q = i_kind;
            return;
        }
    }
}

// Error class / description of an nn result (the masks of the RPX checks).
u32 resultModule(u32 i_result) {
    return i_result & (((i_result >> 27) & 3) == 3 ? 0x7f00000 : 0x1ff00000);
}
u32 resultDesc(u32 i_result) {
    return i_result & (((i_result >> 27) & 3) == 3 ? 0x3ff : 0xfffff);
}

}  // namespace

// ---- Window ----------------------------------------------------------------------------------

dAmiiboWin_c::dAmiiboWin_c() {}

dAmiiboWin_c::~dAmiiboWin_c() {
    for (CPaneMgr*& p : mTouch) {
        JKR_DELETE(p);
        p = NULL;
    }
    JKR_DELETE(mCursor);
    mCursor = NULL;
    for (int i = 0; i < 3; i++) {
        JKR_DELETE(mBtn[i]);
        JKR_DELETE(mBtnHilite[i]);
    }
    JKR_DELETE(mScreen);
    JKR_DELETE(mString);
    if (mMount != NULL) {
        if (mMount->sync() && mMount->getArchive() != NULL) {
            mMount->getArchive()->unmount();
        }
        JKR_DELETE(mMount);
    } else if (mArchive != NULL) {
        mArchive->unmount();
    }
}

bool dAmiiboWin_c::create() {
    if (mScreen != NULL) {
        return true;
    }
    if (mArchive == NULL) {
        if (mMount == NULL) {
            mMount = mDoDvdThd_mountArchive_c::create("/res/LayoutRevo/amiibo.arc", 0, NULL);
        }
        if (mMount == NULL || !mMount->sync()) {
            return false;
        }
        mArchive = mMount->getArchive();
        JKR_DELETE(mMount);
        mMount = NULL;
        if (mArchive == NULL) {
            return false;
        }
    }
    mScreen = JKR_NEW J2DScreen();
    mScreen->setPriority("zelda_amiibo_progress.blo", 0x20000, mArchive);
    mString = JKR_NEW dMsgString_c();

    // RPX 0x02001564: N_Direct is the "look at the GamePad" line of the other screen, off here;
    // the GamePad glow N_GLW_GP is not shown either (no GamePad).
    if (J2DPane* p = mScreen->search(MULTI_CHAR('N_Direct'))) {
        p->hide();
    }
    if (J2DPane* p = mScreen->search(MULTI_CHAR('N_GLW_GP'))) {
        p->hide();
    }
    mMsgText = static_cast<J2DTextBox*>(mScreen->search(MULTI_CHAR('msg_text')));
    if (mMsgText != NULL) {
        mMsgText->setFont(mDoExt_getMesgFont());
        mMsgText->setString(0x400, "");
    }
    static const u64 kBtn[3] = {MULTI_CHAR('N_BTN_00'), MULTI_CHAR('N_BTN_01'), MULTI_CHAR('N_BTN_02')};
    static const u64 kHilite[3] = {MULTI_CHAR('P_BTN_H0'), MULTI_CHAR('P_BTN_H1'), MULTI_CHAR('P_BTN_H2')};
    static const u64 kText[3][2] = {
        {MULTI_CHAR('T_BTN_J0'), MULTI_CHAR('T_BTN_F0')},
        {MULTI_CHAR('T_BTN_J1'), MULTI_CHAR('T_BTN_F1')},
        {MULTI_CHAR('T_BTN_J2'), MULTI_CHAR('T_BTN_F2')},
    };
    for (int i = 0; i < 3; i++) {
        mBtn[i] = JKR_NEW CPaneMgr(mScreen, kBtn[i], 0, NULL);
        mBtnHilite[i] = JKR_NEW CPaneMgr(mScreen, kHilite[i], 0, NULL);
        for (int j = 0; j < 2; j++) {
            J2DTextBox* tb = static_cast<J2DTextBox*>(mScreen->search(kText[i][j]));
            if (tb != NULL) {
                tb->setFont(mDoExt_getMesgFont());
                tb->setString(0x80, "");
            }
            mBtnText[i][j] = tb;
        }
        // RPX: the Japanese / other-language text box pair; the first one shows the label.
        if (mBtnText[i][1] != NULL) {
            mBtnText[i][1]->hide();
        }
    }
    // RPX 0x02001458: the touch animation panes (name table 0x1000005c).
    static const u64 kTouch[5] = {MULTI_CHAR('popup1'), MULTI_CHAR('popup2'), MULTI_CHAR('popup3'),
                                  MULTI_CHAR('popup7'), MULTI_CHAR('popup8')};
    for (int i = 0; i < 5; i++) {
        mTouch[i] = JKR_NEW CPaneMgr(mScreen, kTouch[i], 0, NULL);
        mTouch[i]->hide();
    }
    // Ctor 0x02000020: dSelect_cursor_c(0, 1.0, NULL) on the selected button.
    mCursor = JKR_NEW dSelect_cursor_c(0, 1.0f, NULL);
    mFrame = 0;
    setMessage(mMsgId);
    setButtons(mButtonMsg[0], mButtonMsg[1], mButtonMsg[2], mSelect);
    return true;
}

void dAmiiboWin_c::setText(J2DTextBox* i_box, u32 i_msgId) {
    if (i_box == NULL || mString == NULL) {
        return;
    }
    if (i_msgId == kMsgNone) {
        i_box->setString(0x80, "");
        return;
    }
    mString->getString(i_msgId, i_box, NULL, mDoExt_getMesgFont(), NULL, 0);
}

void dAmiiboWin_c::setMessage(u32 i_msgId) {
    mMsgId = i_msgId;
    setText(mMsgText, i_msgId);
    // RPX 0x02001004: the "touch" animation runs for the touch prompts, the "writing" one for
    // 0x5f4.
    switch (i_msgId) {
    case 0x601:
    case 0x604:
    case 0x607:
    case 0x609:
    case 0x61f:
    case 0x625:
        mAnimRequest = 3;
        break;
    case 0x5f4:
        mAnimRequest = 8;
        break;
    case 0x620:
        mAnimRequest = 1;
        break;
    default:
        mAnimRequest = 0;
        break;
    }
}

void dAmiiboWin_c::setButtons(u32 i_b0, u32 i_b1, u32 i_b2, int i_select) {
    mButtonMsg[0] = i_b0;
    mButtonMsg[1] = i_b1;
    mButtonMsg[2] = i_b2;
    mButtonNum = 0;
    for (int i = 0; i < 3 && mButtonMsg[i] != kMsgNone; i++) {
        mButtonNum++;
    }
    // 0x020011b4: the row is centred by moving every button by x 166 (one button), 94 (two) or 0
    // (three) from its layout position (CPaneMgr::paneTrans 0x02a94bb0).
    const f32 dx = mButtonNum == 1 ? 166.0f : mButtonNum == 2 ? 94.0f : 0.0f;
    for (int i = 0; i < 3; i++) {
        if (mBtn[i] == NULL) {
            continue;
        }
        mBtn[i]->paneTrans(dx, 0.0f);
        if (i < mButtonNum) {
            mBtn[i]->show();
            setText(mBtnText[i][0], mButtonMsg[i]);
        } else {
            mBtn[i]->hide();
        }
    }
    setSelect(i_select < 0 ? 0 : i_select);
}

void dAmiiboWin_c::setSelect(int i_select) {
    mSelect = i_select;
    for (int i = 0; i < 3; i++) {
        if (mBtnHilite[i] != NULL) {
            mBtnHilite[i]->setAlpha(i == mSelect && i < mButtonNum ? 0xff : 0);
        }
    }
}

void dAmiiboWin_c::setAnim(int i_state) {
    mAnimState = i_state;
    mAnimFrame = 0;
}

// RPX 0x02000580: fade of one animation pane over i_frames.
void dAmiiboWin_c::fade(int i_pane, bool i_in, int i_frame, int i_frames) {
    CPaneMgr* p = mTouch[i_pane];
    const f32 t = (f32)i_frame / (f32)i_frames;
    const f32 a = i_in ? 255.0f * t : 255.0f - 255.0f * t;
    p->setAlpha((u8)(a < 0.0f ? 0.0f : a > 255.0f ? 255.0f : a));
    p->show();
}

// RPX 0x02000690: scale pulse of one pane (and its fade at both ends in the steady states).
void dAmiiboWin_c::pulse(f32 i_from, f32 i_to, int i_pane, int i_frame, int i_period) {
    CPaneMgr* p = mTouch[i_pane];
    const f32 t = (f32)(i_frame % i_period) / (f32)i_period;
    const f32 s = t * (i_to - i_from) + i_from;
    p->getPanePtr()->scale(s, s);
    if (mAnimState == 3 || mAnimState == 8) {
        if (t < 0.25f) {
            p->setAlpha((u8)(255.0f * t * 4.0f));
        } else if (t > 0.75f) {
            p->setAlpha((u8)(255.0f * -((t - 0.75f) * 4.0f - 1.0f)));
        } else {
            p->setAlpha(0xff);
        }
    }
}

void dAmiiboWin_c::update() {
    if (!create()) {
        return;
    }
    // RPX 0x02000494: next animation state from the request of the message.
    if (!mVisible) {
        if (mAnimState != 0) {
            setAnim(0);
        }
    } else {
        switch (mAnimRequest) {
        case 0:
            if (mAnimState == 2 || mAnimState == 3) {
                setAnim(4);
            } else if (mAnimState == 5 || mAnimState == 7 || mAnimState == 8) {
                setAnim(9);
            }
            break;
        case 1:
            setAnim(0);
            break;
        case 3:
            if (mAnimState == 8 || mAnimState == 7) {
                setAnim(6);
            } else if (mAnimState != 6 && mAnimState != 2 && mAnimState != 3) {
                setAnim(2);
            }
            break;
        case 8:
            if (mAnimState == 2 || mAnimState == 3) {
                setAnim(5);
            } else if (mAnimState != 5 && mAnimState != 7 && mAnimState != 8) {
                setAnim(7);
            }
            break;
        }
    }

    if (mCursor != NULL) {
        mCursor->update();
    }
    // RPX 0x02000860.
    const int f = ++mAnimFrame;
    mFrame++;
    switch (mAnimState) {
    case 0:
        for (CPaneMgr* p : mTouch) {
            p->hide();
        }
        break;
    case 2:
        fade(0, true, f, 15);
        fade(1, true, f, 15);
        fade(2, true, f, 15);
        pulse(0.5f, 1.0f, 1, mFrame, 0x23);
        if (f > 14) {
            setAnim(3);
        }
        break;
    case 3:
        fade(0, true, 1, 1);
        fade(1, true, 1, 1);
        fade(2, true, 1, 1);
        pulse(0.5f, 1.0f, 1, mFrame, 0x23);
        break;
    case 4:
        fade(0, false, f, 7);
        fade(1, false, f, 7);
        fade(2, false, f, 7);
        pulse(0.5f, 1.0f, 1, mFrame, 0x23);
        if (f >= 7) {
            setAnim(0);
        }
        break;
    case 5:
        fade(1, false, f, 7);
        fade(2, false, f, 7);
        pulse(0.5f, 1.0f, 1, mFrame, 0x23);
        if (f > 6) {
            setAnim(7);
        }
        break;
    case 6:
        fade(3, false, f, 7);
        fade(4, false, f, 7);
        fade(0, false, f, 7);
        pulse(0.5f, 1.0f, 3, mFrame, 0x23);
        if (f > 6) {
            setAnim(2);
        }
        break;
    case 7:
        fade(3, true, f, 7);
        fade(4, true, f, 7);
        fade(0, true, f, 7);
        pulse(1.3f, 0.8f, 3, mFrame, 0x17);
        if (f > 6) {
            setAnim(8);
        }
        break;
    case 8:
        fade(0, true, 1, 1);
        fade(3, true, 1, 1);
        fade(4, true, 1, 1);
        pulse(1.3f, 0.8f, 3, mFrame, 0x17);
        break;
    case 9:
        fade(0, false, f, 0x1e);
        fade(3, false, f, 0x1e);
        fade(4, false, f, 0x1e);
        pulse(1.3f, 0.8f, 3, mFrame, 0x17);
        if (f >= 0x1e) {
            setAnim(0);
        }
        break;
    default:
        break;
    }
}

void dAmiiboWin_c::draw() {
    if (!mVisible || !create()) {
        return;
    }
    // RPX 0x02001a5c: the selected button is raised (1.0 -> 1.11) and lit.
    for (int i = 0; i < mButtonNum; i++) {
        const f32 s = i == mSelect ? 1.11f : 1.0f;
        mBtn[i]->getPanePtr()->scale(s, s);
    }
    J2DGrafContext* graf = dComIfGp_getCurrentGrafPort();
    dusk::tphd::drawRevoScreen(mScreen, graf, 0.0f, 0.0f, true);
    if (mString != NULL && mMsgText != NULL) {
        mString->drawOutFontLocal(mMsgText, -1.0f);
    }
    // 0x02001a5c: the cursor on the selected button, at its centre + (-1.5, -1.0), with the pane
    // scale, alpha rate 1.0 and params (1.05, 0.88, 0.06, 0.5, 0.5).
    if (mCursor != NULL && mSelect >= 0 && mSelect < mButtonNum && mBtn[mSelect] != NULL) {
        J2DPane* pane = mBtn[mSelect]->getPanePtr();
        const Vec c = dusk::tphd::paneGlobalCenter(pane);
        mCursor->setPosRevo(c.x - 1.5f, c.y - 1.0f, pane, true, dusk::tphd::subscreenScaleX(),
                            dusk::tphd::revoMinX());
        mCursor->setAlphaRate(1.0f);
        mCursor->setParam(1.05f, 0.88f, 0.06f, 0.5f, 0.5f);
        graf->setup2D();
        mCursor->draw();
    }
}

// ---- Logo ------------------------------------------------------------------------------------

dAmiiboLogo_c::~dAmiiboLogo_c() {
    JKR_DELETE(mPic);
}

void dAmiiboLogo_c::create(f32 i_x, f32 i_y, int i_anchor) {
    mX = i_x;
    mY = i_y;
    mAnchor = i_anchor;
    if (mPic == NULL) {
        ResTIMG* logo = (ResTIMG*)dComIfG_getObjectRes("Always", "z_amiibo_logo.bti");
        if (logo != NULL) {
            mPic = JKR_NEW J2DPicture(logo);
        }
    }
}

bool dAmiiboLogo_c::getBox(f32& o_x, f32& o_y, f32& o_w, f32& o_h) const {
    if (mPic == NULL || mPic->getTexture(0) == NULL) {
        return false;
    }
    const ResTIMG* tex = mPic->getTexture(0)->getTexInfo();
    // Texture pixels of the 1920 x 1080 TV seen as 808 x 448 units.
    const f32 unit = dusk::tphd::revoWidth() / 808.0f;
    const f32 w = static_cast<f32>(static_cast<u16>(tex->width)) * 808.0f / 1920.0f;
    const f32 h = static_cast<f32>(static_cast<u16>(tex->height)) * 448.0f / 1080.0f;
    const int ax = mAnchor / 3;
    const int ay = mAnchor % 3;
    const f32 x = mX - w * (ax == 0 ? 0.0f : ax == 2 ? 1.0f : 0.5f);
    const f32 y = mY - h * (ay == 0 ? 0.0f : ay == 2 ? 1.0f : 0.5f);
    o_x = dusk::tphd::revoMinX() + (x + 100.0f) * unit;
    o_y = y;
    o_w = w * unit;
    o_h = h;
    return true;
}

void dAmiiboLogo_c::update(bool i_visible) {
    // 0x02003708: fade in by 0x1a / out by 0x33 a frame, RGB 191 +- 32 over 60 frames (sine table
    // 0x1019ab84 at t * 0x8000 / 30).
    mTimer++;
    const int target = i_visible ? 0xff : 0;
    int a = mAlpha;
    a = a < target ? std::min(target, a + 0x1a) : std::max(target, a - 0x33);
    mAlpha = static_cast<u8>(a);
    const f32 ang = static_cast<f32>((mTimer * 0x8000 / 0x1e) & 0xffff) * (2.0f * 3.14159265f / 65536.0f);
    mColor = static_cast<u8>(32.0f * std::sin(ang) + 191.0f);
}

void dAmiiboLogo_c::draw(f32 i_scale) {
    f32 x, y, w, h;
    if (mAlpha == 0 || !getBox(x, y, w, h)) {
        return;
    }
    x -= w * (i_scale - 1.0f) * 0.5f;
    y -= h * (i_scale - 1.0f) * 0.5f;
    w *= i_scale;
    h *= i_scale;
    mPic->setBlackWhite(JUtility::TColor(0, 0, 0, 0), JUtility::TColor(mColor, mColor, mColor, 0xff));
    mPic->setAlpha(mAlpha);
    dComIfGp_getCurrentGrafPort()->setup2D();
    dusk::tphd::RevoClip clip;
    mPic->draw(x, y, w, h, false, false, false);
}

// ---- Session ---------------------------------------------------------------------------------

dAmiiboSession_c::dAmiiboSession_c(int i_mode) : mMode(i_mode) {}

dAmiiboSession_c::~dAmiiboSession_c() {
    // RPX 0x02004c2c: stop the detection unless it is already stopped.
    if (amiibo::current_mode() != amiibo::MODE_STOP) {
        amiibo::request(amiibo::MODE_STOP);
    }
}

void dAmiiboSession_c::setMode(int i_mode) {
    std::memset(mWriteTag, 0, sizeof(mWriteTag));
    mMode = i_mode;
    mShowWaiting = false;
}

void dAmiiboSession_c::setHandler(Handler i_handler, void* i_user) {
    mHandler = i_handler != NULL ? i_handler : &defaultHandler;
    mUser = i_user;
}

void dAmiiboSession_c::setWrite(int i_mask, const u8* i_tagId) {
    mWriteMask = i_mask;
    std::memset(mWriteTag, 0, sizeof(mWriteTag));
    if (i_tagId != NULL) {
        std::memcpy(mWriteTag, i_tagId, sizeof(mWriteTag));
    }
}

void dAmiiboSession_c::showInfo(u32 i_msgId, u32 i_b0, u32 i_b1, u32 i_b2) {
    // RPX 0x02005c00: a message box of the owner, no amiibo request until it is confirmed.
    if (mState != STATE_IDLE) {
        return;
    }
    mWin.setMessage(i_msgId);
    mWin.setButtons(i_b0, i_b1, i_b2, -1);
    mWin.setVisible(true);
    mMode = 0;
    setState(STATE_INFO);
}

bool dAmiiboSession_c::isActive() const {
    return mHold > 0 || mWin.isVisible() || mState == STATE_RESULT || amiibo::picker_open();
}

void dAmiiboSession_c::requestTouch() {
    if (mState == STATE_WAIT && !amiibo::picker_open()) {
        if (!amiibo::open_picker()) {
            // No dump in the folder: same message as an amiibo the game cannot use.
            mResult = amiibo::kResultUnsupported;
            callHandler();
        }
    }
}

void dAmiiboSession_c::setState(int i_state) {
    mState = i_state;
    mPickerAsked = false;
    if (i_state == STATE_COOLDOWN) {
        mTimer = 0x5a;
    }
}

void dAmiiboSession_c::callHandler() {
    // RPX 0x02004fc4.
    const int mode = mMode;
    const bool keepWindow = mShowWaiting;
    mShowWaiting = false;
    Handler handler = mHandler != NULL ? mHandler : &defaultHandler;
    if (handler(this, mUser) == 0) {
        mWin.setVisible(false);
        setState(mState == STATE_INFO ? STATE_IDLE : STATE_COOLDOWN);
        return;
    }
    mWin.setVisible(true);
    if (mMode == 0) {
        // A question of the owner (no amiibo request): wait for A like showInfo().
        mRestart = false;
        setState(STATE_INFO);
        return;
    }
    if (keepWindow || mMode != mode || mRestart) {
        mRestart = false;
        mPickerAsked = false;
        // A new request of the handler ("touch your amiibo"): the window stays while waiting.
        mShowWaiting = true;
        amiibo::request(amiibo::MODE_STOP);
        setState(STATE_IDLE);
        return;
    }
    setState(STATE_MESSAGE);
}

void dAmiiboSession_c::update(bool i_enable) {
    if (mHold > 0) {
        mHold--;
    }
    mWin.update();
    switch (mState) {
    case STATE_IDLE:
        if ((i_enable || mShowWaiting) && mMode >= amiibo::MODE_IDENTIFY && mMode <= amiibo::MODE_WRITE) {
            if (mMode == amiibo::MODE_WRITE) {
                // RPX 0x020031ec: the write goes to the tag of the read (mWriteTag), with the
                // area prepared by the handler in app_area().
                if (mWriteTag[0] != 0) {
                    amiibo::set_write_target(mWriteTag);
                }
                amiibo::request(amiibo::MODE_WRITE, amiibo::app_area());
            } else {
                amiibo::request(static_cast<amiibo::Mode>(mMode));
            }
            mWin.setVisible(mShowWaiting);
            setState(STATE_WAIT);
        }
        break;
    case STATE_WAIT:
        if (!i_enable && !mShowWaiting) {
            amiibo::request(amiibo::MODE_STOP);
            setState(STATE_IDLE);
            break;
        }
        if (amiibo::status() == amiibo::STATUS_DONE || amiibo::status() == amiibo::STATUS_FAILED) {
            mResult = amiibo::result();
            mShowWaiting = false;
            // The A that picked the dump in the list must not confirm the next message
            // (Wii U holds the input 0x14 frames after a read, 0x02005c98).
            mHold = 0x14;
            setState(STATE_RESULT);
            callHandler();
            break;
        }
        if (mShowWaiting && !amiibo::picker_open()) {
            if (!mPickerAsked) {
                // The window asks for an amiibo: the list opens by itself.
                mPickerAsked = true;
                requestTouch();
            } else if (mDoCPd_c::getTrigB(PAD_1)) {
                // Closed the list without picking: cancel (result 0xa7e00003 -> no message).
                amiiboSound(7);
                amiibo::request(amiibo::MODE_STOP);
                mResult = 0xa7e00003;
                mShowWaiting = false;
                setState(STATE_RESULT);
                callHandler();
            } else if (mDoCPd_c::getTrigA(PAD_1)) {
                requestTouch();
            }
        }
        break;
    case STATE_MESSAGE:
    case STATE_INFO:
        if (mHold > 0 || amiibo::picker_open()) {
            break;
        }
        // RPX 0x02005194: left / right move between the buttons, A confirms.
        if (mWin.getButtonNum() > 1) {
            if (mDoCPd_c::getTrigLeft(PAD_1) && mWin.getSelect() > 0) {
                mDoAud_seStart(Z2SE_SY_CURSOR_OK, NULL, 0, 0);
                mWin.setSelect(mWin.getSelect() - 1);
            } else if (mDoCPd_c::getTrigRight(PAD_1) && mWin.getSelect() + 1 < mWin.getButtonNum()) {
                mDoAud_seStart(Z2SE_SY_CURSOR_OK, NULL, 0, 0);
                mWin.setSelect(mWin.getSelect() + 1);
            }
        }
        if (mDoCPd_c::getTrigA(PAD_1) || (mWin.getButtonNum() == 0 && mDoCPd_c::getTrigB(PAD_1))) {
            callHandler();
        }
        break;
    case STATE_COOLDOWN:
        if (--mTimer <= 0) {
            setState(STATE_IDLE);
        }
        break;
    default:
        break;
    }
}

void dAmiiboSession_c::sound(int i_kind) {
    amiiboSound(i_kind);
}

bool dAmiiboSession_c::isSoundBusy() {
    return s_soundBusy != 0;
}

void dAmiiboSession_c::tickSound() {
    if (s_soundBusy == 0) {
        return;
    }
    s_soundBusy--;
    if (s_soundBusy == 0 && s_soundQueue[0] >= 0) {
        const int next = s_soundQueue[0];
        for (int i = 0; i < 3; i++) {
            s_soundQueue[i] = s_soundQueue[i + 1];
        }
        s_soundQueue[3] = -1;
        amiiboSoundPlay(next);
    }
}

void dAmiiboSession_c::draw() {
    mWin.draw();
}

int dAmiiboSession_c::defaultHandler(dAmiiboSession_c* i_this, void*) {
    // RPX 0x02004100: the messages of the interface errors. A message already shown closes the
    // window when it is confirmed.
    const u32 result = i_this->getResult();
    if ((result & 0x80000000) == 0) {
        return 0;
    }
    const u32 module = resultModule(result);
    const u32 desc = resultDesc(result);
    u32 msg = 0;
    u32 b0 = kMsgNone;
    u32 b1 = kMsgNone;
    if (module == 0x7e00000) {
        if (desc == 1) {
            msg = 0x5f6;  // not compatible
        } else if (desc == 2) {
            msg = 0x5f8;  // use it on the Collection screen
        } else {
            amiiboSound(7);  // cancelled
            return 0;
        }
    } else if (module == 0x1b00000) {
        if (desc >= 0xff00 && desc < 0x10400) {
            msg = 0x5fc;
        } else if (desc >= 64000 && desc < 0xff00) {
            msg = 0x5ff;
        } else if (desc >= 0x10900 && desc < 0x10e00) {
            msg = 0x5fd;
        } else if (desc >= 0x11300 && desc < 0x11800) {
            msg = 0x5fe;
        } else if (i_this->getMode() == amiibo::MODE_WRITE && desc >= 0x3e880 && desc < 0x3ea80) {
            msg = 0x607;
        } else if (desc >= 0x11d00 && desc < 0x12200) {
            msg = 0x608;
        } else {
            msg = 0x5fc;
        }
    } else {
        msg = 0x5fc;
    }
    if (i_this->getMessage() == msg) {
        amiiboSound(6);
        return 0;
    }
    amiiboSound(5);
    i_this->setMessage(msg);
    i_this->setButtons(b0, b1, kMsgNone, -1);
    return 1;
}
