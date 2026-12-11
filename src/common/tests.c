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
#include "common/blake2b.h"
#include "common/bsp.h"
#include "common/cmd.h"
#include "common/common.h"
#include "common/files.h"
#include "common/tests.h"
#include "common/utils.h"
#include "refresh/refresh.h"
#include "system/system.h"
#include "client/client.h"
#include "client/sound/sound.h"

// test error shutdown procedures
static void Com_Error_f(void)
{
    Com_Error(ERR_FATAL, "%s", Cmd_Argv(1));
}

static void Com_ErrorDrop_f(void)
{
    Com_Error(ERR_DROP, "%s", Cmd_Argv(1));
}

#if USE_CLIENT
static void Com_Activate_f(void)
{
    active_t act;

    if (Cmd_Argc() < 2) {
        Com_Printf("Usage: %s <mode>\n", Cmd_Argv(0));
        return;
    }

    act = Q_atoi(Cmd_Argv(1));
    if (act < ACT_MINIMIZED || act > ACT_ACTIVATED) {
        Com_Printf("Bad mode\n");
        return;
    }

    CL_Activate(act);
}
#endif

static void Com_Freeze_f(void)
{
    gtime_t start, time;
    float seconds;

    if (Cmd_Argc() < 2) {
        Com_Printf("Usage: %s <seconds>\n", Cmd_Argv(0));
        return;
    }

    seconds = Q_atof(Cmd_Argv(1));
    if (seconds < 0) {
        return;
    }

    start = Sys_Timestamp();
    time = Time_FromSec(seconds);
    while (Sys_Timestamp() - start < time)
        ;
}

// test crash dumps and NX support
static void Com_Crash_f(void)
{
    static byte buf1[16];
    byte buf2[16], *buf3;
    int i = Q_atoi(Cmd_Argv(1));

    switch (i) {
    case 1:
        // data
        memset(buf1, 0xcc, 16);
        buf1[0] = 0xc3;
        ((void (*)(void))buf1)();
        break;
    case 2:
        // stack
        memset(buf2, 0xcc, 16);
        buf2[0] = 0xc3;
        ((void (*)(void))buf2)();
        break;
    case 3:
        // heap
        buf3 = Z_Malloc(16);
        memset(buf3, 0xcc, 16);
        buf3[0] = 0xc3;
        ((void (*)(void))buf3)();
        Z_Free(buf3);
        break;
    case 4:
        Z_Free(malloc(1));
        break;
    default:
        break;
    }
}

static q_noinline void my_free(void *p)
{
    free(p);
}

static void Com_DoubleFree_f(void)
{
    void *p = malloc(64);
    Com_PageInMemory(p, 64);
    my_free(p);
    my_free(p);
}

// use twice normal print buffer size to test for overflows, etc
static void Com_PrintJunk_f(void)
{
    char buf[MAXPRINTMSG * 2];
    int i, count;

    // generate some junk
    for (i = 0; i < sizeof(buf) - 1; i++)
        buf[i] = 'a' + i % ('z' - 'a' + 1);
    buf[i] = 0;

    // randomly break into words
    for (i = 0; i < 64; i++)
        buf[Q_rand() % (sizeof(buf) - 1)] = ' ';

    if (Cmd_Argc() > 1)
        count = Q_atoi(Cmd_Argv(1));
    else
        count = 1;

    for (i = 0; i < count; i++)
        Com_Printf("%s", buf);
    Com_Printf("\n");
}

static void BSP_Test_f(void)
{
    void **list;
    char *name;
    int i, count, errors;
    bsp_t *bsp;
    qerror_t ret;
    gtime_t start, end;

    list = FS_ListFiles(NULL, ".bsp", FS_SEARCH_RECURSIVE, &count);
    if (!list) {
        Com_Printf("No maps found\n");
        return;
    }

    start = Sys_Timestamp();

    errors = 0;
    for (i = 0; i < count; i++) {
        name = list[i];
        ret = BSP_Load(name, &bsp);
        if (!bsp) {
            Com_EPrintf("Couldn't load %s: %s\n", name, BSP_ErrorString(ret));
            errors++;
            continue;
        }

        BSP_Free(bsp);
    }

    end = Sys_Timestamp();

    Com_Printf("%.1f sec, %d failures, %d maps tested\n",
               Time_ToSec(end - start), errors, count);

    FS_FreeList(list);
}

