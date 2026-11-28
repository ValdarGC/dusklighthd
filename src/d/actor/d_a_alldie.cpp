/**
 * d_a_alldie.cpp
 * Activates a switch when all enemies are defeated 
*/

#include "d/dolzel_rel.h" // IWYU pragma: keep

#include "d/actor/d_a_alldie.h"
#include "d/d_com_inf_game.h"
#include "f_op/f_op_actor_mng.h"

#if TARGET_PC
#include "d/actor/d_a_player.h"
#include "dusk/tphd/LosTable.hpp"
#include "f_op/f_op_scene_mng.h"
#include "f_pc/f_pc_manager.h"

// TPHD 0x020d3f04: in the Cave of Shadows only enemies that are not falling into a pit
// (callback 0x02ad19ec) keep the room uncleared.
static void* daAlldie_losEnemyJudge(void* i_actor, void*) {
    if (i_actor != NULL && fopAcM_IsActor(i_actor) && fopAcM_GetGroup((fopAc_ac_c*)i_actor) == fopAc_ENEMY_e &&
        dusk::tphd::los_enemy_counts(i_actor))
    {
        return i_actor;
    }
    return NULL;
}

static fopAc_ac_c* daAlldie_searchEnemy(s8 roomNo) {
    if (dusk::tphd::los_state() == NULL) {
        return fopAcM_myRoomSearchEnemy(roomNo);
    }
    scene_class* roomProc = fopScnM_SearchByID(dStage_roomControl_c::getStatusProcID(roomNo));
    if (roomProc == NULL) {
        return NULL;
    }
    daPy_py_c* player = (daPy_py_c*)dComIfGp_getPlayer(0);
    fopAc_ac_c* grab = fopAcM_SearchByID(player->getGrabActorID());
    if (grab != NULL && fopAcM_GetGroup(grab) == fopAc_ENEMY_e) {
        return grab;
    }
    return (fopAc_ac_c*)fpcM_JudgeInLayer(fpcM_LayerID(roomProc), daAlldie_losEnemyJudge, NULL);
}
#define ALLDIE_SEARCH_ENEMY(roomNo) daAlldie_searchEnemy(roomNo)
#else
#define ALLDIE_SEARCH_ENEMY(roomNo) fopAcM_myRoomSearchEnemy(roomNo)
#endif

u8 daAlldie_c::getEventNo() {
    return fopAcM_GetParam(this) >> 0x18;
}

u8 daAlldie_c::getSwbit() {
    return fopAcM_GetParam(this) >> 0x8;
}

int daAlldie_c::actionWait() {
    return 1;
}

int daAlldie_c::actionCheck() {
    if (ALLDIE_SEARCH_ENEMY(fopAcM_GetRoomNo(this)) == NULL) {
        mAction = ACT_TIMER;
        mTimer = 65;
    }

    return 1;
}

int daAlldie_c::actionTimer() {
    if (ALLDIE_SEARCH_ENEMY(fopAcM_GetRoomNo(this)) != NULL) {
        mAction = ACT_CHECK;
    } else {
        if (mTimer > 0) {
            mTimer--;
        } else {
            if (mEventIdx == -1) {
                mAction = ACT_WAIT;
            } else {
                mAction = ACT_ORDER;
            }

#if TARGET_PC
            // TPHD 0x020d3fd4: the low parameter byte is the cave section that ends here. While
            // the next section is locked (0x7001+0x5420 for section 2, 0x7002+0x7101 for 3) the
            // alternative switch (param >> 16) shows the exit warp instead of the way down.
            if (dusk::tphd::LosState* los = dusk::tphd::los_state()) {
                const u8 section = fopAcM_GetParam(this) & 0xFF;
                const u8 altSw = (fopAcM_GetParam(this) >> 16) & 0xFF;
                bool useAlt = false;
                if (section == 1) {
                    los->section = 1;
                    useAlt = !dComIfGs_isEventBit(0x7001) || !dComIfGs_isEventBit(0x5420);
                } else if (section == 2) {
                    los->section = 2;
                    useAlt = !dComIfGs_isEventBit(0x7002) || !dComIfGs_isEventBit(0x7101);
                } else if (section == 3) {
                    los->section = 3;
                }
                dComIfGs_onSwitch(useAlt ? altSw : getSwbit(), fopAcM_GetRoomNo(this));
                return 1;
            }
#endif
            dComIfGs_onSwitch(getSwbit(), fopAcM_GetRoomNo(this));
        }
    }

    return 1;
}

int daAlldie_c::actionOrder() {
    if (eventInfo.checkCommandDemoAccrpt()) {
        mAction = ACT_EVENT;
    } else {
        fopAcM_orderOtherEventId(this, mEventIdx, getEventNo(), -1, 0, 1);
    }

    return 1;
}

