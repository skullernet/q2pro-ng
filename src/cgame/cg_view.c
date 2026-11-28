/*
Copyright (C) 1997-2001 Id Software, Inc.
Copyright (c) ZeniMax Media Inc.

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program; if not, write to the Free Software Foundation, Inc.,
51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/
// cg_view.c -- player rendering positioning

#include "cg_local.h"

static const cg_entity_t *CG_GetPlayerEntity(void)
{
    const cg_entity_t *ent = &cg_entities[cg.frame->ps.clientnum];

    if (ent->serverframe != cg.frame->number)
        return NULL;
    if (!ent->current.modelindex)
        return NULL;

    return ent;
}

/*
==============
CG_AddViewWeapon
==============
*/
static void CG_AddViewWeapon(void)
{
    const cg_entity_t *ent;
    const player_state_t *ps;
    entity_t    gun;        // view model
    renderfx_t  shellfx;
    int         i;

    // allow the gun to be completely removed
    if (cg_gun.integer < 1)
        return;

    // don't draw gun if center handed
    if (cg_gun.integer == 1 && info_hand.integer == 2)
        return;

    // find states to interpolate between
    ps = &cg.frame->ps;

    memset(&gun, 0, sizeof(gun));

    gun.model = cgs.models.precache[ps->gunindex];
    gun.skinnum = ps->gunskin;
    if (!gun.model)
        return;

    // set up gun position
    gun.origin = cg.refdef.vieworg;
    gun.angles = cg.refdef.viewangles;

    if (!(ps->rdflags & RDF_NO_WEAPON_BOB) && !cg_skip_view_modifiers.integer) {
        // gun angles from bobbing
        gun.angles.roll += cg.xyspeed * cg.bobfracsin * 0.005f;
        gun.angles.yaw += cg.xyspeed * cg.bobfracsin * 0.01f;
        gun.angles.pitch += cg.xyspeed * fabsf(cg.bobfracsin) * 0.005f;

        cg.slow_view_angles = Vec3_Add(cg.slow_view_angles, cg.viewangles_delta);

        // gun angles from delta movement
        for (i = 0; i < 3; i++) {
            float d = cg.slow_view_angles.xyz[i];

            if (!d)
                continue;

            if (d > 180)
                d -= 360;
            if (d < -180)
                d += 360;

            d = Q_clipf(d, -45, 45);

            // [Sam-KEX] Apply only half-delta. Makes the weapons look less detached from the player.
            if (i == ROLL)
                gun.angles.xyz[i] += (0.1f * d) * 0.5f;
            else
                gun.angles.xyz[i] += (0.2f * d) * 0.5f;

            float reduction_factor = cg.viewangles_delta.xyz[i] ? 50 : 150;

            if (d > 0)
                d = max(0, d - cgs.frametime * reduction_factor);
            else if (d < 0)
                d = min(0, d + cgs.frametime * reduction_factor);

            cg.slow_view_angles.xyz[i] = d;
        }
    }

    gun.origin = Vec3_MA(gun.origin, cg_gun_y.value, cg.v_forward);
    gun.origin = Vec3_MA(gun.origin, cg_gun_x.value, cg.v_right);
    gun.origin = Vec3_MA(gun.origin, cg_gun_z.value, cg.v_up);

    // run weapon model animation
    if (cg.weapon.prev_frame != ps->gunframe) {
        gtime_t delta = cg.time - cg.weapon.anim_start;
        gtime_t frametime = BASE_FRAMETIME >> ps->gunrate;
        float frac;

        if (delta > frametime) {
            cg.weapon.prev_frame = ps->gunframe;
            frac = 1;
        } else if (delta > 0) {
            frac = (float)delta / frametime;
        } else {
            frac = 0;
        }

        gun.oldframe = cg.weapon.prev_frame;
        gun.backlerp = 1.0f - frac;
    } else {
        gun.oldframe = ps->gunframe;
    }
    gun.frame = ps->gunframe;

    gun.flags = RF_MINLIGHT | RF_DEPTHHACK | RF_WEAPONMODEL;
    gun.alpha = Q_clipf(cg_gunalpha.value, 0.1f, 1.0f);

    ent = CG_GetPlayerEntity();

    // add alpha from cvar or player entity
    if (ent && gun.alpha == 1.0f)
        gun.alpha = CG_LerpEntityAlpha(ent);

    if (gun.alpha != 1.0f)
        gun.flags |= RF_TRANSLUCENT;

    if (cg_gunfov.value > 0) {
        float fov_x, fov_y;

        fov_x = Q_clipf(cg_gunfov.value, 30, MAX_FOV);
        if (cg_adjustfov.integer) {
            fov_y = V_CalcFov(fov_x, 4, 3);
            fov_x = V_CalcFov(fov_y, scr_vrect.height, scr_vrect.width);
        } else {
            fov_y = V_CalcFov(fov_x, scr_vrect.width, scr_vrect.height);
        }

        gun.oldorigin.x = fov_x;
        gun.oldorigin.y = fov_y;
        gun.flags |= RF_FOVHACK;
    }

    if ((info_hand.integer == 1 && cg_gun.integer == 1) || cg_gun.integer == 3)
        gun.flags |= RF_LEFTHAND;

    trap_R_AddEntity(&gun);

    // add shell effect from player entity
    if (ent && (shellfx = CG_EntityShellEffect(&ent->current))) {
        gun.alpha *= 0.30f;
        gun.flags |= shellfx | RF_TRANSLUCENT;
        trap_R_AddEntity(&gun);
    }

    // add muzzle flash
    if (!cg.weapon.muzzle.model)
        return;

    if (cg.time - cg.weapon.muzzle.time > MUZZLE_TIME) {
        cg.weapon.muzzle.model = 0;
        return;
    }

    gun.flags &= RF_FOVHACK | RF_LEFTHAND;
    gun.flags |= RF_FULLBRIGHT | RF_DEPTHHACK | RF_WEAPONMODEL | RF_TRANSLUCENT;
    gun.alpha = 1.0f;
    gun.model = cg.weapon.muzzle.model;
    gun.skinnum = 0;
    gun.scale = cg.weapon.muzzle.scale;
    gun.backlerp = 0.0f;
    gun.frame = gun.oldframe = 0;

    vec3_t forward, right, up;
    AngleVectors(gun.angles, &forward, &right, &up);

    gun.origin = Vec3_MA(gun.origin, cg.weapon.muzzle.offset.forward, forward);
    gun.origin = Vec3_MA(gun.origin, cg.weapon.muzzle.offset.right, right);
    gun.origin = Vec3_MA(gun.origin, cg.weapon.muzzle.offset.up, up);

    gun.angles = cg.refdef.viewangles;
    gun.angles.roll += cg.weapon.muzzle.roll;

    trap_R_AddEntity(&gun);
}

