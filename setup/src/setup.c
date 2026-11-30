/* Game setup: pick your own copy of the game, check it is the exact version
 * the native edition was built from, then install the native edition.
 * One source file, built once per game (-DGAME_MK1 or -DGAME_SMB3). */
#ifdef _WIN32
#define _WIN32_WINNT 0x0601
#define WINVER 0x0601
#endif
#include <SDL.h>
#include <SDL_syswm.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "puff.h"
#ifdef _WIN32
#define COBJMACROS
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <commdlg.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

/* ================================================================ embedded files */
#ifdef _WIN32
#define RO_SECTION ".section .rdata,\"dr\"\n"
#else
#define RO_SECTION ".section .rodata\n"
#endif
#define INCBIN(sym, file) \
    __asm__(RO_SECTION ".balign 16\n.global " #sym "\n" #sym ":\n.incbin \"" file "\"\n.global " #sym "_end\n" #sym "_end:\n.byte 0\n.text\n"); \
    extern const unsigned char sym[], sym##_end[];
INCBIN(bin_bg, BG_FILE)
INCBIN(bin_icon, ICON_FILE)
INCBIN(bin_payload, PAYLOAD_FILE)
INCBIN(bin_readme, README_FILE)

/* ================================================================ per-game setup */
enum { KIND_MK1, KIND_SMB3 };
typedef struct {
    int kind;
    const char *id, *title, *subtitle, *exe_name, *dir_name, *pick_hint1, *pick_hint2, *size_note;
    uint32_t accent, accent_text, panel, panel_edge, title_rgb;
    int allow_folder;
} Game;
#ifdef GAME_MK1
static const Game G = {KIND_MK1, "MK1Native", "Mortal Kombat", "1993  -  native PC edition  -  setup", "MK1.exe", "Mortal Kombat",
    "Choose your Mortal Kombat (1993, MS-DOS) game: its folder, its MK1.EXE,",
    "or a .zip of the game. You can also drag it onto this window.", "Needs about 25 MB.",
    0xFFD4A020u, 0x1A0A04, 0xD8140808u, 0xFF5A2A18u, 0xFFE6B0, 1};
#else
static const Game G = {KIND_SMB3, "SMB3Native", "Super Mario Bros. 3", "NES  -  native PC edition  -  setup", "SMB3.exe", "Super Mario Bros. 3",
    "Choose your Super Mario Bros. 3 (NES) ROM: a .nes file or a .zip with it inside.",
    "You can also drag it onto this window.", "Needs about 8 MB.",
    0xFFE8402Cu, 0xFFFFFF, 0xD810204Cu, 0xFF4A6AB0u, 0xFFFFFF, 0};
#endif

/* ================================================================ small utils */
static uint32_t crc32_buf(const uint8_t *p, size_t n, uint32_t c) {
    static uint32_t T[256];
    if (!T[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t v = i; for (int k = 0; k < 8; k++) v = (v >> 1) ^ (0xEDB88320u & (0u - (v & 1))); T[i] = v; }
    c = ~c;
    while (n--) c = T[(c ^ *p++) & 255] ^ (c >> 8);
    return ~c;
}
static void upcase(char *s) { for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s -= 32; }
static const char *base_name(const char *p) {
    const char *b = p;
    for (; *p; p++) if (*p == '/' || *p == '\\') b = p + 1;
    return b;
}
static int ends_with_ci(const char *s, const char *suf) {
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && !SDL_strcasecmp(s + a - b, suf);
}
static void commas(char *out, size_t n, long v) {
    char t[32]; snprintf(t, sizeof t, "%ld", v);
    int L = (int)strlen(t), o = 0;
    for (int i = 0; i < L && o < (int)n - 1; i++) { out[o++] = t[i]; if ((L - i - 1) % 3 == 0 && i != L - 1 && o < (int)n - 1) out[o++] = ','; }
    out[o] = 0;
}

#ifdef _WIN32
static wchar_t *wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = malloc(sizeof(wchar_t) * (size_t)(n ? n : 1));
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}
static void narrow(const wchar_t *w, char *out, int n) { WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, NULL, NULL); }
#endif

static FILE *xfopen(const char *path, const char *mode) {
#ifdef _WIN32
    wchar_t *wp = wide(path), *wm = wide(mode);
    FILE *f = _wfopen(wp, wm);
    free(wp); free(wm);
    return f;
#else
    return fopen(path, mode);
#endif
}
static uint8_t *read_all(const char *path, long *size) {
    FILE *f = xfopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc((size_t)(n ? n : 1));
    if (!p || fread(p, 1, (size_t)n, f) != (size_t)n) { free(p); fclose(f); return NULL; }
    fclose(f); *size = n;
    return p;
}
static int is_dir(const char *path) {
#ifdef _WIN32
    wchar_t *w = wide(path); DWORD a = GetFileAttributesW(w); free(w);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st; return !stat(path, &st) && S_ISDIR(st.st_mode);
#endif
}
static int make_dirs(const char *path) {
    char tmp[1024]; snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/' || *p == '\\') {
            char c = *p; *p = 0;
            if (!(strlen(tmp) == 2 && tmp[1] == ':')) {
#ifdef _WIN32
                wchar_t *w = wide(tmp); CreateDirectoryW(w, NULL); free(w);
#else
                mkdir(tmp, 0755);
#endif
            }
            *p = c;
        }
    }
#ifdef _WIN32
    wchar_t *w = wide(tmp); CreateDirectoryW(w, NULL); free(w);
#else
    mkdir(tmp, 0755);
#endif
    return is_dir(path);
}
#ifdef _WIN32
#define SEP "\\"
#else
#define SEP "/"
#endif

/* ================================================================ game sources: folder, zip or single file */
typedef struct {
    char name[260];        /* path relative to the source root, '/' separators */
    long size;
    /* zip */
    long local_off, csize; int method;
    /* disk */
    char *path;
} Entry;
typedef struct {
    char label[1024];      /* what the user picked */
    int is_zip;
    FILE *zf;
    Entry *e; int n, cap;
} Source;
static void src_free(Source *s) {
    for (int i = 0; i < s->n; i++) free(s->e[i].path);
    free(s->e); if (s->zf) fclose(s->zf);
    memset(s, 0, sizeof *s);
}
static Entry *src_add(Source *s) {
    if (s->n == s->cap) { s->cap = s->cap ? s->cap * 2 : 256; s->e = realloc(s->e, sizeof(Entry) * (size_t)s->cap); }
    Entry *e = &s->e[s->n++]; memset(e, 0, sizeof *e);
    return e;
}
static int zip_open(Source *s, const char *path) {
    FILE *f = xfopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END); long len = ftell(f);
    long tail = len < 66000 ? len : 66000;
    uint8_t *t = malloc((size_t)tail);
    fseek(f, len - tail, SEEK_SET);
    if (fread(t, 1, (size_t)tail, f) != (size_t)tail) { free(t); fclose(f); return 0; }
    long eocd = -1;
    for (long i = tail - 22; i >= 0; i--) if (t[i] == 'P' && t[i + 1] == 'K' && t[i + 2] == 5 && t[i + 3] == 6) { eocd = i; break; }
    if (eocd < 0) { free(t); fclose(f); return -1; }      /* not a complete zip */
    int count = t[eocd + 10] | t[eocd + 11] << 8;
    long cd_size = (long)(t[eocd + 12] | t[eocd + 13] << 8 | t[eocd + 14] << 16 | (uint32_t)t[eocd + 15] << 24);
    long cd_off = (long)(t[eocd + 16] | t[eocd + 17] << 8 | t[eocd + 18] << 16 | (uint32_t)t[eocd + 19] << 24);
    free(t);
    uint8_t *cd = malloc((size_t)cd_size + 1);
    fseek(f, cd_off, SEEK_SET);
    if (fread(cd, 1, (size_t)cd_size, f) != (size_t)cd_size) { free(cd); fclose(f); return 0; }
    long p = 0;
    for (int i = 0; i < count && p + 46 <= cd_size; i++) {
        if (memcmp(cd + p, "PK\1\2", 4)) break;
        int method = cd[p + 10] | cd[p + 11] << 8;
        long csize = (long)(cd[p + 20] | cd[p + 21] << 8 | cd[p + 22] << 16 | (uint32_t)cd[p + 23] << 24);
        long usize = (long)(cd[p + 24] | cd[p + 25] << 8 | cd[p + 26] << 16 | (uint32_t)cd[p + 27] << 24);
        int nl = cd[p + 28] | cd[p + 29] << 8, xl = cd[p + 30] | cd[p + 31] << 8, cl = cd[p + 32] | cd[p + 33] << 8;
        long lo = (long)(cd[p + 42] | cd[p + 43] << 8 | cd[p + 44] << 16 | (uint32_t)cd[p + 45] << 24);
        if (nl > 0 && nl < 259 && cd[p + 46 + nl - 1] != '/') {
            Entry *e = src_add(s);
            memcpy(e->name, cd + p + 46, (size_t)nl); e->name[nl] = 0;
            for (char *c = e->name; *c; c++) if (*c == '\\') *c = '/';
            e->size = usize; e->csize = csize; e->method = method; e->local_off = lo;
        }
        p += 46 + nl + xl + cl;
    }
    free(cd);
    s->is_zip = 1; s->zf = f;
    return 1;
}
static void dir_walk(Source *s, const char *root, const char *rel, int depth) {
    if (depth > 5 || s->n > 20000) return;
    char dir[1024]; snprintf(dir, sizeof dir, "%s%s%s", root, rel[0] ? SEP : "", rel);
#ifdef _WIN32
    char pat[1100]; snprintf(pat, sizeof pat, "%s\\*", dir);
    wchar_t *wp = wide(pat); WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(wp, &fd); free(wp);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        char nm[520]; narrow(fd.cFileName, nm, sizeof nm);
        if (!strcmp(nm, ".") || !strcmp(nm, "..")) continue;
        char r2[1024]; snprintf(r2, sizeof r2, "%s%s%s", rel, rel[0] ? "/" : "", nm);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { char rr[1024]; snprintf(rr, sizeof rr, "%s", r2); for (char *c = rr; *c; c++) if (*c == '/') *c = '\\'; dir_walk(s, root, rr, depth + 1); continue; }
        if (strlen(r2) >= 259) continue;
        Entry *e = src_add(s);
        snprintf(e->name, sizeof e->name, "%s", r2);
        for (char *c = e->name; *c; c++) if (*c == '\\') *c = '/';
        e->size = (long)fd.nFileSizeLow;
        char full[1300]; snprintf(full, sizeof full, "%s\\%s", dir, nm);
        e->path = SDL_strdup(full);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (de->d_name[0] == '.') continue;
        char r2[1024]; snprintf(r2, sizeof r2, "%s%s%s", rel, rel[0] ? "/" : "", de->d_name);
        char full[1300]; snprintf(full, sizeof full, "%s/%s", dir, de->d_name);
        if (is_dir(full)) { dir_walk(s, root, r2, depth + 1); continue; }
        if (strlen(r2) >= 259) continue;
        struct stat st; stat(full, &st);
        Entry *e = src_add(s);
        snprintf(e->name, sizeof e->name, "%s", r2);
        e->size = (long)st.st_size;
        e->path = SDL_strdup(full);
    }
    closedir(d);