typedef struct {
    const char *filter;
    const char *string;
    int result;
} wildtest_t;

static const wildtest_t wildtests[] = {
    { "",               "",                 1 },
    { "*",              "foo",              1 },
    { "***",            "foo",              1 },
    { "foo*bar",        "foobar",           1 },
    { "foo*bar*baz",    "foobaz",           0 },
    { "bar*",           "bar",              1 },
    { "bar*",           "barfoo",           1 },
    { "???*",           "barfoo",           1 },
    { "???\\*",         "bar*",             1 },
    { "???\\*",         "bar*bar",          0 },
    { "???\\*",         "bar?",             0 },
    { "*\\?",           "bar?",             1 },
    { "\\\\",           "\\",               1 },
    { "\\",             "\\",               0 },
    { "foo*bar\\*baz",  "foo*abcbar*baz",   1 },
    { "\\a\\b\\c",      "abc",              1 },
};

static const int numwildtests = q_countof(wildtests);

static void Com_TestWild_f(void)
{
    const wildtest_t *w;
    bool match;
    int i, errors;

    errors = 0;
    for (i = 0; i < numwildtests; i++) {
        w = &wildtests[i];
        match = Com_WildCmp(w->filter, w->string);
        if (match != w->result) {
            Com_EPrintf(
                "Com_WildCmp( \"%s\", \"%s\" ) == %d, expected %d\n",
                w->filter, w->string, match, w->result);
            errors++;
        }
    }

    Com_Printf("%d failures, %d patterns tested\n",
               errors, numwildtests);
}

typedef struct {
    const char *in;
    const char *out;
} normtest_t;

static const normtest_t normtests[] = {
    { "",               "",         },
    { "///",            "",         },
    { "foo///",         "foo",      },
    { "\\/\\",          "",         },
    { "///foo",         "foo"       },
    { "\\/foo",         "foo"       },
    { "foo\\bar",       "foo/bar"   },
    { "foo/..",         ""          },
    { "foo.bar.baz/..", ""          },
    { "foo/../bar",     "bar"       },
    { "foo/.././bar",   "bar"       },
    { "foo/./../bar",   "bar"       },
    { "foo/./bar",      "foo/bar"   },
    { "foo//bar",       "foo/bar"   },
    { "foo///.////bar", "foo/bar"   },
    { "foo/./././bar",  "foo/bar"   },
    { "./foo",          "foo"       },
    { "../foo",         "foo"       },
    { "../../../foo",   "foo"       },
    { "./../../foo",    "foo"       },
    { "../bar/../foo",  "foo"       },
    { "foo/bar/..",     "foo"       },
    { "foo/bar/../",    "foo"       },
    { "foo/bar//..//",  "foo"       },
    { "foo/bar/.",      "foo/bar"   },
    { "foo/bar/./",     "foo/bar"   },
    { "..",             ""          },
    { ".",              ""          },
    { "/..",            ""          },
    { "/.",             ""          },
    { "../",            ""          },
    { "./",             ""          },
    { "/../",           ""          },
    { "/./",            ""          },
    { "../..",          ""          },
    { "../../../../",   ""          },
    { "../foo..bar/",   "foo..bar"  },
    { "......./",       "......."   },

    { "foo/bar/baz/abc/../def",                             "foo/bar/baz/def"   },
    { "foo/bar/baz/abc/../../def",                          "foo/bar/def"       },
    { "foo/bar/../baz/abc/../def",                          "foo/baz/def"       },
    { "foo/bar/../../baz/abc/../../def",                    "def"               },
    { "foo/bar/../../../../baz/abc/../../zzz/../def/ghi",   "def/ghi"           },
};

static const int numnormtests = q_countof(normtests);

static void Com_TestNorm_f(void)
{
    const normtest_t *n;
    char buffer[MAX_QPATH];
    int i, ret, errors, pass;

    for (pass = 0; pass < 2; pass++) {
        errors = 0;
        for (i = 0; i < numnormtests; i++) {
            n = &normtests[i];
            if (pass == 0) {
                ret = FS_NormalizePathBuffer(buffer, n->in, sizeof(buffer));
            } else {
                // test in place operation
                strcpy(buffer, n->in);
                ret = FS_NormalizePath(buffer);
            }
            if (ret != strlen(n->out) || strcmp(n->out, buffer)) {
                Com_EPrintf(
                    "FS_NormalizePath( \"%s\" ) == \"%s\", expected \"%s\" (pass %d)\n",
                    n->in, buffer, n->out, pass);
                errors++;
            }
        }
        if (errors)
            break;
    }

    memset(buffer, 0, sizeof(buffer));
    i = FS_NormalizePathBuffer(buffer, "foo/bar/baz", 8);
    if (i != 8 || strcmp(buffer, "foo/bar")) {
        Com_EPrintf("Overflow test failed");
        errors++;
    }

    Com_Printf("%d failures, %d paths tested (%d passes)\n",
               errors, numnormtests, pass);
}

