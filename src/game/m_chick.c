// Copyright (c) ZeniMax Media Inc.
// Licensed under the GNU General Public License 2.0.
/*
==============================================================================

chick

==============================================================================
*/

#include "g_local.h"
#include "m_chick.h"

#define SOUND   sound[!!self->style]

void chick_stand(edict_t *self);
void chick_run(edict_t *self);
static void chick_reslash(edict_t *self);
static void chick_rerocket(edict_t *self);
static void chick_attack1(edict_t *self);

static struct {
    int missile_prelaunch;
    int missile_reload;
    int melee_swing;
    int melee_hit;
    int death1;
    int death2;
    int fall_down;
    int idle[2];
    int pain[3];
    int sight;
    int search;
} sound[2];

static void ChickMoan(edict_t *self)
{
    G_StartSound(self, CHAN_VOICE, random_element(SOUND.idle), 1, ATTN_IDLE);
}

static const mframe_t chick_frames_fidget[] = {
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand, 0, ChickMoan },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand }
};
const mmove_t MMOVE_T(chick_move_fidget) = { FRAME_stand201, FRAME_stand230, chick_frames_fidget, chick_stand };

static void chick_fidget(edict_t *self)
{
    if (self->monsterinfo.aiflags & AI_STAND_GROUND)
        return;
    if (self->enemy)
        return;
    if (frandom() <= 0.3f)
        M_SetAnimation(self, &chick_move_fidget);
}

static const mframe_t chick_frames_stand[] = {
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand },
    { ai_stand, 0, chick_fidget },
};
const mmove_t MMOVE_T(chick_move_stand) = { FRAME_stand101, FRAME_stand130, chick_frames_stand, NULL };

void MONSTERINFO_STAND(chick_stand)(edict_t *self)
{
    M_SetAnimation(self, &chick_move_stand);
}

static const mframe_t chick_frames_start_run[] = {
    { ai_run, 1 },
    { ai_run },
    { ai_run, 0, monster_footstep },
    { ai_run, -1 },
    { ai_run, -1, monster_footstep },
    { ai_run },
    { ai_run, 1 },
    { ai_run, 3 },
    { ai_run, 6 },
    { ai_run, 3 }
};
const mmove_t MMOVE_T(chick_move_start_run) = { FRAME_walk01, FRAME_walk10, chick_frames_start_run, chick_run };

static const mframe_t chick_frames_run[] = {
    { ai_run, 6 },
    { ai_run, 8, monster_footstep },
    { ai_run, 13 },
    { ai_run, 5, monster_done_dodge }, // make sure to clear dodge bit
    { ai_run, 7 },
    { ai_run, 4 },
    { ai_run, 11, monster_footstep },
    { ai_run, 5 },
    { ai_run, 9 },
    { ai_run, 7 }
};

const mmove_t MMOVE_T(chick_move_run) = { FRAME_walk11, FRAME_walk20, chick_frames_run, NULL };

static const mframe_t chick_frames_walk[] = {
    { ai_walk, 6 },
    { ai_walk, 8, monster_footstep },
    { ai_walk, 13 },
    { ai_walk, 5 },
    { ai_walk, 7 },
    { ai_walk, 4 },
    { ai_walk, 11, monster_footstep },
    { ai_walk, 5 },
    { ai_walk, 9 },
    { ai_walk, 7 }
};

const mmove_t MMOVE_T(chick_move_walk) = { FRAME_walk11, FRAME_walk20, chick_frames_walk, NULL };

void MONSTERINFO_WALK(chick_walk)(edict_t *self)
{
    M_SetAnimation(self, &chick_move_walk);
}

void MONSTERINFO_RUN(chick_run)(edict_t *self)
{
    monster_done_dodge(self);

    if (self->monsterinfo.aiflags & AI_STAND_GROUND)
        M_SetAnimation(self, &chick_move_stand);
    else if (self->monsterinfo.active_move == &chick_move_walk || self->monsterinfo.active_move == &chick_move_start_run)
        M_SetAnimation(self, &chick_move_run);
    else
        M_SetAnimation(self, &chick_move_start_run);
}