#endif
}
/* returns 1 ok, 0 cannot read, -1 broken/partial zip */
static int src_open(Source *s, const char *path) {
    memset(s, 0, sizeof *s);
    snprintf(s->label, sizeof s->label, "%s", path);
    if (is_dir(path)) { dir_walk(s, path, "", 0); return 1; }
    if (ends_with_ci(path, ".zip")) return zip_open(s, path);
    /* a single file: also look at its folder (MK1.EXE needs its data files) */
    char dir[1024]; snprintf(dir, sizeof dir, "%s", path);
    char *b = (char *)base_name(dir);
    if (b > dir) b[-1] = 0; else snprintf(dir, sizeof dir, ".");
    if (G.kind == KIND_MK1) { dir_walk(s, dir, "", 2); return 1; }
    Entry *e = src_add(s);
    snprintf(e->name, sizeof e->name, "%s", base_name(path));
    long n = 0; FILE *f = xfopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END); n = ftell(f); fclose(f);
    e->size = n; e->path = SDL_strdup(path);
    return 1;
}
static uint8_t *src_load(Source *s, const Entry *e) {
    if (!s->is_zip) { long n; return read_all(e->path, &n); }
    uint8_t h[30];
    fseek(s->zf, e->local_off, SEEK_SET);
    if (fread(h, 1, 30, s->zf) != 30 || memcmp(h, "PK\3\4", 4)) return NULL;
    long skip = (h[26] | h[27] << 8) + (h[28] | h[29] << 8);
    fseek(s->zf, e->local_off + 30 + skip, SEEK_SET);
    uint8_t *c = malloc((size_t)e->csize + 1), *u = malloc((size_t)e->size + 1);
    if (!c || !u || fread(c, 1, (size_t)e->csize, s->zf) != (size_t)e->csize) { free(c); free(u); return NULL; }
    if (e->method == 0) { memcpy(u, c, (size_t)e->size); free(c); return u; }
    if (e->method != 8) { free(c); free(u); return NULL; }
    unsigned long dl = (unsigned long)e->size, sl = (unsigned long)e->csize;
    int r = puff(u, &dl, c, &sl);
    free(c);
    if (r || dl != (unsigned long)e->size) { free(u); return NULL; }
    return u;
}
static Entry *src_find(Source *s, const char *root, const char *name) {
    char want[600]; snprintf(want, sizeof want, "%s%s", root, name); upcase(want);
    for (int i = 0; i < s->n; i++) { char t[260]; snprintf(t, sizeof t, "%s", s->e[i].name); upcase(t); if (!strcmp(t, want)) return &s->e[i]; }
    return NULL;
}

/* ================================================================ identification */
enum { V_NONE, V_OK, V_WARN, V_BAD };
typedef struct {
    int verdict;
    char headline[200], line[6][200];
    /* what to install */
    char root[260];                 /* MK1: folder prefix inside the source */
    Entry *rom; uint8_t *rom_data; long rom_size;   /* SMB3 */
} Check;

static Check CK;
static Source SRC;

static const char *MK1_KEEP[] = {"MK1.EXE", "RM.DRV", "SB16.DIG", "CMOS.MK1", "SAMPLES.DAT", "LEGAL.GRA", NULL};
#define MK1_EXE_SIZE 1157222
#define MK1_EXE_CRC 0xEF0DA4ADu
#define SMB3_CRC 0x2E6301EDu     /* PRG+CHR of Super Mario Bros. 3 (USA) (Rev 1) */

static int count_under(Source *s, const char *root, const char *sub) {
    char want[600]; snprintf(want, sizeof want, "%s%s/", root, sub); upcase(want);
    size_t L = strlen(want); int n = 0;
    for (int i = 0; i < s->n; i++) {
        char t[260]; snprintf(t, sizeof t, "%s", s->e[i].name); upcase(t);
        if (!strncmp(t, want, L) && !strchr(t + L, '/')) n++;
    }
    return n;
}
static int nes_info(const uint8_t *d, long n, int *mapper, long *prg, long *chr, uint32_t *crc) {
    if (n < 16 || memcmp(d, "NES\x1A", 4)) return 0;
    *mapper = (d[6] >> 4) | (d[7] & 0xF0);
    *prg = d[4] * 16384L; *chr = d[5] * 8192L;
    long off = 16 + ((d[6] & 4) ? 512 : 0);
    if (off + *prg + *chr > n) return 0;
    *crc = crc32_buf(d + off, (size_t)(*prg + *chr), 0);
    return 1;
}

static void check_mk1(Source *s) {
    Entry *best = NULL; uint32_t best_crc = 0; int found = 0;
    for (int i = 0; i < s->n; i++) {
        if (SDL_strcasecmp(base_name(s->e[i].name), "MK1.EXE")) continue;
        found++;
        uint8_t *d = src_load(s, &s->e[i]);
        if (!d) continue;
        uint32_t c = crc32_buf(d, (size_t)s->e[i].size, 0);
        free(d);
        if (!best || (c == MK1_EXE_CRC && best_crc != MK1_EXE_CRC)) { best = &s->e[i]; best_crc = c; }
    }
    if (!best) {
        int nes = 0;
        for (int i = 0; i < s->n; i++) if (ends_with_ci(s->e[i].name, ".nes")) nes++;
        CK.verdict = V_BAD;
        snprintf(CK.headline, sizeof CK.headline, "This isn't Mortal Kombat (DOS)");
        if (nes) snprintf(CK.line[0], sizeof CK.line[0], "It contains a NES ROM. Use the setup for that game instead.");
        else snprintf(CK.line[0], sizeof CK.line[0], found ? "MK1.EXE could not be read." : "No MK1.EXE was found here.");
        snprintf(CK.line[1], sizeof CK.line[1], "Pick the folder that has MK1.EXE, GRAPHICS and SFX in it, or the game's .zip.");
        return;
    }
    snprintf(CK.root, sizeof CK.root, "%s", best->name);
    *(char *)base_name(CK.root) = 0;
    char sz[32]; commas(sz, sizeof sz, best->size);
    if (best_crc != MK1_EXE_CRC || best->size != MK1_EXE_SIZE) {
        CK.verdict = V_BAD;
        snprintf(CK.headline, sizeof CK.headline, "Mortal Kombat (DOS) - different version");
        snprintf(CK.line[0], sizeof CK.line[0], "MK1.EXE  %s bytes  CRC-32 %08X", sz, best_crc);
        snprintf(CK.line[1], sizeof CK.line[1], "Needed:  1,157,222 bytes  CRC-32 %08X (DOS/4GW release, 1993)", MK1_EXE_CRC);
        snprintf(CK.line[2], sizeof CK.line[2], "The native code was built from that exact program, so it can't run this one.");
        return;
    }
    const char *missing = NULL;
    for (int k = 0; MK1_KEEP[k]; k++) if (!src_find(s, CK.root, MK1_KEEP[k])) { missing = MK1_KEEP[k]; break; }
    int gfx = count_under(s, CK.root, "GRAPHICS"), sfx = count_under(s, CK.root, "SFX");
    snprintf(CK.headline, sizeof CK.headline, "Mortal Kombat (1993)  -  MS-DOS  -  Acclaim / Probe");
    snprintf(CK.line[0], sizeof CK.line[0], "MK1.EXE  %s bytes  CRC-32 %08X  -  exact match", sz, best_crc);
    if (missing || !gfx || !sfx) {
        CK.verdict = V_BAD;
        snprintf(CK.line[1], sizeof CK.line[1], "But game files are missing: %s", missing ? missing : (!gfx ? "the GRAPHICS folder" : "the SFX folder"));
        snprintf(CK.line[2], sizeof CK.line[2], "Pick the complete game folder (or .zip), not just MK1.EXE on its own.");
        return;
    }
    CK.verdict = V_OK;
    snprintf(CK.line[1], sizeof CK.line[1], "Game data: %d graphics files, %d sound effects, samples, drivers - all present", gfx, sfx);
    snprintf(CK.line[2], sizeof CK.line[2], "Ready to install the native PC edition.");
}

