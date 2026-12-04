/*
Copyright (C) 1997-2001 Id Software, Inc.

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

#include "shared/shared.h"
#include "common/msg.h"
#include "common/protocol.h"
#include "common/sizebuf.h"
#include "common/math.h"

/*
==============================================================================

            MESSAGE IO FUNCTIONS

Handles byte ordering and avoids alignment errors
==============================================================================
*/

sizebuf_t   msg_write;
byte        msg_write_buffer[MAX_MSGLEN];

sizebuf_t   msg_read;
byte        msg_read_buffer[MAX_MSGLEN];

uint32_t    msg_max_entity_bytes;

const entity_state_t    nullEntityState;
const player_state_t    nullPlayerState;
const usercmd_t         nullUserCmd;

/*
=============
MSG_Clear

Initialize default buffers (also called from Com_Error).
This is the only place where writing buffer is initialized.
=============
*/
void MSG_Clear(void)
{
    SZ_Init(&msg_read, msg_read_buffer, MAX_MSGLEN, "msg_read");
    SZ_Init(&msg_write, msg_write_buffer, MAX_MSGLEN, "msg_write");
    msg_read.allowunderflow = true;
    msg_write.allowoverflow = true;
}


/*
==============================================================================

            WRITING

==============================================================================
*/

/*
=============
MSG_BeginWriting
=============
*/
void MSG_BeginWriting(void)
{
    msg_write.cursize = 0;
    msg_write.bits_buf = 0;
    msg_write.bits_left = 32;
    msg_write.overflowed = false;
}

/*
=============
MSG_WriteByte
=============
*/
void MSG_WriteByte(int c)
{
    Q_WN8(SZ_GetSpace(&msg_write, 1), c);
}

/*
=============
MSG_WriteShort
=============
*/
void MSG_WriteShort(int c)
{
    Q_WL16(SZ_GetSpace(&msg_write, 2), c);
}

/*
=============
MSG_WriteLong
=============
*/
void MSG_WriteLong(int c)
{
    Q_WL32(SZ_GetSpace(&msg_write, 4), c);
}

/*
=============
MSG_WriteLong64
=============
*/
void MSG_WriteLong64(int64_t c)
{
    Q_WL64(SZ_GetSpace(&msg_write, 8), c);
}

/*
=============
MSG_WriteString
=============
*/
void MSG_WriteString(const char *string)
{
    SZ_WriteString(&msg_write, string);
}

/*
=============
MSG_WriteBits
=============
*/
void MSG_WriteBits(int value, int bits)
{
    Q_assert(!(bits == 0 || bits < -32 || bits > 32));

    if (bits < 0) {
        bits = -bits;
    }

    uint64_t bits_buf  = msg_write.bits_buf;
    uint32_t bits_left = msg_write.bits_left;
    uint64_t v = value & MASK_ULL(bits);

    bits_buf |= v << (32 - bits_left);
    if (bits >= bits_left) {
        MSG_WriteLong(bits_buf);
        bits_buf   = v >> bits_left;
        bits_left += 32;
    }
    bits_left -= bits;

    msg_write.bits_buf  = bits_buf;
    msg_write.bits_left = bits_left;
}

void MSG_WriteBit(bool value)
{
    if (!msg_write.bits_left) {
        MSG_WriteLong(msg_write.bits_buf);
        msg_write.bits_buf  = 0;
        msg_write.bits_left = 32;
    }

    msg_write.bits_buf |= (uint32_t)value << (32 - msg_write.bits_left);
    msg_write.bits_left--;
}

static void MSG_WriteLeb32(uint32_t v)
{
    while (v) {
        MSG_WriteBit(1);
        MSG_WriteBits(v, 8);
        v >>= 8;
    }
    MSG_WriteBit(0);
}

static void MSG_WriteSignedLeb32(int32_t v)
{
    MSG_WriteLeb32(((uint32_t)v << 1) ^ (v >> 31));
}

void MSG_WriteLeb64(uint64_t v)
{
    while (v) {
        MSG_WriteBit(1);
        MSG_WriteBits(v, 8);
        v >>= 8;
    }
    MSG_WriteBit(0);
}

/*
=============
MSG_FlushBits
=============
*/
void MSG_FlushBits(void)
{
    uint32_t bits_buf  = msg_write.bits_buf;
    uint32_t bits_left = msg_write.bits_left;

    while (bits_left < 32) {
        MSG_WriteByte(bits_buf & 255);
        bits_buf >>= 8;
        bits_left += 8;
    }

    msg_write.bits_buf  = 0;
    msg_write.bits_left = 32;
}