static const mframe_t chick_frames_pain1[] = {
    { ai_move },
    { ai_move },
    { ai_move },
    { ai_move },
    { ai_move }
};
const mmove_t MMOVE_T(chick_move_pain1) = { FRAME_pain101, FRAME_pain105, chick_frames_pain1, chick_run };

static const mframe_t chick_frames_pain2[] = {
    { ai_move },
    { ai_move },
    { ai_move },
    { ai_move },
    { ai_move }
};
const mmove_t MMOVE_T(chick_move_pain2) = { FRAME_pain201, FRAME_pain205, chick_frames_pain2, chick_run };

static const mframe_t chick_frames_pain3[] = {
    { ai_move },
    { ai_move, 0, monster_footstep },
    { ai_move, -6 },
    { ai_move, 3, monster_footstep },
    { ai_move, 11 },
    { ai_move, 3, monster_footstep },
    { ai_move },
    { ai_move },
    { ai_move, 4 },
    { ai_move, 1 },
    { ai_move },
    { ai_move, -3 },
    { ai_move, -4 },
    { ai_move, 5 },
    { ai_move, 7 },
    { ai_move, -2 },
    { ai_move, 3 },
    { ai_move, -5 },
    { ai_move, -2 },
    { ai_move, -8 },
    { ai_move, 2, monster_footstep }
};
const mmove_t MMOVE_T(chick_move_pain3) = { FRAME_pain301, FRAME_pain321, chick_frames_pain3, chick_run };

void PAIN(chick_pain)(edict_t *self, edict_t *other, float kick, int damage, mod_t mod)
{
    monster_done_dodge(self);

    if (level.time < self->pain_debounce_time)
        return;

    self->pain_debounce_time = level.time + Time_FromSec(3);

    G_StartSound(self, CHAN_VOICE, random_element(SOUND.pain), 1, ATTN_NORM);

    if (!M_ShouldReactToPain(self, mod))
        return; // no pain anims in nightmare

    // PMM - clear this from blindfire
    self->monsterinfo.aiflags &= ~AI_MANUAL_STEERING;

    if (damage <= 10)
        M_SetAnimation(self, &chick_move_pain1);
    else if (damage <= 25)
        M_SetAnimation(self, &chick_move_pain2);
    else
        M_SetAnimation(self, &chick_move_pain3);

    // PMM - clear duck flag
    if (self->monsterinfo.aiflags & AI_DUCKED)
        monster_duck_up(self);
}

void MONSTERINFO_SETSKIN(chick_setpain)(edict_t *self)
{
    if (self->health < (self->max_health / 2))
        self->s.skinnum |= 1;
    else
        self->s.skinnum &= ~1;
}

static void chick_dead(edict_t *self)
{
    self->r.box.maxs.z = 8 * G_EntityScale(self);
    monster_dead(self);
}

static void chick_shrink(edict_t *self)
{
    self->r.box.maxs.z = 12 * G_EntityScale(self);
    self->r.svflags |= SVF_DEADMONSTER;
    trap_LinkEntity(self);
}

static void chick_fall_down(edict_t *self)
{
    G_StartSound(self, CHAN_VOICE, SOUND.fall_down, 1, ATTN_NORM);
}

static const mframe_t chick_frames_death2[] = {
    { ai_move, -6 },
    { ai_move },
    { ai_move, -1 },
    { ai_move, -5, monster_footstep },
    { ai_move },
    { ai_move, -1 },
    { ai_move, -2 },
    { ai_move, 1 },
    { ai_move, 10 },
    { ai_move, 2 },
    { ai_move, 3, monster_footstep },
    { ai_move, 1 },
    { ai_move, 2 },
    { ai_move },
    { ai_move, 3 },
    { ai_move, 3 },
    { ai_move, 1, monster_footstep },
    { ai_move, -3 },
    { ai_move, -5 },
    { ai_move, 4 },
    { ai_move, 15, chick_shrink },
    { ai_move, 14, chick_fall_down },
    { ai_move, 1 }
};
const mmove_t MMOVE_T(chick_move_death2) = { FRAME_death201, FRAME_death223, chick_frames_death2, chick_dead };

