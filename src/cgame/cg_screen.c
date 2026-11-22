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
// cg_screen.c -- master for refresh, status bar, console, chat, notify, etc

#include "cg_local.h"

#define STAT_PICS       11
#define STAT_MINUS      (STAT_PICS - 1)  // num frame for '-' stats digit

static struct {
    refcfg_t    config;

    qhandle_t   crosshair_pic;
    vec2_t      crosshair_size;
    color_t     crosshair_color;

    qhandle_t   hit_marker_pic;
    vec2_t      hit_marker_size;

    qhandle_t   damage_display_pic;
    vec2_t      damage_display_size;

    qhandle_t   pause_pic;

    qhandle_t   sb_pics[2][STAT_PICS];
    qhandle_t   inven_pic;
    qhandle_t   field_pic;

    qhandle_t   backtile_pic;
    qhandle_t   net_pic;

    qhandle_t   legacy_font;
    qhandle_t   norm_font, big_font, small_font;
    bool        font_is_ttf;

    qhandle_t   wheel_pic;
    qhandle_t   wheel_cursor;
    vec2_t      wheel_cursor_size;

    qhandle_t   selected_pic;

    int         hud_width, hud_height;
    vec2_t      hud_center;
    float       hud_scale;

    gtime_t     timestamp;
    int         frames, fps;
} scr;

static vm_cvar_t scr_centertime;
static vm_cvar_t scr_printspeed;
static vm_cvar_t scr_showpause;
static vm_cvar_t scr_showfps;
static vm_cvar_t scr_showpoi;

static vm_cvar_t scr_draw2d;
static vm_cvar_t scr_lag_x;
static vm_cvar_t scr_lag_y;
static vm_cvar_t scr_lag_draw;
static vm_cvar_t scr_lag_min;
static vm_cvar_t scr_lag_max;
static vm_cvar_t scr_alpha;

static vm_cvar_t scr_viewaspect;
static vm_cvar_t scr_demobar;
static vm_cvar_t scr_font;
static vm_cvar_t scr_font_size;
static vm_cvar_t scr_scale;

static vm_cvar_t scr_crosshair;

static vm_cvar_t scr_chathud;
static vm_cvar_t scr_chathud_lines;
static vm_cvar_t scr_chathud_time;
static vm_cvar_t scr_chathud_x;
static vm_cvar_t scr_chathud_y;

static vm_cvar_t ch_health;
static vm_cvar_t ch_red;
static vm_cvar_t ch_green;
static vm_cvar_t ch_blue;
static vm_cvar_t ch_alpha;

static vm_cvar_t ch_scale;

static vm_cvar_t scr_hit_marker_time;
static vm_cvar_t scr_damage_indicators;
static vm_cvar_t scr_damage_indicator_time;

vrect_t     scr_vrect;      // position of render window on screen

/*
===============================================================================

UTILS

===============================================================================
*/

#define SCR_DrawString(x, y, flags, string) \
    SCR_DrawStringEx(x, y, flags, MAX_STRING_CHARS, string, scr.norm_font)

/*
==============
SCR_DrawStringEx
==============
*/
float SCR_DrawStringEx(float x, float y, ui_flags_t flags, size_t maxlen,
                       const char *s, qhandle_t font)
{
    if (flags & UI_RIGHT) {
        float w = trap_R_MeasureString(flags, maxlen, s, font);
        if (flags & UI_LEFT)
            x -= w / 2;
        else
            x -= w;
    }

    return trap_R_DrawString(x, y, flags, maxlen, s, font);
}

/*
==============
SCR_DrawStringMulti
==============
*/
void SCR_DrawStringMulti(float x, float y, ui_flags_t flags, size_t maxlen,
                         const char *s, qhandle_t font)
{
    const char *o;
    size_t      len;
    float       last_x = x;
    float       last_y = y;
    float       h = trap_R_GetFontHeight(font);

    while (*s && maxlen) {
        for (o = s, len = 0; *o && len < maxlen; len++) {
            if (*o == '\n') {
                o++;
                break;
            }
            UTF8_ReadCodePoint(&o);
        }

        last_x = SCR_DrawStringEx(x, y, flags, len, s, font);
        last_y = y;
        maxlen -= len;

        y += h;
        s = o;
    }

    if (flags & UI_DRAWCURSOR && cgs.realtime & TIME_BLINK_BIT) {
        if (scr.font_is_ttf)
            trap_R_DrawChar(last_x, last_y, flags, '_', font);
        else
            trap_R_DrawChar(last_x, last_y, flags, 11, scr.legacy_font);
    }
}


/*
=================
SCR_FadeAlpha
=================
*/
float SCR_FadeAlpha(gtime_t startTime, gtime_t visTime, gtime_t fadeTime)
{
    float alpha;
    gtime_t timeLeft, delta = cgs.realtime - startTime;

    if (delta >= visTime) {
        return 0;
    }

    if (fadeTime > visTime) {
        fadeTime = visTime;
    }

    alpha = 1;
    timeLeft = visTime - delta;
    if (timeLeft < fadeTime) {
        alpha = (float)timeLeft / fadeTime;
    }

    return alpha;
}

static void SCR_DrawStretchPic(float x, float y, float w, float h, qhandle_t pic)
{
    trap_R_DrawBoxPic(Box2_At(x, y, w, h), box2_unit, pic);
}

static void SCR_DrawCenterPic(vec2_t pos, vec2_t size, qhandle_t pic)
{
    trap_R_DrawBoxPic(Box2_CenterAt(pos, size), box2_unit, pic);
}

/*
===============================================================================

DEMO BAR

===============================================================================
*/

static void SCR_DrawDemo(void)
{
    cg_server_info_t info;
    char buffer[16];
    int x, w, h;
    size_t len;

    if (!scr_demobar.integer)
        return;
    if (!cgs.demoplayback)
        return;

    trap_GetServerInfo(&info);
    w = Q_rint(scr.hud_width * info.demoprogress);
    h = Q_rint(CONCHAR_HEIGHT / scr.hud_scale);

    scr.hud_height -= h;

    trap_R_DrawFill8(0, scr.hud_height, w, h, 4);
    trap_R_DrawFill8(w, scr.hud_height, scr.hud_width - w, h, 0);

    trap_R_SetScale(scr.hud_scale);

    w = Q_rint(scr.hud_width * scr.hud_scale);
    h = Q_rint(scr.hud_height * scr.hud_scale);

    len = Q_scnprintf(buffer, sizeof(buffer), "%.f%%", info.demoprogress * 100);
    x = (w - len * CONCHAR_WIDTH) / 2;
    SCR_DrawString(x, h, UI_NONE, buffer);

    if (scr_demobar.integer > 1) {
        gtime_t time = cg.frame->servertime - info.demostarttime;
        int min = time / Time_FromMin(1);
        int sec = (time / Time_FromSec(1)) % 60;
        int sub = (time / Time_FromMsec(100)) % 10;

        Q_snprintf(buffer, sizeof(buffer), "%d:%02d.%d", min, sec, sub);
        SCR_DrawString(0, h, UI_NONE, buffer);
    }

    if (sv_paused.integer && cl_paused.integer && scr_showpause.integer == 2)
        SCR_DrawString(w, h, UI_RIGHT, "[PAUSED]");

    trap_R_SetScale(1.0f);
}

/*
===============================================================================

CENTER PRINTING

===============================================================================
*/

#define MAX_CENTERPRINTS    4

typedef struct {
    char string[MAX_STRING_CHARS];
    gtime_t start, typewrite;
    int lines;
} centerprint_t;

static centerprint_t    scr_centerprints[MAX_CENTERPRINTS];
static unsigned         scr_centerhead, scr_centertail;

void SCR_ClearCenterPrints(void)
{
    for (int i = 0; i < MAX_CENTERPRINTS; i++)
        scr_centerprints[i].string[0] = 0;
    scr_centerhead = scr_centertail = 0;
}

#define SCR_Printf(...) \
    Com_LPrintf(PRINT_ALL | PRINT_SKIPNOTIFY, __VA_ARGS__)

/*
==============
SCR_CenterPrint

Called for important messages that should stay in the center of the screen
for a few moments. Typewritten strings are queued (for objective printing).
Instant centerprints always override any displayed string.
==============
*/
void SCR_CenterPrint(const char *str, bool typewrite)
{
    centerprint_t *cp;
    const char *s;

    if (typewrite) {
        cp = &scr_centerprints[++scr_centerhead & (MAX_CENTERPRINTS - 1)];
    } else {
        cp = &scr_centerprints[scr_centertail & (MAX_CENTERPRINTS - 1)];
        // refresh duplicate message
        if (!strcmp(cp->string, str)) {
            cp->start = cgs.realtime;
            return;
        }
    }

    Q_strlcpy(cp->string, str, sizeof(cp->string));
    if (!cp->string[0])
        return;

    // count the number of lines for centering
    cp->lines = 1;
    s = cp->string;
    while (*s) {
        if (*s == '\n')
            cp->lines++;
        s++;
    }

    cp->start = 0;  // not yet displayed
    cp->typewrite = 0;

    // for typewritten strings set minimum display time
    if (typewrite && scr_printspeed.value > 0) {
        size_t nb_chars = strlen(cp->string) - cp->lines + 2;
        cp->typewrite = Time_FromSec(nb_chars / scr_printspeed.value + 0.3f);
    }

    // echo it to the console
    if (typewrite) {
        int w;
        SCR_Printf(BAR_STR);
        for (s = cp->string; *s; s += w) {
            w = Q_strchrnul(s, '\n') - s;
            SCR_Printf("%*.*s\n", 18 + w / 2, w, s);
            if (s[w]) w++;
        }
        SCR_Printf(&BAR_STR[1]);
    } else {
        SCR_Printf("%s\n", cp->string);
    }
}

