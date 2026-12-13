/* Creating and moving peds in GTA VI from the payload. See gta6_ped.h.
 *
 * How a call reaches the game (proven on PPSA38500 01.002.001, PID 189/201):
 *   - A 5-byte jmp at the start of PLAYER_PED_ID (which scripts call every
 *     frame on the script thread) enters a small cave. If the mailbox flag is
 *     5, the cave calls mailbox.fn(mailbox + 0x10) and sets the flag to 2.
 *     Creating peds from another thread crashed the game (Web Menu notes).
 *   - A SysV call stub lets the mailbox call ordinary functions.
 *   - The creation adapter (Web Menu, tools/stub/ped_create.c) queues the
 *     creation job and receives the new ped through the engine's callback.
 * Credits: GTA VI Web Menu (github.com/firmanjml/gta6-web-menu), built on
 * GTA VI Live Mods by 0x6162 (github.com/0xOthmanGTA/GTA6-Live-Mods) and
 * Basic Menu by XeMo (github.com/OnlyMoisties/basic-menu-src). */
#include "gta6_ped.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef NGM_PS5
#include <time.h>
#include <unistd.h>
#include <ps5/kernel.h>
#endif

#define BASE 0x400000ull
#define MB_FLAG_IDLE 0u
#define MB_FLAG_DONE 2u
#define MB_FLAG_SCRIPT 5u
#define MB_ARGS 0x40
#define MB_RET 0xC0
#define MB_SCRATCH 0x90 /* model request handle; args stay below it */
#define CODE_PROT 4      /* the game's code mapping is execute-only (maps: "--x") */
#define JOB_SIZE 0x240
#define JOB_DESC 0x40
#define JOB_CALLBACKS 0x1B0

/* Offsets inside the adapter, from the Web Menu's generated header. */
#define AD_CREATED 0x9D
#define AD_COPY 0xCE
#define AD_DROP 0xD9
#define AD_READY 0xEE

static char g_err[160];

const char *gta6_ped_error(void) { return g_err; }

static void set_err(const char *msg) { snprintf(g_err, sizeof(g_err), "%s", msg); }

static const uint8_t SITE_ORIG[6] = {0x55, 0x48, 0x89, 0xE5, 0x41, 0x57};

static const uint8_t THUNK_CODE[55] = {
    0x53, 0x48, 0x89, 0xFB, 0x48, 0x8B, 0x03, 0xFF, 0x70, 0x40, 0xFF, 0x70, 0x38, 0x48, 0x8B, 0x78, 0x08, 0x48, 0x8B,
    0x70, 0x10, 0x48, 0x8B, 0x50, 0x18, 0x48, 0x8B, 0x48, 0x20, 0x4C, 0x8B, 0x40, 0x28, 0x4C, 0x8B, 0x48, 0x30, 0x48,
    0x8B, 0x00, 0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x10, 0x48, 0x8B, 0x4B, 0x08, 0x48, 0x89, 0x01, 0x5B, 0xC3};