static const mframe_t chick_frames_death1[] = {
    { ai_move },
    { ai_move, 0, monster_footstep },
    { ai_move, -7 },
    { ai_move, 4, monster_footstep },
    { ai_move, 11, chick_shrink },
    { ai_move },
    { ai_move, 0, monster_footstep },
    { ai_move },
    { ai_move },
    { ai_move },
    { ai_move, 0, monster_footstep },
    { ai_move }
};
const mmove_t MMOVE_T(chick_move_death1) = { FRAME_death101, FRAME_death112, chick_frames_death1, chick_dead };

static const gib_def_t chick_gibs[] = {
    { "models/objects/gibs/bone/tris.md2", 2 },
    { "models/objects/gibs/sm_meat/tris.md2", 3 },
    { "models/monsters/bitch/gibs/arm.md2", 1, GIB_SKINNED | GIB_UPRIGHT },
    { "models/monsters/bitch/gibs/foot.md2", 1, GIB_SKINNED | GIB_UPRIGHT },
    { "models/monsters/bitch/gibs/tube.md2", 1, GIB_SKINNED | GIB_UPRIGHT },
    { "models/monsters/bitch/gibs/chest.md2", 1, GIB_SKINNED },
    { "models/monsters/bitch/gibs/head.md2", 1, GIB_HEAD | GIB_SKINNED },
    { 0 }
};

static const gib_def_t ironvore_gibs[] = {
    { "models/objects/gibs/bone/tris.md2", 2 },
    { "models/objects/gibs/sm_meat/tris.md2", 3 },
    { "models/monsters/ironvore/gibs/g_arm1.md2", 1, GIB_SKINNED | GIB_UPRIGHT },
    { "models/monsters/ironvore/gibs/g_arm2.md2", 1, GIB_SKINNED | GIB_UPRIGHT },
    { "models/monsters/ironvore/gibs/g_leg.md2", 1, GIB_SKINNED | GIB_UPRIGHT },
    { "models/monsters/ironvore/gibs/g_torso.md2", 1, GIB_SKINNED },
    { "models/monsters/ironvore/gibs/g_head.md2", 1, GIB_HEAD | GIB_SKINNED },
    { 0 }
};

void DIE(chick_die)(edict_t *self, edict_t *inflictor, edict_t *attacker, int damage, vec3_t point, mod_t mod)
{
    // check for gib
    if (M_CheckGib(self, mod)) {
        G_StartSound(self, CHAN_VOICE, G_SoundIndex("misc/udeath.wav"), 1, ATTN_NORM);
        self->s.skinnum /= 2;
        ThrowGibs(self, damage, chick_gibs);
        self->deadflag = true;
        return;
    }

    if (self->deadflag)
        return;

    // regular death
    self->deadflag = true;
    self->takedamage = true;

    if (brandom()) {
        M_SetAnimation(self, &chick_move_death1);
        G_StartSound(self, CHAN_VOICE, SOUND.death1, 1, ATTN_NORM);
    } else {
        M_SetAnimation(self, &chick_move_death2);
        G_StartSound(self, CHAN_VOICE, SOUND.death2, 1, ATTN_NORM);
    }
}

// PMM - changes to duck code for new dodge

static const mframe_t chick_frames_duck[] = {
    { ai_move, 0, monster_duck_down },
    { ai_move, 1 },
    { ai_move, 4, monster_duck_hold },
    { ai_move, -4 },
    { ai_move, -5, monster_duck_up },
    { ai_move, 3 },
    { ai_move, 1 }
};
const mmove_t MMOVE_T(chick_move_duck) = { FRAME_duck01, FRAME_duck07, chick_frames_duck, chick_run };

static void ChickSlash(edict_t *self)
{
    vec3_t aim = { MELEE_DISTANCE, self->r.box.mins.x, 10 };
    G_StartSound(self, CHAN_WEAPON, SOUND.melee_swing, 1, ATTN_NORM);
    fire_hit(self, aim, irandom2(10, 16), 100);
}

static void chick_fire_rocket(edict_t *self, vec3_t start, vec3_t dir)
{
    if (self->style)
        monster_fire_plasma(self, start, dir, 35, 725, MZ2_IRONVORE_PLASMA, 45, 45);
    else if (self->s.skinnum > 1)
        monster_fire_heat(self, start, dir, 50, 500, MZ2_CHICK_ROCKET_1, 0.075f);
    else
        monster_fire_rocket(self, start, dir, 50, 650, MZ2_CHICK_ROCKET_1);
}