static void CG_RunViewKicks(int frame)
{
    vec3_t angles, origin;
    float ratio;

    // add angles based on weapon kick
    angles = cg.weapon.kick.angles;
    cg.weapon.kick.angles = vec3_origin;

    // add offset based on weapon kick
    origin = cg.weapon.kick.origin;
    cg.weapon.kick.origin = vec3_origin;

    // add angles based on damage kick
    if (cg.v_dmg_time > cg.time) {
        ratio = (float)(cg.v_dmg_time - cg.time) / DAMAGE_TIME;
        angles.pitch += ratio * cg.v_dmg_pitch;
        angles.roll += ratio * cg.v_dmg_roll;
    }

    // add pitch based on fall kick
    if (cg.fall_time > cg.time) {
        ratio = (float)(cg.fall_time - cg.time) / FALL_TIME;
        angles.pitch += ratio * cg.fall_value;

        // add fall height
        origin.z -= ratio * cg.fall_value * 0.4f;
    }

    cg.kick_angles[frame] = angles;
    cg.kick_origin[frame] = origin;
}

static void CG_CalcViewOffset(void)
{
    if (cg.frame->ps.pm_type != PM_NORMAL)
        return;
    if (cg_skip_view_modifiers.integer)
        return;

    // run kick angles at 10 Hz
    if (true) {
        int ofs = (cg.time / BASE_FRAMETIME) & 1;
        float f = (cg.time % BASE_FRAMETIME) * BASE_1_FRAMETIME;

        if (cg.kick_frame != ofs) {
            CG_RunViewKicks(ofs ^ 1);
            cg.kick_frame = ofs;
        }

        vec3_t kick = Vec3_Lerp(cg.kick_angles[ofs], cg.kick_angles[ofs ^ 1], f);
        cg.refdef.viewangles = Vec3_Add(cg.refdef.viewangles, kick);

        kick = Vec3_Lerp(cg.kick_origin[ofs], cg.kick_origin[ofs ^ 1], f);
        cg.refdef.vieworg = Vec3_Add(cg.refdef.vieworg, kick);
    }

    // run earthquake angles at 40 Hz
    if (cg.quake_time > cg.time) {
        int ofs = (cg.time / Time_FromHertz(40)) & 1;
        float f = (cg.time % Time_FromHertz(40)) * (1.0f / Time_FromHertz(40));

        if (cg.quake_frame != ofs) {
            cg.quake_angles[ofs ^ 1] = Vec3_CenterRandom();
            cg.quake_frame = ofs;
        }

        vec3_t kick = Vec3_Lerp(cg.quake_angles[ofs], cg.quake_angles[ofs ^ 1], f);

        f = cg.quake_time * 0.25f / cg.time;
        cg.refdef.viewangles = Vec3_MA(cg.refdef.viewangles, f, kick);
    }

    // add angles based on velocity
    float delta = Vec3_Dot(cg.slowvelocity, cg.v_forward);
    cg.refdef.viewangles.pitch += delta * cg_run_pitch.value;

    delta = Vec3_Dot(cg.slowvelocity, cg.v_right);
    cg.refdef.viewangles.roll += delta * cg_run_roll.value;

    float factor = 1;
    if ((cg.predicted_ps.pm_flags & (PMF_DUCKED | PMF_ON_GROUND)) == (PMF_DUCKED | PMF_ON_GROUND))
        factor = 6;
    CG_AdvanceValue(&cg.bob_factor, factor, 50);

    // add angles based on bob
    delta = fabsf(cg.bobfracsin) * cg_bob_pitch.value * cg.xyspeed * cg.bob_factor;
    cg.refdef.viewangles.pitch += delta;

    delta = cg.bobfracsin * cg_bob_roll.value * cg.xyspeed * cg.bob_factor;
    cg.refdef.viewangles.roll += delta;

    // add bob height
    float bob = fabsf(cg.bobfracsin) * cg.xyspeed * cg_bob_up.value;
    if (bob > 6)
        bob = 6;
    cg.refdef.vieworg.z += bob;
}