static bool SCR_DrawCenterString(unsigned index)
{
    centerprint_t *cp = &scr_centerprints[index & (MAX_CENTERPRINTS - 1)];
    ui_flags_t flags;
    float y, h, alpha;
    size_t maxlen;

    if (!cp->string[0])
        return false;

    if (!cp->start)
        cp->start = cgs.realtime;

    alpha = SCR_FadeAlpha(cp->start, Time_FromSec(scr_centertime.integer) + cp->typewrite, Time_FromSec(0.3f));
    if (!alpha)
        return false;

    trap_R_SetAlpha(alpha * scr_alpha.value);

    h = trap_R_GetFontHeight(scr.norm_font);
    if (cg.frame->ps.stats[STAT_LAYOUTS] & (LAYOUTS_LAYOUT | LAYOUTS_INVENTORY))
        y = h * 2;
    else
        y = scr.hud_height / 4 - cp->lines * h / 2;

    flags = UI_CENTER | UI_DROPSHADOW;

    if (cp->typewrite) {
        maxlen = scr_printspeed.value * Time_ToSec(cgs.realtime - cp->start);
        flags |= UI_DRAWCURSOR;
    } else {
        maxlen = MAX_STRING_CHARS;
    }

    SCR_DrawStringMulti(scr.hud_width / 2, y, flags,
                        maxlen, cp->string, scr.norm_font);

    trap_R_SetAlpha(scr_alpha.value);

    return true;
}

static void SCR_DrawCenterStrings(void)
{
    if (scr_centertime.value <= 0 || (cg.frame->ps.stats[STAT_LAYOUTS] & LAYOUTS_INTERMISSION))
        return;

    while (true) {
        if (SCR_DrawCenterString(scr_centertail))
            break;
        if (scr_centertail == scr_centerhead)
            break;
        scr_centertail++;
    }
}

/*
===============================================================================

LAGOMETER

===============================================================================
*/

#define LAG_WIDTH   48
#define LAG_HEIGHT  48

#define LAG_WARN_BIT    BIT(30)
#define LAG_CRIT_BIT    BIT(31)

#define LAG_BASE    0xD5
#define LAG_WARN    0xDC
#define LAG_CRIT    0xF2

static struct {
    unsigned samples[LAG_WIDTH];
    unsigned head;
} lag;

void SCR_LagClear(void)
{
    lag.head = 0;
}

void SCR_LagSample(const cg_server_frame_t *frame)
{
    unsigned ping;

    if (!frame) {
        lag.samples[lag.head++ % LAG_WIDTH] = 200 | LAG_CRIT_BIT;
        return;
    }

    ping = Time_ToMsec(frame->latency);
    if (frame->flags)
        ping |= LAG_WARN_BIT;

    lag.samples[lag.head++ % LAG_WIDTH] = ping;
}

static void SCR_LagDraw(int x, int y)
{
    int i, j, v, c, v_min, v_max, v_range;

    v_min = Q_clip(scr_lag_min.integer, 0, LAG_HEIGHT * 10);
    v_max = Q_clip(scr_lag_max.integer, 0, LAG_HEIGHT * 10);

    v_range = v_max - v_min;
    if (v_range < 1)
        return;

    for (i = 0; i < LAG_WIDTH; i++) {
        j = lag.head - i - 1;
        if (j < 0) {
            break;
        }

        v = lag.samples[j % LAG_WIDTH];

        if (v & LAG_CRIT_BIT) {
            c = LAG_CRIT;
        } else if (v & LAG_WARN_BIT) {
            c = LAG_WARN;
        } else {
            c = LAG_BASE;
        }

        v &= ~(LAG_WARN_BIT | LAG_CRIT_BIT);
        v = Q_clip((v - v_min) * LAG_HEIGHT / v_range, 0, LAG_HEIGHT);

        trap_R_DrawFill8(x + LAG_WIDTH - i - 1, y + LAG_HEIGHT - v, 1, v, c);
    }
}

static void SCR_DrawNet(void)
{
    int x = scr_lag_x.integer;
    int y = scr_lag_y.integer;

    if (x < 0) {
        x += scr.hud_width - LAG_WIDTH + 1;
    }
    if (y < 0) {
        y += scr.hud_height - LAG_HEIGHT + 1;
    }

    // draw ping graph
    if (scr_lag_draw.integer) {
        if (scr_lag_draw.integer > 1) {
            trap_R_DrawFill8(x, y, LAG_WIDTH, LAG_HEIGHT, 4);
        }
        SCR_LagDraw(x, y);
    }

    if (cgs.demoplayback || !cg.frame)
        return;

    // draw phone jack
    unsigned current = trap_GetUsercmdNumber();
    if (current - cg.frame->cmdnum > CMD_BACKUP) {
        if ((cgs.realtime >> 18) & 3) {
            SCR_DrawStretchPic(x, y, LAG_WIDTH, LAG_HEIGHT, scr.net_pic);
        }
    }
}

/*
===============================================================================

CHAT HUD

===============================================================================
*/

#define MAX_CHAT_TEXT       150
#define MAX_CHAT_LINES      32
#define CHAT_LINE_MASK      (MAX_CHAT_LINES - 1)

typedef struct {
    char        text[MAX_CHAT_TEXT];
    gtime_t     time;
} chatline_t;

static chatline_t   scr_chatlines[MAX_CHAT_LINES];
static unsigned     scr_chathead;

void SCR_ClearChatHUD_f(void)
{
    memset(scr_chatlines, 0, sizeof(scr_chatlines));
    scr_chathead = 0;
}

void SCR_AddToChatHUD(const char *text)
{
    chatline_t *line;
    char *p;

    line = &scr_chatlines[scr_chathead++ & CHAT_LINE_MASK];
    Q_strlcpy(line->text, text, sizeof(line->text));
    line->time = cgs.realtime;

    p = strrchr(line->text, '\n');
    if (p)
        *p = 0;
}

static void SCR_DrawChatHUD(void)
{
    int x, y, i, lines, flags, step;
    float alpha;
    gtime_t timeout;
    chatline_t *line;

    if (scr_chathud.integer == 0)
        return;

    x = scr_chathud_x.integer;
    y = scr_chathud_y.integer;

    if (scr_chathud.integer == 2)
        flags = UI_ALTCOLOR;
    else
        flags = 0;

    if (x < 0) {
        x += scr.hud_width + 1;
        flags |= UI_RIGHT;
    } else {
        flags |= UI_LEFT;
    }

    if (y < 0) {
        y += scr.hud_height - CONCHAR_HEIGHT + 1;
        step = -CONCHAR_HEIGHT;
    } else {
        step = CONCHAR_HEIGHT;
    }

    lines = scr_chathud_lines.integer;
    if (lines > scr_chathead)
        lines = scr_chathead;

    timeout = Time_FromSec(scr_chathud_time.value);

    for (i = 0; i < lines; i++) {
        line = &scr_chatlines[(scr_chathead - i - 1) & CHAT_LINE_MASK];

        if (timeout) {
            alpha = SCR_FadeAlpha(line->time, timeout, Time_FromSec(1));
            if (!alpha)
                break;

            trap_R_SetAlpha(alpha * scr_alpha.value);
            SCR_DrawString(x, y, flags, line->text);
            trap_R_SetAlpha(scr_alpha.value);
        } else {
            SCR_DrawString(x, y, flags, line->text);
        }

        y += step;
    }
}

//============================================================================

static void ch_scale_changed(void)
{
    float scale = Q_clipf(ch_scale.value, 0.1f, 9.0f);

    // prescale
    scr.crosshair_size = Vec2_Scale(trap_R_GetPicSize(scr.crosshair_pic), scale);
    scr.hit_marker_size = Vec2_Scale(trap_R_GetPicSize(scr.hit_marker_pic), scale);
}

static void ch_color_changed(void)
{
    if (ch_health.integer) {
        SCR_SetCrosshairColor();
    } else {
        scr.crosshair_color.r = Q_clip_uint8(ch_red.value * 255);
        scr.crosshair_color.g = Q_clip_uint8(ch_green.value * 255);
        scr.crosshair_color.b = Q_clip_uint8(ch_blue.value * 255);
    }
    scr.crosshair_color.a = Q_clip_uint8(ch_alpha.value * 255);
}

static void scr_crosshair_changed(void)
{
    if (scr_crosshair.integer > 0) {
        scr.crosshair_pic = trap_R_RegisterPic(va("ch%i", scr_crosshair.integer));
        ch_scale_changed();
    } else {
        scr.crosshair_pic = 0;
    }
}