static void ChickRocket(edict_t *self)
{
    vec3_t  forward, right;
    vec3_t  start;
    vec3_t  dir;
    vec3_t  vec;
    trace_t trace; // PMM - check target
    int     rocketSpeed;
    // pmm - blindfire
    vec3_t target;
    bool   blindfire;

    if (!self->enemy || !self->enemy->r.inuse) // PGM
        return;                                // PGM

    blindfire = self->monsterinfo.aiflags & AI_MANUAL_STEERING;

    AngleVectors(self->s.angles, &forward, &right, NULL);
    start = M_ProjectFlashSource(self, monster_flash_offset[MZ2_CHICK_ROCKET_1], forward, right);

    // [Paril-KEX]
    if (self->style)
        rocketSpeed = 725;
    else if (self->s.skinnum > 1)
        rocketSpeed = 500;
    else
        rocketSpeed = 650;

    // PMM
    if (blindfire)
        target = self->monsterinfo.blind_fire_target;
    else
        target = self->enemy->s.origin;
    // pmm
    // PGM
    vec = target;
    //  PMM - blindfire shooting
    if (blindfire) {
    // pmm
    // don't shoot at feet if they're above where i'm shooting from.
    } else if (frandom() < 0.33f || (start.z < self->enemy->r.absbox.mins.z)) {
        vec.z += self->enemy->viewheight;
    } else {
        vec.z = self->enemy->r.absbox.mins.z + 1;
    }
    dir = Vec3_Direction(vec, start);
    // PGM

    //======
    // PMM - lead target  (not when blindfiring)
    // 20, 35, 50, 65 chance of leading
    if ((!blindfire) && (frandom() < 0.35f))
        M_PredictAim(self, self->enemy, start, rocketSpeed, PA_NONE, 0, &dir, &vec);
    // PMM - lead target
    //======

    // pmm blindfire doesn't check target (done in checkattack)
    // paranoia, make sure we're not shooting a target right next to us
    trace = G_TraceLine(start, vec, self->s.number, MASK_PROJECTILE);
    if (blindfire) {
        // blindfire has different fail criteria for the trace
        if (!(trace.startsolid || trace.allsolid || (trace.fraction < 0.5f))) {
            chick_fire_rocket(self, start, dir);
        } else {
            // geez, this is bad.  she's avoiding about 80% of her blindfires due to hitting things.
            // hunt around for a good shot
            // try shifting the target to the left a little (to help counter her large offset)
            vec = Vec3_MA(target, -10, right);
            dir = Vec3_Direction(vec, start);
            trace = G_TraceLine(start, vec, self->s.number, MASK_PROJECTILE);
            if (!(trace.startsolid || trace.allsolid || (trace.fraction < 0.5f))) {
                chick_fire_rocket(self, start, dir);
            } else {
                // ok, that failed.  try to the right
                vec = Vec3_MA(target, 10, right);
                dir = Vec3_Direction(vec, start);
                trace = G_TraceLine(start, vec, self->s.number, MASK_PROJECTILE);
                if (!(trace.startsolid || trace.allsolid || (trace.fraction < 0.5f)))
                    chick_fire_rocket(self, start, dir);
            }
        }
    } else {
        if (trace.fraction > 0.5f || g_edicts[trace.entnum].r.solid != SOLID_BSP)
            chick_fire_rocket(self, start, dir);
    }
}

static void Chick_PreAttack1(edict_t *self)
{
    G_StartSound(self, CHAN_VOICE, SOUND.missile_prelaunch, 1, ATTN_NORM);

    if (self->monsterinfo.aiflags & AI_MANUAL_STEERING) {
        vec3_t aim = Vec3_Sub(self->monsterinfo.blind_fire_target, self->s.origin);
        self->ideal_yaw = vectoyaw(aim);
    }
}

static void ChickReload(edict_t *self)
{
    G_StartSound(self, CHAN_VOICE, SOUND.missile_reload, 1, ATTN_NORM);
}