#if USE_CLIENT

static void MSG_WriteDeltaAngle(int from, int to)
{
    int delta = to - from;

    if (!delta) {
        MSG_WriteBit(0);
        return;
    }

    MSG_WriteBit(1);
    if (delta >= -128 && delta <= 127) {
        MSG_WriteBit(1);
        MSG_WriteBits(delta, -8);
    } else {
        MSG_WriteBit(0);
        MSG_WriteBits(to, -16);
    }
}

static void MSG_WriteDeltaValue(int from, int to, int bits)
{
    if (from == to) {
        MSG_WriteBit(0);
        return;
    }
    MSG_WriteBit(1);
    MSG_WriteBits(to, bits);
}

/*
=============
MSG_WriteDeltaUsercmd
=============
*/
void MSG_WriteDeltaUsercmd(const usercmd_t *from, const usercmd_t *to)
{
    Q_assert(to);

    if (!from)
        from = &nullUserCmd;

    if (!memcmp(from, to, sizeof(*to))) {
        MSG_WriteBit(0);
        return;
    }

//
// send the movement message
//
    MSG_WriteBit(1);
    MSG_WriteDeltaAngle(from->angles[0], to->angles[0]);
    MSG_WriteDeltaAngle(from->angles[1], to->angles[1]);
    MSG_WriteDeltaValue(from->angles[2], to->angles[2], -16);
    MSG_WriteDeltaValue(from->forwardmove, to->forwardmove, -10);
    MSG_WriteDeltaValue(from->sidemove, to->sidemove, -10);
    MSG_WriteDeltaValue(from->upmove, to->upmove, -10);
    MSG_WriteDeltaValue(from->buttons, to->buttons, 8);
    MSG_WriteDeltaValue(from->msec, to->msec, 8);
}

#endif // USE_CLIENT

typedef struct {
    const char *name;
    int offset;
    int bits;
} netfield_t;

// special values for bits
typedef enum {
    NETF_FLOAT = 0,
    NETF_LEB   = -1,
    NETF_LEB64 = -2,
    NETF_ANGLE = -3,
    NETF_COLOR = -4,
} netfield_kind_t;

#define NETF(f, bits)  { #f, offsetof(entity_state_t, f), bits }

static const netfield_t entity_state_fields[] = {
    NETF(angles.x, NETF_ANGLE),
    NETF(angles.y, NETF_ANGLE),
    NETF(angles.z, NETF_ANGLE),
    NETF(origin.x, NETF_FLOAT),
    NETF(origin.y, NETF_FLOAT),
    NETF(origin.z, NETF_FLOAT),
    NETF(modelindex, MODELINDEX_BITS),
    NETF(modelindex2, MODELINDEX_BITS),
    NETF(modelindex3, MODELINDEX_BITS),
    NETF(modelindex4, MODELINDEX_BITS),
    NETF(skinnum, NETF_LEB),
    NETF(othernum, ENTITYNUM_BITS),
    NETF(effects, NETF_LEB64),
    NETF(renderfx, NETF_LEB),
    NETF(solid, NETF_LEB),
    NETF(frame, NETF_LEB),
    NETF(old_frame, NETF_LEB),
    NETF(sound, NETF_LEB),
    NETF(event_sequence, EVSEQ_BITS),
    NETF(event[0], 8),
    NETF(event[1], 8),
    NETF(event[2], 8),
    NETF(event[3], 8),
    NETF(event_param[0], NETF_LEB),
    NETF(event_param[1], NETF_LEB),
    NETF(event_param[2], NETF_LEB),
    NETF(event_param[3], NETF_LEB),
    NETF(alpha, NETF_FLOAT),
    NETF(scale, NETF_FLOAT),
};

static const netfield_t old_origin_fields[] = {
    NETF(old_origin.x, NETF_FLOAT),
    NETF(old_origin.y, NETF_FLOAT),
    NETF(old_origin.z, NETF_FLOAT),
};

static unsigned entity_state_counts[q_countof(entity_state_fields)];

static const int entity_state_nc_bits = 32 - __builtin_clz(q_countof(entity_state_fields));

#undef NETF