static void check_smb3(Source *s) {
    int found = 0, mk = 0;
    Entry *bestE = NULL; uint8_t *bestD = NULL; int bestScore = -1; int bm = 0; long bp = 0, bc = 0; uint32_t bcrc = 0;
    for (int i = 0; i < s->n; i++) {
        if (!SDL_strcasecmp(base_name(s->e[i].name), "MK1.EXE")) mk = 1;
        if (!ends_with_ci(s->e[i].name, ".nes") || s->e[i].size > 8 * 1024 * 1024) continue;
        found++;
        uint8_t *d = src_load(s, &s->e[i]);
        if (!d) continue;
        int m; long p, c; uint32_t crc;
        if (!nes_info(d, s->e[i].size, &m, &p, &c, &crc)) { free(d); continue; }
        int score = crc == SMB3_CRC ? 3 : (m == 4 && p == 262144 && c == 131072) ? 2 : 1;
        if (score > bestScore) { free(bestD); bestD = d; bestE = &s->e[i]; bestScore = score; bm = m; bp = p; bc = c; bcrc = crc; }
        else free(d);
    }
    if (!bestE) {
        CK.verdict = V_BAD;
        snprintf(CK.headline, sizeof CK.headline, "No NES ROM found");
        if (mk) snprintf(CK.line[0], sizeof CK.line[0], "This is Mortal Kombat for DOS. Use the Mortal Kombat setup instead.");
        else snprintf(CK.line[0], sizeof CK.line[0], found ? "The .nes file couldn't be read (damaged or not a real ROM)." : "Pick a .nes file, or a .zip with the .nes inside.");
        return;
    }
    char sz[32]; commas(sz, sizeof sz, bestE->size);
    CK.rom = bestE; CK.rom_data = bestD; CK.rom_size = bestE->size;
    snprintf(CK.line[0], sizeof CK.line[0], "%s", base_name(bestE->name));
    if (bestScore == 3) {
        CK.verdict = V_OK;
        snprintf(CK.headline, sizeof CK.headline, "Super Mario Bros. 3  -  NES  -  USA  -  Rev 1");
        snprintf(CK.line[1], sizeof CK.line[1], "%s bytes  -  mapper 4 (MMC3)  -  256 KB PRG + 128 KB CHR", sz);
#ifdef INTERP_ONLY
        snprintf(CK.line[2], sizeof CK.line[2], "CRC-32 %08X  -  exact match", bcrc);
#else
        snprintf(CK.line[2], sizeof CK.line[2], "CRC-32 %08X  -  exact match for the recompiled code", bcrc);
#endif
        snprintf(CK.line[3], sizeof CK.line[3], "Ready to install the native PC edition.");
    } else if (bestScore == 2) {
        CK.verdict = V_WARN;
        snprintf(CK.headline, sizeof CK.headline, "Super Mario Bros. 3  -  other revision or region");
        snprintf(CK.line[1], sizeof CK.line[1], "CRC-32 %08X (the recompiled code was built from %08X, USA Rev 1)", bcrc, SMB3_CRC);
#ifdef INTERP_ONLY
        snprintf(CK.line[2], sizeof CK.line[2], "This build runs the game through its built-in 6502 interpreter, so other");
        snprintf(CK.line[3], sizeof CK.line[3], "revisions play exactly the same way.");
#else
        snprintf(CK.line[2], sizeof CK.line[2], "It will still play, in compatibility mode: the built-in interpreter runs");
        snprintf(CK.line[3], sizeof CK.line[3], "all of the code instead of the recompiled version. Same game, a bit slower.");
#endif
    } else {
        CK.verdict = V_BAD;
        snprintf(CK.headline, sizeof CK.headline, "This isn't Super Mario Bros. 3");
        snprintf(CK.line[1], sizeof CK.line[1], "NES ROM, mapper %d, %ld KB PRG + %ld KB CHR, CRC-32 %08X", bm, bp / 1024, bc / 1024, bcrc);
        snprintf(CK.line[2], sizeof CK.line[2], "SMB3 is mapper 4 with 256 KB PRG and 128 KB CHR.");
        free(bestD); CK.rom = NULL; CK.rom_data = NULL;
    }
}

static void run_check(const char *path) {
    free(CK.rom_data);
    memset(&CK, 0, sizeof CK);
    src_free(&SRC);
    int r = src_open(&SRC, path);
    if (r <= 0) {
        CK.verdict = V_BAD;
        snprintf(CK.headline, sizeof CK.headline, r < 0 ? "That .zip is incomplete or damaged" : "Couldn't open that");
        snprintf(CK.line[0], sizeof CK.line[0], r < 0 ? "It may still be downloading. Let the download finish and try again." : "Check the file still exists and isn't in use.");
        return;
    }
    if (G.kind == KIND_MK1) check_mk1(&SRC); else check_smb3(&SRC);
}

/* ================================================================ install / uninstall */
static char install_dir[1024];
static int opt_desktop = 1, opt_startmenu = 1;
static volatile float progress;
static volatile int install_state;          /* 0 idle, 1 running, 2 done, 3 failed */
static char install_msg[300], install_err[300];

static FILE *manifest;
static void note_file(const char *path) { if (manifest) fprintf(manifest, "%s\n", path); }
static int write_file(const char *dir, const char *name, const void *data, size_t n) {
    char p[1300]; snprintf(p, sizeof p, "%s" SEP "%s", dir, name);
    FILE *f = xfopen(p, "wb");
    if (!f) return 0;
    int ok = fwrite(data, 1, n, f) == n;
    ok = !fclose(f) && ok;
    if (ok) note_file(p);
    return ok;
}

typedef struct { char name[56]; Entry *e; const uint8_t *mem; long size; } PakItem;
static int cmp_pak(const void *a, const void *b) { return strcmp(((const PakItem *)a)->name, ((const PakItem *)b)->name); }
static const char DIG_INI[] = ";\r\n;Miles Design Audio Interface Library V3.02 of 18-Jan-95\r\n;\r\n\r\n"
    "DEVICE      Creative Labs Sound Blaster 16 or AWE32\r\nDRIVER      SB16.DIG\r\n"
    "IO_ADDR     220h\r\nIRQ         5\r\nDMA_8_BIT   1\r\nDMA_16_BIT  5\r\n";