typedef struct {
    const char *string;
    int result;
} info_validate_test_t;

static const info_validate_test_t info_validate_tests[] = {
    { "",                       0 },
    { "\\",                     0 },
    { "\\\\",                   0 },
    { "\\\\\\",                 0 },
    { "\\\\\\key\\value",       1 },
    { "\\\\value",              1 },
    { "\\key\\\\key\\value",    1 },
    { "\\key\\value",           1 },
    { "\\key\\value\\",         0 },
    { "key\\value",             1 },
    { "key\\value\\",           0 },
    { "\\key",                  0 },
    { "\\key\\",                0 },
    { "key",                    0 },
    { "key\\",                  0 },
    { "\\ke;y\\value",          0 },
    { "\\ke\"y\\value",         0 },
    { "\\key\\va;lue",          0 },
    { "\\key\\va\"lue",         0 },
    { "\\ke\x81y\\value",       0 },
    { "\\key\\val\x82ue",       0 },
    { "\\ke\ny\\value",         0 },
    { "\\key\\val\nue",         0 },
    { "\\abcdabcdabcdabcd"
        "abcdabcdabcdabcd"
        "abcdabcdabcdabcd"
        "abcdabcdabcdabcd"
        "\\value",              0 },
    { "\\key\\"
        "abcdabcdabcdabcd"
        "abcdabcdabcdabcd"
        "abcdabcdabcdabcd"
        "abcdabcdabcdabcd",     0 },
};

static const int num_info_validate_tests = q_countof(info_validate_tests);

typedef struct {
    const char *string;
    const char *key;
    const char *result;
} info_remove_test_t;

static const info_remove_test_t info_remove_tests[] = {
    { "",                                           "",     ""               },
    { "\\key\\value",                               "key",  ""               },
    { "key\\value",                                 "key",  ""               },
    { "key\\",                                      "key",  ""               },
    { "key\\\\key\\\\key\\",                        "key",  ""               },
    { "key",                                        "key",  "key"            },
    { "\\key1\\value1\\key2\\value2",               "key1", "\\key2\\value2" },
    { "\\key1\\value1\\key2\\value2",               "key2", "\\key1\\value1" },
    { "\\key1\\value1\\key2\\value2\\key1\\value3", "key1", "\\key2\\value2" },
    { "\\key\\value",                               "",     "\\key\\value"   },
    { "\\\\value",                                  "",     ""               },
};

static const int num_info_remove_tests = q_countof(info_remove_tests);

typedef struct {
    const char *string;
    const char *key;
    const char *value;
    int result_b;
    const char *result_s;
} info_set_test_t;