static const mframe_t chick_frames_start_attack1[] = {
    { ai_charge, 0, Chick_PreAttack1 },
    { ai_charge },
    { ai_charge },
    { ai_charge, 4 },
    { ai_charge },
    { ai_charge, -3 },
    { ai_charge, 3 },
    { ai_charge, 5 },
    { ai_charge, 7, monster_footstep },
    { ai_charge },
    { ai_charge },
    { ai_charge },
    { ai_charge, 0, chick_attack1 }
};
const mmove_t MMOVE_T(chick_move_start_attack1) = { FRAME_attak101, FRAME_attak113, chick_frames_start_attack1, NULL };

static void chick_rerocket2(edict_t *self)
{
    chick_rerocket(self);
    monster_footstep(self);
}

static const mframe_t chick_frames_attack1[] = {
    { ai_charge, 19, ChickRocket },
    { ai_charge, -6, monster_footstep },
    { ai_charge, -5 },
    { ai_charge, -2 },
    { ai_charge, -7, monster_footstep },
    { ai_charge },
    { ai_charge, 1 },
    { ai_charge, 10, ChickReload },
    { ai_charge, 4 },
    { ai_charge, 5, monster_footstep },
    { ai_charge, 6 },
    { ai_charge, 6 },
    { ai_charge, 4 },
    { ai_charge, 3, chick_rerocket2 }
};
const mmove_t MMOVE_T(chick_move_attack1) = { FRAME_attak114, FRAME_attak127, chick_frames_attack1, NULL };

static const mframe_t chick_frames_end_attack1[] = {
    { ai_charge, -3 },
    { ai_charge },
    { ai_charge, -6 },
    { ai_charge, -4 },
    { ai_charge, -2, monster_footstep }
};
const mmove_t MMOVE_T(chick_move_end_attack1) = { FRAME_attak128, FRAME_attak132, chick_frames_end_attack1, chick_run };

static void chick_rerocket(edict_t *self)
{
    if (self->monsterinfo.aiflags & AI_MANUAL_STEERING) {
        self->monsterinfo.aiflags &= ~AI_MANUAL_STEERING;
        M_SetAnimation(self, &chick_move_end_attack1);
        return;
    }

    if (!M_CheckClearShot(self, monster_flash_offset[MZ2_CHICK_ROCKET_1])) {
        M_SetAnimation(self, &chick_move_end_attack1);
        return;
    }

    if (self->enemy->health > 0 && range_to(self, self->enemy) > RANGE_MELEE && visible(self, self->enemy) && frandom() <= 0.7f)
        M_SetAnimation(self, &chick_move_attack1);
    else
        M_SetAnimation(self, &chick_move_end_attack1);
}

static void chick_attack1(edict_t *self)
{
    M_SetAnimation(self, &chick_move_attack1);
}

static const mframe_t chick_frames_slash[] = {
    { ai_charge, 1 },
    { ai_charge, 7, ChickSlash },
    { ai_charge, -7, monster_footstep },
    { ai_charge, 1 },
    { ai_charge, -1 },
    { ai_charge, 1 },
    { ai_charge },
    { ai_charge, 1 },
    { ai_charge, -2, chick_reslash }
};
const mmove_t MMOVE_T(chick_move_slash) = { FRAME_attak204, FRAME_attak212, chick_frames_slash, NULL };

static const mframe_t chick_frames_end_slash[] = {
    { ai_charge, -6 },
    { ai_charge, -1 },
    { ai_charge, -6 },
    { ai_charge, 0, monster_footstep }
};
const mmove_t MMOVE_T(chick_move_end_slash) = { FRAME_attak213, FRAME_attak216, chick_frames_end_slash, chick_run };

static void chick_reslash(edict_t *self)
{
    if (self->enemy->health > 0 && range_to(self, self->enemy) <= RANGE_MELEE && frandom() <= 0.9f)
        M_SetAnimation(self, &chick_move_slash);
    else
        M_SetAnimation(self, &chick_move_end_slash);
}

static void chick_slash(edict_t *self)
{
    M_SetAnimation(self, &chick_move_slash);
}