static int build_mk1_pak(const char *dir) {
    int cap = 1024, n = 0;
    PakItem *it = calloc((size_t)cap, sizeof *it);
    for (int k = 0; MK1_KEEP[k]; k++) {
        Entry *e = src_find(&SRC, CK.root, MK1_KEEP[k]);
        if (!e) { snprintf(install_err, sizeof install_err, "Missing %s", MK1_KEEP[k]); free(it); return 0; }
        snprintf(it[n].name, 56, "%s", MK1_KEEP[k]); it[n].e = e; it[n].size = e->size; n++;
    }
    snprintf(it[n].name, 56, "DIG.INI"); it[n].mem = (const uint8_t *)DIG_INI; it[n].size = (long)strlen(DIG_INI); n++;
    const char *subs[2] = {"GRAPHICS", "SFX"};
    for (int k = 0; k < 2; k++) {
        char want[600]; snprintf(want, sizeof want, "%s%s/", CK.root, subs[k]); upcase(want);
        size_t L = strlen(want); int first = n;
        for (int i = 0; i < SRC.n && n < cap; i++) {
            char t[260]; snprintf(t, sizeof t, "%s", SRC.e[i].name); upcase(t);
            if (strncmp(t, want, L) || strchr(t + L, '/')) continue;
            snprintf(it[n].name, 56, "%s/%s", subs[k], t + L); it[n].e = &SRC.e[i]; it[n].size = SRC.e[i].size; n++;
        }
        qsort(it + first, (size_t)(n - first), sizeof *it, cmp_pak);
    }
    char p[1300]; snprintf(p, sizeof p, "%s" SEP "mk1data.pak", dir);
    FILE *f = xfopen(p, "wb");
    if (!f) { snprintf(install_err, sizeof install_err, "Can't write mk1data.pak"); free(it); return 0; }
    uint32_t cnt = (uint32_t)n, off = 12 + 64u * cnt;
    fwrite("MK1PAK01", 1, 8, f); fwrite(&cnt, 4, 1, f);
    for (int i = 0; i < n; i++) {
        uint8_t rec[64] = {0};
        memcpy(rec, it[i].name, strlen(it[i].name));
        uint32_t sz = (uint32_t)it[i].size;
        memcpy(rec + 56, &off, 4); memcpy(rec + 60, &sz, 4);
        fwrite(rec, 1, 64, f); off += sz;
    }
    int ok = 1;
    for (int i = 0; i < n && ok; i++) {
        snprintf(install_msg, sizeof install_msg, "Packing %s", it[i].name);
        if (it[i].mem) { ok = fwrite(it[i].mem, 1, (size_t)it[i].size, f) == (size_t)it[i].size; continue; }
        uint8_t *d = src_load(&SRC, it[i].e);
        if (!d) { ok = 0; snprintf(install_err, sizeof install_err, "Couldn't read %s", it[i].name); break; }
        ok = fwrite(d, 1, (size_t)it[i].size, f) == (size_t)it[i].size;
        free(d);
        progress = 0.25f + 0.6f * (float)(i + 1) / (float)n;
    }
    ok = !fclose(f) && ok;
    free(it);
    if (ok) note_file(p); else if (!install_err[0]) snprintf(install_err, sizeof install_err, "Writing mk1data.pak failed (disk full?)");
    return ok;
}

#ifdef _WIN32
static void win_shortcut(const char *lnk, const char *target, const char *workdir, const char *desc) {
    IShellLinkW *sl = NULL;
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&sl))) return;
    wchar_t *t = wide(target), *w = wide(workdir), *d = wide(desc), *l = wide(lnk);
    IShellLinkW_SetPath(sl, t); IShellLinkW_SetWorkingDirectory(sl, w); IShellLinkW_SetDescription(sl, d);
    IShellLinkW_SetIconLocation(sl, t, 0);
    IPersistFile *pf = NULL;
    if (SUCCEEDED(IShellLinkW_QueryInterface(sl, &IID_IPersistFile, (void **)&pf))) {
        if (SUCCEEDED(IPersistFile_Save(pf, l, TRUE))) note_file(lnk);
        IPersistFile_Release(pf);
    }
    IShellLinkW_Release(sl);
    free(t); free(w); free(d); free(l);
}
static void special_dir(int csidl, char *out, int n) {
    wchar_t w[MAX_PATH]; out[0] = 0;
    if (SUCCEEDED(SHGetFolderPathW(NULL, csidl, NULL, 0, w))) narrow(w, out, n);
}
static void reg_str(HKEY k, const char *name, const char *val) {
    wchar_t *n = wide(name), *v = wide(val);
    RegSetValueExW(k, n, 0, REG_SZ, (const BYTE *)v, (DWORD)((wcslen(v) + 1) * sizeof(wchar_t)));
    free(n); free(v);
}
static void reg_dword(HKEY k, const char *name, DWORD v) { wchar_t *n = wide(name); RegSetValueExW(k, n, 0, REG_DWORD, (const BYTE *)&v, 4); free(n); }
#endif

static int install_thread(void *u) {
    (void)u;
    char d[1024]; snprintf(d, sizeof d, "%s", install_dir);
    snprintf(install_msg, sizeof install_msg, "Creating folder");
    if (!make_dirs(d)) { snprintf(install_err, sizeof install_err, "Can't create the folder. Try another location."); install_state = 3; return 0; }
    char mp[1300]; snprintf(mp, sizeof mp, "%s" SEP "install.log", d);
    manifest = xfopen(mp, "w");
    progress = 0.05f;
    snprintf(install_msg, sizeof install_msg, "Writing %s", G.exe_name);
    if (!write_file(d, G.exe_name, bin_payload, (size_t)(bin_payload_end - bin_payload))) {
        snprintf(install_err, sizeof install_err, "Can't write %s. Is the game still running?", G.exe_name); goto fail;
    }
    write_file(d, "README.txt", bin_readme, (size_t)(bin_readme_end - bin_readme));
    progress = 0.25f;
    if (G.kind == KIND_MK1) { if (!build_mk1_pak(d)) goto fail; }
    else {
        snprintf(install_msg, sizeof install_msg, "Copying your ROM");
        if (!write_file(d, "Super Mario Bros. 3.nes", CK.rom_data, (size_t)CK.rom_size)) { snprintf(install_err, sizeof install_err, "Can't write the ROM file."); goto fail; }
    }
    progress = 0.88f;
    snprintf(install_msg, sizeof install_msg, "Adding shortcuts");
    char exe[1300]; snprintf(exe, sizeof exe, "%s" SEP "%s", d, G.exe_name);
#ifdef _WIN32
    {
        wchar_t self[MAX_PATH]; GetModuleFileNameW(NULL, self, MAX_PATH);
        char un[1300]; snprintf(un, sizeof un, "%s\\Uninstall.exe", d);
        wchar_t *wu = wide(un);
        if (CopyFileW(self, wu, FALSE)) note_file(un);
        free(wu);
        CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        char sd[MAX_PATH * 3], lnk[1500];
        if (opt_desktop) { special_dir(CSIDL_DESKTOPDIRECTORY, sd, sizeof sd); snprintf(lnk, sizeof lnk, "%s\\%s.lnk", sd, G.title); win_shortcut(lnk, exe, d, G.title); }
        if (opt_startmenu) { special_dir(CSIDL_PROGRAMS, sd, sizeof sd); snprintf(lnk, sizeof lnk, "%s\\%s.lnk", sd, G.title); win_shortcut(lnk, exe, d, G.title); }
        CoUninitialize();
        char key[200]; snprintf(key, sizeof key, "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\%s", G.id);
        wchar_t *wk = wide(key); HKEY k;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, wk, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL) == ERROR_SUCCESS) {
            char us[1400]; snprintf(us, sizeof us, "\"%s\" /uninstall", un);
            char dn[200]; snprintf(dn, sizeof dn, "%s (native PC edition)", G.title);
            reg_str(k, "DisplayName", dn); reg_str(k, "DisplayIcon", exe); reg_str(k, "UninstallString", us);
            reg_str(k, "InstallLocation", d); reg_str(k, "Publisher", "Personal native recompile"); reg_str(k, "DisplayVersion", "1.0");
            reg_dword(k, "NoModify", 1); reg_dword(k, "NoRepair", 1);
            reg_dword(k, "EstimatedSize", (DWORD)((bin_payload_end - bin_payload) / 1024 + (G.kind == KIND_MK1 ? 18400 : 400)));
            RegCloseKey(k);
        }
        free(wk);
    }
#endif
    if (manifest) { fclose(manifest); manifest = NULL; }
    progress = 1.0f;
    install_state = 2;
    return 0;
fail:
    if (manifest) { fclose(manifest); manifest = NULL; }
    install_state = 3;
    return 0;
}

/* files the game itself creates next to the exe */
static const char *RUNTIME_FILES[] = {"mk1native.ini", "mk1native.log", "CMOS.MK1", "smb3native.ini", "install.log", NULL};

/* is the game already installed? (Windows: our uninstall registry entry, and the exe still there) */
static int installed;
static char installed_dir[1024];
static int file_exists(const char *p) { FILE *f = xfopen(p, "rb"); if (f) fclose(f); return f != NULL; }
static void check_installed(void) {
    installed = 0; installed_dir[0] = 0;
#ifdef _WIN32
    char key[200]; snprintf(key, sizeof key, "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\%s", G.id);
    wchar_t *wk = wide(key); HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, wk, 0, KEY_READ, &k) == ERROR_SUCCESS) {
        wchar_t v[1024]; DWORD sz = sizeof v, type = 0;
        if (RegQueryValueExW(k, L"InstallLocation", NULL, &type, (BYTE *)v, &sz) == ERROR_SUCCESS && type == REG_SZ) {
            v[1023] = 0; narrow(v, installed_dir, sizeof installed_dir);
        }
        RegCloseKey(k);
    }
    free(wk);
#else
    snprintf(installed_dir, sizeof installed_dir, "%s", install_dir);