int daAlldie_c::actionEvent() {
    if (dComIfGp_evmng_endCheck(mEventIdx)) {
        dComIfGp_getEvent()->reset();

        if (mNextEventIdx != -1) {
            mAction = ACT_NEXT;
            fopAcM_orderOtherEventId(this, mNextEventIdx, mMapToolID, -1, 0, 1);
        } else {
            mAction = ACT_WAIT;
            mMapToolID = -1;
        }
    }

    return 1;
}

int daAlldie_c::actionNext() {
    if (eventInfo.checkCommandDemoAccrpt()) {
        mEventIdx = mNextEventIdx;
        s8 roomNo = fopAcM_GetRoomNo(this);

        mNextEventIdx = -1;
        dStage_MapEvent_dt_c* map_evt = dEvt_control_c::searchMapEventData(mMapToolID, roomNo);

        if (map_evt != NULL) {
            mMapToolID = map_evt->field_0x5;
            mNextEventIdx = dComIfGp_getEventManager().getEventIdx(this, mMapToolID);
        } else {
            mMapToolID = -1;
        }

        mAction = ACT_EVENT;
        actionEvent();
    } else {
        fopAcM_orderOtherEventId(this, mNextEventIdx, mMapToolID, -1, 0, 1);
    }

    return 1;
}

int daAlldie_c::execute() {
    switch (mAction) {
    case ACT_CHECK:
        actionCheck();
        break;
    case ACT_TIMER:
        actionTimer();
        break;
    case ACT_ORDER:
        actionOrder();
        break;
    case ACT_EVENT:
        actionEvent();
        break;
    case ACT_NEXT:
        actionNext();
        break;
    default:
        actionWait();
        break;
    }

    return 1;
}

static int daAlldie_Draw(daAlldie_c*) {
    return 1;
}

static int daAlldie_Execute(daAlldie_c* i_this) {
    i_this->execute();
    return 1;
}

static int daAlldie_IsDelete(daAlldie_c*) {
    return 1;
}

static int daAlldie_Delete(daAlldie_c* i_this) {
    i_this->~daAlldie_c();
    return 1;
}

int daAlldie_c::create() {
    fopAcM_ct(this, daAlldie_c);

    s8 roomNo = fopAcM_GetRoomNo(this);

    if (!dComIfGs_isSwitch(getSwbit(), fopAcM_GetRoomNo(this))) {
        mAction = ACT_CHECK;
    } else {
        mAction = ACT_WAIT;
    }

    shape_angle.z = 0;
    shape_angle.x = 0;
    current.angle.z = 0;
    current.angle.x = 0;

    mEventIdx = dComIfGp_getEventManager().getEventIdx(this, getEventNo());
    mMapToolID = -1;
    mNextEventIdx = -1;

    dStage_MapEvent_dt_c* map_evt = dEvt_control_c::searchMapEventData(getEventNo(), roomNo);
    if (map_evt != NULL) {
        mMapToolID = map_evt->field_0x5;
        mNextEventIdx = dComIfGp_getEventManager().getEventIdx(this, mMapToolID);
    }

    eventInfo.setEventId(mEventIdx);
    eventInfo.setMapToolId(getEventNo());

    return cPhs_COMPLEATE_e;
}

static int daAlldie_Create(fopAc_ac_c* i_this) {
    return static_cast<daAlldie_c*>(i_this)->create();
}

static DUSK_CONST actor_method_class l_daAlldie_Method = {
    (process_method_func)daAlldie_Create,
    (process_method_func)daAlldie_Delete,
    (process_method_func)daAlldie_Execute,
    (process_method_func)daAlldie_IsDelete,
    (process_method_func)daAlldie_Draw,
};

DUSK_PROFILE actor_process_profile_definition DUSK_CONST g_profile_ALLDIE = {
    /* Layer ID     */ fpcLy_CURRENT_e,
    /* List ID      */ 2,
    /* List Prio    */ fpcPi_CURRENT_e,
    /* Proc Name    */ fpcNm_ALLDIE_e,
    /* Proc SubMtd  */ &g_fpcLf_Method.base,
    /* Size         */ sizeof(daAlldie_c),
    /* Size Other   */ 0,
    /* Parameters   */ 0,
    /* Leaf SubMtd  */ &g_fopAc_Method.base,
    /* Draw Prio    */ fpcDwPi_ALLDIE_e,
    /* Actor SubMtd */ &l_daAlldie_Method,
    /* Status       */ fopAcStts_UNK_0x40000_e | fopAcStts_UNK_0x4000_e,
    /* Group        */ fopAc_ACTOR_e,
    /* Cull Type    */ fopAc_CULLBOX_6_e,
};