static const info_set_test_t info_set_tests[] = {
    { "",                                           "",         "",             1,  ""                              },
    { "\\key\\value1",                              "key",      "value2",       1,  "\\key\\value2"                 },
    { "\\key\\value1",                              "key",      "",             1,  ""                              },
    { "\\key\\value1",                              "",         "value2",       1,  "\\key\\value1\\\\value2"       },
    { "\\key\\value1",                              "ke\"y",    "value2",       0,  "\\key\\value1"                 },
    { "\\key\\value1",                              "ke\\y",    "value2",       0,  "\\key\\value1"                 },
    { "\\key\\value1",                              "ke;y",     "value2",       0,  "\\key\\value1"                 },
    { "\\key\\value1",                              "ke\xa2y",  "value2",       0,  "\\key\\value1"                 },
    { "\\key\\value1",                              "ke\xdcy",  "value2",       0,  "\\key\\value1"                 },
    { "\\key\\value1",                              "ke\xbby",  "value2",       0,  "\\key\\value1"                 },
    { "\\key\\value1",                              "key",      "val\"ue2",     0,  "\\key\\value1"                 },
    { "\\key\\value1",                              "key",      "val\\ue2",     0,  "\\key\\value1"                 },
    { "\\key\\value1",                              "key",      "val;ue2",      0,  "\\key\\value1"                 },
    { "\\key\\value1",                              "key",      "val\xa2ue2",   0,  "\\key\\value1"                 },
    { "\\key\\value1",                              "key",      "val\xdcue2",   0,  "\\key\\value1"                 },
    { "\\key\\value1",                              "key",      "val\xbbue2",   0,  "\\key\\value1"                 },
    { "\\key1\\value1\\key2\\value2",               "key1",     "value3",       1,  "\\key2\\value2\\key1\\value3"  },
    { "\\key1\\value1\\key2\\value2",               "key1",     "",             1,  "\\key2\\value2"                },
    { "\\key1\\value1\\key2\\value2\\key1\\value3", "key1",     "value4",       1,  "\\key2\\value2\\key1\\value4"  },
    { "\\key1\\value1\\key2\\value2",               "key1",     "v\xe1lue3",    1,  "\\key2\\value2\\key1\\value3"  },
    { "\\key\\value",                               "key",      "\r\n",         1,  "\\key\\"                       },
    { "\\key1\\value1\\key2\\value2",               "key1",     "\r\n",         1,  "\\key2\\value2\\key1\\"        },
};

static const int num_info_set_tests = q_countof(info_set_tests);

static void Com_TestInfo_f(void)
{
    const info_validate_test_t *v;
    const info_remove_test_t *r;
    const info_set_test_t *s;
    char buffer[MAX_INFO_STRING];
    int i, errors;
    bool result;

    errors = 0;
    for (i = 0; i < num_info_validate_tests; i++) {
        v = &info_validate_tests[i];
        result = Info_Validate(v->string);
        if (result != v->result) {
            Com_EPrintf("Info_Validate( \"%s\" ) == %d, expected %d\n",
                        v->string, result, v->result);
            errors++;
        }
    }

    for (i = 0; i < num_info_remove_tests; i++) {
        r = &info_remove_tests[i];
        Q_strlcpy(buffer, r->string, sizeof(buffer));
        Info_RemoveKey(buffer, r->key);
        if (strcmp(buffer, r->result)) {
            Com_EPrintf("Info_RemoveKey( \"%s\", \"%s\" ) == \"%s\", expected \"%s\"\n",
                        r->string, r->key, buffer, r->result);
            errors++;
        }
    }

    for (i = 0; i < num_info_set_tests; i++) {
        s = &info_set_tests[i];
        Q_strlcpy(buffer, s->string, sizeof(buffer));
        result = Info_SetValueForKey(buffer, s->key, s->value);
        if (result != s->result_b || strcmp(buffer, s->result_s)) {
            Com_EPrintf("Info_SetValueForKey( \"%s\", \"%s\", \"%s\" ) == \"%s\" (%d), expected \"%s\" (%d)\n",
                        s->string, s->key, s->value, buffer, result, s->result_s, s->result_b);
            errors++;
        }
    }

    Com_Printf("%d failures, %d strings tested\n", errors,
               num_info_validate_tests +
               num_info_remove_tests +
               num_info_set_tests);
}

typedef struct {
    size_t size;
    size_t len1, len2;
    bool overflow1, overflow2;
    const char *res;
} snprintf_test_t;

static const snprintf_test_t snprintf_tests[] = {
    { 12, 11, 11, 0, 0, "hello world"     },
    { 11, 11, 10, 1, 0, "hello worl"      },
    { 10, 11,  9, 1, 0, "hello wor"       },
    { 0,  11,  0, 1, 1, "xxxxxxxxxxxxxxx" },
};

static const int num_snprintf_tests = q_countof(snprintf_tests);