static const uint8_t ADAPTER_CODE[244] = {
    0x41, 0x55, 0x41, 0x54, 0x49, 0x89, 0xfc, 0x55, 0x53, 0x51, 0x48, 0x8b, 0x07, 0x48, 0x8b, 0x28, 0x48, 0x8b, 0x58,
    0x10, 0x48, 0x8d, 0xbd, 0x10, 0x6f, 0x6b, 0x0e, 0x48, 0x8d, 0x85, 0x50, 0x10, 0x00, 0x00, 0xff, 0xd0, 0x49, 0x8b,
    0x04, 0x24, 0x48, 0x83, 0x78, 0x08, 0x00, 0x74, 0x22, 0xf0, 0xff, 0x4b, 0x14, 0x75, 0x0e, 0x48, 0x8b, 0x03, 0x48,
    0x89, 0xdf, 0x48, 0x05, 0xa0, 0x4c, 0x3a, 0x00, 0xff, 0xd0, 0x49, 0x8b, 0x44, 0x24, 0x08, 0x48, 0xc7, 0x00, 0x01,
    0x00, 0x00, 0x00, 0xeb, 0x35, 0x48, 0x83, 0xc4, 0x80, 0x48, 0x8d, 0xb3, 0xb0, 0x01, 0x00, 0x00, 0xb9, 0x20, 0x00,
    0x00, 0x00, 0x48, 0x89, 0xe7, 0x48, 0x8d, 0x85, 0x90, 0x22, 0xaf, 0x02, 0xf3, 0xa5, 0xbe, 0x01, 0x00, 0x00, 0x00,
    0x48, 0x8d, 0x7b, 0x40, 0xff, 0xd0, 0x48, 0x83, 0xec, 0x80, 0x89, 0xc1, 0x49, 0x8b, 0x44, 0x24, 0x08, 0x48, 0x89,
    0x08, 0x5a, 0x48, 0x8d, 0x85, 0x00, 0x10, 0x00, 0x00, 0x48, 0x8d, 0xbd, 0x10, 0x6f, 0x6b, 0x0e, 0x5b, 0x5d, 0x41,
    0x5c, 0x41, 0x5d, 0xff, 0xe0, 0x48, 0x8b, 0x07, 0x89, 0xf1, 0x48, 0x89, 0x50, 0x08, 0x48, 0xf7, 0xda, 0x48, 0x89,
    0x48, 0x18, 0x19, 0xd2, 0x83, 0xc2, 0x02, 0x89, 0x50, 0x10, 0xc3, 0x48, 0x8b, 0x07, 0x89, 0xf1, 0x48, 0x89, 0x48,
    0x18, 0x8b, 0x50, 0x10, 0x85, 0xd2, 0x75, 0x07, 0xc7, 0x40, 0x10, 0x02, 0x00, 0x00, 0x00, 0xc3, 0x48, 0x8b, 0x06,
    0x48, 0x89, 0x07, 0xf0, 0xff, 0x40, 0x14, 0xc3, 0x48, 0x8b, 0x3f, 0xf0, 0xff, 0x4f, 0x14, 0x75, 0x0b, 0x48, 0x8b,
    0x07, 0x48, 0x05, 0xa0, 0x4c, 0x3a, 0x00, 0xff, 0xe0, 0xc3, 0xb8, 0x01, 0x00, 0x00, 0x00, 0xc3};

static void put32(uint8_t *b, size_t off, uint32_t v) { memcpy(b + off, &v, 4); }
static void put64(uint8_t *b, size_t off, uint64_t v) { memcpy(b + off, &v, 8); }

/* The packed position the game uses: local float x, y, z, then int16 sector
 * x, y; world = sector * 32 + local, sector truncated toward zero (as the
 * game stores the player). Fills 16 bytes. */
static void pack_pos(uint8_t *b, const float pos[3]) {
    int16_t sx = (int16_t)(pos[0] / 32.0f), sy = (int16_t)(pos[1] / 32.0f);
    float local[3] = {pos[0] - 32.0f * sx, pos[1] - 32.0f * sy, pos[2]};
    memcpy(b, local, 12);
    memcpy(b + 12, &sx, 2);
    memcpy(b + 14, &sy, 2);
}

/* Rotation rows as the game stores them (checked on the player): right =
 * (sin h, -cos h, 0), forward = (cos h, sin h, 0), up = (0, 0, 1). The 4th
 * float of each row is kept from `old` (its meaning is unknown). */
static void rot_rows(uint8_t *rows, const uint8_t *old, float heading) {
    float s = sinf(heading), c = cosf(heading);
    float r[12] = {s, -c, 0, 0, c, s, 0, 0, 0, 0, 1, 0};
    int i;
    for (i = 0; i < 3; i++) {
        if (old) memcpy(&r[4 * i + 3], old + 16 * i + 12, 4);
    }
    memcpy(rows, r, sizeof(r));
}