static void CG_SetupFirstPersonView(void)
{
    if (cg.teleported) {
        cg.kick_angles[0] = cg.kick_angles[1] = vec3_origin;
        cg.kick_origin[0] = cg.kick_origin[1] = vec3_origin;
        cg.v_dmg_time = cg.fall_time = 0;
    }

    cg.bobfracsin = sinf(cg.predicted_ps.bobtime * (M_PIf / 128));
    cg.xyspeed = Vec2_Length(Vec2_FromVec3(cg.slowvelocity));

    CG_CalcViewOffset();

    // add the weapon
    CG_AddViewWeapon();

    cg.third_person_view = false;
}

// need to interpolate bmodel positions, or third person view would be very jerky
static trace_t CG_LerpedTrace(const trace_args_t *args)
{
    trace_t trace, tr;
    const cg_entity_t *ent;
    vec3_t org, ang;

    // check against world
    tr = trap_BoxTrace(args, MODELINDEX_WORLD);
    tr.entnum = ENTITYNUM_WORLD;
    if (tr.fraction == 0)
        return tr;  // blocked by the world

    // check all other solid models
    for (int i = 0; i < cg.num_solid_entities; i++) {
        ent = cg.solid_entities[i];

        // special value for bmodel
        if (ent->current.solid != PACKED_BSP)
            continue;

        org = Vec3_Lerp(ent->prev.origin, ent->current.origin, cg.lerpfrac);
        ang = Vec3_LerpAngles(ent->prev.angles, ent->current.angles, cg.lerpfrac);

        trace = trap_TransformedBoxTrace(args, ent->current.modelindex, org, ang);

        CM_ClipEntity(&tr, &trace, ent->current.number);
    }

    return tr;
}