static int MSG_CountDeltaMaxBits(const netfield_t *f, int n)
{
    int bits = n;

    for (int i = 0; i < n; i++, f++) {
        switch (f->bits) {
        case NETF_FLOAT:
            bits += 2 + 32;
            break;
        case NETF_LEB:
            bits += 4 * 9;
            break;
        case NETF_LEB64:
            bits += 8 * 9;
            break;
        case NETF_ANGLE:
            bits += 16;
            break;
        case NETF_COLOR:
            bits += 8;
            break;
        default:
            bits += abs(f->bits);
            break;
        }
    }

    return bits;
}

static int MSG_CountDeltaFields(const netfield_t *field, int n, const void *from, const void *to, unsigned *counts)
{
    int nc = 0;

    for (int i = 0; i < n; i++, field++) {
        const void *f = (const byte *)from + field->offset;
        const void *t = (const byte *)to   + field->offset;

        if (!memcmp(f, t, field->bits == NETF_LEB64 ? 8 : 4))
            continue;

        counts[i]++;
        nc = i + 1;
    }

    return nc;
}

#define FLOAT_INT_BITS  14
#define FLOAT_INT_BIAS  (1 << (FLOAT_INT_BITS - 1))

static void MSG_WriteFloat(float f_val)
{
    if (f_val == 0.0f) {
        MSG_WriteBit(0);
        return;
    }

    MSG_WriteBit(1);
    if (f_val >= -FLOAT_INT_BIAS && f_val < FLOAT_INT_BIAS && (int)f_val == f_val) {
        MSG_WriteBit(1);
        MSG_WriteBits(f_val, -FLOAT_INT_BITS);
    } else {
        MSG_WriteBit(0);
        MSG_WriteBits(FloatAsLong(f_val), 32);
    }
}

static void MSG_WriteDeltaFields(const netfield_t *field, int n, const void *from, const void *to)
{
    for (int i = 0; i < n; i++, field++) {
        const void *f = (const byte *)from + field->offset;
        const void *t = (const byte *)to   + field->offset;

        if (!memcmp(f, t, field->bits == NETF_LEB64 ? 8 : 4)) {
            MSG_WriteBit(0);    // not changed
            continue;
        }

        MSG_WriteBit(1);

        switch (field->bits) {
        case NETF_FLOAT:
            MSG_WriteFloat(*(float *)t);
            break;
        case NETF_LEB:
            MSG_WriteLeb32(*(uint32_t *)t);
            break;
        case NETF_LEB64:
            MSG_WriteLeb64(*(uint64_t *)t);
            break;
        case NETF_ANGLE:
            MSG_WriteBits(ANGLE2SHORT(*(float *)t), -16);
            break;
        case NETF_COLOR:
            MSG_WriteBits(Q_clip_uint8(*(float *)t * 255), 8);
            break;
        default:
            MSG_WriteBits(*(uint32_t *)t, field->bits);
            break;
        }
    }
}

enum { OO_UNC, OO_OLD, OO_NEW, OO_RAW, OO_BITS = 2 };

void MSG_WriteDeltaEntity(const entity_state_t *from, const entity_state_t *to, bool force)
{
    int oldorg, nc;
    bool baseline;

    if (!to) {
        Q_assert(from);
        Q_assert(from->number < ENTITYNUM_WORLD);

        MSG_WriteBits(from->number, ENTITYNUM_BITS);
        MSG_WriteBit(1);    // removed
        return;
    }

    Q_assert(to->number < ENTITYNUM_WORLD);

    baseline = false;
    if (!from) {
        Q_assert(!force);
        from = &nullEntityState;
        baseline = true;
    }

    // old_origin is always sent, but uses special encoding
    if (Vec3_IsEqual(to->old_origin, from->old_origin))
        oldorg = OO_UNC;
    else if (Vec3_IsEqual(to->old_origin, from->origin))
        oldorg = OO_OLD;
    else if (Vec3_IsEqual(to->old_origin, to->origin))
        oldorg = OO_NEW;
    else
        oldorg = OO_RAW;

    nc = MSG_CountDeltaFields(entity_state_fields, q_countof(entity_state_fields), from, to, entity_state_counts);
    if (!nc && !oldorg) {
        if (!force)
            return;     // nothing to send!
        MSG_WriteBits(to->number, ENTITYNUM_BITS);
        MSG_WriteBit(0);    // not removed
        MSG_WriteBit(0);    // not changed
        return;
    }

    MSG_WriteBits(to->number, ENTITYNUM_BITS);
    if (!baseline) {
        MSG_WriteBit(0);    // not removed
        MSG_WriteBit(1);    // changed
    }
    MSG_WriteBits(nc, entity_state_nc_bits);
    MSG_WriteDeltaFields(entity_state_fields, nc, from, to);

    MSG_WriteBits(oldorg, OO_BITS);
    if (oldorg == OO_RAW)
        MSG_WriteDeltaFields(old_origin_fields, q_countof(old_origin_fields), from, to);
}