#ifdef NGM_PS5

static uint64_t ms_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
}

static int rd(int pid, uint64_t a, void *b, size_t n) { return kernel_proc_copyout(pid, (intptr_t)a, b, n); }
static int wr(int pid, uint64_t a, const void *b, size_t n) {
    return kernel_proc_copyin(pid, (void *)b, (intptr_t)a, n);
}
static uint64_t rd64(int pid, uint64_t a) {
    uint64_t v = 0;
    return rd(pid, a, &v, 8) == 0 ? v : 0;
}

static int wr_verified(int pid, uint64_t a, const void *b, size_t n) {
    uint8_t chk[320];
    if (n > sizeof(chk) || wr(pid, a, b, n) != 0 || rd(pid, a, chk, n) != 0) return -1;
    return memcmp(chk, b, n) == 0 ? 0 : -1;
}

/* Writes into the execute-only code mapping: one 16 KiB page made writable,
 * written, verified and set back to execute-only. */
static int wr_code(int pid, uint64_t a, const void *b, size_t n) {
    uint64_t page = a & ~0x3FFFull;
    int rc;
    if (((a + n - 1) & ~0x3FFFull) != page) return -1;
    if (kernel_mprotect(pid, (intptr_t)page, 0x4000, 7) != 0) return -1;
    rc = wr_verified(pid, a, b, n);
    kernel_mprotect(pid, (intptr_t)page, 0x4000, CODE_PROT);
    return rc;
}

static int all_zero_or(const uint8_t *cur, const uint8_t *want, size_t n) {
    size_t i;
    if (memcmp(cur, want, n) == 0) return 1;
    for (i = 0; i < n; i++)
        if (cur[i]) return 0;
    return 1;
}

static void build_cave(uint8_t *c, const gta6_offsets *o) {
    static const uint8_t body[63] = {
        0x83, 0x38, MB_FLAG_SCRIPT, 0x75, 0x3A,                                           /* cmp [rax],5 ; jne out */
        0x53, 0x57, 0x56, 0x52, 0x51, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,     /* push */
        0x48, 0x89, 0xC3, 0xB8, MB_FLAG_SCRIPT, 0, 0, 0, 0xBA, 0x03, 0, 0, 0,             /* rbx=rax eax=5 edx=3 */
        0xF0, 0x0F, 0xB1, 0x13, 0x75, 0x0D,                                               /* lock cmpxchg ; jne */
        0x48, 0x8D, 0x7B, 0x10, 0xFF, 0x53, 0x08,                                         /* call [rbx+8](rbx+16) */
        0xC7, 0x03, MB_FLAG_DONE, 0, 0, 0,                                                /* [rbx]=2 */
        0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x59, 0x5A, 0x5E, 0x5F, 0x5B};    /* pop */
    uint64_t back = o->ped.script_site + 6;
    c[0] = 0x48;
    c[1] = 0xB8; /* mov rax, mailbox */
    memcpy(c + 2, &o->ped.mailbox, 8);
    memcpy(c + 10, body, sizeof(body));
    memcpy(c + 73, SITE_ORIG, 6); /* the displaced instructions */
    c[79] = 0x48;
    c[80] = 0xB8;
    memcpy(c + 81, &back, 8);
    c[89] = 0xFF;
    c[90] = 0xE0; /* jmp rax */
}