static const mframe_t chick_frames_start_slash[] = {
    { ai_charge, 1 },
    { ai_charge, 8 },
    { ai_charge, 3 }
};
const mmove_t MMOVE_T(chick_move_start_slash) = { FRAME_attak201, FRAME_attak203, chick_frames_start_slash, chick_slash };

void MONSTERINFO_MELEE(chick_melee)(edict_t *self)
{
    M_SetAnimation(self, &chick_move_start_slash);
}

void MONSTERINFO_ATTACK(chick_attack)(edict_t *self)
{
    if (!M_CheckClearShot(self, monster_flash_offset[MZ2_CHICK_ROCKET_1]))
        return;

    monster_done_dodge(self);

    // PMM
    if (self->monsterinfo.attack_state == AS_BLIND) {
        float chance;

        // setup shot probabilities
        if (self->monsterinfo.blind_fire_delay < Time_FromSec(1.0f))
            chance = 1.0f;
        else if (self->monsterinfo.blind_fire_delay < Time_FromSec(7.5f))
            chance = 0.4f;
        else
            chance = 0.1f;

        // minimum of 5.5 seconds, plus 0-1, after the shots are done
        self->monsterinfo.blind_fire_delay += random_time_sec(5.5f, 6.5f);

        // don't shoot at the origin
        if (Vec3_IsEmpty(self->monsterinfo.blind_fire_target))
            return;

        // don't shoot if the dice say not to
        if (frandom() > chance)
            return;

        // turn on manual steering to signal both manual steering and blindfire
        self->monsterinfo.aiflags |= AI_MANUAL_STEERING;
        M_SetAnimation(self, &chick_move_start_attack1);
        self->monsterinfo.attack_finished = level.time + random_time_sec(0, 2);
        return;
    }
    // pmm

    M_SetAnimation(self, &chick_move_start_attack1);
}

void MONSTERINFO_SIGHT(chick_sight)(edict_t *self, edict_t *other)
{
    G_StartSound(self, CHAN_VOICE, SOUND.sight, 1, ATTN_NORM);
}

void MONSTERINFO_SEARCH(chick_search)(edict_t *self)
{
    G_StartSound(self, CHAN_VOICE, SOUND.search, 1, ATTN_NORM);
}

//===========
// PGM
bool MONSTERINFO_BLOCKED(chick_blocked)(edict_t *self, float dist)
{
    if (blocked_checkplat(self, dist))
        return true;

    return false;
}
// PGM
//===========

bool MONSTERINFO_DUCK(chick_duck)(edict_t *self, gtime_t eta)
{
    if ((self->monsterinfo.active_move == &chick_move_start_attack1) ||
        (self->monsterinfo.active_move == &chick_move_attack1)) {
        // if we're shooting don't dodge
        self->monsterinfo.unduck(self);
        return false;
    }

    M_SetAnimation(self, &chick_move_duck);

    return true;
}

bool MONSTERINFO_SIDESTEP(chick_sidestep)(edict_t *self)
{
    if ((self->monsterinfo.active_move == &chick_move_start_attack1) ||
        (self->monsterinfo.active_move == &chick_move_attack1) ||
        (self->monsterinfo.active_move == &chick_move_pain3))
        // if we're shooting, don't dodge
        return false;

    if (self->monsterinfo.active_move != &chick_move_run)
        M_SetAnimation(self, &chick_move_run);

    return true;
}

void PR_monster_chick(void)
{
    sound[0].missile_prelaunch = G_SoundIndex("chick/chkatck1.wav");
    sound[0].missile_reload = G_SoundIndex("chick/chkatck5.wav");
    sound[0].melee_swing = G_SoundIndex("chick/chkatck3.wav");
    sound[0].melee_hit = G_SoundIndex("chick/chkatck4.wav");
    sound[0].death1 = G_SoundIndex("chick/chkdeth1.wav");
    sound[0].death2 = G_SoundIndex("chick/chkdeth2.wav");
    sound[0].fall_down = G_SoundIndex("chick/chkfall1.wav");
    sound[0].idle[0] = G_SoundIndex("chick/chkidle1.wav");
    sound[0].idle[1] = G_SoundIndex("chick/chkidle2.wav");
    sound[0].pain[0] = G_SoundIndex("chick/chkpain1.wav");
    sound[0].pain[1] = G_SoundIndex("chick/chkpain2.wav");
    sound[0].pain[2] = G_SoundIndex("chick/chkpain3.wav");
    sound[0].sight = G_SoundIndex("chick/chksght1.wav");
    sound[0].search = G_SoundIndex("chick/chksrch1.wav");
}