#endif
    if (installed_dir[0]) {
        char e[1300]; snprintf(e, sizeof e, "%s" SEP "%s", installed_dir, G.exe_name);
        installed = file_exists(e);
    }
}

/* remove an install. self_inside: we are the Uninstall.exe in that folder, so we can't delete ourselves yet */
static void do_uninstall(const char *dir_in, int self_inside) {
    char d[1024]; snprintf(d, sizeof d, "%s", dir_in);
    size_t L = strlen(d); if (L && (d[L - 1] == '\\' || d[L - 1] == '/')) d[L - 1] = 0;
    char me[1024] = "";
#ifdef _WIN32
    { wchar_t self[MAX_PATH]; GetModuleFileNameW(NULL, self, MAX_PATH); narrow(self, me, sizeof me); }
#endif
    char mp[1300]; snprintf(mp, sizeof mp, "%s" SEP "install.log", d);
    FILE *m = xfopen(mp, "r");
    char line[1500];
    while (m && fgets(line, sizeof line, m)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0]) continue;
        if (self_inside && !SDL_strcasecmp(line, me)) continue;      /* the running uninstaller goes last */
#ifdef _WIN32
        wchar_t *w = wide(line); DeleteFileW(w); free(w);
#else
        remove(line);
#endif
    }
    if (m) fclose(m);
    for (int k = 0; RUNTIME_FILES[k]; k++) {
        char p[1300]; snprintf(p, sizeof p, "%s" SEP "%s", d, RUNTIME_FILES[k]);
#ifdef _WIN32
        wchar_t *w = wide(p); DeleteFileW(w); free(w);
#else
        remove(p);
#endif
    }
#ifdef _WIN32
    char key[200]; snprintf(key, sizeof key, "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\%s", G.id);
    wchar_t *wk = wide(key); RegDeleteKeyW(HKEY_CURRENT_USER, wk); free(wk);
    if (self_inside) {
        /* delete this exe and the (now empty) folder after we exit; rmdir without /s never removes anything else */
        char cmd[3000];
        snprintf(cmd, sizeof cmd, "cmd.exe /c ping -n 3 127.0.0.1 >nul & del /f /q \"%s\" & rmdir \"%s\"", me, d);
        wchar_t *wc = wide(cmd);
        STARTUPINFOW si; PROCESS_INFORMATION pi; memset(&si, 0, sizeof si); si.cb = sizeof si;
        si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
        if (CreateProcessW(NULL, wc, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
        free(wc);
    } else {
        wchar_t *wd = wide(d); RemoveDirectoryW(wd); free(wd);       /* only succeeds if empty */
    }
#else
    rmdir(d);
#endif
    check_installed();
}

/* ================================================================ dialogs (Windows) */
static SDL_Window *win;
static int uninstall_mode;
#ifdef _WIN32
static HWND hwnd_of(void) { SDL_SysWMinfo i; SDL_VERSION(&i.version); return SDL_GetWindowWMInfo(win, &i) ? i.info.win.window : NULL; }
static int pick_file(char *out, int n) {
    wchar_t buf[4096] = L"";
    OPENFILENAMEW o; memset(&o, 0, sizeof o);
    o.lStructSize = sizeof o; o.hwndOwner = hwnd_of();
    o.lpstrFilter = G.kind == KIND_MK1 ? L"Mortal Kombat game files (MK1.EXE, .zip)\0*.exe;*.zip\0All files\0*.*\0"
                                       : L"NES ROM (.nes, .zip)\0*.nes;*.zip\0All files\0*.*\0";
    o.lpstrFile = buf; o.nMaxFile = 4096;
    o.lpstrTitle = G.kind == KIND_MK1 ? L"Select MK1.EXE or the game's .zip" : L"Select your Super Mario Bros. 3 ROM";
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (!GetOpenFileNameW(&o)) return 0;
    narrow(buf, out, n);
    return 1;
}
static int pick_folder(char *out, int n, const wchar_t *title) {
    int ok = 0;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    IFileOpenDialog *d = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&d))) {
        FILEOPENDIALOGOPTIONS opt; IFileOpenDialog_GetOptions(d, &opt);
        IFileOpenDialog_SetOptions(d, opt | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        IFileOpenDialog_SetTitle(d, title);
        if (SUCCEEDED(IFileOpenDialog_Show(d, hwnd_of()))) {
            IShellItem *it = NULL;
            if (SUCCEEDED(IFileOpenDialog_GetResult(d, &it))) {
                PWSTR p = NULL;
                if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &p))) { narrow(p, out, n); CoTaskMemFree(p); ok = 1; }
                IShellItem_Release(it);
            }
        }
        IFileOpenDialog_Release(d);
    }
    CoUninitialize();
    return ok;
}
static void open_path(const char *p, const char *dir) {
    wchar_t *w = wide(p), *wd = dir ? wide(dir) : NULL;
    ShellExecuteW(NULL, L"open", w, NULL, wd, SW_SHOWNORMAL);
    free(w); free(wd);
}
#else
static int pick_file(char *out, int n) { const char *e = getenv("SETUP_PICK"); if (!e) return 0; snprintf(out, (size_t)n, "%s", e); return 1; }
static int pick_folder(char *out, int n, const void *t) { (void)t; const char *e = getenv("SETUP_PICKDIR"); if (!e) return 0; snprintf(out, (size_t)n, "%s", e); return 1; }
static void open_path(const char *p, const char *dir) { (void)p; (void)dir; }
#endif

/* ================================================================ drawing */
#define OVL_W 1024
#define OVL_H 576
static uint32_t ovl_px[OVL_W * OVL_H];
#include "menufont.h"
#include "music.h"

static void blend_px(uint32_t *d, uint32_t rgb, unsigned a) {
    if (!a) return;
    if (a >= 255) { *d = 0xFF000000u | rgb; return; }
    uint32_t bg = *d;
    uint32_t r = (((rgb >> 16) & 255) * a + ((bg >> 16) & 255) * (255 - a)) / 255;
    uint32_t g = (((rgb >> 8) & 255) * a + ((bg >> 8) & 255) * (255 - a)) / 255;
    uint32_t b = ((rgb & 255) * a + (bg & 255) * (255 - a)) / 255;
    *d = 0xFF000000u | (r << 16) | (g << 8) | b;
}
static void rrect(int x, int y, int w, int h, int rad, uint32_t argb) {
    unsigned A = argb >> 24;
    for (int j = 0; j < h; j++) {
        int py = y + j; if (py < 0 || py >= OVL_H) continue;
        for (int i = 0; i < w; i++) {
            int px = x + i; if (px < 0 || px >= OVL_W) continue;
            float cov = 1.0f;
            int cx = i < rad ? rad - i : (i >= w - rad ? i - (w - rad - 1) : 0);
            int cy = j < rad ? rad - j : (j >= h - rad ? j - (h - rad - 1) : 0);
            if (cx && cy) {
                float dist = SDL_sqrtf((float)(cx * cx + cy * cy)) - (float)rad;
                cov = dist <= -0.5f ? 1.0f : dist >= 0.5f ? 0.0f : 0.5f - dist;
            }
            blend_px(&ovl_px[py * OVL_W + px], argb & 0xFFFFFF, (unsigned)(A * cov));
        }
    }
}
static int text_w(const MFont *f, const char *s) {
    int w = 0;
    for (; *s; s++) { int c = (unsigned char)*s; if (c >= 32 && c < 127) w += f->adv[c - 32]; }
    return w;
}
static void text(const MFont *f, int x, int y, const char *s, uint32_t rgb, unsigned alpha) {
    for (; *s; s++) {
        int c = (unsigned char)*s;
        if (c < 32 || c > 126) continue;
        int k = c - 32, w = f->w[k];
        const unsigned char *g = f->data + f->off[k];
        for (int j = 0; j < f->h; j++) {
            int py = y + j; if (py < 0 || py >= OVL_H) continue;
            for (int i = 0; i < w; i++) {
                int px = x + i; if (px < 0 || px >= OVL_W) continue;
                unsigned a = g[j * w + i] * alpha / 255;
                if (a) blend_px(&ovl_px[py * OVL_W + px], rgb, a);
            }
        }
        x += f->adv[k];
    }
}
static void text_c(const MFont *f, int xc, int y, const char *s, uint32_t rgb) { text(f, xc - text_w(f, s) / 2, y, s, rgb, 255); }
/* shorten long paths in the middle so they fit */
static void fit(const MFont *f, const char *s, int maxw, char *out, int n) {
    snprintf(out, (size_t)n, "%s", s);
    if (text_w(f, out) <= maxw) return;
    int L = (int)strlen(s);
    for (int keep = L - 1; keep > 6; keep--) {
        int a = keep / 3, b = keep - a;
        snprintf(out, (size_t)n, "%.*s...%s", a, s, s + L - b);
        if (text_w(f, out) <= maxw) return;
    }
}
/* anti-aliased thick line (for check marks, crosses, the spinner) */
static void stroke(float x0, float y0, float x1, float y1, float r, uint32_t rgb) {
    int minx = (int)SDL_floorf(SDL_min(x0, x1) - r - 1), maxx = (int)SDL_ceilf(SDL_max(x0, x1) + r + 1);
    int miny = (int)SDL_floorf(SDL_min(y0, y1) - r - 1), maxy = (int)SDL_ceilf(SDL_max(y0, y1) + r + 1);
    float dx = x1 - x0, dy = y1 - y0, ll = dx * dx + dy * dy;
    for (int y = miny; y <= maxy; y++) for (int x = minx; x <= maxx; x++) {
        if (x < 0 || y < 0 || x >= OVL_W || y >= OVL_H) continue;
        float t = ll > 0 ? ((x - x0) * dx + (y - y0) * dy) / ll : 0;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        float px = x0 + t * dx - x, py = y0 + t * dy - y;
        float d = SDL_sqrtf(px * px + py * py) - r;
        float cov = d <= -0.5f ? 1.0f : d >= 0.5f ? 0.0f : 0.5f - d;
        if (cov > 0) blend_px(&ovl_px[y * OVL_W + x], rgb, (unsigned)(cov * 255));
    }
}
static void disc(int cx, int cy, int r, uint32_t argb) { rrect(cx - r, cy - r, 2 * r, 2 * r, r, argb); }
static void status_icon(int cx, int cy, int verdict) {
    uint32_t col = verdict == V_OK ? 0xFF2EB85Cu : verdict == V_WARN ? 0xFFE0A020u : 0xFFD8402Cu;
    disc(cx, cy, 26, col);
    if (verdict == V_OK) { stroke(cx - 12, cy + 1, cx - 3, cy + 10, 3.5f, 0xFFFFFF); stroke(cx - 3, cy + 10, cx + 13, cy - 9, 3.5f, 0xFFFFFF); }
    else if (verdict == V_WARN) { stroke(cx, cy - 13, cx, cy + 3, 3.5f, 0xFFFFFF); disc(cx, cy + 12, 4, 0xFFFFFFFFu); }
    else { stroke(cx - 10, cy - 10, cx + 10, cy + 10, 3.5f, 0xFFFFFF); stroke(cx + 10, cy - 10, cx - 10, cy + 10, 3.5f, 0xFFFFFF); }
}