#define NETF(f, bits)  { #f, offsetof(player_state_t, f), bits }

static const netfield_t player_state_fields[] = {
    NETF(pm_type, 8),
    NETF(origin.x, NETF_FLOAT),
    NETF(origin.y, NETF_FLOAT),
    NETF(origin.z, NETF_FLOAT),
    NETF(velocity.x, NETF_FLOAT),
    NETF(velocity.y, NETF_FLOAT),
    NETF(velocity.z, NETF_FLOAT),
    NETF(pm_flags, NETF_LEB),
    NETF(pm_time, 16),
    NETF(gravity, -16),
    NETF(delta_angles.x, NETF_ANGLE),
    NETF(delta_angles.y, NETF_ANGLE),
    NETF(delta_angles.z, NETF_ANGLE),

    NETF(clientnum, ENTITYNUM_BITS),
    NETF(viewangles.x, NETF_ANGLE),
    NETF(viewangles.y, NETF_ANGLE),
    NETF(viewangles.z, NETF_ANGLE),
    NETF(viewheight, -8),
    NETF(bobtime, 8),
    NETF(gunindex, MODELINDEX_BITS),
    NETF(gunskin, 8),
    NETF(gunframe, 8),
    NETF(gunrate, 2),
    NETF(fov, 8),
    NETF(rdflags, NETF_LEB),

    NETF(screen_blend.r, NETF_COLOR),
    NETF(screen_blend.g, NETF_COLOR),
    NETF(screen_blend.b, NETF_COLOR),
    NETF(screen_blend.a, NETF_COLOR),
    NETF(damage_blend.r, NETF_COLOR),
    NETF(damage_blend.g, NETF_COLOR),
    NETF(damage_blend.b, NETF_COLOR),
    NETF(damage_blend.a, NETF_COLOR),

    NETF(damage_dir, 8),
    NETF(damage_kick, 6),
    NETF(damage_indicators[0], 16),
    NETF(damage_indicators[1], 16),
    NETF(damage_indicators[2], 16),
    NETF(damage_indicators[3], 16),

    NETF(fog.color.r, NETF_COLOR),
    NETF(fog.color.g, NETF_COLOR),
    NETF(fog.color.b, NETF_COLOR),
    NETF(fog.density, NETF_FLOAT),
    NETF(fog.sky_factor, NETF_FLOAT),

    NETF(heightfog.start.color.r, NETF_COLOR),
    NETF(heightfog.start.color.g, NETF_COLOR),
    NETF(heightfog.start.color.b, NETF_COLOR),
    NETF(heightfog.start.dist, NETF_FLOAT),

    NETF(heightfog.end.color.r, NETF_COLOR),
    NETF(heightfog.end.color.g, NETF_COLOR),
    NETF(heightfog.end.color.b, NETF_COLOR),
    NETF(heightfog.end.dist, NETF_FLOAT),

    NETF(heightfog.density, NETF_FLOAT),
    NETF(heightfog.falloff, NETF_FLOAT),
};

static unsigned player_state_counts[q_countof(player_state_fields)];

static const int player_state_nc_bits = 32 - __builtin_clz(q_countof(player_state_fields));

#undef NETF