/* Installs hook, call stub and adapter once per game process. */
static int ensure_hook(int pid, const gta6_offsets *o) {
    static int hooked_pid = -1;
    uint8_t site[6], jmp[5], cave[91], cur[244];
    int32_t rel = (int32_t)(o->ped.script_cave - (o->ped.script_site + 5));
    uint32_t idle = MB_FLAG_IDLE;
    if (hooked_pid == pid) return 0;
    jmp[0] = 0xE9;
    memcpy(jmp + 1, &rel, 4);
    build_cave(cave, o);
    if (rd(pid, o->ped.script_site, site, 6) != 0) return set_err("Haken: nicht lesbar"), -1;
    if (memcmp(site, jmp, 5) == 0) {
        if (rd(pid, o->ped.script_cave, cur, 91) != 0 || memcmp(cur, cave, 91) != 0)
            return set_err("Haken: fremder Code in der Höhle"), -1;
        hooked_pid = pid;
        return 0;
    }
    if (memcmp(site, SITE_ORIG, 6) != 0) return set_err("Haken: unerwartete Bytes (anderer Patch?)"), -1;
    if (rd(pid, o->ped.script_cave, cur, 91) != 0 || !all_zero_or(cur, cave, 91) ||
        rd(pid, o->ped.thunk, cur, 55) != 0 || !all_zero_or(cur, THUNK_CODE, 55) ||
        rd(pid, o->ped.adapter, cur, 244) != 0 || !all_zero_or(cur, ADAPTER_CODE, 244))
        return set_err("Haken: Zielbereich nicht leer"), -1;
    if (wr(pid, o->ped.mailbox, &idle, 4) != 0 || wr_code(pid, o->ped.script_cave, cave, 91) != 0 ||
        wr_code(pid, o->ped.thunk, THUNK_CODE, 55) != 0 || wr_code(pid, o->ped.adapter, ADAPTER_CODE, 244) != 0 ||
        wr_code(pid, o->ped.script_site, jmp, 5) != 0) /* last: only now can the game enter the cave */
        return set_err("Haken: Schreiben fehlgeschlagen"), -1;
    hooked_pid = pid;
    return 0;
}

/* fn(mailbox + 0x10) on the script thread; returns ret[0] in *out. */
static int mb_call(int pid, const gta6_offsets *o, uint64_t fn, const uint64_t *args, int n, uint64_t *out) {
    uint64_t mb = o->ped.mailbox, t0;
    uint8_t argbuf[MB_SCRATCH - MB_ARGS] = {0}, ret[0x40] = {0};
    struct {
        uint64_t fn, args, ret;
        uint32_t argc, nret;
    } head = {fn, mb + MB_ARGS, mb + MB_RET, (uint32_t)n, 1};
    uint32_t flag = 0, go = MB_FLAG_SCRIPT;
    if (n * 8 > (int)sizeof(argbuf)) return -1;
    if (rd(pid, mb, &flag, 4) != 0 || (flag != MB_FLAG_IDLE && flag != MB_FLAG_DONE))
        return set_err("Briefkasten belegt"), -1;
    memcpy(argbuf, args, 8 * (size_t)n);
    if (wr(pid, mb + MB_ARGS, argbuf, sizeof(argbuf)) != 0 || wr(pid, mb + MB_RET, ret, sizeof(ret)) != 0 ||
        wr(pid, mb + 8, &head, sizeof(head)) != 0 || wr(pid, mb, &go, 4) != 0)
        return set_err("Briefkasten: Schreiben fehlgeschlagen"), -1;
    t0 = ms_now();
    while (ms_now() - t0 < 3000) {
        if (rd(pid, mb, &flag, 4) != 0) return -1;
        if (flag == MB_FLAG_DONE) return out ? rd(pid, mb + MB_RET, out, 8) : 0;
        usleep(1000);
    }
    if (flag == MB_FLAG_SCRIPT) { /* never taken: withdraw it */
        uint32_t idle = MB_FLAG_IDLE;
        wr(pid, mb, &idle, 4);
        return set_err("Spiel hat den Aufruf nicht angenommen (Pause/Menü?)"), -1;
    }
    return set_err("Aufruf im Spiel nicht fertig geworden"), -1;
}

static int call_fn(int pid, const gta6_offsets *o, uint64_t fn, const uint64_t *a, int n, uint64_t *out) {
    uint64_t args[9] = {fn};
    int i;
    for (i = 0; i < n && i < 8; i++) args[1 + i] = a[i];
    return mb_call(pid, o, o->ped.thunk, args, 9, out);
}