/* ---- buttons */
typedef struct { int x, y, w, h, id; } Btn;
static Btn btns[16]; static int nbtn;
static int mx = -1, my = -1, hot = -1, focus_btn = -1;
enum { B_FILE = 1, B_FOLDER, B_BACK, B_NEXT, B_CHANGE, B_INSTALL, B_DESKTOP, B_START, B_PLAY, B_OPEN, B_CLOSE, B_RETRY, B_REMOVE, B_CANCEL, B_UNINSTALL, B_PLAYINST, B_TOSETUP, B_MUTE };
static void button(int x, int y, int w, const char *label, int id, int primary) {
    int h = 44;
    int over = mx >= x && mx < x + w && my >= y && my < y + h;
    uint32_t bg = primary ? G.accent : 0xFF2A2A34u;
    if (over) bg = primary ? (bg + 0x00141414u) : 0xFF3C3C4Au;
    rrect(x, y + 2, w, h, 10, 0x60000000u);
    rrect(x, y, w, h, 10, bg);
    if (!primary) rrect(x + 1, y + 1, w - 2, h - 2, 9, over ? 0xFF3C3C4Au : 0xFF24242Cu);
    uint32_t tc = primary ? G.accent_text : 0xEDE6DE;
    text_c(&F_SMALL, x + w / 2, y + 11, label, tc);
    if (nbtn < 16) btns[nbtn++] = (Btn){x, y, w, h, id};
}
static void checkbox(int x, int y, const char *label, int on, int id) {
    int w = 30 + text_w(&F_SMALL, label) + 10;
    int over = mx >= x && mx < x + w && my >= y && my < y + 26;
    rrect(x, y, 24, 24, 6, over ? 0xFF8A8A9Au : 0xFF6A6A7Au);
    rrect(x + 2, y + 2, 20, 20, 5, on ? G.accent : 0xFF1C1C24u);
    if (on) { uint32_t c = G.accent_text; stroke(x + 6, y + 12, x + 10, y + 17, 2.0f, c); stroke(x + 10, y + 17, x + 18, y + 7, 2.0f, c); }
    text(&F_SMALL, x + 34, y, label, 0xEDE6DE, 255);
    if (nbtn < 16) btns[nbtn++] = (Btn){x, y, w, 26, id};
}

static void small_button(int x, int y, int w, const char *label, int id) {
    int h = 34, over = mx >= x && mx < x + w && my >= y && my < y + h;
    rrect(x, y, w, h, 8, over ? 0xFF4A4A58u : 0xFF33333Eu);
    text_c(&F_SMALL, x + w / 2, y + 6, label, 0xF2EAE0);
    if (nbtn < 16) btns[nbtn++] = (Btn){x, y, w, h, id};
}
static void status_icon_small(int cx, int cy) {
    disc(cx, cy, 12, 0xFF2EB85Cu);
    stroke(cx - 6, cy, cx - 2, cy + 5, 2.0f, 0xFFFFFF); stroke(cx - 2, cy + 5, cx + 6, cy - 4, 2.0f, 0xFFFFFF);
}

/* ================================================================ screens */
enum { S_PICK, S_RESULT, S_OPTIONS, S_INSTALLING, S_DONE, S_FAILED, S_UNINSTALL, S_REMOVED };
static int screen = S_PICK;
static uint32_t bg_argb[OVL_W * OVL_H];
static uint32_t icon_argb[112 * 112];