void MSG_WriteDeltaPlayerstate(const player_state_t *from, const player_state_t *to)
{
    Q_assert(to);

    if (!from)
        from = &nullPlayerState;

    uint32_t ammobits = 0;
    for (int i = 0; i < MAX_AMMO; i++)
        if (to->ammo[i] != from->ammo[i])
            ammobits |= BIT(i);

    uint64_t statbits = 0;
    for (int i = 0; i < MAX_STATS; i++)
        if (to->stats[i] != from->stats[i])
            statbits |= BIT_ULL(i);

    int nc = MSG_CountDeltaFields(player_state_fields, q_countof(player_state_fields), from, to, player_state_counts);
    if (!nc && !ammobits && !statbits) {
        MSG_WriteBit(0);
        return;
    }

    MSG_WriteBit(1);
    MSG_WriteBits(nc, player_state_nc_bits);
    MSG_WriteDeltaFields(player_state_fields, nc, from, to);

    MSG_WriteLeb32(ammobits);
    if (ammobits)
        for (int i = 0; i < MAX_AMMO; i++)
            if (ammobits & BIT(i))
                MSG_WriteBits(to->ammo[i], AMMO_BITS);

    MSG_WriteLeb64(statbits);
    if (statbits)
        for (int i = 0; i < MAX_STATS; i++)
            if (statbits & BIT_ULL(i))
                MSG_WriteSignedLeb32(to->stats[i]);
}

void MSG_WriteDeltaAreaBits(const byte *from, const byte *to, unsigned areabytes)
{
    Q_assert(areabytes <= MAX_MAP_AREA_BYTES);
    if (areabytes == 0 || (from && !memcmp(from, to, areabytes))) {
        MSG_WriteBit(0);
    } else {
        MSG_WriteBit(1);
        MSG_WriteBits(areabytes - 1, 5);
        for (int i = 0; i < areabytes; i++)
            MSG_WriteBits(to[i], 8);
    }
}

/*
==============================================================================

            READING

==============================================================================
*/

void MSG_BeginReading(void)
{
    msg_read.readcount = 0;
    msg_read.bits_buf  = 0;
    msg_read.bits_left = 0;
}

byte *MSG_ReadData(size_t len)
{
    return SZ_ReadData(&msg_read, len);
}

void MSG_ReadBuffer(void *dest, size_t len)
{
    byte *buf = MSG_ReadData(len);
    if (buf)
        memcpy(dest, buf, len);
    else
        memset(dest, 0, len);
}

int MSG_ReadByte(void)
{
    byte *buf = MSG_ReadData(1);
    return buf ? Q_RN8(buf) : -1;
}

int MSG_ReadShort(void)
{
    byte *buf = MSG_ReadData(2);
    return buf ? Q_RL16(buf) : -1;
}

int MSG_ReadLong(void)
{
    byte *buf = MSG_ReadData(4);
    return buf ? Q_RL32(buf) : -1;
}

int64_t MSG_ReadLong64(void)
{
    byte *buf = MSG_ReadData(8);
    return buf ? Q_RL64(buf) : -1;
}

size_t MSG_ReadString(char *dest, size_t size)
{
    int     c;
    size_t  len = 0;

    while (1) {
        c = MSG_ReadByte();
        if (c == -1 || c == 0) {
            break;
        }
        if (len + 1 < size) {
            *dest++ = c;
        }
        len++;
    }
    if (size) {
        *dest = 0;
    }

    return len;
}

size_t MSG_ReadStringLine(char *dest, size_t size)
{
    int     c;
    size_t  len = 0;

    while (1) {
        c = MSG_ReadByte();
        if (c == -1 || c == 0 || c == '\n') {
            break;
        }
        if (len + 1 < size) {
            *dest++ = c;
        }
        len++;
    }
    if (size) {
        *dest = 0;
    }

    return len;
}

int MSG_ReadBits(int bits)
{
    bool sgn = false;

    Q_assert(!(bits == 0 || bits < -32 || bits > 32));

    if (bits < 0) {
        bits = -bits;
        sgn = true;
    }

    uint64_t bits_buf  = msg_read.bits_buf;
    uint32_t bits_left = msg_read.bits_left;

    while (bits > bits_left) {
        bits_buf  |= (uint64_t)MSG_ReadByte() << bits_left;
        bits_left += 8;
    }

    uint32_t value = bits_buf & MASK_ULL(bits);

    msg_read.bits_buf  = bits_buf >> bits;
    msg_read.bits_left = bits_left - bits;

    if (sgn) {
        return SignExtend(value, bits);
    }

    return value;
}

bool MSG_ReadBit(void)
{
    if (!msg_read.bits_left) {
        msg_read.bits_buf  = MSG_ReadByte();
        msg_read.bits_left = 8;
    }

    bool v = msg_read.bits_buf & 1;
    msg_read.bits_buf >>= 1;
    msg_read.bits_left--;
    return v;
}

void MSG_AlignBits(void)
{
    msg_read.bits_buf  = 0;
    msg_read.bits_left = 0;
}