/* model hash -> model id through the archetype map (Basic Menu LookupModel). */
static int model_lookup(int pid, const gta6_offsets *o, uint64_t hash, uint32_t *model) {
    uint8_t bucket[0x58];
    uint32_t nbuckets = 0, n, i;
    uint64_t keys, vals, overflow;
    uint16_t noverflow;
    uint64_t map = o->ped.archetype_map;
    if (rd(pid, map + 4, &nbuckets, 4) != 0 || !nbuckets) return -1;
    if (rd(pid, map + 8 + (hash % nbuckets) * sizeof(bucket), bucket, sizeof(bucket)) != 0) return -1;
    memcpy(&n, bucket + 4, 4);
    memcpy(&keys, bucket + 8, 8);
    memcpy(&vals, bucket + 0x18, 8);
    memcpy(&overflow, bucket + 0x48, 8);
    memcpy(&noverflow, bucket + 0x50, 2);
    for (i = 0; i < n && i < 4096 && keys && vals; i++) {
        if (rd64(pid, keys + 8ull * i) == hash) return rd(pid, vals + 4ull * i, model, 4);
    }
    for (i = 0; i < noverflow && overflow; i++) {
        if (rd64(pid, overflow + 16ull * i) == hash) return rd(pid, overflow + 16ull * i + 8, model, 4);
    }
    return 1;
}