#define CX 40
#define CY 176
#define CW 944
#define CH 360
static void steps_bar(int active) {
    const char *names[3] = {"1  Your game", "2  Location", "3  Install"};
    int x = CX + 28;
    for (int k = 0; k < 3; k++) {
        uint32_t c = k == active ? G.title_rgb : 0x8A8480;
        if (k == active) rrect(x - 10, CY + 18, text_w(&F_SMALL, names[k]) + 20, 30, 15, (G.accent & 0x00FFFFFFu) | 0x50000000u);
        text(&F_SMALL, x, CY + 21, names[k], c, 255);
        x += text_w(&F_SMALL, names[k]) + 44;
    }
    rrect(CX + 24, CY + 60, CW - 48, 1, 0, 0x40FFFFFFu);
}
static void draw(Uint32 now) {
    memcpy(ovl_px, bg_argb, sizeof ovl_px);
    nbtn = 0;
    /* header */
    rrect(CX - 8, 32, 128, 128, 26, 0x50000000u);
    for (int y = 0; y < 112; y++) for (int x = 0; x < 112; x++) {
        uint32_t p = icon_argb[y * 112 + x];
        blend_px(&ovl_px[(40 + y) * OVL_W + CX + x], p & 0xFFFFFF, p >> 24);
    }
    text(&F_TITLE, CX + 2 + 134, 52 + 2, G.title, 0x000000, 160);
    text(&F_TITLE, CX + 134, 52, G.title, G.title_rgb, 255);
    char sub[200]; snprintf(sub, sizeof sub, "%s", G.subtitle);
    if (uninstall_mode) { char *p = strstr(sub, "setup"); if (p) snprintf(p, sizeof sub - (size_t)(p - sub), "uninstall"); }
    text(&F_SMALL, CX + 137 + 1, 112 + 1, sub, 0x000000, 170);
    text(&F_SMALL, CX + 137, 112, sub, 0xF2E8DC, 255);
    {   /* music on/off */
        int x = OVL_W - 84, y = 44, w = 44, h = 44;
        int over = mx >= x && mx < x + w && my >= y && my < y + h;
        rrect(x, y, w, h, 22, over ? 0x90000000u : 0x60000000u);
        uint32_t c = 0xF2EAE0;
        rrect(x + 11, y + 17, 7, 10, 1, 0xFF000000u | c);
        for (int k = 0; k < 9; k++) stroke(x + 17, y + 22 - k * 0.0f, x + 25, y + 12 + k * 2.5f, 1.0f, c);
        if (music_on) {
            for (int k = -3; k <= 3; k++) { float a = k * 0.25f; disc(x + 28 + (int)(SDL_cosf(a) * 7), y + 22 + (int)(SDL_sinf(a) * 7), 1, 0xFF000000u | c); }
            for (int k = -4; k <= 4; k++) { float a = k * 0.2f; disc(x + 28 + (int)(SDL_cosf(a) * 12), y + 22 + (int)(SDL_sinf(a) * 12), 1, 0xFF000000u | c); }
        } else { stroke(x + 28, y + 17, x + 36, y + 27, 1.6f, c); stroke(x + 36, y + 17, x + 28, y + 27, 1.6f, c); }
        if (nbtn < 16) btns[nbtn++] = (Btn){x, y, w, h, B_MUTE};
    }
    /* card */
    rrect(CX, CY + 4, CW, CH, 18, 0x60000000u);
    rrect(CX, CY, CW, CH, 18, G.panel_edge);
    rrect(CX + 2, CY + 2, CW - 4, CH - 4, 16, G.panel);
    char buf[400];
    int bx = CX + CW - 28, by = CY + CH - 68;
    switch (screen) {
    case S_PICK:
        steps_bar(0);
        text(&F_BODY, CX + 28, CY + 82, "Select your game", 0xFFFFFF, 255);
        text(&F_SMALL, CX + 28, CY + 126, G.pick_hint1, 0xD6CCC2, 255);
        text(&F_SMALL, CX + 28, CY + 152, G.pick_hint2, 0xD6CCC2, 255);
        text(&F_SMALL, CX + 28, CY + 184, "Setup checks that your copy is the exact version the native edition", 0x9A918A, 255);
        text(&F_SMALL, CX + 28, CY + 208, "was built from, then installs it using your game files.", 0x9A918A, 255);
        if (installed) {
            rrect(CX + 24, CY + 238, CW - 48, 44, 10, 0x40FFFFFFu);
            status_icon_small(CX + 48, CY + 260);
            fit(&F_SMALL, installed_dir, CW - 470, buf, sizeof buf);
            text(&F_SMALL, CX + 72, CY + 249, "Installed:", 0xFFFFFF, 255);
            text(&F_SMALL, CX + 72 + text_w(&F_SMALL, "Installed:  "), CY + 249, buf, 0xD6CCC2, 255);
            small_button(CX + CW - 34 - 130, CY + 243, 130, "Uninstall", B_UNINSTALL);
            small_button(CX + CW - 34 - 130 - 12 - 110, CY + 243, 110, "Play", B_PLAYINST);
        }
        if (G.allow_folder) { button(bx - 200, by, 200, "Choose folder...", B_FOLDER, 1); button(bx - 420, by, 200, "Choose file...", B_FILE, 0); }
        else button(bx - 220, by, 220, "Choose ROM file...", B_FILE, 1);
        if (installed) text(&F_SMALL, CX + 28, by + 11, "Pick your game again to reinstall.", 0x9A918A, 255);
        break;
    case S_RESULT:
        steps_bar(0);
        status_icon(CX + 58, CY + 106, CK.verdict);
        text(&F_BODY, CX + 100, CY + 78, CK.verdict == V_OK ? "Verified" : CK.verdict == V_WARN ? "Recognised, with a note" : "Can't use this", 0xFFFFFF, 255);
        fit(&F_SMALL, CK.headline, CW - 130, buf, sizeof buf);
        text(&F_SMALL, CX + 100, CY + 112, buf, CK.verdict == V_BAD ? 0xF0B0A0 : G.title_rgb, 255);
        for (int k = 0; k < 6; k++) if (CK.line[k][0]) { fit(&F_SMALL, CK.line[k], CW - 60, buf, sizeof buf); text(&F_SMALL, CX + 28, CY + 156 + k * 26, buf, 0xD6CCC2, 255); }
        fit(&F_SMALL, SRC.label, CW - 130, buf, sizeof buf);
        text(&F_SMALL, CX + 28, CY + CH - 96, "From:", 0x8A8480, 255);
        text(&F_SMALL, CX + 90, CY + CH - 96, buf, 0x8A8480, 255);
        button(CX + 28, by, 150, "Back", B_BACK, 0);
        if (CK.verdict != V_BAD) button(bx - 150, by, 150, "Next", B_NEXT, 1);
        break;
    case S_OPTIONS:
        steps_bar(1);
        text(&F_BODY, CX + 28, CY + 82, "Where should it go?", 0xFFFFFF, 255);
        rrect(CX + 28, CY + 128, CW - 210, 40, 8, 0xFF0E0E14u);
        fit(&F_SMALL, install_dir, CW - 236, buf, sizeof buf);
        text(&F_SMALL, CX + 40, CY + 137, buf, 0xF2EAE0, 255);
        button(CX + CW - 170, CY + 126, 142, "Change...", B_CHANGE, 0);
        checkbox(CX + 28, CY + 192, "Desktop shortcut", opt_desktop, B_DESKTOP);
        checkbox(CX + 28, CY + 226, "Start menu shortcut", opt_startmenu, B_START);
        text(&F_SMALL, CX + 28, CY + 266, G.size_note, 0x9A918A, 255);
        button(CX + 28, by, 150, "Back", B_BACK, 0);
        button(bx - 170, by, 170, "Install", B_INSTALL, 1);
        break;
    case S_INSTALLING: {
        steps_bar(2);
        text(&F_BODY, CX + 28, CY + 82, "Installing...", 0xFFFFFF, 255);
        int pw = CW - 56;
        rrect(CX + 28, CY + 150, pw, 22, 11, 0xFF0E0E14u);
        int fw = (int)(pw * progress); if (fw > 22) rrect(CX + 28, CY + 150, fw, 22, 11, G.accent);
        fit(&F_SMALL, install_msg, CW - 56, buf, sizeof buf);
        text(&F_SMALL, CX + 28, CY + 186, buf, 0xB8AEA6, 255);
        float a = now / 160.0f;
        for (int k = 0; k < 8; k++) { float t = a + k * 0.785f; disc(CX + CW - 60 + (int)(SDL_cosf(t) * 16), CY + 96 + (int)(SDL_sinf(t) * 16), 3, 0xFF000000u | (k * 30 + 40) * 0x010101u); }
        break; }
    case S_DONE:
        steps_bar(2);
        status_icon(CX + 58, CY + 106, V_OK);
        text(&F_BODY, CX + 100, CY + 78, "All done!", 0xFFFFFF, 255);
        snprintf(buf, sizeof buf, "%s is installed.", G.title);
        text(&F_SMALL, CX + 100, CY + 112, buf, G.title_rgb, 255);
        fit(&F_SMALL, install_dir, CW - 60, buf, sizeof buf);
        text(&F_SMALL, CX + 28, CY + 160, buf, 0xD6CCC2, 255);
        text(&F_SMALL, CX + 28, CY + 196, "Press F12 in the game for display, sound and control settings.", 0x9A918A, 255);
        text(&F_SMALL, CX + 28, CY + 220, "Remove it any time from Windows Settings > Apps.", 0x9A918A, 255);
        button(CX + 28, by, 150, "Close", B_CLOSE, 0);
        button(bx - 330, by, 160, "Open folder", B_OPEN, 0);
        button(bx - 150, by, 150, "Play now", B_PLAY, 1);
        break;
    case S_FAILED:
        status_icon(CX + 58, CY + 106, V_BAD);
        text(&F_BODY, CX + 100, CY + 78, "Install failed", 0xFFFFFF, 255);
        fit(&F_SMALL, install_err, CW - 130, buf, sizeof buf);
        text(&F_SMALL, CX + 100, CY + 112, buf, 0xF0B0A0, 255);
        button(CX + 28, by, 150, "Back", B_RETRY, 0);
        button(bx - 150, by, 150, "Close", B_CLOSE, 1);
        break;
    case S_UNINSTALL:
        snprintf(buf, sizeof buf, "Remove %s?", G.title);
        text(&F_BODY, CX + 28, CY + 40, buf, 0xFFFFFF, 255);
        text(&F_SMALL, CX + 28, CY + 92, "This removes the native edition, its settings and its shortcuts.", 0xD6CCC2, 255);
        text(&F_SMALL, CX + 28, CY + 118, "Your original game files are not touched.", 0xD6CCC2, 255);
        button(CX + 28, by, 150, "Cancel", B_CANCEL, 0);
        button(bx - 150, by, 150, "Remove", B_REMOVE, 1);
        break;
    case S_REMOVED:
        status_icon(CX + 58, CY + 70, V_OK);
        text(&F_BODY, CX + 100, CY + 54, "Removed", 0xFFFFFF, 255);
        text(&F_SMALL, CX + 28, CY + 118, uninstall_mode ? "You can close this window." : "Your original game files were not touched.", 0xD6CCC2, 255);
        if (!uninstall_mode) button(CX + 28, by, 190, "Back to setup", B_TOSETUP, 0);
        button(bx - 150, by, 150, "Close", B_CLOSE, 1);
        break;
    }
    (void)focus_btn; (void)hot;
}