static void Com_TestSnprintf_f(void)
{
    const snprintf_test_t *t;
    char buf[16], *ptr;
    size_t len;
    int i, errors;
    bool overflow;

    errors = 0;
    for (i = 0; i < num_snprintf_tests; i++) {
        t = &snprintf_tests[i];

        ptr = t->size ? buf : NULL;

        memset(buf, 'x', 15); buf[15] = 0;
        len = Q_snprintf(ptr, t->size, "hello world");
        overflow = len >= t->size;
        if (t->len1 != len || strcmp(buf, t->res) || overflow != t->overflow1) {
            Com_EPrintf("%s( %p, %zu ) == \"%s\" (%zu) [%d], expected \"%s\" (%zu) [%d]\n",
                        "Q_snprintf", ptr, t->size, buf, len, overflow, t->res, t->len1, t->overflow1);
            errors++;
        }

        memset(buf, 'x', 15); buf[15] = 0;
        len = Q_scnprintf(ptr, t->size, "hello world");
        overflow = len >= t->size;
        if (t->len2 != len || strcmp(buf, t->res) || overflow != t->overflow2) {
            Com_EPrintf("%s( %p, %zu ) == \"%s\" (%zu) [%d], expected \"%s\" (%zu) [%d]\n",
                        "Q_scnprintf", ptr, t->size, buf, len, overflow, t->res, t->len2, t->overflow2);
            errors++;
        }
    }

    Com_Printf("%d failures, %d strings tested\n", errors, num_snprintf_tests * 2);
}

#if USE_REF
static void Com_TestModels_f(void)
{
    void **list;
    int i, count, errors;
    gtime_t start, end;

    list = FS_ListFiles(NULL, ".md2", FS_SEARCH_RECURSIVE, &count);
    if (!list) {
        Com_Printf("No models found\n");
        return;
    }

    start = Sys_Timestamp();

    R_BeginRegistration(NULL);

    errors = 0;
    for (i = 0; i < count; i++) {
        if (i > 0 && !(i & 255)) {
            R_EndRegistration();
            R_BeginRegistration(NULL);
        }
        if (!R_RegisterModel(list[i])) {
            errors++;
            continue;
        }
    }

    R_EndRegistration();

    end = Sys_Timestamp();

    Com_Printf("%.1f sec, %d failures, %d models tested\n",
               Time_ToSec(end - start), errors, count);

    FS_FreeList(list);
}

static void Com_TestImages_f(void)
{
    void **list;
    int i, count, errors;
    gtime_t start, end;
    const char *filter = ".pcx;.wal;.png;.jpg;.tga";

    if (Cmd_Argc() > 1)
        filter = Cmd_Argv(1);

    list = FS_ListFiles(NULL, filter, FS_SEARCH_RECURSIVE, &count);
    if (!list) {
        Com_Printf("No images found\n");
        return;
    }

    start = Sys_Timestamp();

    R_BeginRegistration(NULL);

    errors = 0;
    for (i = 0; i < count; i++) {
        if (i > 0 && !(i & 255)) {
            R_EndRegistration();
            R_BeginRegistration(NULL);
        }
        if (!R_RegisterTempPic(va("#%s", (char *)list[i]))) {
            errors++;
            continue;
        }
    }

    R_EndRegistration();

    end = Sys_Timestamp();

    Com_Printf("%.1f sec, %d failures, %d images tested\n",
               Time_ToSec(end - start), errors, count);

    FS_FreeList(list);
}
#endif

#if USE_CLIENT
static void Com_TestSounds_f(void)
{
    void **list;
    int i, count, errors;
    gtime_t start, end;

    list = FS_ListFiles(NULL, ".wav", FS_SEARCH_RECURSIVE, &count);
    if (!list) {
        Com_Printf("No sounds found\n");
        return;
    }

    start = Sys_Timestamp();

    S_BeginRegistration();

    errors = 0;
    for (i = 0; i < count; i++) {
        if (i > 0 && !(i & 255)) {
            S_EndRegistration();
            S_BeginRegistration();
        }
        if (!S_RegisterSound(va("#%s", (char *)list[i]))) {
            errors++;
            continue;
        }
    }

    S_EndRegistration();

    end = Sys_Timestamp();

    Com_Printf("%.1f sec, %d failures, %d sounds tested\n",
               Time_ToSec(end - start), errors, count);

    FS_FreeList(list);
}
#endif

static const char *const blake2b_str[] = {
    "", "a", "abc", "message digest", "abcdefghijklmnopqrstuvwxyz",
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789",
    "12345678901234567890123456789012345678901234567890123456789012345678901234567890"
};