void SCR_SetCrosshairColor(void)
{
    int health;

    if (!ch_health.integer) {
        return;
    }

    health = cg.frame->ps.stats[STAT_HEALTH];
    if (health <= 0) {
        Vec3_Set(scr.crosshair_color.u8, 0, 0, 0);
        return;
    }

    // red
    scr.crosshair_color.r = 255;

    // green
    if (health >= 66) {
        scr.crosshair_color.g = 255;
    } else if (health < 33) {
        scr.crosshair_color.g = 0;
    } else {
        scr.crosshair_color.g = (255 * (health - 33)) / 33;
    }

    // blue
    if (health >= 99) {
        scr.crosshair_color.b = 255;
    } else if (health < 66) {
        scr.crosshair_color.b = 0;
    } else {
        scr.crosshair_color.b = (255 * (health - 66)) / 33;
    }
}

static qhandle_t SCR_RegisterScaledFont(float scale)
{
    int size = scr_font_size.value * scale + 0.5f;
    qhandle_t h = trap_R_RegisterFont(scr_font.string, size);
    if (h)
        return h;
    trap_Cvar_Set("scr_font", "conchars");
    return trap_R_RegisterFont("conchars", size);
}

static void scr_font_changed(void)
{
    trap_R_SetScale(scr.hud_scale);

    scr.legacy_font = trap_R_RegisterFont("conchars", scr_font_size.value + 0.5f);
    scr.norm_font  = SCR_RegisterScaledFont(1.0f);
    scr.small_font = SCR_RegisterScaledFont(0.8f);
    scr.big_font   = SCR_RegisterScaledFont(2.0f);

    const char *ext = COM_FileExtension(scr_font.string);
    scr.font_is_ttf = !Q_stricmp(ext, ".ttf") || !Q_stricmp(ext, ".otf");

    trap_R_SetScale(1.0f);
}

static void scr_scale_changed(void)
{
    if (scr_scale.value >= 1.0f)
        scr.hud_scale = 1.0f / min(scr_scale.value, 10.0f);
    else
        scr.hud_scale = scr.config.scale;
    scr_font_changed();
}

static void SCR_UpdateCvars(void)
{
    if (scr_scale.modified) {
        scr_scale_changed();
        scr_scale.modified = false;
    }

    if (scr_font.modified || scr_font_size.modified) {
        scr_font_changed();
        scr_font.modified = scr_font_size.modified = false;
    }

    if (ch_scale.modified) {
        ch_scale_changed();
        ch_scale.modified = false;
    }

    if (ch_red.modified || ch_green.modified || ch_blue.modified || ch_alpha.modified) {
        ch_color_changed();
        ch_red.modified = ch_green.modified = ch_blue.modified = ch_alpha.modified = false;
    }

    if (scr_crosshair.modified) {
        scr_crosshair_changed();
        scr_crosshair.modified = false;
    }
}

/*
==================
SCR_RegisterMedia
==================
*/
void SCR_RegisterMedia(void)
{
    int     i;

    for (i = 0; i < STAT_MINUS; i++)
        scr.sb_pics[0][i] = trap_R_RegisterPic(va("num_%d", i));
    scr.sb_pics[0][i] = trap_R_RegisterPic("num_minus");

    for (i = 0; i < STAT_MINUS; i++)
        scr.sb_pics[1][i] = trap_R_RegisterPic(va("anum_%d", i));
    scr.sb_pics[1][i] = trap_R_RegisterPic("anum_minus");

    scr.inven_pic = trap_R_RegisterPic("inventory");
    scr.field_pic = trap_R_RegisterPic("field_3");
    scr.backtile_pic = trap_R_RegisterPic("*backtile");
    scr.pause_pic = trap_R_RegisterPic("pause");
    scr.net_pic = trap_R_RegisterPic("net");
    scr.hit_marker_pic = trap_R_RegisterPic("marker");
    scr.damage_display_pic = trap_R_RegisterPic("damage_indicator");
    scr.wheel_pic = trap_R_RegisterPic("/gfx/weaponwheel.png");
    scr.wheel_cursor = trap_R_RegisterPic("/gfx/wheelbutton.png");
    scr.selected_pic = trap_R_RegisterPic("carousel/selected");

    scr.wheel_cursor_size = trap_R_GetPicSize(scr.wheel_cursor);
    scr.damage_display_size = trap_R_GetPicSize(scr.damage_display_pic);

    scr_font.modified = true;
    scr_crosshair.modified = true;
    scr.timestamp = 0;

    SCR_UpdateCvars();
}

static const vm_cvar_reg_t scr_cvars[] = {
    { &scr_viewaspect, "scr_viewaspect", "0", 0 },
    { &scr_showpause, "scr_showpause", "1", 0 },
    { &scr_showfps, "scr_showfps", "0", 0 },
    { &scr_showpoi, "scr_showpoi", "1", 0 },
    { &scr_centertime, "scr_centertime", "5", 0 },
    { &scr_printspeed, "scr_printspeed", "25", 0 },
    { &scr_demobar, "scr_demobar", "1", 0 },
    { &scr_font, "scr_font", "qconfont.kfont", 0 },
    { &scr_font_size, "scr_font_size", STRINGIFY(CONCHAR_HEIGHT), 0 },
    { &scr_scale, "scr_scale", "0", 0 },
    { &scr_crosshair, "crosshair", "0", CVAR_ARCHIVE },

    { &scr_chathud, "scr_chathud", "0", 0 },
    { &scr_chathud_lines, "scr_chathud_lines", "4", 0 },
    { &scr_chathud_time, "scr_chathud_time", "0", 0 },
    { &scr_chathud_x, "scr_chathud_x", "8", 0 },
    { &scr_chathud_y, "scr_chathud_y", "-64", 0 },

    { &ch_health, "ch_health", "0", 0 },
    { &ch_red, "ch_red", "1", 0 },
    { &ch_green, "ch_green", "1", 0 },
    { &ch_blue, "ch_blue", "1", 0 },
    { &ch_alpha, "ch_alpha", "1", 0 },

    { &ch_scale, "ch_scale", "1", 0 },

    { &scr_draw2d, "scr_draw2d", "2", 0 },
    { &scr_lag_x, "scr_lag_x", "-1", 0 },
    { &scr_lag_y, "scr_lag_y", "-1", 0 },
    { &scr_lag_draw, "scr_lag_draw", "0", 0 },
    { &scr_lag_min, "scr_lag_min", "0", 0 },
    { &scr_lag_max, "scr_lag_max", "200", 0 },
    { &scr_alpha, "scr_alpha", "1", 0 },

    { &scr_hit_marker_time, "scr_hit_marker_time", "0.5", 0 },
    { &scr_damage_indicators, "scr_damage_indicators", "1", 0 },
    { &scr_damage_indicator_time, "scr_damage_indicator_time", "1", 0 },
};

/*
==================
SCR_Init
==================
*/
void SCR_Init(void)
{
    for (int i = 0; i < q_countof(scr_cvars); i++) {
        const vm_cvar_reg_t *reg = &scr_cvars[i];
        trap_Cvar_Register(reg->var, reg->name, reg->default_string, reg->flags);
    }

    CG_ModeChanged();
}

//=============================================================================

// Sets scr_vrect, the coordinates of the rendered window
static void SCR_CalcVrect(void)
{
    if (scr_viewaspect.modified) {
        char *s = scr_viewaspect.string;
        float a = strtof(s, &s);
        if (*s == '/' || *s == ':') {
            float b = strtof(s + 1, NULL);
            scr_viewaspect.value = a / b;
        }
        scr_viewaspect.modified = false;
    }

    float aspect1 = (float)scr.hud_width / scr.hud_height;
    float aspect2 = aspect1;

    if (scr_viewaspect.value > 0.0f)
        aspect2 = Q_clipf(scr_viewaspect.value, 0.4f, 4.0f);

    if (aspect1 > aspect2) {
        scr_vrect.width = scr.hud_height * aspect2 + 0.5f;
        scr_vrect.height = scr.hud_height;
    } else {
        scr_vrect.width = scr.hud_width;
        scr_vrect.height = scr.hud_width / aspect2 + 0.5f;
    }

    scr_vrect.x = (scr.hud_width - scr_vrect.width) / 2;
    scr_vrect.y = (scr.hud_height - scr_vrect.height) / 2;
}

static void SCR_TileClearBox(box2_t box)
{
    trap_R_DrawBoxPic(box, Box2_Scale(box, 1.0f / 64.0f), scr.backtile_pic);
}

// Clear any parts of the tiled background that were drawn on last frame
static void SCR_TileClear(void)
{
    int top, bottom, left, right;

    if (scr_vrect.width == scr.hud_width &&
        scr_vrect.height == scr.hud_height)
        return;     // full screen rendering

    top = scr_vrect.y;
    bottom = top + scr_vrect.height;
    left = scr_vrect.x;
    right = left + scr_vrect.width;

    // clear above view screen
    SCR_TileClearBox(Box2(Vec2(0, 0), Vec2(scr.hud_width, top)));

    // clear below view screen
    SCR_TileClearBox(Box2(Vec2(0, bottom), Vec2(scr.hud_width, scr.hud_height)));

    // clear left of view screen
    SCR_TileClearBox(Box2(Vec2(0, top), Vec2(left, bottom)));

    // clear right of view screen
    SCR_TileClearBox(Box2(Vec2(right, top), Vec2(scr.hud_width, bottom)));
}

/*
===============================================================================

STAT PROGRAMS

===============================================================================
*/

#define ICON_WIDTH  24
#define ICON_HEIGHT 24
#define DIGIT_WIDTH 16
#define ICON_SPACE  8