/* ================================================================ main */
static int quit;
static SDL_Thread *worker;
static void picked(const char *p) {
    if (!p || !p[0]) return;
    run_check(p);
    screen = S_RESULT;
}
static void default_dir(void) {
#ifdef _WIN32
    char la[MAX_PATH * 3]; special_dir(CSIDL_LOCAL_APPDATA, la, sizeof la);
    snprintf(install_dir, sizeof install_dir, "%s\\Programs\\%s", la, G.dir_name);
#else
    snprintf(install_dir, sizeof install_dir, "%s/%s", getenv("SETUP_DEST") ? getenv("SETUP_DEST") : "/tmp/setup_out", G.dir_name);
#endif
}
static void clicked(int id) {
    char p[2048];
    switch (id) {
    case B_FILE: if (pick_file(p, sizeof p)) picked(p); break;
#ifdef _WIN32
    case B_FOLDER: if (pick_folder(p, sizeof p, L"Select the Mortal Kombat game folder")) picked(p); break;
    case B_CHANGE: if (pick_folder(p, sizeof p, L"Install to which folder?")) {
            size_t L = strlen(p);
            if (L && p[L - 1] == '\\') p[--L] = 0;
            if (SDL_strcasecmp(base_name(p), G.dir_name)) snprintf(install_dir, sizeof install_dir, "%s\\%s", p, G.dir_name);
            else snprintf(install_dir, sizeof install_dir, "%s", p);
        } break;
#else
    case B_FOLDER: if (pick_folder(p, sizeof p, NULL)) picked(p); break;
    case B_CHANGE: if (pick_folder(p, sizeof p, NULL)) snprintf(install_dir, sizeof install_dir, "%s/%s", p, G.dir_name); break;
#endif
    case B_BACK: screen = screen == S_OPTIONS ? S_RESULT : S_PICK; break;
    case B_NEXT: screen = S_OPTIONS; break;
    case B_DESKTOP: opt_desktop ^= 1; break;
    case B_START: opt_startmenu ^= 1; break;
    case B_INSTALL:
        progress = 0; install_state = 1; install_err[0] = 0; screen = S_INSTALLING;
        worker = SDL_CreateThread(install_thread, "install", NULL);
        break;
    case B_PLAY: { char e[1300]; snprintf(e, sizeof e, "%s" SEP "%s", install_dir, G.exe_name); open_path(e, install_dir); quit = 1; break; }
    case B_OPEN: open_path(install_dir, NULL); break;
    case B_RETRY: screen = S_OPTIONS; break;
    case B_CLOSE: quit = 1; break;
    case B_CANCEL: if (uninstall_mode) quit = 1; else screen = S_PICK; break;
    case B_REMOVE:
        if (uninstall_mode) {
#ifdef _WIN32
            wchar_t self[MAX_PATH]; GetModuleFileNameW(NULL, self, MAX_PATH);
            char me[MAX_PATH * 3]; narrow(self, me, sizeof me); *(char *)base_name(me) = 0;
            do_uninstall(me, 1);
#else
            do_uninstall(install_dir, 1);
#endif
        } else do_uninstall(installed_dir, 0);
        screen = S_REMOVED; break;
    case B_UNINSTALL: screen = S_UNINSTALL; break;
    case B_PLAYINST: { char e[1300]; snprintf(e, sizeof e, "%s" SEP "%s", installed_dir, G.exe_name); open_path(e, installed_dir); quit = 1; break; }
    case B_TOSETUP: screen = S_PICK; break;
    case B_MUTE: music_toggle(); break;
    }
}

int main(int argc, char **argv) {
    if (argc > 0 && !SDL_strcasecmp(base_name(argv[0]), "Uninstall.exe")) uninstall_mode = 1;
    for (int i = 1; i < argc; i++) if (!SDL_strcasecmp(argv[i], "/uninstall") || !SDL_strcasecmp(argv[i], "--uninstall")) uninstall_mode = 1;
#ifdef _WIN32
    SetProcessDPIAware();
#endif
    if (getenv("SETUP_WAV")) {           /* test: render the music to a raw float file */
        music_build();
        FILE *f = fopen(getenv("SETUP_WAV"), "wb");
        static float buf[2 * 4096];
        master = master_target;
        for (long n = 0; n < (long)SR * 60; n += 4096) { synth(buf, 4096); fwrite(buf, sizeof(float), 2 * 4096, f); }
        fclose(f);
        return 0;
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) return 1;
    for (int i = 0; i < OVL_W * OVL_H; i++) {
        const unsigned char *s = bin_bg + i * 3;
        bg_argb[i] = 0xFF000000u | (uint32_t)s[0] << 16 | (uint32_t)s[1] << 8 | s[2];
    }
    for (int i = 0; i < 112 * 112; i++) {
        const unsigned char *s = bin_icon + i * 4;
        icon_argb[i] = (uint32_t)s[3] << 24 | (uint32_t)s[0] << 16 | (uint32_t)s[1] << 8 | s[2];
    }
    char wt[160]; snprintf(wt, sizeof wt, "%s - %s", G.title, uninstall_mode ? "Uninstall" : "Setup");
    win = SDL_CreateWindow(wt, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, OVL_W, OVL_H, SDL_WINDOW_ALLOW_HIGHDPI);
    if (!win) return 1;
    {
        SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom((void *)icon_argb, 112, 112, 32, 112 * 4, SDL_PIXELFORMAT_ARGB8888);
        if (s) { SDL_SetWindowIcon(win, s); SDL_FreeSurface(s); }
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_PRESENTVSYNC);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, OVL_W, OVL_H);
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    default_dir();
    check_installed();
    music_start();
    if (uninstall_mode) screen = S_UNINSTALL;
    if (getenv("SETUP_AUTOPICK")) picked(getenv("SETUP_AUTOPICK"));
    const char *shots = getenv("SETUP_SHOT");
    const char *script = getenv("SETUP_SCRIPT");     /* test: comma list of button ids to press, one per 10 frames */
    long frame = 0;
    int dirty = 2;
    while (!quit) {
        SDL_Event e;
        /* sleep until something happens, unless something is animating */
        if (!dirty && screen != S_INSTALLING && !script && !shots && SDL_WaitEventTimeout(&e, 250)) SDL_PushEvent(&e);
        while (SDL_PollEvent(&e)) {
            dirty = 2;
            if (e.type == SDL_QUIT) quit = 1;
            else if (e.type == SDL_MOUSEMOTION) { int ww, wh; SDL_GetWindowSize(win, &ww, &wh); mx = e.motion.x * OVL_W / (ww ? ww : 1); my = e.motion.y * OVL_H / (wh ? wh : 1); }
            else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
                int ww, wh; SDL_GetWindowSize(win, &ww, &wh);
                int x = e.button.x * OVL_W / (ww ? ww : 1), y = e.button.y * OVL_H / (wh ? wh : 1);
                for (int k = nbtn - 1; k >= 0; k--) if (x >= btns[k].x && x < btns[k].x + btns[k].w && y >= btns[k].y && y < btns[k].y + btns[k].h) { clicked(btns[k].id); break; }
            } else if (e.type == SDL_DROPFILE) {
                if (screen == S_PICK || screen == S_RESULT) picked(e.drop.file);
                SDL_free(e.drop.file);
            } else if (e.type == SDL_KEYDOWN) {
                SDL_Keycode k = e.key.keysym.sym;
                if (k == SDLK_m) music_toggle();
                if (k == SDLK_ESCAPE) { if (screen == S_RESULT || screen == S_OPTIONS) clicked(B_BACK); else if (screen != S_INSTALLING) quit = 1; }
                if (k == SDLK_RETURN || k == SDLK_KP_ENTER) for (int b = 0; b < nbtn; b++) {
                    int id = btns[b].id;
                    if (id == B_NEXT || id == B_INSTALL || id == B_PLAY || id == B_REMOVE || (id == B_CLOSE && screen == S_REMOVED)) { clicked(id); break; }
                }
            }
        }
        if (screen == S_INSTALLING && install_state >= 2) {
            SDL_WaitThread(worker, NULL); worker = NULL;
            screen = install_state == 2 ? S_DONE : S_FAILED;
            check_installed();
        }
        if (dirty || screen == S_INSTALLING || shots) { draw(SDL_GetTicks()); if (dirty) dirty--; }
        SDL_UpdateTexture(tex, NULL, ovl_px, OVL_W * 4);
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, NULL, NULL);
        SDL_RenderPresent(ren);
        if (script && frame % 10 == 9) {
            int id = atoi(script);
            const char *c = strchr(script, ',');
            script = c ? c + 1 : NULL;
            if (id) clicked(id);
        }
        if (shots && frame % 10 == 8) {
            char p[600]; snprintf(p, sizeof p, "%s/shot_%04ld_s%d.ppm", shots, frame, screen);
            FILE *f = fopen(p, "wb");
            if (f) { fprintf(f, "P6 %d %d 255\n", OVL_W, OVL_H); for (int i = 0; i < OVL_W * OVL_H; i++) { unsigned char c[3] = {ovl_px[i] >> 16, ovl_px[i] >> 8, ovl_px[i]}; fwrite(c, 1, 3, f); } fclose(f); }
        }
        if (getenv("SETUP_FRAMES") && frame >= atol(getenv("SETUP_FRAMES"))) quit = 1;
        frame++;
#ifndef _WIN32
        SDL_Delay(5);
#endif
    }
    if (worker) SDL_WaitThread(worker, NULL);
    music_stop();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