/*
===============
CG_SetupThirdPersionView
===============
*/
static void CG_SetupThirdPersionView(void)
{
    vec3_t focus;
    float fscale, rscale;
    float dist, angle, range;
    trace_t trace;

    // if dead, set a nice view angle
    if (cg.frame->ps.stats[STAT_HEALTH] <= 0) {
        cg.refdef.viewangles.roll = 0;
        cg.refdef.viewangles.pitch = 10;
    }

    focus = Vec3_MA(cg.refdef.vieworg, 512, cg.v_forward);
    cg.refdef.vieworg.z += 8;

    cg.refdef.viewangles.pitch *= 0.5f;
    AngleVectors(cg.refdef.viewangles, &cg.v_forward, &cg.v_right, &cg.v_up);

    angle = DEG2RAD(cg_thirdperson_angle.value);
    range = cg_thirdperson_range.value;
    fscale = cosf(angle);
    rscale = sinf(angle);
    cg.refdef.vieworg = Vec3_MA(cg.refdef.vieworg, -range * fscale, cg.v_forward);
    cg.refdef.vieworg = Vec3_MA(cg.refdef.vieworg, -range * rscale, cg.v_right);

    trace_args_t args = {
        .start = cg.player_entity_origin,
        .end = cg.refdef.vieworg,
        .box = Box3_FromRadius(4),
        .entnum = ENTITYNUM_NONE,
        .mask = CONTENTS_SOLID
    };

    trace = CG_LerpedTrace(&args);
    cg.refdef.vieworg = trace.endpos;
    cg.third_person_alpha = trace.fraction;

    focus = Vec3_Sub(focus, cg.refdef.vieworg);
    dist = Vec2_Length(Vec2_FromVec3(focus));

    cg.refdef.viewangles.pitch = -RAD2DEG(atan2f(focus.z, dist));
    cg.refdef.viewangles.yaw -= cg_thirdperson_angle.value;

    cg.third_person_view = true;
}

static void CG_FinishViewValues(void)
{
    if (cg_thirdperson.integer && CG_GetPlayerEntity())
        CG_SetupThirdPersionView();
    else
        CG_SetupFirstPersonView();
}

static void CG_ScreenEffects(void)
{
    // add for contents
    contents_t contents = CG_PointContents(cg.refdef.vieworg);

    if (contents & MASK_WATER)
        cg.refdef.rdflags |= RDF_UNDERWATER;
    else
        cg.refdef.rdflags &= ~RDF_UNDERWATER;

    if (contents & CONTENTS_LAVA)
        BG_AddBlend(&cg.refdef.screen_blend, Vec4(1.0f, 0.3f, 0.0f, 0.6f));
    else if (contents & CONTENTS_SLIME)
        BG_AddBlend(&cg.refdef.screen_blend, Vec4(0.0f, 0.1f, 0.05f, 0.6f));
    else if (contents & CONTENTS_WATER)
        BG_AddBlend(&cg.refdef.screen_blend, Vec4(0.5f, 0.3f, 0.2f, 0.4f));

    // add depth of field
    if (cg.draw_weapon_wheel || cg.draw_powerup_wheel || (trap_Key_GetDest() & KEY_MENU))
        cg.refdef.rdflags |= RDF_DOF;
    else
        cg.refdef.rdflags &= ~RDF_DOF;
}

#define S 0.57735f

static const vec3_t size_probe_dirs[SIZE_PROBES] = {
    { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 },
    {-1, 0, 0 }, { 0,-1, 0 }, { 0, 0,-1 },
    { S, S, S }, {-S, S, S }, { S,-S, S }, {-S,-S, S },
    { S, S,-S }, {-S, S,-S }, { S,-S,-S }, {-S,-S,-S },
};

#undef S