static const char *const blake2b_res[] = {
    "786a02f742015903c6c6fd852552d272912f4740e15847618a86e217f71f5419d25e1031afee585313896444934eb04b903a685b1448b755d56f701afe9be2ce",
    "333fcb4ee1aa7c115355ec66ceac917c8bfd815bf7587d325aec1864edd24e34d5abe2c6b1b5ee3face62fed78dbef802f2a85cb91d455a8f5249d330853cb3c",
    "ba80a53f981c4d0d6a2797b69f12f6e94c212f14685ac4b74b12bb6fdbffa2d17d87c5392aab792dc252d5de4533cc9518d38aa8dbf1925ab92386edd4009923",
    "3c26ce487b1c0f062363afa3c675ebdbf5f4ef9bdc022cfbef91e3111cdc283840d8331fc30a8a0906cff4bcdbcd230c61aaec60fdfad457ed96b709a382359a",
    "c68ede143e416eb7b4aaae0d8e48e55dd529eafed10b1df1a61416953a2b0a5666c761e7d412e6709e31ffe221b7a7a73908cb95a4d120b8b090a87d1fbedb4c",
    "99964802e5c25e703722905d3fb80046b6bca698ca9e2cc7e49b4fe1fa087c2edf0312dfbb275cf250a1e542fd5dc2edd313f9c491127c2e8c0c9b24168e2d50",
    "686f41ec5afff6e87e1f076f542aa466466ff5fbde162c48481ba48a748d842799f5b30f5b67fc684771b33b994206d05cc310f31914edd7b97e41860d77d282"
};

static bool blake2b_test(int num, int chunk)
{
    blake2b_state md;
    uint8_t digest[BLAKE2B_OUTBYTES];
    uint8_t *data = (uint8_t *)blake2b_str[num];
    size_t size = strlen(blake2b_str[num]);
    const char *res = blake2b_res[num];
    int i;

    blake2b_init(&md, sizeof(digest));
    if (chunk == 0) {
        blake2b_update(&md, data, size);
    } else while (size) {
        size_t n = min(size, chunk);
        blake2b_update(&md, data, n);
        data += n;
        size -= n;
    }
    blake2b_final(&md, digest, sizeof(digest));

    for (i = 0; i < sizeof(digest); i++) {
        int c1 = Q_charhex(res[i*2+0]);
        int c2 = Q_charhex(res[i*2+1]);
        if (digest[i] != (c1 << 4 | c2))
            break;
    }

    if (i != sizeof(digest)) {
        Com_EPrintf("String '%s', expected '%s', calculated '", blake2b_str[num], blake2b_res[num]);
        for (i = 0; i < sizeof(digest); i++)
            Com_EPrintf("%02x", digest[i]);
        Com_EPrintf("'\n");
        return false;
    }

    return true;
}

static void Com_Blake2Test_f(void)
{
    static const uint8_t chunks[] = { 0, 1, 3, 5, 7, 16, 32, 48, 64 };
    int errors = 0;
    int tests = 0;

    for (int i = 0; i < q_countof(chunks); i++) {
        Com_Printf("Testing chunk size %d...\n", chunks[i]);
        for (int j = 0; j < q_countof(blake2b_str); j++) {
            if (!blake2b_test(j, chunks[i]))
                errors++;
            tests++;
        }
    }

    Com_Printf("%d failures, %d strings tested\n", errors, tests);
}

static void Com_Blake2Sum_f(void)
{
    uint8_t digest[BLAKE2B_OUTBYTES];
    blake2b_state md;
    qhandle_t f;
    int64_t len;

    if (Cmd_Argc() < 2) {
        Com_Printf("Usage: %s <file>\n", Cmd_Argv(0));
        return;
    }

    len = FS_OpenFile(Cmd_Argv(1), &f, FS_MODE_READ);
    if (!f) {
        Com_Printf("Couldn't open %s: %s\n", Cmd_Argv(1), Q_ErrorString(len));
        return;
    }

    blake2b_init(&md, sizeof(digest));
    while (len > 0) {
        uint8_t buf[1 << 16];
        int n = min(len, sizeof(buf));
        if (FS_Read(buf, n, f) != n) {
            Com_Printf("Read error\n");
            goto fail;
        }
        blake2b_update(&md, buf, n);
        len -= n;
    }

    blake2b_final(&md, digest, sizeof(digest));
    for (int i = 0; i < sizeof(digest); i++)
        Com_Printf("%02x", digest[i]);
    Com_Printf("\n");

fail:
    FS_CloseFile(f);
}

typedef struct {
    const char *ext;
    const char *name;
    bool result;
} extcmptest_t;

