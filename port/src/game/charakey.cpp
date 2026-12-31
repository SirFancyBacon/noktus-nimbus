#include "common.h"
#include "input/controls.hpp"

/* The per-character attack key handlers: Toan's, Ungaga's and Goro's. Their
 * timing is their actions' events (game/action_events.hpp). */

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <optional>
#include <print>
#include <set>
#include <string>

#include "btactstatus.hpp"
#include "btmisc.hpp"
#include "charakey.hpp"
#include "character.hpp"
#include "clothread.hpp"
#include "combat/hits.hpp"
#include "collisiondata.hpp"
#include "action_events.hpp"
#include "combat/actions.hpp"
#include "combat/trace.hpp"
#include "dataread.hpp"
#include "dun/gameloop.hpp"
#include "frame.hpp"
#include "framevu1.hpp"
#include "gamepad.hpp"
#include "itemdata.hpp"
#include "motionmodel.hpp"
#include "shot_effect.hpp"
#include "shot_freefuncs.hpp"
#include "snd.hpp"
#include "userstatus.hpp"
#include "weaponeffect.hpp"

namespace dc::game {

void ToanKey_On() {
    if (BtActStatus.special_cooldown > 0) {
        return;
    }

    if (BtActStatus.action_on == 0) {
        sceVu0FVECTOR rotation;

        BtActStatus.refill_frames = 0;
        BtActStatus.action_no = 0x24;
        BtActStatus.action_on = 1;
        BtActStatus.action_step = 0;
        BtActStatus.charge_time = 1.0f;
        BtActStatus.charge_level = 0;
        driveNoInterpolate = 1;
        CharaMain.motion_type.state.time = 136.0f;
        BtActStatus.combo_window = 0;
        BtActStatus.combo_queued = 0;
        BtActStatus.frames_since_attack = 0;
        CharaMain.GetRotation(rotation);
        BtActStatus.swing_heading = rotation[1];
    } else {
        if (BtActStatus.action_no == 0x24 && BtActStatus.combo_window != 0 && BtActStatus.action_gauge >= 20.0f) {
            BtActStatus.combo_queued = 1;
            BtActStatus.refill_frames = 0;
        }

        if (BtActStatus.action_no == 0x25 && BtActStatus.combo_window != 0 && BtActStatus.action_gauge >= 20.0f) {
            BtActStatus.combo_queued = 1;
            BtActStatus.refill_frames = 0;
        }

        if (BtActStatus.action_no == 0x26 && BtActStatus.combo_window != 0 && BtActStatus.action_gauge >= 20.0f) {
            BtActStatus.combo_queued = 1;
            BtActStatus.refill_frames = 0;
        }

        if (BtActStatus.action_no == 0x27 && BtActStatus.combo_window != 0 && BtActStatus.action_gauge >= 20.0f) {
            BtActStatus.combo_queued = 1;
            BtActStatus.refill_frames = 0;
        }
    }
}

void ToanKey_Play() {
    float time = CharaMain.motion_type.state.time;
    int   damage = NowWeaponHave->attack;

    if (StatusErrCheck(AILMENT_STAMINA) != 0) {
        damage *= 2;
    }

    // Its actions' events: attacks, sounds, trails and moves.
    PlayActionEvents(combat::Character::Toan, CharaMain, false, damage);

    constexpr std::array swing_motions{0x25, 0x26, 0x27, 0x28};

    for (int motion : swing_motions) {
        float swing_start = CharaMain.motion_type.motion_info[motion].start;
        float swing_end = CharaMain.motion_type.motion_info[motion].end;

        if (swing_start < time && swing_end > time) {
            BtActStatus.swinging = 1;
        }
    }

    sceVu0FVECTOR forward = {0.0f, 0.0f, 1.0f, 1.0f};
    sceVu0FVECTOR rotation;
    sceVu0FMATRIX matrix;

    CharaMain.frame->GetRotation(rotation);
    sceVu0UnitMatrix(matrix);
    sceVu0RotMatrixY(matrix, matrix, rotation[1]);
    sceVu0ApplyMatrix(BtActStatus.move_vector, matrix, forward);

    if (BtActStatus.action_no == 0x24) {
        BtActStatus.motion_no = 0x24;

        if (!input::controls::Held(input::controls::Action::Attack)) {
            BtActStatus.action_step = 1;
        }

        float end = CharaMain.motion_type.motion_info[0x24].end;

        BtActStatus.combo_window = 1;

        if (time >= end - 1.0f && time <= end) {
            if (BtActStatus.action_step == 0) {
                BtActStatus.action_no = 14;
                BtActStatus.motion_no = 14;
                BtActStatus.action_gauge = 0.0f;
                BtActStatus.move_power = 0.0f;
            } else if (BtActStatus.combo_queued == 1) {
                BtActStatus.action_gauge -= 25.0f;

                if (BtActStatus.action_gauge <= 0.0f) {
                    BtActStatus.action_gauge = 0.0f;
                }

                BtActStatus.action_no = 0x25;
                BtActStatus.motion_no = 0x25;
                driveNoInterpolate = 1;
                CharaMain.frame->SearchFrame("dcol1");
                BtActStatus.frames_since_attack = 0;
                BtActStatus.swing_heading = atan2f(BtActStatus.move_x, BtActStatus.move_z);
            } else {
                if (lockOnTargetFlag != 0) {
                    BtActStatus.motion_no = 0x12;
                }

                BtActStatus.unk_028 = 0;
                BtActStatus.motion_no = 0;
                BtActStatus.action_on = 0;
                BtActStatus.move_power = 0.0f;
                BtActStatus.move_power_decay = 0.0f;
                BtActStatus.special_cooldown = 15;
            }

            BtActStatus.combo_window = 0;
            BtActStatus.combo_queued = 0;
        }
    }

    if (BtActStatus.action_no == 0x25) {
        if (BtActStatus.stick_strength > 0.0f) {
            CharaMain.frame->SetRotation(0.0f, unitRotation(static_cast<CFrameVu1 *>(CharaMain.frame), BtActStatus.swing_heading), 0.0f);
        }

        BtActStatus.motion_no = 0x25;

        float end = CharaMain.motion_type.motion_info[0x25].end;

        BtActStatus.combo_window = 1;

        if (time >= end - 1.0f && time <= end) {
            if (BtActStatus.combo_queued == 1) {
                BtActStatus.action_gauge -= 25.0f;

                if (BtActStatus.action_gauge <= 0.0f) {
                    BtActStatus.action_gauge = 0.0f;
                }

                BtActStatus.action_no = 0x26;
                BtActStatus.motion_no = 0x26;
                driveNoInterpolate = 1;
                CharaMain.frame->SearchFrame("dcol1");
                BtActStatus.frames_since_attack = 0;
                BtActStatus.swing_heading = atan2f(BtActStatus.move_x, BtActStatus.move_z);
            } else {
                if (lockOnTargetFlag != 0) {
                    BtActStatus.motion_no = 0x12;
                }

                BtActStatus.unk_028 = 0;
                BtActStatus.motion_no = 0;
                BtActStatus.action_on = 0;
                BtActStatus.move_power = 0.0f;
                BtActStatus.move_power_decay = 0.0f;
            }

            BtActStatus.combo_window = 0;
            BtActStatus.combo_queued = 0;
        }
    }

    if (BtActStatus.action_no == 0x26) {
        if (BtActStatus.stick_strength > 0.0f) {
            CharaMain.frame->SetRotation(0.0f, unitRotation(static_cast<CFrameVu1 *>(CharaMain.frame), BtActStatus.swing_heading), 0.0f);
        }

        BtActStatus.motion_no = 0x26;

        float end = CharaMain.motion_type.motion_info[0x26].end;

        BtActStatus.combo_window = 1;

        if (time >= end - 1.0f && time <= end) {
            if (BtActStatus.combo_queued == 1) {
                BtActStatus.action_gauge -= 25.0f;

                if (BtActStatus.action_gauge <= 0.0f) {
                    BtActStatus.action_gauge = 0.0f;
                }

                BtActStatus.action_no = 0x27;
                BtActStatus.motion_no = 0x27;
                driveNoInterpolate = 1;
                CharaMain.frame->SearchFrame("dcol1");
                BtActStatus.frames_since_attack = 0;
                BtActStatus.swing_heading = atan2f(BtActStatus.move_x, BtActStatus.move_z);
            } else {
                if (lockOnTargetFlag != 0) {
                    BtActStatus.motion_no = 0x12;
                }

                BtActStatus.unk_028 = 0;
                BtActStatus.motion_no = 0;
                BtActStatus.action_on = 0;
                BtActStatus.move_power = 0.0f;
                BtActStatus.move_power_decay = 0.0f;
            }

            BtActStatus.combo_window = 0;
            BtActStatus.combo_queued = 0;
        }
    }

    if (BtActStatus.action_no == 0x27) {
        if (BtActStatus.stick_strength > 0.0f) {
            CharaMain.frame->SetRotation(0.0f, unitRotation(static_cast<CFrameVu1 *>(CharaMain.frame), BtActStatus.swing_heading), 0.0f);
        }

        BtActStatus.motion_no = 0x27;

        float end = CharaMain.motion_type.motion_info[0x27].end;

        BtActStatus.combo_window = 1;

        if (time >= end - 1.0f && time <= end) {
            if (BtActStatus.combo_queued == 1) {
                BtActStatus.action_gauge -= 25.0f;

                if (BtActStatus.action_gauge <= 0.0f) {
                    BtActStatus.action_gauge = 0.0f;
                }

                BtActStatus.action_no = 0x28;
                BtActStatus.motion_no = 0x28;
                driveNoInterpolate = 1;
                CharaMain.frame->SearchFrame("dcol1");
                BtActStatus.frames_since_attack = 0;
            } else {
                if (lockOnTargetFlag != 0) {
                    BtActStatus.motion_no = 0x12;
                }

                BtActStatus.unk_028 = 0;
                BtActStatus.motion_no = 0;
                BtActStatus.action_on = 0;
                BtActStatus.move_power = 0.0f;
                BtActStatus.move_power_decay = 0.0f;
            }

            BtActStatus.combo_window = 0;
            BtActStatus.combo_queued = 0;
        }
    }

    if (BtActStatus.action_no == 0x28) {
        BtActStatus.motion_no = 0x28;

        float end = CharaMain.motion_type.motion_info[0x28].end;

        if (time >= end - 1.0f && time <= end) {
            if (lockOnTargetFlag != 0) {
                BtActStatus.motion_no = 0x12;
            }

            BtActStatus.unk_028 = 0;
            BtActStatus.motion_no = 0;
            BtActStatus.action_on = 0;
            BtActStatus.move_power = 0.0f;
            BtActStatus.move_power_decay = 0.0f;
            BtActStatus.combo_window = 0;
            BtActStatus.combo_queued = 0;
        }
    }

    if (BtActStatus.action_no == 14) {
        if (!input::controls::Held(input::controls::Action::Attack)) {
            BtActStatus.action_step = 1;
        }

        BtActStatus.motion_no = 14;
        BtActStatus.charge_time += 0.016666667f;

        if (BtActStatus.charge_time >= 1.5f && BtActStatus.charge_level == 0) {
            BtActStatus.charge_level = 1;
            setUnitAmbientAnime(15.0f, 1.0f, 0.0f, 122.0f, 208.0f);
        }

        if (UserStatus->skill_owned[0] != 0 && BtActStatus.charge_time >= 2.5f && BtActStatus.charge_level == 1) {
            BtActStatus.charge_level = 2;
            setUnitAmbientAnime(15.0f, 1.0f, 0.0f, 122.0f, 208.0f);
        }

        if (BtActStatus.action_step == 1) {
            if (BtActStatus.charge_time >= 1.5f) {
                int charged = 0;

                if (UserStatus->skill_owned[0] != 0 && BtActStatus.charge_time >= 2.5f) {
                    charged = 1;
                }

                if (BtActStatus.charge_time >= 3.0f) {
                    BtActStatus.charge_time = 3.0f;
                }

                if (charged == 0) {
                    BtActStatus.action_no = 0xF;
                    BtActStatus.motion_no = 0xF;
                    driveNoInterpolate = 1;
                    SwordDmgCheck1(2.0f, 0);
                }

                if (charged != 0) {
                    sceVu0FVECTOR shot_pos;
                    sceVu0FVECTOR shot_vector = {0.0001f, 0.9998f, 0.0001f, 1.0f};

                    sceVu0CopyVector(shot_pos, CharaMain.pos);
                    // Toan's full charge's wave: his level 2 charged attack's (combat/hits.hpp), as the blade's hits of action 24.
                    combat::hits::BeginFiring({.attacker = combat::hits::Attacker::Character, .who = 0, .move = combat::hits::Move::Charged, .step = 2, .action = 24});
                    NowMainEffect->Set(shot_pos, shot_vector, 0, -1, 0, nullptr, -1);
                    combat::hits::EndFiring();
                    NowMainEffect->SetVsMonster(NowWeaponHave->vs_monster);
                    NowMainEffect->SetWepStatus(NowWeaponHave->flags);
                    NowMainEffect->SetDmg(static_cast<int>(1.5f * static_cast<float>(damage)));
                    NowMainEffect->SetWait(45);
                    NowMainEffect->SetAttribute(GetWeaponElementAttr(NowWeaponHave->best_elem));
                    SwordDmgCheck1(3.0f, 0);
                    BtActStatus.action_no = 0x18;
                    BtActStatus.motion_no = 0x18;
                    driveNoInterpolate = 1;
                    SndSePlay(SE_CHARA_SHOUT_4, -1, 0);
                }
            } else {
                if (lockOnTargetFlag != 0) {
                    BtActStatus.motion_no = 0x12;
                }

                BtActStatus.unk_028 = 0;
                BtActStatus.motion_no = 0;
                BtActStatus.action_on = 0;
            }
        }
    }

    if (BtActStatus.action_no == 0x18) {
        BtActStatus.invincible_frames = 0x1770;
        BtActStatus.action_busy = 1;
        BtActStatus.can_act = 0;
        BtActStatus.motion_no = 0x18;

        float end = CharaMain.motion_type.motion_info[0x18].end;

        if (time >= end - 1.0f && time <= end) {
            if (lockOnTargetFlag != 0) {
                BtActStatus.motion_no = 0x12;
            }

            BtActStatus.unk_028 = 0;
            BtActStatus.motion_no = 0;
            BtActStatus.action_on = 0;
            BtActStatus.invincible_frames = 0;
            BtActStatus.action_busy = 0;
            BtActStatus.can_act = 1;
        }
    }

    if (BtActStatus.action_no == 0xF) {
        BtActStatus.motion_no = 0xF;
        BtActStatus.invincible_frames = 0x1770;
        BtActStatus.action_busy = 1;
        BtActStatus.can_act = 0;

        float end = CharaMain.motion_type.motion_info[15].end;

        if (time >= end - 1.0f && time <= end) {
            BtActStatus.action_no = 0x10;
            BtActStatus.motion_no = 0x10;
            driveNoInterpolate = 1;
            CharaMain.motion_type.state.time = CharaMain.motion_type.motion_info[16].start;
        }
    }

    if (BtActStatus.action_no == 0x10) {
        BtActStatus.motion_no = 0x10;

        if (BtActStatus.jump_velocity_y <= -0.4f) {
            BtActStatus.action_no = 3;
            driveNoInterpolate = 1;
            CWeaponFx.Set(0x14, 16.0f, 64.0f);
            CharaMain.motion_type.state.time = CharaMain.motion_type.motion_info[3].start;
            SndSePlay(SE_CHARA_SHOUT_3, -1, 0);
        }
    }

    if (BtActStatus.action_no == 3) {
        BtActStatus.motion_no = 3;

        float end = CharaMain.motion_type.motion_info[3].end;

        if (time >= end - 1.0f && time <= end) {
            BtActStatus.action_no = 0x19;
            driveNoInterpolate = 1;
            CharaMain.motion_type.state.time = CharaMain.motion_type.motion_info[0x19].start;
        }
    }

    if (BtActStatus.action_no == 0x19) {
        BtActStatus.motion_no = 0x19;

        if (BtActStatus.ground_height < 2.0f) {
            BtActStatus.action_no = 0x11;
            BtActStatus.jumping = 0;
            driveNoInterpolate = 1;
            CharaMain.motion_type.state.time = CharaMain.motion_type.motion_info[0x11].start;
        }
    }

    if (BtActStatus.action_no == 0x11) {
        BtActStatus.motion_no = 0x11;

        float end = CharaMain.motion_type.motion_info[0x11].end;

        if (time >= end - 1.0f && time <= end) {
            if (lockOnTargetFlag != 0) {
                BtActStatus.motion_no = 0x12;
            }

            BtActStatus.unk_028 = 0;
            BtActStatus.motion_no = 0;
            BtActStatus.action_on = 0;
            BtActStatus.invincible_frames = 0;
            BtActStatus.action_busy = 0;
            BtActStatus.can_act = 1;
        }
    }
}

void UngagaKey_On() {
    if (BtActStatus.special_cooldown > 0) {
        return;
    }

    CUserStatus *status = UserStatus;

    status->skill_owned[4] = 1;

    if (BtActStatus.action_on == 0) {
        sceVu0FVECTOR rotation;

        BtActStatus.refill_frames = 0;
        BtActStatus.action_no = 0x25;
        BtActStatus.action_on = 1;
        BtActStatus.action_step = 0;
        BtActStatus.charge_time = 1.0f;
        BtActStatus.charge_level = 0;
        driveNoInterpolate = 1;
        CharaMain.motion_type.state.time = 136.0f;
        BtActStatus.combo_window = 0;
        BtActStatus.combo_queued = 0;
        BtActStatus.frames_since_attack = 0;
        CharaMain.GetRotation(rotation);
        BtActStatus.swing_heading = rotation[1];
    } else {
        if (BtActStatus.action_no == 0x25 && BtActStatus.combo_window != 0 && BtActStatus.action_gauge >= 40.0f) {
            BtActStatus.combo_queued = 1;
            BtActStatus.refill_frames = 0;
        }

        if (BtActStatus.action_no == 0x26 && BtActStatus.combo_window != 0 && BtActStatus.action_gauge >= 40.0f) {
            BtActStatus.combo_queued = 1;
            BtActStatus.refill_frames = 0;
        }
    }
}

void UngagaKey_Play() {
    float         time = CharaMain.motion_type.state.time;
    int damage = NowWeaponHave->attack;

    if (StatusErrCheck(AILMENT_STAMINA) != 0) {
        damage *= 2;
    }

    // Its actions' events: attacks, sounds, trails and moves.
    PlayActionEvents(combat::Character::Ungaga, CharaMain, false, damage);

    constexpr std::array swing_motions{0x25, 0x26, 0x27};

    for (int motion : swing_motions) {
        float swing_start = CharaMain.motion_type.motion_info[motion].start;
        float swing_end = CharaMain.motion_type.motion_info[motion].end;

        if (swing_start < time && swing_end > time) {
            BtActStatus.swinging = 1;
        }
    }


    sceVu0FVECTOR forward = {0.0f, 0.0f, 1.0f, 1.0f};
    sceVu0FVECTOR rotation;
    sceVu0FMATRIX matrix;

    CharaMain.frame->GetRotation(rotation);
    sceVu0UnitMatrix(matrix);
    sceVu0RotMatrixY(matrix, matrix, rotation[1]);
    sceVu0ApplyMatrix(BtActStatus.move_vector, matrix, forward);

    if (BtActStatus.action_no == 0x25) {
        if (!input::controls::Held(input::controls::Action::Attack)) {
            BtActStatus.action_step = 1;
        }

        BtActStatus.motion_no = 0x25;

        float end = CharaMain.motion_type.motion_info[0x25].end;

        BtActStatus.combo_window = 1;

        if (time >= end - 1.0f && time <= end) {
            if (BtActStatus.combo_queued == 1) {
                BtActStatus.action_gauge -= 20.0f;

                if (BtActStatus.action_gauge <= 0.0f) {
                    BtActStatus.action_gauge = 0.0f;
                }

                BtActStatus.action_no = 0x26;
                BtActStatus.motion_no = 0x26;
                driveNoInterpolate = 1;
                BtActStatus.frames_since_attack = 0;
                BtActStatus.combo_window = 0;
                BtActStatus.combo_queued = 0;
                BtActStatus.swing_heading = atan2f(BtActStatus.move_x, BtActStatus.move_z);
            } else {
                if (BtActStatus.action_step == 0) {
                    BtActStatus.motion_no = 13;
                    BtActStatus.action_no = 13;
                    driveNoInterpolate = 1;
                    return;
                }

                if (lockOnTargetFlag != 0) {
                    BtActStatus.motion_no = 0x12;
                }

                BtActStatus.unk_028 = 0;
                BtActStatus.motion_no = 0;
                BtActStatus.action_on = 0;
                BtActStatus.move_power = 0.0f;
                BtActStatus.move_power_decay = 0.0f;
                BtActStatus.special_cooldown = 20;
            }
        }
    }

    if (BtActStatus.action_no == 0x26) {
        if (!input::controls::Held(input::controls::Action::Attack)) {
            BtActStatus.action_step = 1;
        }

        BtActStatus.motion_no = 0x26;

        float end = CharaMain.motion_type.motion_info[0x26].end;

        BtActStatus.combo_window = 1;

        if (time >= end - 0.5f && time <= end) {
            if (BtActStatus.combo_queued == 1) {
                BtActStatus.action_gauge -= 20.0f;

                if (BtActStatus.action_gauge <= 0.0f) {
                    BtActStatus.action_gauge = 0.0f;
                }

                BtActStatus.action_no = 0x27;
                BtActStatus.motion_no = 0x27;
                driveNoInterpolate = 1;
                BtActStatus.frames_since_attack = 0;
                BtActStatus.combo_window = 0;
                BtActStatus.combo_queued = 0;
            } else {
                if (lockOnTargetFlag != 0) {
                    BtActStatus.motion_no = 0x12;
                }

                BtActStatus.unk_028 = 0;
                BtActStatus.motion_no = 0;
                BtActStatus.action_on = 0;
                BtActStatus.move_power = 0.0f;
                BtActStatus.move_power_decay = 0.0f;
            }
        }
    }

    if (BtActStatus.action_no == 0x27) {
        if (!input::controls::Held(input::controls::Action::Attack)) {
            BtActStatus.action_step = 1;
        }

        BtActStatus.motion_no = 0x27;

        float end = CharaMain.motion_type.motion_info[0x27].end;

        BtActStatus.combo_window = 1;

        if (time >= end - 1.0f && time <= end) {
            if (lockOnTargetFlag != 0) {
                BtActStatus.motion_no = 0x12;
            }

            BtActStatus.unk_028 = 0;
            BtActStatus.motion_no = 0;
            BtActStatus.action_on = 0;
            BtActStatus.move_power = 0.0f;
            BtActStatus.move_power_decay = 0.0f;
        }
    }

    if (BtActStatus.action_no == 13) {
        if (!input::controls::Held(input::controls::Action::Attack)) {
            BtActStatus.action_step = 1;
        }

        BtActStatus.motion_no = 13;

        if (BtActStatus.action_step != 0) {
            BtActStatus.unk_028 = 0;
            BtActStatus.motion_no = 0;
            BtActStatus.action_on = 0;

            if (lockOnTargetFlag != 0) {
                BtActStatus.motion_no = 0x12;
            }
        }

        float end = CharaMain.motion_type.motion_info[13].end;

        if (time >= end - 2.0f && time <= end) {
            BtActStatus.motion_no = 14;
            BtActStatus.action_no = 14;
            SndSePlay(SE_CHARA_SHOUT_3, -1, 0);
        }
    }

    if (BtActStatus.action_no == 14) {
        if (!input::controls::Held(input::controls::Action::Attack)) {
            BtActStatus.action_step = 1;
        }

        BtActStatus.motion_no = 14;

        static int wait;
        static s8  init;

        if (init == 0) {
            wait = 0;
            init = 1;
        }

        wait++;

        if (wait >= 30) {
            sceVu0FVECTOR effect_pos;
            sceVu0FVECTOR effect_vector;

            SndSeSeqPlayStop(0x192, 30, 1);
            wait = 0;
            getFramePos(static_cast<CFrameVu1 *>(CharaMain.frame), "weapon", effect_pos);
            getCharacterVector(effect_vector, 0.0f);
            effect_vector[0] += effect_pos[0];
            effect_vector[1] += effect_pos[1];
            effect_vector[2] += effect_pos[2];
            // Ungaga's charge's wave (combat/hits.hpp).
            combat::hits::BeginFiring({.attacker = combat::hits::Attacker::Character, .who = 4, .move = combat::hits::Move::Charged, .step = 1, .action = 14});
            NowMainEffect->Set(effect_pos, effect_vector, 4, 2, 0, nullptr, -1);
            combat::hits::EndFiring();
            NowMainEffect->SetVsMonster(NowWeaponHave->vs_monster);
            NowMainEffect->SetWepStatus(NowWeaponHave->flags);
            NowMainEffect->SetAttribute(GetWeaponElementAttr(NowWeaponHave->best_elem));
            NowMainEffect->SetDmg(static_cast<int>(1.5f * static_cast<float>(damage)));
            NowMainEffect->SetWait(45);
            SwordDmgCheck1(0.8f, 0);
        }

        if (BtActStatus.action_step != 0) {
            BtActStatus.motion_no = 0xF;
            BtActStatus.action_no = 0xF;
        }
    }

    if (BtActStatus.action_no == 0xF) {
        BtActStatus.motion_no = 0xF;

        float end = CharaMain.motion_type.motion_info[15].end;

        if (time >= end - 2.0f && time <= end) {
            BtActStatus.unk_028 = 0;
            BtActStatus.motion_no = 0;
            BtActStatus.action_on = 0;

            if (lockOnTargetFlag != 0) {
                BtActStatus.motion_no = 0x12;
            }

            NowMainEffect->EndEffect();
        }
    }
}

void GoroKey_On() {
    if (BtActStatus.action_on == 0) {
        if (BtActStatus.action_gauge >= 100.0f) {
            sceVu0FVECTOR rotation;

            BtActStatus.action_no = 0x24;
            BtActStatus.action_on = 1;
            BtActStatus.action_step = 0;
            BtActStatus.charge_time = 1.0f;
            BtActStatus.action_gauge = 0.0f;
            BtActStatus.charge_level = 0;
            driveNoInterpolate = 1;
            CharaMain.motion_type.state.time = 136.0f;
            BtActStatus.combo_window = 0;
            BtActStatus.combo_queued = 0;
            BtActStatus.frames_since_attack = 0;
            CharaMain.GetRotation(rotation);
            BtActStatus.swing_heading = rotation[1];
        }

        return;
    }
}

void GoroKey_Play() {
    float time = CharaMain.motion_type.state.time;
    int   damage = NowWeaponHave->attack;

    if (StatusErrCheck(AILMENT_STAMINA) != 0) {
        damage *= 2;
    }

    // Its actions' events: attacks, sounds, moves, its shockwave and camera shakes; the charge's damage scale is the shockwave's too, on the
    // frame both are.
    PlayActionEvents(combat::Character::Goro, CharaMain, false, damage);

    sceVu0FVECTOR forward = {0.0f, 0.0f, 1.0f, 1.0f};
    sceVu0FVECTOR rotation;
    sceVu0FMATRIX matrix;

    CharaMain.frame->GetRotation(rotation);
    sceVu0UnitMatrix(matrix);
    sceVu0RotMatrixY(matrix, matrix, rotation[1]);
    sceVu0ApplyMatrix(BtActStatus.move_vector, matrix, forward);

    if (BtActStatus.action_no == 0x24) {
        BtActStatus.motion_no = 0x24;

        if (!input::controls::Held(input::controls::Action::Attack)) {
            BtActStatus.action_step = 1;
        }

        float end = CharaMain.motion_type.motion_info[36].end;

        BtActStatus.combo_window = 1;

        if (InAction(CharaMain, 0x24, 5.0, 5.5) && BtActStatus.action_step == 0) {
            BtActStatus.action_step = 0;
            BtActStatus.motion_no = 13;
            BtActStatus.action_no = 13;
            BtActStatus.move_power = 0.0f;
            BtActStatus.move_power_decay = 0.0f;
            return;
        }

        if (time >= end - 1.0f && time <= end) {
            if (lockOnTargetFlag != 0) {
                BtActStatus.motion_no = 0x12;
            }

            BtActStatus.unk_028 = 0;
            BtActStatus.motion_no = 0;
            BtActStatus.action_on = 0;
            BtActStatus.move_power = 0.0f;
            BtActStatus.move_power_decay = 0.0f;
            BtActStatus.combo_window = 0;
            BtActStatus.combo_queued = 0;
        }
    }

    if (BtActStatus.action_no == 13) {
        BtActStatus.action_step++;

        if (BtActStatus.action_step >= 45) {
            if (BtActStatus.action_step == 45) {
                setUnitAmbientAnime(15.0f, 1.0f, 0.0f, 122.0f, 208.0f);
            }

            BtActStatus.action_step = 46;
        }

        BtActStatus.motion_no = 13;

        if (!input::controls::Held(input::controls::Action::Attack)) {
            if (BtActStatus.action_step < 45) {
                sceVu0FVECTOR restart_rotation;

                BtActStatus.action_on = 1;
                BtActStatus.action_step = 0;
                BtActStatus.charge_time = 1.0f;
                BtActStatus.action_gauge -= 15.0f;
                BtActStatus.charge_level = 0;
                BtActStatus.combo_window = 0;
                BtActStatus.combo_queued = 0;
                BtActStatus.frames_since_attack = 0;
                CharaMain.GetRotation(restart_rotation);
                BtActStatus.swing_heading = restart_rotation[1];
                BtActStatus.action_no = 0x24;
            } else {
                BtActStatus.action_no = 14;
                BtActStatus.action_gauge = 0.0f;
                BtActStatus.invincible_frames = 1;
                BtActStatus.action_busy = 1;
                BtActStatus.can_act = 0;
                BtActStatus.invincible_frames = 0x3E7;
                SwordDmgCheck1(2.0f, 0);
                SndSePlay(SE_GORO_SMASH, -1, 0);
            }
        }
    }

    if (BtActStatus.action_no == 14) {
        BtActStatus.motion_no = 14;

        float end = CharaMain.motion_type.motion_info[14].end;

        if (time >= end - 1.0f && time <= end) {
            BtActStatus.unk_028 = 0;
            BtActStatus.motion_no = 0;
            BtActStatus.action_on = 0;
            BtActStatus.invincible_frames = 0;
            BtActStatus.action_busy = 0;
            BtActStatus.invincible_frames = 0;
            BtActStatus.can_act = 1;

            if (lockOnTargetFlag != 0) {
                BtActStatus.motion_no = 0x12;
            }
        }
    }
}

} // namespace dc::game