#define HUD_DrawString(x, y, string) \
    trap_R_DrawString(x, y, UI_NONE, MAX_STRING_CHARS, string, scr.norm_font)

#define HUD_DrawAltString(x, y, string) \
    trap_R_DrawString(x, y, UI_XORCOLOR, MAX_STRING_CHARS, string, scr.norm_font)

#define HUD_DrawCenterString(x, y, string) \
    SCR_DrawStringMulti(x, y, UI_CENTER, MAX_STRING_CHARS, string, scr.norm_font)

#define HUD_DrawAltCenterString(x, y, string) \
    SCR_DrawStringMulti(x, y, UI_CENTER | UI_XORCOLOR, MAX_STRING_CHARS, string, scr.norm_font)

#define HUD_DrawRightString(x, y, string) \
    SCR_DrawStringEx(x, y, UI_RIGHT, MAX_STRING_CHARS, string, scr.norm_font)

#define HUD_DrawAltRightString(x, y, string) \
    SCR_DrawStringEx(x, y, UI_RIGHT | UI_XORCOLOR, MAX_STRING_CHARS, string, scr.norm_font)

static void HUD_DrawNumber(int x, int y, int color, int width, int value)
{
    char    num[16], *ptr;
    int     l;
    int     frame;

    if (width < 1)
        return;

    // draw number string
    if (width > 5)
        width = 5;

    color &= 1;

    l = Q_scnprintf(num, sizeof(num), "%i", value);
    if (l > width)
        l = width;
    x += 2 + DIGIT_WIDTH * (width - l);

    ptr = num;
    while (*ptr && l) {
        if (*ptr == '-')
            frame = STAT_MINUS;
        else
            frame = *ptr - '0';

        trap_R_DrawPic(x, y, scr.sb_pics[color][frame]);
        x += DIGIT_WIDTH;
        ptr++;
        l--;
    }
}

static void SCR_DrawInventory(void)
{
    int     i;
    int     num, selected_num, item;
    int     index[MAX_ITEMS];
    char    string[MAX_QPATH];
    char    name[MAX_QPATH];
    int     x, y, h, l, flags;
    int     selected;
    int     top, display_items;

    if (!(cg.frame->ps.stats[STAT_LAYOUTS] & LAYOUTS_INVENTORY))
        return;

    selected = cg.frame->ps.stats[STAT_SELECTED_ITEM];

    num = 0;
    selected_num = 0;
    for (i = 0; i < MAX_ITEMS; i++) {
        if (i == selected) {
            selected_num = num;
        }
        if (cg.inventory[i]) {
            index[num++] = i;
        }
    }

    h = trap_R_GetFontHeight(scr.norm_font);
    display_items = 152 / h;

    // determine scroll point
    top = selected_num - display_items / 2;
    if (top > num - display_items) {
        top = num - display_items;
    }
    if (top < 0) {
        top = 0;
    }

    x = (scr.hud_width - 256) / 2;
    y = (scr.hud_height - 256) / 2;

    trap_R_DrawPic(x, y, scr.inven_pic);
    y += 20;
    x += 16;

    const char *cur;
    qhandle_t   cur_font;

    if (scr.font_is_ttf) {
        cur = "•";
        cur_font = scr.norm_font;
    } else {
        cur = "\x0E";
        cur_font = scr.legacy_font;
    }

    l = trap_R_MeasureString(UI_NONE, -1, cur, cur_font);

    for (i = top; i < num && i < top + display_items; i++) {
        item = index[i];

        trap_GetConfigstring(CS_ITEMS + item, name, sizeof(name));
        Q_snprintf(string, sizeof(string), "%3i", cg.inventory[item]);

        flags = item == selected ? 0 : UI_XORCOLOR;
        SCR_DrawString(x + l, y, flags, name);
        SCR_DrawString(x + 256 - 34, y, flags | UI_RIGHT, string);

        // draw a blinky cursor by the selected item
        if (item == selected && cgs.realtime & TIME_BLINK_BIT)
            SCR_DrawStringEx(x, y, flags, -1, cur, cur_font);

        y += h;
    }
}

static void SCR_SkipToEndif(const char **s)
{
    int i, skip = 1;
    char *token;

    while (*s) {
        token = COM_Parse(s);
        if (!strcmp(token, "xl") || !strcmp(token, "xr") || !strcmp(token, "xv") ||
            !strcmp(token, "yt") || !strcmp(token, "yb") || !strcmp(token, "yv") ||
            !strcmp(token, "pic") || !strcmp(token, "picn") || !strcmp(token, "color") ||
            !strcmp(token, "dogtag") || !strcmp(token, "lives_num") || strstr(token, "string")) {
            COM_SkipToken(s);
            continue;
        }

        if (!strcmp(token, "client")) {
            for (i = 0; i < 6; i++)
                COM_SkipToken(s);
            continue;
        }

        if (!strcmp(token, "ctf")) {
            for (i = 0; i < 5; i++)
                COM_SkipToken(s);
            continue;
        }

        if (!strcmp(token, "num") || !strcmp(token, "health_bars")) {
            COM_SkipToken(s);
            COM_SkipToken(s);
            continue;
        }

        if (!strcmp(token, "hnum")) continue;
        if (!strcmp(token, "anum")) continue;
        if (!strcmp(token, "rnum")) continue;

        if (!strcmp(token, "if")) {
            COM_SkipToken(s);
            skip++;
            continue;
        }

        if (!strcmp(token, "endif")) {
            if (--skip > 0)
                continue;
            return;
        }
    }
}

static void SCR_DrawHealthBar(int x, int y, int value)
{
    if (!value)
        return;

    int bar_width = scr.hud_width / 3;
    float percent = (value - 1) / 254.0f;
    int w = bar_width * percent + 0.5f;
    int h = CONCHAR_HEIGHT / 2;

    x -= bar_width / 2;
    trap_R_DrawFill8(x, y, w, h, 240);
    trap_R_DrawFill8(x + w, y, bar_width - w, h, 4);
}