static void CG_RunSizeProbes(void)
{
    if (cg.time < cg.size_probe_time)
        return;

    vec3_t end = Vec3_MA(cg.refdef.vieworg, 8192, size_probe_dirs[cg.size_probe_index]);
    trace_t tr = CG_TraceLine(cg.refdef.vieworg, end, ENTITYNUM_NONE, MASK_SOLID);
    cg.size_probes[cg.size_probe_index] = Vec3_Sub(tr.endpos, cg.refdef.vieworg);

    if (cg.size_probe_index == 2 && (tr.surface_flags & SURF_SKY))
        cg.size_probes[cg.size_probe_index].z += 4096;
    if (cg.size_probe_index == 5)
        cg.size_probe_ground_surf = tr.surface_id;

    cg.size_probe_index = (cg.size_probe_index + 1) % SIZE_PROBES;
    cg.size_probe_time = cg.time + SIZE_PROBE_TIME;
}

static void CG_UpdateReverb(void)
{
    reverb_preset_t preset;
    surface_info_t info;
    box3_t box;
    float len;

    if (!s_reverb.integer)
        return;

    CG_RunSizeProbes();

    if (cg.time < cg.reverb_time) {
        if (cg.reverb_lerp) {
            float lerp = 1.0f - (float)(cg.reverb_time - cg.time) / REVERB_TIME;
            cg.listener.reverb[cg.reverb_index    ].gain = lerp;
            cg.listener.reverb[cg.reverb_index ^ 1].gain = 1.0f - lerp;
        }
        return;
    }

    box = Box3_FromPoints(cg.size_probes, SIZE_PROBES);
    len = Box3_Diameter(box);

    // hardcoded, not going to parse json shit for this
    if (len <= 200) {
        preset = REVERB_PRESET_SEWERPIPE;
    } else if (len <= 500) {
        trap_GetSurfaceInfo(cg.size_probe_ground_surf, &info);
        if (!strcmp(info.material, "boot") ||
            !strcmp(info.material, "mech") ||
            !strcmp(info.material, "clank"))
            preset = REVERB_PRESET_STONEROOM;
        else if (!strcmp(info.material, "grass") ||
                 !strcmp(info.material, "flesh") ||
                 !strcmp(info.material, "water") ||
                 !strcmp(info.material, "snow"))
            preset = REVERB_PRESET_ROOM;
        else
            preset = REVERB_PRESET_LIVINGROOM;
    } else if (len <= 900) {
        trap_GetSurfaceInfo(cg.size_probe_ground_surf, &info);
        if (!strcmp(info.material, "grass") ||
            !strcmp(info.material, "flesh") ||
            !strcmp(info.material, "water") ||
            !strcmp(info.material, "snow"))
            preset = REVERB_PRESET_ARENA;
        else
            preset = REVERB_PRESET_HANGAR;
    } else if (len <= 1200) {
        preset = REVERB_PRESET_AUDITORIUM;
    } else if (len <= 1600) {
        preset = REVERB_PRESET_CONCERTHALL;
    } else if (len <= 2000) {
        preset = REVERB_PRESET_CITY;
    } else {
        preset = REVERB_PRESET_PLAIN;
    }

    cg.reverb_lerp = false;
    cg.listener.reverb[cg.reverb_index    ].gain   = 1.0f;
    cg.listener.reverb[cg.reverb_index ^ 1].preset = REVERB_PRESET_NONE;

    if (preset != cg.listener.reverb[cg.reverb_index].preset) {
        cg.reverb_lerp = true;
        cg.reverb_index ^= 1;
        cg.listener.reverb[cg.reverb_index].gain   = 0.0f;
        cg.listener.reverb[cg.reverb_index].preset = preset;
    }

    cg.reverb_time = cg.time + REVERB_TIME;
}

static float CG_CalcRoll(float side)
{
    float sign;
    float value;

    sign = side < 0 ? -1 : 1;
    side = fabsf(side);

    value = cg_rollangle.value;

    if (side < cg_rollspeed.value)
        side = side * value / cg_rollspeed.value;
    else
        side = value;

    return side * sign;
}