static const extcmptest_t extcmptests[] = {
    { ".foo;.bar",          "test.bar",         true  },
    { ".foo;.bar",          "test.FOO",         true  },
    { ".foo;.bar",          "test.baz",         false },
    { ".foo;.BAR;.baz;",    "test.bar",         true  },
    { ".abc;.foo;.def",     "",                 false },
    { "",                   "test",             true  },
    { "",                   "test.foo",         true  },
    { ".foo.bar",           "test.foo.bar",     true  },
    { ".bar;;.baz",         "test",             true  },
    { ";;;",                "test.foo",         true  },
};

static const int numextcmptests = q_countof(extcmptests);

static void Com_ExtCmpTest_f(void)
{
    int errors = 0;

    for (int i = 0; i < numextcmptests; i++) {
        const extcmptest_t *t = &extcmptests[i];
        bool res = FS_ExtCmp(t->ext, t->name);
        if (res != t->result) {
            Com_EPrintf("FS_ExtCmp(\"%s\", \"%s\") == %d, expected %d\n",
                        t->ext, t->name, res, t->result);
            errors++;
        }
    }

    Com_Printf("%d failures, %d strings tested\n", errors, numextcmptests);
}

static void Com_NextPathTest_f(void)
{
    const char *path = NULL;

    while (1) {
        path = FS_NextPath(path);
        if (!path)
            break;
        Com_Printf("%s\n", path);
    }
}

static void Com_Extract_f(void)
{
    char *path;
    void *data;
    int len, ret;

    if (Cmd_Argc() < 2) {
        Com_Printf("Usage: %s <file>\n", Cmd_Argv(0));
        return;
    }

    path = Cmd_Argv(1);
    len = FS_LoadFileEx(path, &data, FS_TYPE_PAK, TAG_FILESYSTEM);
    if (!data) {
        if (len == Q_ERR_DOES_NOT_EXIST && FS_FileExistsEx(path, FS_TYPE_REAL))
            Com_Printf("%s is not in a pack file\n", path);
        else
            Com_Printf("Couldn't extract %s: %s\n", path, Q_ErrorString(len));
        return;
    }

    ret = FS_WriteFile(path, data, len);
    FS_FreeFile(data);
    if (ret)
        Com_Printf("Couldn't write %s: %s\n", path, Q_ErrorString(ret));
    else
        Com_Printf("Extracted %s (%d bytes)\n", path, len);
}

#if USE_CLIENT
// https://github.com/flenniken/utf8tests
static void UTF8_Test_f(void)
{
    void *data;
    int len = FS_LoadFile("utf8tests.bin", &data);
    if (!data)
        return;

    const char *src = data;
    const char *end = src + len;
    while (src < end) {
        if (!*src) {
            Com_Printf("<00>");
            src++;
            continue;
        }
        const char *pos = src;
        uint32_t code = UTF8_ReadCodePoint(&src);

        if (code == UNICODE_UNKNOWN) {
            while (pos < src) {
                Com_Printf("<%02X>", (byte)*pos);
                pos++;
            }
        } else if (Q_isprint(code) || Q_isspace(code)) {
            Com_Printf("%c", code);
        } else {
            Com_Printf("<U+%04X>", code);
        }
    }

    FS_FreeFile(data);
}
#endif

static const cmdreg_t c_test[] = {
    { "error", Com_Error_f },
    { "errordrop", Com_ErrorDrop_f },
    { "freeze", Com_Freeze_f },
    { "crash", Com_Crash_f },
    { "doublefree", Com_DoubleFree_f },
    { "printjunk", Com_PrintJunk_f },
    { "bsptest", BSP_Test_f },
    { "wildtest", Com_TestWild_f },
    { "normtest", Com_TestNorm_f },
    { "infotest", Com_TestInfo_f },
    { "snprintftest", Com_TestSnprintf_f },
#if USE_REF
    { "modeltest", Com_TestModels_f },
    { "imagetest", Com_TestImages_f },
#endif
#if USE_CLIENT
    { "soundtest", Com_TestSounds_f },
    { "activate", Com_Activate_f },
    { "utf8test", UTF8_Test_f },
#endif
    { "blake2test", Com_Blake2Test_f },
    { "blake2sum", Com_Blake2Sum_f },
    { "extcmptest", Com_ExtCmpTest_f },
    { "nextpathtest", Com_NextPathTest_f },
    { "extract", Com_Extract_f },
    { NULL }
};

void TST_Init(void)
{
    Cmd_Register(c_test);
}