static void SCR_ExecuteLayoutString(const char *s)
{
    char    buffer[MAX_QPATH];
    int     x, y;
    int     value;
    char    *token;
    int     width;
    int     index;
    const cg_clientinfo_t   *ci;

    if (!s[0])
        return;

    x = 0;
    y = 0;

    while (s) {
        token = COM_Parse(&s);
        if (token[2] == 0) {
            if (token[0] == 'x') {
                if (token[1] == 'l') {
                    token = COM_Parse(&s);
                    x = Q_atoi(token);
                    continue;
                }

                if (token[1] == 'r') {
                    token = COM_Parse(&s);
                    x = scr.hud_width + Q_atoi(token);
                    continue;
                }

                if (token[1] == 'v') {
                    token = COM_Parse(&s);
                    x = scr.hud_width / 2 - 160 + Q_atoi(token);
                    continue;
                }
            }

            if (token[0] == 'y') {
                if (token[1] == 't') {
                    token = COM_Parse(&s);
                    y = Q_atoi(token);
                    continue;
                }

                if (token[1] == 'b') {
                    token = COM_Parse(&s);
                    y = scr.hud_height + Q_atoi(token);
                    continue;
                }

                if (token[1] == 'v') {
                    token = COM_Parse(&s);
                    y = scr.hud_height / 2 - 120 + Q_atoi(token);
                    continue;
                }
            }
        }

        if (!strcmp(token, "pic")) {
            // draw a pic from a stat number
            token = COM_Parse(&s);
            value = Q_atoi(token);
            if (value < 0 || value >= MAX_STATS) {
                Com_Error(ERR_DROP, "%s: invalid stat index", __func__);
            }
            value = cg.frame->ps.stats[value];
            if (value < 0 || value >= MAX_IMAGES) {
                Com_Error(ERR_DROP, "%s: invalid pic index", __func__);
            }
            if (value) {
                trap_R_DrawPic(x, y, cgs.images.precache[value]);
            }
            continue;
        }

        if (!strcmp(token, "dogtag")) {
            token = COM_Parse(&s);
            value = Q_atoi(token);
            if (value < 0 || value >= MAX_CLIENTS) {
                Com_Error(ERR_DROP, "%s: invalid client index", __func__);
            }
            ci = &cgs.clientinfo[value];
            if (!ci->dogtag) {
                ci = &cgs.baseclientinfo;
            }
            trap_R_DrawPic(x, y, ci->dogtag);
            continue;
        }

        if (!strcmp(token, "client")) {
            // draw a deathmatch client block
            int     score, ping, time;

            token = COM_Parse(&s);
            x = scr.hud_width / 2 - 160 + Q_atoi(token);
            token = COM_Parse(&s);
            y = scr.hud_height / 2 - 120 + Q_atoi(token);

            token = COM_Parse(&s);
            value = Q_atoi(token);
            if (value < 0 || value >= MAX_CLIENTS) {
                Com_Error(ERR_DROP, "%s: invalid client index", __func__);
            }
            ci = &cgs.clientinfo[value];

            token = COM_Parse(&s);
            score = Q_atoi(token);

            token = COM_Parse(&s);
            ping = Q_atoi(token);

            token = COM_Parse(&s);
            time = Q_atoi(token);

            HUD_DrawAltString(x + 32, y, ci->name);
            HUD_DrawString(x + 32, y + 1 * CONCHAR_HEIGHT, "Score:");
            HUD_DrawString(x + 32, y + 2 * CONCHAR_HEIGHT, "Ping:");
            HUD_DrawString(x + 32, y + 3 * CONCHAR_HEIGHT, "Time:");
            Q_snprintf(buffer, sizeof(buffer), "%i", score);
            HUD_DrawAltString(x + 32 + 7 * CONCHAR_WIDTH, y + CONCHAR_HEIGHT, buffer);
            Q_snprintf(buffer, sizeof(buffer), "%i", ping);
            HUD_DrawString(x + 32 + 7 * CONCHAR_WIDTH, y + 2 * CONCHAR_HEIGHT, buffer);
            Q_snprintf(buffer, sizeof(buffer), "%i", time);
            HUD_DrawString(x + 32 + 7 * CONCHAR_WIDTH, y + 3 * CONCHAR_HEIGHT, buffer);

            if (!ci->icon) {
                ci = &cgs.baseclientinfo;
            }
            trap_R_DrawPic(x, y, ci->icon);
            continue;
        }

        if (!strcmp(token, "ctf")) {
            // draw a ctf client block
            int     score, ping;

            token = COM_Parse(&s);
            x = scr.hud_width / 2 - 160 + Q_atoi(token);
            token = COM_Parse(&s);
            y = scr.hud_height / 2 - 120 + Q_atoi(token);

            token = COM_Parse(&s);
            value = Q_atoi(token);
            if (value < 0 || value >= MAX_CLIENTS) {
                Com_Error(ERR_DROP, "%s: invalid client index", __func__);
            }
            ci = &cgs.clientinfo[value];

            token = COM_Parse(&s);
            score = Q_atoi(token);

            token = COM_Parse(&s);
            ping = Q_atoi(token);
            if (ping > 999)
                ping = 999;

            Q_snprintf(buffer, sizeof(buffer), "%3d %3d %-12.12s",
                       score, ping, ci->name);
            if (value == cg.frame->ps.clientnum) {
                HUD_DrawAltString(x, y, buffer);
            } else {
                HUD_DrawString(x, y, buffer);
            }
            continue;
        }

        if (!strcmp(token, "picn")) {
            // draw a pic from a name
            token = COM_Parse(&s);
            trap_R_DrawPic(x, y, trap_R_RegisterPic(token));
            continue;
        }

        if (!strcmp(token, "num")) {
            // draw a number
            token = COM_Parse(&s);
            width = Q_atoi(token);
            token = COM_Parse(&s);
            value = Q_atoi(token);
            if (value < 0 || value >= MAX_STATS) {
                Com_Error(ERR_DROP, "%s: invalid stat index", __func__);
            }
            value = cg.frame->ps.stats[value];
            HUD_DrawNumber(x, y, 0, width, value);
            continue;
        }

        if (!strcmp(token, "lives_num")) {
            // lives number
            int     color;

            token = COM_Parse(&s);
            value = Q_atoi(token);
            if (value < 0 || value >= MAX_STATS) {
                Com_Error(ERR_DROP, "%s: invalid stat index", __func__);
            }

            value = cg.frame->ps.stats[value];
            if (value > 2)
                color = 0;  // green
            else if (value > 1)
                color = (cg.time / FLASH_TIME) & 1; // flash
            else
                color = 1;

            HUD_DrawNumber(x, y, color, 1, max(value - 2, 0));
            continue;
        }

        if (!strcmp(token, "hnum")) {
            // health number
            int     color;

            width = 3;
            value = cg.frame->ps.stats[STAT_HEALTH];
            if (value > 25)
                color = 0;  // green
            else if (value > 0)
                color = (cg.time / FLASH_TIME) & 1; // flash
            else
                color = 1;

            if (cg.frame->ps.stats[STAT_FLASHES] & 1)
                trap_R_DrawPic(x, y, scr.field_pic);

            HUD_DrawNumber(x, y, color, width, value);
            continue;
        }

        if (!strcmp(token, "anum")) {
            // ammo number
            int     color;
            int     warn = 5;

            value = cg.frame->ps.stats[STAT_ACTIVE_WEAPON];
            if (value > 0 && value <= cgs.wheel.num_weapons)
                warn = cgs.wheel.weapons[value - 1].quantity_warn;

            width = 3;
            value = cg.frame->ps.stats[STAT_AMMO];
            if (value > warn)
                color = 0;  // green
            else if (value >= 0)
                color = (cg.time / FLASH_TIME) & 1; // flash
            else
                continue;   // negative number = don't show

            if (cg.frame->ps.stats[STAT_FLASHES] & 4)
                trap_R_DrawPic(x, y, scr.field_pic);

            HUD_DrawNumber(x, y, color, width, value);
            continue;
        }

        if (!strcmp(token, "rnum")) {
            // armor number
            int     color;

            width = 3;
            value = cg.frame->ps.stats[STAT_ARMOR];
            if (value < 1)
                continue;

            color = 0;  // green

            if (cg.frame->ps.stats[STAT_FLASHES] & 2)
                trap_R_DrawPic(x, y, scr.field_pic);

            HUD_DrawNumber(x, y, color, width, value);
            continue;
        }

        if (!strncmp(token, "stat_", 5)) {
            char *cmd = token + 5;
            token = COM_Parse(&s);
            index = Q_atoi(token);
            if (index < 0 || index >= MAX_STATS) {
                Com_Error(ERR_DROP, "%s: invalid stat index", __func__);
            }
            index = cg.frame->ps.stats[index];
            if (index < 0 || index >= MAX_CONFIGSTRINGS) {
                Com_Error(ERR_DROP, "%s: invalid string index", __func__);
            }
            trap_GetConfigstring(index, buffer, sizeof(buffer));
            if (!strcmp(cmd, "string"))
                HUD_DrawString(x, y, buffer);
            else if (!strcmp(cmd, "string2"))
                HUD_DrawAltString(x, y, buffer);
            else if (!strcmp(cmd, "cstring"))
                HUD_DrawCenterString(x + 320 / 2, y, buffer);
            else if (!strcmp(cmd, "cstring2"))
                HUD_DrawAltCenterString(x + 320 / 2, y, buffer);
            else if (!strcmp(cmd, "rstring"))
                HUD_DrawRightString(x, y, buffer);
            else if (!strcmp(cmd, "rstring2"))
                HUD_DrawAltRightString(x, y, buffer);
            continue;
        }

        if (!strcmp(token, "cstring")) {
            token = COM_Parse(&s);
            HUD_DrawCenterString(x + 320 / 2, y, token);
            continue;
        }

        if (!strcmp(token, "cstring2")) {
            token = COM_Parse(&s);
            HUD_DrawAltCenterString(x + 320 / 2, y, token);
            continue;
        }

        if (!strcmp(token, "string")) {
            token = COM_Parse(&s);
            HUD_DrawString(x, y, token);
            continue;
        }

        if (!strcmp(token, "string2")) {
            token = COM_Parse(&s);
            HUD_DrawAltString(x, y, token);
            continue;
        }

        if (!strcmp(token, "rstring")) {
            token = COM_Parse(&s);
            HUD_DrawRightString(x, y, token);
            continue;
        }

        if (!strcmp(token, "rstring2")) {
            token = COM_Parse(&s);
            HUD_DrawAltRightString(x, y, token);
            continue;
        }

        if (!strcmp(token, "if")) {
            token = COM_Parse(&s);
            value = Q_atoi(token);
            if (value < 0 || value >= MAX_STATS) {
                Com_Error(ERR_DROP, "%s: invalid stat index", __func__);
            }
            value = cg.frame->ps.stats[value];
            if (!value) {   // skip to endif
                SCR_SkipToEndif(&s);
            }
            continue;
        }

        // Q2PRO extension
        if (!strcmp(token, "color")) {
            color_t     color;

            token = COM_Parse(&s);
            if (COM_ParseColor(token, &color)) {
                color.a *= scr_alpha.value;
                trap_R_SetColor32(color.u32);
            }
            continue;
        }

        if (!strcmp(token, "health_bars")) {
            token = COM_Parse(&s);
            value = Q_atoi(token);
            if (value < 0 || value >= MAX_STATS) {
                Com_Error(ERR_DROP, "%s: invalid stat index", __func__);
            }
            value = cg.frame->ps.stats[value];

            token = COM_Parse(&s);
            index = Q_atoi(token);
            if (index < 0 || index >= MAX_CONFIGSTRINGS) {
                Com_Error(ERR_DROP, "%s: invalid string index", __func__);
            }

            trap_GetConfigstring(index, buffer, sizeof(buffer));
            HUD_DrawCenterString(x + 320 / 2, y, buffer);
            SCR_DrawHealthBar(x + 320 / 2, y + CONCHAR_HEIGHT + 4, value & 0xff);
            SCR_DrawHealthBar(x + 320 / 2, y + CONCHAR_HEIGHT + 12, (value >> 8) & 0xff);
            continue;
        }
    }

    trap_R_ClearColor();
    trap_R_SetAlpha(scr_alpha.value);
}

/*
===============================================================================

ITEM WHEEL

===============================================================================
*/

#define SELECTED_LOW    MakeColor(255,  62,  33, 255)
#define SELECTED_NORM   MakeColor(255, 248, 134, 255)