/*
===============
CG_CalcViewValues

Sets cg.refdef view values and sound spatialization params.
===============
*/
static void CG_CalcViewValues(void)
{
    const player_state_t *ps, *ops;
    float lerp;

    // find states to interpolate between
    ps = &cg.frame->ps;
    ops = &cg.oldframe->ps;

    lerp = cg.lerpfrac;

    // calculate the origin
    if (CG_PredictionEnabled()) {
        // use predicted values
        float backlerp = lerp - 1.0f;
        cg.refdef.vieworg = Vec3_MA(cg.predicted_ps.origin, backlerp, cg.prediction_error);
    } else {
        // just use interpolated values
        cg.refdef.vieworg = Vec3_Lerp(ops->origin, ps->origin, lerp);
        cg.predicted_ps.velocity = Vec3_Lerp(ops->velocity, ps->velocity, lerp);
        cg.predicted_ps.viewheight = ps->viewheight;

        int delta = ps->bobtime - ops->bobtime;
        if (delta < -128)
            delta += 256;
        cg.predicted_ps.bobtime = ops->bobtime + cg.lerpfrac * delta;
        cg.predicted_ps.pm_flags = ps->pm_flags;
    }

    // smooth out stair climbing
    gtime_t steptime = cgs.realtime_s - cg.predicted_step_time;
    if (steptime < STEP_TIME)
        cg.refdef.vieworg.z -= cg.predicted_step * (STEP_TIME - steptime);

    // if not running a demo or on a locked frame, add the local angle movement
    if (cgs.demoplayback) {
        if (trap_Key_GetDest() == KEY_NONE && trap_Key_IsDown(K_SHIFT)) {
            cg.refdef.viewangles = cg.predicted_ps.viewangles;
        } else {
            cg.refdef.viewangles = Vec3_LerpAngles(ops->viewangles, ps->viewangles, lerp);
        }
    } else if (ps->pm_type < PM_DEAD) {
        // use predicted values
        cg.refdef.viewangles = cg.predicted_ps.viewangles;
    } else if (ops->pm_type < PM_DEAD) {
        // lerp from predicted angles, since enhanced servers
        // do not send viewangles each frame
        cg.refdef.viewangles = Vec3_LerpAngles(cg.predicted_ps.viewangles, ps->viewangles, lerp);
    } else {
        // just use interpolated values
        cg.refdef.viewangles = Vec3_LerpAngles(ops->viewangles, ps->viewangles, lerp);
    }

    cg.viewangles_delta = Vec3_Sub(cg.oldviewangles, cg.refdef.viewangles);
    cg.oldviewangles = cg.refdef.viewangles;

    // interpolate blend
    if (ops->screen_blend.a)
        cg.refdef.screen_blend = Vec4_Lerp(ops->screen_blend, ps->screen_blend, lerp);
    else
        cg.refdef.screen_blend = ps->screen_blend;

    if (ops->damage_blend.a)
        cg.refdef.damage_blend = Vec4_Lerp(ops->damage_blend, ps->damage_blend, lerp);
    else
        cg.refdef.damage_blend = ps->damage_blend;

    // interpolate fog
    cg.refdef.fog = BG_LerpFog(ops->fog, ps->fog, lerp);

    // no lerping if moved too far
    if (fabsf(ps->heightfog.start.dist - ops->heightfog.start.dist) > 512 ||
        fabsf(ps->heightfog.end  .dist - ops->heightfog.end  .dist) > 512)
        cg.refdef.heightfog = ps->heightfog;
    else
        cg.refdef.heightfog = BG_LerpHeightFog(ops->heightfog, ps->heightfog, lerp);

    // set field of view
    cg.fov_x = ps->fov;
    if (cg.fov_time > cg.time)
        cg.fov_x -= (cg.fov_time - cg.time) * cg.fov_factor;
    cg.fov_y = V_CalcFov(cg.fov_x, 4, 3);

    AngleVectors(cg.refdef.viewangles, &cg.v_forward, &cg.v_right, &cg.v_up);

    // smooth out abrupt stops
    if (cg.teleported)
        cg.slowvelocity = ps->velocity;
    else if (Vec3_DistanceSquared(cg.slowvelocity, cg.predicted_ps.velocity) > 1000 * 1000)
        cg.slowvelocity = cg.predicted_ps.velocity;
    else for (int i = 0; i < 3; i++)
        CG_AdvanceValue(&cg.slowvelocity.xyz[i], cg.predicted_ps.velocity.xyz[i], 1500);

    cg.player_entity_origin = cg.refdef.vieworg;
    cg.player_entity_angles = cg.refdef.viewangles;

    if (cg.player_entity_angles.pitch > 180) {
        cg.player_entity_angles.pitch -= 360;
    }

    cg.player_entity_angles.pitch = cg.player_entity_angles.pitch / 3;
    cg.player_entity_angles.roll = CG_CalcRoll(Vec3_Dot(cg.slowvelocity, cg.v_right)) * -4;

    // add view height
    cg.refdef.vieworg.z += cg.predicted_ps.viewheight;
    if (cg.duck_time > cg.time)
        cg.refdef.vieworg.z -= (cg.duck_time - cg.time) * cg.duck_factor;

    cg.refdef.rdflags = ps->rdflags;

    CG_ScreenEffects();

    // update listener
    cg.listener.entnum = ps->clientnum;
    cg.listener.origin = cg.refdef.vieworg;
    cg.listener.velocity = cg.predicted_ps.velocity;
    cg.listener.v_forward = cg.v_forward;
    cg.listener.v_up = cg.v_up;
    cg.listener.underwater = cg.refdef.rdflags & RDF_UNDERWATER;
    CG_UpdateReverb();

    trap_S_UpdateListener(&cg.listener);
}