static int MSG_ReadDeltaAngle(int from)
{
    if (!MSG_ReadBit())
        return from;
    if (MSG_ReadBit())
        return from + MSG_ReadBits(-8);
    return MSG_ReadBits(-16);
}

static int MSG_ReadDeltaValue(int from, int bits)
{
    if (MSG_ReadBit())
        return MSG_ReadBits(bits);
    return from;
}

void MSG_ReadDeltaUsercmd(const usercmd_t *from, usercmd_t *to)
{
    Q_assert(to);

    if (!from)
        from = &nullUserCmd;

    if (!MSG_ReadBit()) {
        *to = *from;
        return;
    }

    to->angles[0] = MSG_ReadDeltaAngle(from->angles[0]);
    to->angles[1] = MSG_ReadDeltaAngle(from->angles[1]);
    to->angles[2] = MSG_ReadDeltaValue(from->angles[2], -16);
    to->forwardmove = MSG_ReadDeltaValue(from->forwardmove, -10);
    to->sidemove = MSG_ReadDeltaValue(from->sidemove, -10);
    to->upmove = MSG_ReadDeltaValue(from->upmove, -10);
    to->buttons = MSG_ReadDeltaValue(from->buttons, 8);
    to->msec = MSG_ReadDeltaValue(from->msec, 8);
}

#if USE_CLIENT

static uint32_t MSG_ReadLeb32(void)
{
    uint32_t v = 0;
    int bits = 0;

    while (MSG_ReadBit()) {
        Q_assert_soft(bits < 32);
        v |= (uint32_t)MSG_ReadBits(8) << bits;
        bits += 8;
    }

    return v;
}

static int32_t MSG_ReadSignedLeb32(void)
{
    uint32_t v = MSG_ReadLeb32();
    return (v >> 1) ^ -(v & 1);
}

uint64_t MSG_ReadLeb64(void)
{
    uint64_t v = 0;
    int bits = 0;

    while (MSG_ReadBit()) {
        Q_assert_soft(bits < 64);
        v |= (uint64_t)MSG_ReadBits(8) << bits;
        bits += 8;
    }

    return v;
}

static float MSG_ReadFloat(void)
{
    if (MSG_ReadBit()) {
        if (MSG_ReadBit())
            return MSG_ReadBits(-FLOAT_INT_BITS);
        else
            return LongAsFloat(MSG_ReadBits(32));
    } else {
        return 0.0f;
    }
}

static void MSG_ReadDeltaFields(const netfield_t *f, int n, void *to)
{
    for (int i = 0; i < n; i++, f++) {
        if (!MSG_ReadBit())
            continue;

        void *t = (byte *)to + f->offset;
        switch (f->bits) {
        case NETF_FLOAT:
            *(float *)t = MSG_ReadFloat();
            SHOWNET(3, "%s:%g ", f->name, *(float *)t);
            break;
        case NETF_LEB:
            *(uint32_t *)t = MSG_ReadLeb32();
            SHOWNET(3, *(uint32_t *)t > 1023 ? "%s:%#x " : "%s:%d ", f->name, *(uint32_t *)t);
            break;
        case NETF_LEB64:
            *(uint64_t *)t = MSG_ReadLeb64();
            SHOWNET(3, *(uint64_t *)t > 1023 ? "%s:%#"PRIx64" " : "%s:%"PRId64" ", f->name, *(uint64_t *)t);
            break;
        case NETF_ANGLE:
            *(float *)t = SHORT2ANGLE(MSG_ReadBits(-16));
            SHOWNET(3, "%s:%g ", f->name, *(float *)t);
            break;
        case NETF_COLOR:
            *(float *)t = MSG_ReadBits(8) / 255.0f;
            SHOWNET(3, "%s:%g ", f->name, *(float *)t);
            break;
        default:
            *(uint32_t *)t = MSG_ReadBits(f->bits);
            SHOWNET(3, "%s:%d ", f->name, *(uint32_t *)t);
            break;
        }
    }
}