static void SCR_DrawAmmoCount(float x, float y, const cg_wheel_item_t *item, bool selected)
{
    if (item->ammo >= MAX_AMMO)
        return;

    int ammo = cg.frame->ps.ammo[item->ammo];
    if (ammo == INFINITE_AMMO)
        return;

    if (ammo <= item->quantity_warn)
        trap_R_SetColor24(selected ? SELECTED_LOW  : U32_RED);
    else
        trap_R_SetColor24(selected ? SELECTED_NORM : U32_WHITE);

    SCR_DrawStringEx(x, y, UI_CENTER | UI_DROPSHADOW, -1, va("%d", ammo), scr.small_font);

    trap_R_SetColor24(U32_WHITE);
}

static void SCR_DrawWeaponSelect(void)
{
    char name[MAX_QPATH];
    int x, y, count, owned;

    if (!cg.weapon_select)
        return;

    if (cg.weapon_select_time < cg.time) {
        trap_AddCommandString("-holster\n");
        trap_ClientCommand(va("use_index_only %u", cgs.wheel.weapons[cg.weapon_select - 1].id));
        cg.weapon_select = 0;
        return;
    }

    owned = cg.frame->ps.stats[STAT_WEAPONS_OWNED] & MASK(cgs.wheel.num_weapons);
    count = __builtin_popcount(owned);

    x = (scr.hud_width - count * 32) / 2;
    y = scr.hud_height - 150;

    trap_GetConfigstring(CS_ITEMS + cgs.wheel.weapons[cg.weapon_select - 1].id, name, sizeof(name));
    SCR_DrawString(scr.hud_width / 2, y, UI_CENTER | UI_DROPSHADOW, name);
    y += 12;

    for (int i = 0; i < cgs.wheel.num_weapons; i++) {
        if (!(owned & BIT(i)))
            continue;

        const cg_wheel_item_t *weap = &cgs.wheel.weapons[i];
        bool sel = i == cg.weapon_select - 1;

        if (sel)
            trap_R_DrawPic(x + 4, y, scr.selected_pic);
        trap_R_DrawPic(x + 4, y, weap->icon[sel]);

        SCR_DrawAmmoCount(x + 16, y + 28, weap, sel);
        x += 32;
    }
}

#define WHEEL_RADIUS    116
#define WHEEL_SIZE      450

#define WHEEL_CENTER_POWERUP    Vec2(WHEEL_SIZE / 2, scr.hud_height / 2)
#define WHEEL_CENTER_WEAPON     Vec2(scr.hud_width - WHEEL_SIZE / 2, scr.hud_height / 2)

static void SCR_DrawItemWheel(vec2_t center, int owned, const cg_wheel_item_t *items, int num_items, int selected)
{
    SCR_DrawCenterPic(center, Vec2_Fill(WHEEL_SIZE), scr.wheel_pic);

    int count = __builtin_popcount(owned & MASK(num_items));
    float degrees = min(360.0f / count, 20.0f);
    float angle = 0.0f;

    for (int i = 0; i < num_items; i++) {
        if (!(owned & BIT(i)))
            continue;

        const cg_wheel_item_t *item = &items[i];
        bool sel = selected && selected == i + 1;

        float a = DEG2RAD(angle);
        vec2_t pos = Vec2_MA(center, WHEEL_RADIUS, Vec2(sinf(a), -cosf(a)));
        vec2_t size = Vec2_Fill(24 + 12 * sel);

        SCR_DrawCenterPic(pos, size, item->icon[sel]);

        SCR_DrawAmmoCount(pos.x, pos.y + 12, item, sel);
        angle += degrees;
    }

    if (selected) {
        const cg_wheel_item_t *item = &items[selected - 1];
        char name[MAX_QPATH];

        trap_GetConfigstring(CS_ITEMS + item->id, name, sizeof(name));
        SCR_DrawString(center.x, center.y - 24, UI_CENTER | UI_DROPSHADOW, name);

        if (item->ammo < MAX_AMMO) {
            trap_R_DrawPic(center.x - 12, center.y - 12, cgs.wheel.ammo[item->ammo].icon);

            int ammo = cg.frame->ps.ammo[item->ammo];
            if (ammo != INFINITE_AMMO) {
                char num[4];
                int l = Q_scnprintf(num, sizeof(num), "%u", ammo);
                float x = center.x - l * DIGIT_WIDTH / 2;
                float y = center.y + 16;
                bool color = ammo <= item->quantity_warn;

                for (int i = 0; i < l; i++) {
                    trap_R_DrawPic(x, y, scr.sb_pics[color][num[i] - '0']);
                    x += DIGIT_WIDTH;
                }
            }
        }
    }
}

static void SCR_DrawWeaponWheel(void)
{
    if (!cg.draw_weapon_wheel)
        return;

    SCR_DrawItemWheel(WHEEL_CENTER_WEAPON, cg.frame->ps.stats[STAT_WEAPONS_OWNED],
                      cgs.wheel.weapons, cgs.wheel.num_weapons, cg.weapon_wheel_select);
}

static void SCR_DrawPowerupWheel(void)
{
    if (!cg.draw_powerup_wheel)
        return;

    SCR_DrawItemWheel(WHEEL_CENTER_POWERUP, cg.frame->ps.stats[STAT_POWERUPS_OWNED],
                      cgs.wheel.powerups, cgs.wheel.num_powerups, cg.powerup_wheel_select);
}

static void SCR_DrawMouse(void)
{
    if (!(scr.config.flags & QVF_FULLSCREEN))
        return;

    if (!cg.draw_weapon_wheel && !cg.draw_powerup_wheel)
        return;

    trap_R_SetAlpha(scr_alpha.value * 0.5f);
    SCR_DrawCenterPic(cg.mouse_pos, scr.wheel_cursor_size, scr.wheel_cursor);
    trap_R_SetAlpha(scr_alpha.value);
}

static int CG_MouseSelectWheel(vec2_t center, int owned, int num_items)
{
    int count = __builtin_popcount(owned & MASK(num_items));
    if (!count)
        return 0;

    vec2_t delta = Vec2_Sub(cg.mouse_pos, center);
    if (fabsf(Vec2_Length(delta) - WHEEL_RADIUS) > 30.0f)
        return 0;

    float mouse_angle = RAD2DEG(atan2f(delta.x, -delta.y));
    float degrees = min(360.0f / count, 20.0f);
    float angle = 0.0f;

    for (int i = 0; i < num_items; i++) {
        if (!(owned & BIT(i)))
            continue;

        float diff = mouse_angle - angle;
        if (diff < -180)
            diff += 360;
        if (diff > 180)
            diff -= 360;

        if (fabsf(diff) < degrees * 0.5f)
            return i + 1;

        angle += degrees;
    }

    return 0;
}

qvm_exported void CG_MouseEvent(int x, int y)
{
    cg.mouse_pos.x = Q_clipf(x * scr.hud_scale, 0, scr.hud_width - 1);
    cg.mouse_pos.y = Q_clipf(y * scr.hud_scale, 0, scr.hud_height - 1);

    if (!cg.frame)
        return;

    if (cg.draw_weapon_wheel) {
        cg.weapon_wheel_select = CG_MouseSelectWheel(WHEEL_CENTER_WEAPON,
            cg.frame->ps.stats[STAT_WEAPONS_OWNED], cgs.wheel.num_weapons);
    }

    if (cg.draw_powerup_wheel) {
        cg.powerup_wheel_select = CG_MouseSelectWheel(WHEEL_CENTER_POWERUP,
            cg.frame->ps.stats[STAT_POWERUPS_OWNED], cgs.wheel.num_powerups);
    }
}

static void CG_SetTimeScale(void)
{
    if (cgs.maxclients != 1)
        return;

    if (cg.draw_weapon_wheel || cg.draw_powerup_wheel)
        trap_Cvar_Set("timescale", "0.3");
    else
        trap_Cvar_Set("timescale", "1");
}

void CG_ShowWeaponWheel_f(void)
{
    cg.draw_weapon_wheel = true;
    cg.weapon_wheel_select = 0;

    trap_Key_SetDest(trap_Key_GetDest() | KEY_GAME);
    trap_InsertCommandString("+holster");

    CG_SetTimeScale();

    cg.mouse_pos = WHEEL_CENTER_WEAPON;
    trap_WarpMouse(cg.mouse_pos.x / scr.hud_scale, cg.mouse_pos.y / scr.hud_scale);
}

void CG_HideWeaponWheel_f(void)
{
    cg.draw_weapon_wheel = false;

    trap_Key_SetDest(trap_Key_GetDest() & ~KEY_GAME);
    trap_InsertCommandString("-holster");

    CG_SetTimeScale();

    if (cg.weapon_wheel_select) {
        trap_ClientCommand(va("use_index_only %u", cgs.wheel.weapons[cg.weapon_wheel_select - 1].id));
        cg.weapon_wheel_select = 0;
    }
}

void CG_ShowPowerupWheel_f(void)
{
    cg.draw_powerup_wheel = true;
    cg.powerup_wheel_select = 0;

    trap_Key_SetDest(trap_Key_GetDest() | KEY_GAME);

    CG_SetTimeScale();

    cg.mouse_pos = WHEEL_CENTER_POWERUP;
    trap_WarpMouse(cg.mouse_pos.x / scr.hud_scale, cg.mouse_pos.y / scr.hud_scale);
}