static void CG_SetMouseSpeed(void)
{
    if (cg_autosens.modified) {
        float fov;

        if (cg_autosens.value > 90.0f && cg_autosens.value <= 179.0f)
            fov = cg_autosens.value;
        else
            fov = 90.0f;

        cg.autosens_x = 1.0f / fov;
        cg.autosens_y = 1.0f / V_CalcFov(fov, 4, 3);
    }

    if (cg_autosens.integer)
        trap_SetMouseSpeed(cg.fov_x * cg.autosens_x, cg.fov_y * cg.autosens_y);
    else if (cg_autosens.modified)
        trap_SetMouseSpeed(1.0f, 1.0f);

    cg_autosens.modified = false;
}


/*
==================
CG_RenderView

==================
*/
void CG_RenderView(void)
{
    // wrap time after one day to avoid floating point issues
    cg.refdef.frametime = cgs.frametime;
    cg.refdef.time = Time_ToSec(cgs.realtime_s % Time_FromSec(24 * 60 * 60));

    CG_PredictMovement();

    CG_CalcViewValues();

    CG_FinishViewValues();

    CG_SetMouseSpeed();

    // build a refresh entity list
    CG_AddEntities();

#if USE_DEBUG
    if (cg.test_model.model)
        trap_R_AddEntity(&cg.test_model);
    if (cg.test_muzzle.model)
        trap_R_AddEntity(&cg.test_muzzle);
#endif

    cg.refdef.x = scr_vrect.x;
    cg.refdef.y = scr_vrect.y;
    cg.refdef.width = scr_vrect.width;
    cg.refdef.height = scr_vrect.height;

    // adjust for non-4/3 screens
    if (cg_adjustfov.integer) {
        cg.refdef.fov_y = cg.fov_y;
        cg.refdef.fov_x = V_CalcFov(cg.refdef.fov_y, cg.refdef.height, cg.refdef.width);
    } else {
        cg.refdef.fov_x = cg.fov_x;
        cg.refdef.fov_y = V_CalcFov(cg.refdef.fov_x, cg.refdef.width, cg.refdef.height);
    }

    memcpy(cg.refdef.areabits, cg.frame->areabits, sizeof(cg.refdef.areabits));

    if (cg_custom_fog.density)
        cg.refdef.fog = cg_custom_fog;
    if (cg_custom_heightfog.density)
        cg.refdef.heightfog = cg_custom_heightfog;

    trap_R_RenderScene(&cg.refdef);
}
