#ifndef D_AMIIBO_H
#define D_AMIIBO_H

#include "dolphin/types.h"

class dSelect_cursor_c;
class J2DPicture;

class CPaneMgr;
class J2DScreen;
class J2DTextBox;
class JKRArchive;
class dMsgString_c;
class mDoDvdThd_mountArchive_c;

// TPHD amiibo window (RPX 0x02000020 .. 0x02001ec0): the popup of /res/LayoutRevo/Amiibo.arc
// (zelda_amiibo_progress.blo) with a message, up to three buttons and the "touch the amiibo"
// animation (popup1 / popup2 / popup3 / popup7 / popup8).
class dAmiiboWin_c {
public:
    dAmiiboWin_c();
    ~dAmiiboWin_c();

    void setMessage(u32 i_msgId);                                  // 0x02001004
    void setButtons(u32 i_b0, u32 i_b1, u32 i_b2, int i_select);  // 0x020011b4 (0x5f3: none)
    void setSelect(int i_select);                                  // 0x02001138
    void setVisible(bool i_visible) { mVisible = i_visible; }      // 0x02001ec0
    bool isVisible() const { return mVisible; }
    u32 getMessage() const { return mMsgId; }
    int getSelect() const { return mSelect; }
    int getButtonNum() const { return mButtonNum; }
    bool isReady() const { return mScreen != NULL; }

    void update();  // 0x02000f00 (animation of the touch prompt)
    void draw();    // 0x02001a5c

private:
    bool create();  // 0x02001564
    void setText(J2DTextBox* i_box, u32 i_msgId);
    void setAnim(int i_state);
    void fade(int i_pane, bool i_in, int i_frame, int i_frames);
    void pulse(f32 i_from, f32 i_to, int i_pane, int i_frame, int i_period);

    mDoDvdThd_mountArchive_c* mMount = NULL;
    JKRArchive* mArchive = NULL;
    J2DScreen* mScreen = NULL;
    dMsgString_c* mString = NULL;
    J2DTextBox* mMsgText = NULL;
    J2DTextBox* mBtnText[3][2] = {};  // T_BTN_Jn, T_BTN_Fn
    CPaneMgr* mBtn[3] = {};           // N_BTN_0n
    CPaneMgr* mBtnHilite[3] = {};     // P_BTN_Hn
    CPaneMgr* mTouch[5] = {};         // popup1, popup2, popup3, popup7, popup8
    dSelect_cursor_c* mCursor = NULL;  // +0x58, created by the ctor 0x02000020
    u32 mMsgId = 0x5f3;
    u32 mButtonMsg[3] = {0x5f3, 0x5f3, 0x5f3};
    int mButtonNum = 0;
    int mSelect = -1;
    int mAnimRequest = 0;  // +0x70
    int mAnimState = 0;    // +0x6c
    int mAnimFrame = 0;    // +0x8c
    int mFrame = 0;        // +0x88
    bool mVisible = false;
};

// The amiibo logo of a session (RPX 0x0200333c create, 0x02003708 fade / pulse, 0x02003824 draw):
// z_amiibo_logo.bti of Always.arc at a point of the 808 x 448 Wii U TV units (x from -100), the
// anchor giving which corner / edge sits there (x part = anchor / 3, y part = anchor % 3: 0 left /
// top, 1 centre, 2 right / bottom).
class dAmiiboLogo_c {
public:
    ~dAmiiboLogo_c();
    void create(f32 i_x, f32 i_y, int i_anchor);
    bool getBox(f32& o_x, f32& o_y, f32& o_w, f32& o_h) const;  // drawn coordinates
    void update(bool i_visible);
    void draw(f32 i_scale = 1.0f);
    u8 getAlpha() const { return mAlpha; }

private:
    J2DPicture* mPic = NULL;
    f32 mX = 0.0f;
    f32 mY = 0.0f;
    int mAnchor = 4;
    u8 mAlpha = 0;   // +0x58
    u8 mColor = 0;   // +0x5c
    u32 mTimer = 0;  // +0x54
};

// TPHD amiibo session (RPX 0x02004a88 .. 0x02005cf0): asks the amiibo interface for a tag, calls
// the owner's handler with the result, shows the handler's messages and calls it again when a
// message is confirmed. On PC a touch is picking a .bin (dusk::tphd::amiibo::open_picker): the list
// opens by itself while the window asks for an amiibo, or with requestTouch() (Y on Collection).
class dAmiiboSession_c {
public:
    typedef int (*Handler)(dAmiiboSession_c*, void*);

    explicit dAmiiboSession_c(int i_mode);
    ~dAmiiboSession_c();

    void setMode(int i_mode);                           // 0x02004ce4
    void setHandler(Handler i_handler, void* i_user);   // 0x02004a6c
    void setWrite(int i_mask, const u8* i_tagId);       // 0x02004d30
    void showInfo(u32 i_msgId, u32 i_b0, u32 i_b1, u32 i_b2);  // 0x02005c00
    void setMessage(u32 i_msgId) { mWin.setMessage(i_msgId); }           // 0x020040a8
    void setButtons(u32 i_b0, u32 i_b1, u32 i_b2, int i_select) {        // 0x020040b0
        mWin.setButtons(i_b0, i_b1, i_b2, i_select);
    }
    void setShowWindow(bool i_show) { mShowWaiting = i_show; }          // 0x020040b8
    void setHold(int i_frames) { mHold = i_frames < 0 ? 0 : i_frames; }  // 0x02005c98
    void restart() { mRestart = true; }  // 0x020040f4: ask for the amiibo again

    u32 getMessage() const { return mWin.getMessage(); }  // 0x0200409c
    int getSelect() const { return mWin.getSelect(); }    // 0x020040c0
    u32 getResult() const { return mResult; }             // +0x1c
    int getMode() const { return mMode; }
    bool isActive() const;                                // 0x02005bb8: window or busy
    bool isWindowOpen() const { return mWin.isVisible(); }

    // Opens the .bin list when the session waits for a touch (Y on Collection).
    void requestTouch();

    void update(bool i_enable);  // 0x02005528
    void draw();                 // 0x02005cf0

    // Default handler for unexpected results: the error messages of 0x02004100.
    static int defaultHandler(dAmiiboSession_c* i_this, void* i_user);
    // RPX 0x02003bc0: 5 window, 6 ok, 7 cancel, 9 written (the GamePad rumbles 0..4 are not ported).
    static void sound(int i_kind);
    static bool isSoundBusy();  // 0x02003fe8
    static void tickSound();    // 0x02003ed8, once per frame

private:
    enum {
        STATE_IDLE = 0,
        STATE_WAIT = 1,
        STATE_RESULT = 2,
        STATE_MESSAGE = 3,
        STATE_COOLDOWN = 4,
        STATE_INFO = 5,
    };
    void callHandler();  // 0x02004fc4
    void setState(int i_state);

    dAmiiboWin_c mWin;
    Handler mHandler = NULL;
    void* mUser = NULL;
    int mMode;
    int mState = STATE_IDLE;
    u32 mResult = 0;
    int mTimer = 0;
    int mHold = 0;
    int mWriteMask = 7;
    u8 mWriteTag[0x20] = {};
    bool mShowWaiting = false;
    bool mPickerAsked = false;
    bool mRestart = false;
};

#endif /* D_AMIIBO_H */