void CG_HidePowerupWheel_f(void)
{
    cg.draw_powerup_wheel = false;

    trap_Key_SetDest(trap_Key_GetDest() & ~KEY_GAME);

    CG_SetTimeScale();

    if (cg.powerup_wheel_select) {
        trap_ClientCommand(va("use_index_only %u", cgs.wheel.powerups[cg.powerup_wheel_select - 1].id));
        cg.powerup_wheel_select = 0;
    }
}

/*
===============================================================================

POI

===============================================================================
*/

#define MAX_POIS    32

typedef struct {
    poi_id_t    id;
    gtime_t     time;
    vec3_t      pos;
    qhandle_t   image;
    vec2_t      size;
    uint32_t    color;
} scr_poi_t;

static scr_poi_t scr_pois[MAX_POIS];

void SCR_RemovePOI(poi_id_t id)
{
    scr_poi_t *poi;
    int i;

    if (id == POI_NONE) {
        memset(scr_pois, 0, sizeof(scr_pois));
        return;
    }

    for (i = 0, poi = scr_pois; i < MAX_POIS; i++, poi++) {
        if (poi->id == id) {
            memset(poi, 0, sizeof(*poi));
            break;
        }
    }
}

static scr_poi_t *SCR_AllocPOI(poi_id_t id)
{
    scr_poi_t *poi, *oldest = NULL;
    gtime_t oldest_time = INT64_MAX;
    int i;

    for (i = 0, poi = scr_pois; i < MAX_POIS; i++, poi++) {
        if (poi->id) {
            if (poi->id == id)
                return poi;
            if (poi->time > cg.time)
                continue;
        }
        if (poi->time < oldest_time) {
            oldest_time = poi->time;
            oldest = poi;
        }
    }

    return oldest;
}

void SCR_AddPOI(poi_id_t id, vec3_t point, qhandle_t image, uint32_t color, gtime_t time)
{
    scr_poi_t *poi = SCR_AllocPOI(id);
    if (!poi)
        return;

    poi->id = id;
    poi->time = cg.time + time;
    poi->pos = point;
    poi->image = image;
    poi->size = trap_R_GetPicSize(poi->image);
    poi->color = color;
}

static void SCR_DrawPOIs(void)
{
    scr_poi_t *poi;
    int i;

    if (!scr_showpoi.integer)
        return;
    if (cg.frame->ps.stats[STAT_LAYOUTS] & (LAYOUTS_HIDE_HUD | LAYOUTS_HIDE_CROSSHAIR))
        return;

    mat4_t vp = Mat4_Multiply(
        Mat4_Frustum(cg.refdef.fov_x, cg.refdef.fov_y, 2.0f, 8192.0f),
        Mat4_RotateForViewer(cg.refdef.vieworg, Axis3_FromAngles(cg.refdef.viewangles))
    );

    float vrect_x = scr_vrect.x * scr.hud_scale;
    float vrect_y = scr_vrect.y * scr.hud_scale;
    float vrect_width  = scr_vrect.width  * scr.hud_scale;
    float vrect_height = scr_vrect.height * scr.hud_scale;

    trap_R_SetAlpha(scr_alpha.value);
    trap_R_SetClipBox(Box2_At(vrect_x, vrect_y, vrect_width, vrect_height));

    for (i = 0, poi = scr_pois; i < MAX_POIS; i++, poi++) {
        if (poi->time <= cg.time)
            continue;
        vec4_t sp = Mat4_TransformVector(vp, Vec4_FromVec3(poi->pos, 1.0f));

        float w = sp.w;
        if (w)
            sp = Vec4_Scale(sp, 1.0f / fabsf(w));

        bool player = poi->id >= 1 && poi->id <= cgs.maxclients;
        if (player && w < 0)
            continue;

        float s =  sp.x * 0.5f + 0.5f;
        float t = -sp.y * 0.5f + 0.5f;
        if (w < 0)
            s = s > 0.5f;

        float pic_w = poi->size.x;
        float pic_h = poi->size.y;

        float x = s * vrect_width  - pic_w * 0.5f;
        float y = t * vrect_height - pic_h * 0.5f;

        if (player) {
            y -= pic_h * 0.5f;
        } else {
            x = Q_clipf(x, 0, vrect_width  - pic_w);
            y = Q_clipf(y, 0, vrect_height - pic_h);
        }

        x += vrect_x;
        y += vrect_y;

        trap_R_SetColor24(poi->color);
        SCR_DrawStretchPic(x, y, pic_w, pic_h, poi->image);

        if (player) {
            trap_R_SetColor24(U32_WHITE);
            x += pic_w * 0.5f;
            y -= trap_R_GetFontHeight(scr.norm_font) * 1.5f;
            SCR_DrawString(x, y, UI_CENTER | UI_DROPSHADOW, cgs.clientinfo[poi->id - 1].name);
        }
    }

    trap_R_SetClipBox(Box2_Null());
}

/*
===============================================================================

DAMAGE INDICATORS

===============================================================================
*/

#define SCR_DAMAGE_ENTRIES  8

typedef struct {
    gtime_t time;
    int damage;
    vec3_t color;
    float yaw;
} scr_damage_entry_t;

static scr_damage_entry_t   scr_damage_entries[SCR_DAMAGE_ENTRIES];

void SCR_ClearDamageDisplays(void)
{
    memset(scr_damage_entries, 0, sizeof(scr_damage_entries));
}

static scr_damage_entry_t *SCR_AllocDamageDisplay(float yaw)
{
    scr_damage_entry_t *oldest = &scr_damage_entries[0];

    for (int i = 0; i < q_countof(scr_damage_entries); i++) {
        scr_damage_entry_t *entry = &scr_damage_entries[i];
        if (entry->time > cgs.realtime && entry->yaw == yaw)
            return entry;
        if (entry->time < oldest->time)
            oldest = entry;
    }

    memset(oldest, 0, sizeof(*oldest));
    return oldest;
}

void SCR_AddToDamageDisplay(int damage, vec3_t color, float yaw)
{
    if (!scr_damage_indicators.integer)
        return;

    scr_damage_entry_t *entry = SCR_AllocDamageDisplay(yaw);
    entry->damage += damage;
    entry->color = Vec3_Add(entry->color, color);
    entry->yaw = yaw;
    entry->time = cgs.realtime + Time_FromSec(scr_damage_indicator_time.value);
}

static void SCR_DrawDamageDisplays(void)
{
    for (int i = 0; i < q_countof(scr_damage_entries); i++) {
        const scr_damage_entry_t *entry = &scr_damage_entries[i];
        if (entry->time <= cgs.realtime)
            continue;

        float frac = Time_ToSec(entry->time - cgs.realtime) / scr_damage_indicator_time.value;
        color_t color = Vec4_ToColor(Vec4_FromVec3(Vec3_Normalize(entry->color), frac * ch_alpha.value));

        float angle = DEG2RAD(cg.refdef.viewangles.yaw - entry->yaw + 180);
        float s = sinf(angle);
        float c = cosf(angle);

        mat4_t mat = Mat4_FromRows(
            Vec4(c,-s, 0, scr.hud_center.x),
            Vec4(s, c, 0, scr.hud_center.y),
            Vec4(0, 0, 1, 0),
            Vec4(0, 0, 0, 1)
        );

        float w = min(scr.damage_display_size.x, entry->damage) * ch_scale.value;
        float h = scr.damage_display_size.y * ch_scale.value;

        trap_R_SetTransform(mat);
        trap_R_SetColor32(color.u32);
        SCR_DrawStretchPic(-w / 2, scr.crosshair_size.y, w, h, scr.damage_display_pic);
    }

    trap_R_SetTransform(Mat4_Identity());
}

/*
===============================================================================

END OF UNIT

===============================================================================
*/

static void SCR_EndOfUnitEntry(float x, float y, const level_entry_t *entry, float widths[3])
{
    // we didn't visit this level, so print it as an unknown entry
    if (!entry->pretty_name[0]) {
        SCR_DrawString(x, y, UI_DROPSHADOW, "???");
        return;
    }

    SCR_DrawString(x, y, UI_DROPSHADOW, entry->pretty_name);
    x += widths[0];

    SCR_DrawString(x + widths[1] / 2, y, UI_CENTER | UI_DROPSHADOW, va("%d/%d", entry->killed_monsters, entry->total_monsters));
    x += widths[1];

    SCR_DrawString(x + widths[2] / 2, y, UI_CENTER | UI_DROPSHADOW, va("%d/%d", entry->found_secrets, entry->total_secrets));
    x += widths[2];

    int minutes = entry->time / Time_FromMin(1);
    int seconds = (entry->time / Time_FromSec(1)) % 60;
    int tensofsec = (entry->time / Time_FromMsec(100)) % 10;

    SCR_DrawString(x, y, UI_DROPSHADOW, va("%02d:%02d.%d", minutes, seconds, tensofsec));
}

static void SCR_EndOfUnitHeader(float x, float y, float widths[3])
{
    SCR_DrawString(x, y, UI_DROPSHADOW | UI_ALTCOLOR, "Level");
    x += widths[0];

    SCR_DrawString(x + widths[1] / 2, y, UI_CENTER | UI_DROPSHADOW | UI_ALTCOLOR, "Kills");
    x += widths[1];

    SCR_DrawString(x + widths[2] / 2, y, UI_CENTER | UI_DROPSHADOW | UI_ALTCOLOR, "Secrets");
    x += widths[2];

    SCR_DrawString(x, y, UI_DROPSHADOW | UI_ALTCOLOR, "Time");
}