/*
==================
MSG_ParseDeltaEntity

Can go from either a baseline or a previous packet_entity
==================
*/
void MSG_ParseDeltaEntity(const entity_state_t *from, entity_state_t *to)
{
    Q_assert(to);
    Q_assert(to->number < ENTITYNUM_WORLD);

    int nc = MSG_ReadBits(entity_state_nc_bits);
    Q_assert_soft(nc <= q_countof(entity_state_fields));

    MSG_ReadDeltaFields(entity_state_fields, nc, to);

    switch (MSG_ReadBits(OO_BITS)) {
    case OO_OLD:
        to->old_origin = from->origin;
        break;
    case OO_NEW:
        to->old_origin = to->origin;
        break;
    case OO_RAW:
        MSG_ReadDeltaFields(old_origin_fields, q_countof(old_origin_fields), to);
        break;
    }
}

/*
===================
MSG_ParseDeltaPlayerstate
===================
*/
void MSG_ParseDeltaPlayerstate(player_state_t *to)
{
    Q_assert(to);

    if (!MSG_ReadBit())
        return;

    int nc = MSG_ReadBits(player_state_nc_bits);
    Q_assert_soft(nc <= q_countof(player_state_fields));

    MSG_ReadDeltaFields(player_state_fields, nc, to);

    uint32_t ammobits = MSG_ReadLeb32();
    if (ammobits) {
        SHOWNET(3, "ammo");
        for (int i = 0; i < MAX_AMMO; i++) {
            if (ammobits & BIT(i)) {
                to->ammo[i] = MSG_ReadBits(AMMO_BITS);
                SHOWNET(3, "[%d]:%d ", i, to->ammo[i]);
            }
        }
    }

    uint64_t statbits = MSG_ReadLeb64();
    if (statbits) {
        SHOWNET(3, "stats");
        for (int i = 0; i < MAX_STATS; i++) {
            if (statbits & BIT_ULL(i)) {
                to->stats[i] = MSG_ReadSignedLeb32();
                SHOWNET(3, "[%d]:%d ", i, to->stats[i]);
            }
        }
    }
}

#endif // USE_CLIENT


/*
==============================================================================

            DEBUGGING STUFF

==============================================================================
*/

#if USE_CLIENT && USE_DEBUG

#define SVC(x) [svc_##x] = "svc_" #x

static const char *const svc_names[svc_num_types] = {
    SVC(bad),
    SVC(nop),
    SVC(zpacket),
    SVC(disconnect),
    SVC(reconnect),
    SVC(stringcmd),
    SVC(configstring),
    SVC(serverdata),
    SVC(configstringstream),
    SVC(baselinestream),
    SVC(frame),
};

#undef SVC

const char *MSG_ServerCommandString(int cmd)
{
    if (cmd < 0)
        return "END OF MESSAGE";
    if (cmd < q_countof(svc_names) && svc_names[cmd])
        return svc_names[cmd];
    return "UNKNOWN COMMAND";
}

typedef struct {
    const char *name;
    unsigned count;
} changevec_t;

static int veccmp(const void *p1, const void *p2)
{
    const changevec_t *v1 = p1;
    const changevec_t *v2 = p2;
    if (v1->count > v2->count)
        return -1;
    if (v1->count < v2->count)
        return 1;
    return 0;
}

static void dumpvecs(changevec_t *vecs, const netfield_t *f, int n, const unsigned *counts)
{
    for (int i = 0; i < n; i++) {
        vecs[i].name  = f[i].name;
        vecs[i].count = counts[i];
    }
    qsort(vecs, n, sizeof(vecs[0]), veccmp);

    for (int i = 0; i < n; i++)
        Com_Printf("%s: %u\n", vecs[i].name, vecs[i].count);
}

static void MSG_ChangeVectors_f(void)
{
    changevec_t vecs[max(q_countof(entity_state_fields), q_countof(player_state_fields))];

    Com_Printf("\n");
    dumpvecs(vecs, entity_state_fields, q_countof(entity_state_fields), entity_state_counts);

    Com_Printf("\n");
    dumpvecs(vecs, player_state_fields, q_countof(player_state_fields), player_state_counts);
}

#endif // USE_CLIENT && USE_DEBUG

void MSG_Init(void)
{
    int bits = ENTITYNUM_BITS + 2 + entity_state_nc_bits + OO_BITS;
    bits += MSG_CountDeltaMaxBits(entity_state_fields, q_countof(entity_state_fields));
    bits += MSG_CountDeltaMaxBits(old_origin_fields,   q_countof(old_origin_fields));
    msg_max_entity_bytes = (bits + 7) / 8;

    MSG_Clear();

#if USE_CLIENT && USE_DEBUG
    Cmd_AddCommand("changevectors", MSG_ChangeVectors_f);
#endif
}