void PR_monster_ironvore(void)
{
    sound[1].missile_prelaunch = G_SoundIndex("shalrath/ironattack.wav");
    sound[1].missile_reload = G_SoundIndex("chick/chkatck5.wav");
    sound[1].melee_swing = G_SoundIndex("chick/chkatck3.wav");
    sound[1].melee_hit = G_SoundIndex("chick/chkatck4.wav");
    sound[1].death1 = G_SoundIndex("shalrath/death_s.wav");
    sound[1].death2 = G_SoundIndex("shalrath/death_s.wav");
    sound[1].fall_down = G_SoundIndex("chick/chkfall1.wav");
    sound[1].idle[0] = G_SoundIndex("shalrath/idle_s.wav");
    sound[1].idle[1] = G_SoundIndex("shalrath/idle_s.wav");
    sound[1].pain[0] = G_SoundIndex("shalrath/pain_s.wav");
    sound[1].pain[1] = G_SoundIndex("shalrath/pain_s.wav");
    sound[1].pain[2] = G_SoundIndex("shalrath/pain_s.wav");
    sound[1].sight = G_SoundIndex("shalrath/sight_s.wav");
    sound[1].search = G_SoundIndex("shalrath/idle_s.wav");
}

/*QUAKED monster_chick (1 .5 0) (-16 -16 -24) (16 16 32) Ambush Trigger_Spawn Sight
 */
static void SP_monster_chick_x(edict_t *self)
{
    self->movetype = MOVETYPE_STEP;
    self->r.solid = SOLID_BBOX;
    self->r.box = Box3_FromSize(16, 0, 56);

    self->health = 175 * st.health_multiplier;
    self->gib_health = -70;
    self->mass = 200;

    self->pain = chick_pain;
    self->die = chick_die;

    self->monsterinfo.stand = chick_stand;
    self->monsterinfo.walk = chick_walk;
    self->monsterinfo.run = chick_run;
    // pmm
    self->monsterinfo.dodge = M_MonsterDodge;
    self->monsterinfo.duck = chick_duck;
    self->monsterinfo.unduck = monster_duck_up;
    self->monsterinfo.sidestep = chick_sidestep;
    self->monsterinfo.blocked = chick_blocked; // PGM
    // pmm
    self->monsterinfo.attack = chick_attack;
    self->monsterinfo.melee = chick_melee;
    self->monsterinfo.sight = chick_sight;
    self->monsterinfo.search = chick_search;
    self->monsterinfo.setskin = chick_setpain;

    M_SetAnimation(self, &chick_move_stand);
    self->monsterinfo.scale = MODEL_SCALE;

    // PMM
    self->monsterinfo.blindfire = true;
    self->monsterinfo.duck_height = 32;
    // pmm
    walkmonster_start(self);
}

void SP_monster_chick(edict_t *self)
{
    self->style = 0;
    self->s.modelindex = G_ModelIndex("models/monsters/bitch/tris.md2");
    SP_monster_chick_x(self);
    G_PrecacheGibs(chick_gibs);
    G_SoundIndex("chick/chkatck2.wav");
}

// RAFAEL
/*QUAKED monster_chick_heat (1 .5 0) (-16 -16 -24) (16 16 32) Ambush Trigger_Spawn Sight
 */
void SP_monster_chick_heat(edict_t *self)
{
    self->s.skinnum = 2;
    SP_monster_chick(self);
    G_SoundIndex("weapons/railgr1a.wav");
}
// RAFAEL

void SP_monster_ironvore(edict_t *self)
{
    self->style = 1;
    self->s.modelindex = G_ModelIndex("models/monsters/ironvore/tris.md2");
    SP_monster_chick_x(self);
    G_PrecacheGibs(ironvore_gibs);
    G_SoundIndex("weapons/plasshot.wav");
}