static void SCR_DrawEndOfUnit(void)
{
    if (!(cg.frame->ps.stats[STAT_LAYOUTS] & LAYOUTS_EOU))
        return;

    level_entry_t totals = { 0 };
    float widths[4] = { 0 };
    int num_rows = 0;

    for (int i = 0; i < MAX_LEVELS_PER_UNIT; i++) {
        const level_entry_t *entry = &cgs.level_entries[i];
        if (!entry->map_name[0])
            break;

        totals.total_secrets += entry->total_secrets;
        totals.found_secrets += entry->found_secrets;
        totals.total_monsters += entry->total_monsters;
        totals.killed_monsters += entry->killed_monsters;
        totals.time += entry->time;

        float w = trap_R_MeasureString(UI_NONE, -1, va("%s ", entry->pretty_name), scr.norm_font);
        widths[0] = max(widths[0], w);

        if (entry->visit_order)
            num_rows++;
    }

    widths[1] =
    widths[2] = trap_R_MeasureString(UI_NONE, -1, "9999/9999 ", scr.norm_font);
    widths[3] = trap_R_MeasureString(UI_NONE, -1, "999:99.9", scr.norm_font);

    float x = scr.hud_center.x - (widths[0] + widths[1] + widths[2] + widths[3]) / 2;
    float y = scr.hud_center.y - 120;
    float h = trap_R_GetFontHeight(scr.norm_font);

    SCR_EndOfUnitHeader(x, y, widths);
    y += h;

    for (int i = 0; i < MAX_LEVELS_PER_UNIT; i++) {
        const level_entry_t *entry = &cgs.level_entries[i];
        if (!entry->map_name[0])
            break;

        SCR_EndOfUnitEntry(x, y, entry, widths);
        y += h;
    }

    // empty row to separate totals
    y += h;

    if (num_rows > 1) {
        // make this a space so it prints totals
        totals.pretty_name[0] = ' ';
        SCR_EndOfUnitEntry(x, y, &totals, widths);
    }

    SCR_DrawString(scr.hud_center.x, scr.hud_height - 48,
                   UI_CENTER | UI_DROPSHADOW | UI_ALTCOLOR, "Press any button to continue.");
}

//=============================================================================

static void SCR_DrawFps(void)
{
    if (!scr_showfps.integer)
        return;
    scr.frames++;
    if (cgs.realtime - scr.timestamp >= Time_FromMsec(250)) {
        scr.fps = scr.frames / Time_ToSec(cgs.realtime - scr.timestamp) + 0.5f;
        scr.timestamp = cgs.realtime;
        scr.frames = 0;
    }
    SCR_DrawStringEx(scr.hud_width, 0, UI_RIGHT, -1, va("%dfps", scr.fps), scr.big_font);
}

static void SCR_DrawDebugString(void)
{
    char string[MAX_NET_STRING];

    if (!trap_GetConfigstring(CS_DEBUG_STRING, string, sizeof(string)))
        return;

    float h = trap_R_GetFontHeight(scr.small_font);
    float w = 0;
    int lines = 0;
    char *s = string;
    while (*s) {
        char *p = Q_strchrnul(s, '\n');
        float x = trap_R_MeasureString(UI_NONE, p - s, s, scr.small_font);
        w = max(w, x);
        s = *p ? p + 1 : p;
        lines++;
    }

    trap_R_DrawFill32(0, 0, w, lines * h, MakeColor(0, 0, 0, 64));
    SCR_DrawStringMulti(0, 0, UI_NONE, -1, string, scr.small_font);
}

static void SCR_DrawPause(void)
{
    if (!sv_paused.integer)
        return;
    if (!cl_paused.integer)
        return;
    if (scr_showpause.integer != 1)
        return;

    SCR_DrawCenterPic(scr.hud_center, trap_R_GetPicSize(scr.pause_pic), scr.pause_pic);
}

static void SCR_DrawLoading(void)
{
    qhandle_t pic = trap_R_RegisterPic("loading");

    vec2_t pos = Vec2_Scale(Vec2(scr.config.width, scr.config.height), 0.5f);
    vec2_t size = Vec2_Scale(trap_R_GetPicSize(pic), 1.0f / scr.hud_scale);

    SCR_DrawCenterPic(pos, size, pic);
}

static void SCR_DrawHitMarker(void)
{
    if (!cg.hit_marker_count)
        return;
    if (!scr.hit_marker_pic || scr_hit_marker_time.value <= 0 ||
        cgs.realtime - cg.hit_marker_time > Time_FromSec(scr_hit_marker_time.value)) {
        cg.hit_marker_count = 0;
        return;
    }

    float frac = Time_ToSec(cgs.realtime - cg.hit_marker_time) / scr_hit_marker_time.value;
    float alpha = 1.0f - (frac * frac);

    float scale = 1.0f - min(frac, 0.5f);
    vec2_t size = Vec2_Scale(scr.hit_marker_size, scale);

    trap_R_SetColor32(MakeColor(255, 0, 0, alpha * 255));
    SCR_DrawCenterPic(scr.hud_center, size, scr.hit_marker_pic);
}

static void SCR_DrawCrosshair(void)
{
    if (!scr_crosshair.integer)
        return;
    if (cg.frame->ps.stats[STAT_LAYOUTS] & (LAYOUTS_HIDE_HUD | LAYOUTS_HIDE_CROSSHAIR))
        return;

    trap_R_SetColor32(scr.crosshair_color.u32);
    SCR_DrawCenterPic(scr.hud_center, scr.crosshair_size, scr.crosshair_pic);

    SCR_DrawHitMarker();

    SCR_DrawDamageDisplays();
}

// The status bar is a small layout program that is based on the stats array
static void SCR_DrawStats(void)
{
    if (scr_draw2d.integer <= 1)
        return;
    if (cg.frame->ps.stats[STAT_LAYOUTS] & LAYOUTS_HIDE_HUD)
        return;

    SCR_ExecuteLayoutString(cgs.statusbar);
}

static void SCR_DrawLayout(void)
{
    if (scr_draw2d.integer == 3 && !trap_Key_IsDown(K_F1))
        return;     // turn off for GTV

    if (cgs.demoplayback && trap_Key_IsDown(K_F1))
        goto draw;

    if (!(cg.frame->ps.stats[STAT_LAYOUTS] & LAYOUTS_LAYOUT))
        return;

draw:
    SCR_ExecuteLayoutString(cg.layout);
}

static void SCR_Draw2D(void)
{
    if (scr_draw2d.integer <= 0)
        return;     // turn off for screenshots

    if (trap_Key_GetDest() & KEY_MENU)
        return;

    trap_R_SetScale(scr.hud_scale);

    scr.hud_center = Vec2_Scale(Vec2(scr.hud_width, scr.hud_height), scr.hud_scale * 0.5);
    scr.hud_width = Q_rint(scr.hud_width * scr.hud_scale);
    scr.hud_height = Q_rint(scr.hud_height * scr.hud_scale);

    SCR_DrawPOIs();

    // crosshair has its own color and alpha
    SCR_DrawCrosshair();

    // the rest of 2D elements share common alpha
    trap_R_ClearColor();
    trap_R_SetAlpha(scr_alpha.value);

    SCR_DrawStats();

    SCR_DrawEndOfUnit();

    SCR_DrawLayout();

    SCR_DrawInventory();

    SCR_DrawCenterStrings();

    SCR_DrawNet();

    SCR_DrawChatHUD();

    SCR_DrawWeaponWheel();

    SCR_DrawPowerupWheel();

    SCR_DrawWeaponSelect();

    SCR_DrawPause();

    SCR_DrawMouse();

    SCR_DrawFps();

    SCR_DrawDebugString();

    trap_R_ClearColor();

    trap_R_SetScale(1.0f);
}

static void SCR_DrawActive(void)
{
    trap_R_ClearScene();

    trap_S_ClearLoopingSounds();

    // this is really ugly, but make damn sure all newly
    // generated usercmds since last frame are predicted.
    CG_PredictMovement();

    CG_ProcessFrames();

    // draw black background if not active
    if (!cg.frame) {
        trap_R_DrawFill8(0, 0, scr.config.width, scr.config.height, 0);
        return;
    }

    // start with full screen HUD
    scr.hud_height = scr.config.height;
    scr.hud_width = scr.config.width;

    SCR_UpdateCvars();

    SCR_DrawDemo();

    SCR_CalcVrect();

    // clear any dirty part of the background
    SCR_TileClear();

    // draw 3D game view
    CG_RenderView();

    // draw all 2D elements
    SCR_Draw2D();
}

// if not active, all we can draw is loading plaque
qvm_exported void CG_DrawFrame(gtime_t delta, gtime_t delta_s, cg_draw_flags_t flags)
{
    // run times
    cgs.realtime += delta;
    cgs.realtime_s += delta_s;
    cgs.frametime = Time_ToSec(delta_s);
    cg.time += delta_s;

    // do 3D refresh drawing
    if (flags & CG_DRAW_ACTIVE)
        SCR_DrawActive();

    // draw loading plaque
    if (flags & CG_DRAW_LOADING)
        SCR_DrawLoading();
}

qvm_exported void CG_ModeChanged(void)
{
    scr.config = trap_R_GetConfig();
    scr_scale_changed();
}