uint64_t gta6_ped_spawn(int pid, const gta6_offsets *o, uint64_t model_hash, const float pos[3], float heading) {
    const uint64_t scr = o->ped.mailbox + MB_SCRATCH;
    struct {
        uint64_t request, model;
        uint8_t aux[16];
        uint64_t hash;
        uint32_t magic, pad;
    } s;
    uint8_t job[JOB_SIZE], player_rows[48];
    uint64_t block = 0, out = 0, ped = 0, t0, player;
    uint32_t model = 0, status = 0;
    int loaded = 0;
    g_err[0] = 0;
    if (ensure_hook(pid, o) != 0) return 0;
    if (model_lookup(pid, o, model_hash, &model) != 0) return set_err("Modell unbekannt"), 0;

    /* 1. request the model and wait until it is loaded */
    memset(&s, 0, sizeof(s));
    s.model = model;
    s.hash = model_hash;
    s.magic = 0x4E505356u;
    if (wr(pid, scr, &s, sizeof(s)) != 0) return set_err("Anforderung nicht schreibbar"), 0;
    {
        uint64_t a[8] = {scr, scr + 8, o->ped.stream_ctx, 0, 9, 1, 0, scr + 0x10};
        if (call_fn(pid, o, o->ped.stream_request, a, 8, NULL) != 0) return 0;
    }
    t0 = ms_now();
    while (ms_now() - t0 < 6000) {
        uint16_t req = 0;
        uint64_t ra = 0, rb = 0;
        if (rd(pid, scr, &req, 2) != 0) break;
        if ((req & 0x3FFF) && call_fn(pid, o, o->ped.stream_ready_a, &scr, 1, &ra) == 0 && (ra & 0xFF) &&
            call_fn(pid, o, o->ped.stream_ready_b, &scr, 1, &rb) == 0 && (rb & 0xFF)) {
            loaded = 1;
            break;
        }
        usleep(30 * 1000);
    }
    if (!loaded) {
        set_err("Modell nicht geladen");
        goto release;
    }
    rd(pid, scr + 8, &s.model, 8); /* the id as the streamer encoded it */

    /* 2. the job block: header, creation descriptor, callbacks */
    {
        uint64_t a[2] = {JOB_SIZE, 16};
        if (call_fn(pid, o, o->ped.alloc_fn, a, 2, &block) != 0 || !block) {
            set_err("Speicher im Spiel nicht bekommen");
            goto release;
        }
    }
    player = rd64(pid, o->ped.player_ped);
    if (!player || rd(pid, player + 0x40, player_rows, sizeof(player_rows)) != 0) memset(player_rows, 0, 48);
    memset(job, 0, sizeof(job));
    put64(job, 0, BASE);
    put32(job, 20, 1); /* our reference */
    put64(job, 32, block);
    {
        uint8_t *d = job + JOB_DESC;
        float p4[4] = {pos[0], pos[1], pos[2] + 0.15f, 0};
        static const uint8_t tail[16] = {0xff, 0xff, 1, 0, 0, 0, 0, 0, 0xff, 0xff, 1, 0, 0xff, 0xff, 0xff, 0xff};
        d[0] = 1;
        put32(d, 4, 7);
        d[8] = 6;
        put32(d, 12, (uint32_t)s.model);
        rot_rows(d + 0x10, player_rows, heading);
        memcpy(d + 0x40, p4, 16);
        d[0x61] = d[0x62] = d[0x63] = d[0x64] = d[0x6d] = d[0x73] = 1;
        put64(d, 0x78, 0xdffffffffull);
        put64(d, 0xa4, 0x10);
        put32(d, 0x10c, 0x1FFFF);
        put64(d, 0x128, 0xffffffff0001ffffull);
        memcpy(d + 0x15c, tail, 16);
    }
    put64(job, JOB_CALLBACKS, block + 32);
    put64(job, JOB_CALLBACKS + 8, o->ped.adapter + AD_CREATED);
    put64(job, JOB_CALLBACKS + 16, o->ped.adapter + AD_COPY);
    put64(job, JOB_CALLBACKS + 24, o->ped.adapter + AD_DROP);
    put64(job, JOB_CALLBACKS + 0x48, o->ped.adapter + AD_READY);
    if (wr(pid, block, job, sizeof(job)) != 0) {
        set_err("Auftrag nicht schreibbar");
        goto release;
    }

    /* 3. queue it and wait for the engine's callback */
    {
        uint64_t a[3] = {BASE, 0, block};
        if (mb_call(pid, o, o->ped.adapter, a, 3, &out) != 0) goto release;
    }
    if ((uint32_t)out == 0xFFFFFFFFu) {
        set_err("Warteschlange hat das Modell abgelehnt");
    } else {
        t0 = ms_now();
        while (ms_now() - t0 < 10000) {
            if (rd(pid, block + 16, &status, 4) != 0) break;
            if (status) break;
            usleep(20 * 1000);
        }
        if (status == 1) rd(pid, block + 8, &ped, 8);
        else set_err(status ? "Spiel meldet Fehler beim Erzeugen" : "keine Rückmeldung in 10 s");
    }
    {
        uint64_t a[3] = {BASE, 1, block}; /* drop our reference; the job keeps its own */
        mb_call(pid, o, o->ped.adapter, a, 3, NULL);
    }
release:
    call_fn(pid, o, o->ped.stream_release, &scr, 1, NULL);
    memset(&s, 0, sizeof(s));
    wr(pid, scr, &s, sizeof(s));
    return ped;
}

int gta6_ped_place(int pid, uint64_t ped, const float pos[3], float heading) {
    uint8_t m[64], old[48];
    if (!ped || rd(pid, ped + 0x40, old, sizeof(old)) != 0) return -1;
    rot_rows(m, old, heading);
    pack_pos(m + 48, pos);
    return wr(pid, ped + 0x40, m, sizeof(m));
}

#else /* desktop builds: nothing to touch */

uint64_t gta6_ped_spawn(int pid, const gta6_offsets *o, uint64_t model_hash, const float pos[3], float heading) {
    (void)pid; (void)o; (void)model_hash; (void)pos; (void)heading;
    set_err("nur auf der PS5");
    return 0;
}

int gta6_ped_place(int pid, uint64_t ped, const float pos[3], float heading) {
    (void)pid; (void)ped; (void)pos; (void)heading;
    return -1;
}

#endif
