/* Frontend for the recompiled Super Mario Bros. 3: window/rendering,
 * settings menu, keyboard layout and game controllers (SDL2). */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "frontend.h"
#include "font.h"
#include "nes.h"
void audio_set_volume(float v);

/* ---------------------------------------------------------------- settings */
enum { DM_WINDOW, DM_BORDERLESS, DM_EXCLUSIVE };
enum { AR_43, AR_169, AR_1610, AR_FILL, AR_SQUARE, AR_COUNT };
typedef struct {
    int display, win_w, win_h, fs_w, fs_h, aspect, smooth, integer, vsync, volume;
} Settings;
static Settings CFG = {DM_BORDERLESS, 960, 720, 0, 0, AR_FILL, 0, 0, 0, 100};
static char settings_path[1024];

static const int WIN_SIZES[][2] = {{640, 480}, {800, 600}, {960, 720}, {1280, 960}, {1440, 1080},
                                   {1600, 1200}, {1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}};
#define N_WIN_SIZES (int)(sizeof WIN_SIZES / sizeof WIN_SIZES[0])
static const char *AR_NAMES[AR_COUNT] = {"4:3 original", "16:9 widescreen", "16:10 widescreen",
                                         "Fill screen", "Square pixels"};
static const double AR_VALUES[AR_COUNT] = {4.0 / 3.0, 16.0 / 9.0, 16.0 / 10.0, 0, 256.0 / 224.0};
static const char *DM_NAMES[] = {"Windowed", "Fullscreen (borderless)", "Fullscreen (exclusive)"};

static void settings_load(void) {
    FILE *f = fopen(settings_path, "r");
    if (!f) return;
    char k[64]; int a, b;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "%63[^=]=%dx%d", k, &a, &b) == 3) {
            if (!strcmp(k, "window")) { CFG.win_w = a; CFG.win_h = b; }
            if (!strcmp(k, "fullscreen_res")) { CFG.fs_w = a; CFG.fs_h = b; }
        } else if (sscanf(line, "%63[^=]=%d", k, &a) == 2) {
            if (!strcmp(k, "display")) CFG.display = a;
            if (!strcmp(k, "aspect")) CFG.aspect = a;
            if (!strcmp(k, "smooth")) CFG.smooth = a;
            if (!strcmp(k, "integer")) CFG.integer = a;
            if (!strcmp(k, "vsync")) CFG.vsync = a;
            if (!strcmp(k, "volume")) CFG.volume = a;
        }
    }
    fclose(f);
    if (CFG.display < 0 || CFG.display > 2) CFG.display = 0;
    if (CFG.aspect < 0 || CFG.aspect >= AR_COUNT) CFG.aspect = 0;
    if (CFG.volume < 0 || CFG.volume > 150) CFG.volume = 100;
    if (CFG.win_w < 320 || CFG.win_h < 200) { CFG.win_w = 960; CFG.win_h = 720; }
}
static void settings_save(void) {
    FILE *f = fopen(settings_path, "w");
    if (!f) return;
    fprintf(f, "; Super Mario Bros. 3 native - settings (F12 in game)\n");
    fprintf(f, "display=%d\nwindow=%dx%d\nfullscreen_res=%dx%d\naspect=%d\nsmooth=%d\ninteger=%d\nvsync=%d\nvolume=%d\n",
            CFG.display, CFG.win_w, CFG.win_h, CFG.fs_w, CFG.fs_h, CFG.aspect, CFG.smooth, CFG.integer, CFG.vsync, CFG.volume);
    fclose(f);
}

/* ---------------------------------------------------------------- video */
static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex, *ovl;
static uint32_t last_px[256 * 224];
#define OVL_W 1280
#define OVL_H 720
static uint32_t ovl_px[OVL_W * OVL_H];

/* exclusive-fullscreen resolutions offered by display 0 */
static int fs_modes[64][2], n_fs_modes;
static void list_modes(void) {
    n_fs_modes = 0;
    int n = SDL_GetNumDisplayModes(0);
    for (int k = 0; k < n && n_fs_modes < 64; k++) {
        SDL_DisplayMode m;
        if (SDL_GetDisplayMode(0, k, &m)) continue;
        if (m.w < 640) continue;
        int dup = 0;
        for (int j = 0; j < n_fs_modes; j++) if (fs_modes[j][0] == m.w && fs_modes[j][1] == m.h) dup = 1;
        if (!dup) { fs_modes[n_fs_modes][0] = m.w; fs_modes[n_fs_modes][1] = m.h; n_fs_modes++; }
    }
    if (!n_fs_modes) { fs_modes[0][0] = 1920; fs_modes[0][1] = 1080; n_fs_modes = 1; }
    if (!CFG.fs_w) { SDL_DisplayMode d; if (!SDL_GetDesktopDisplayMode(0, &d)) { CFG.fs_w = d.w; CFG.fs_h = d.h; } else { CFG.fs_w = fs_modes[0][0]; CFG.fs_h = fs_modes[0][1]; } }
}

static void apply_video(void) {
    if (!win) return;
    SDL_SetWindowFullscreen(win, 0);
    if (CFG.display == DM_WINDOW) {
        SDL_SetWindowSize(win, CFG.win_w, CFG.win_h);
        SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    } else if (CFG.display == DM_BORDERLESS) {
        SDL_SetWindowFullscreen(win, SDL_WINDOW_FULLSCREEN_DESKTOP);
    } else {
        SDL_DisplayMode want = {0, CFG.fs_w, CFG.fs_h, 0, 0}, got;
        if (SDL_GetClosestDisplayMode(0, &want, &got)) SDL_SetWindowDisplayMode(win, &got);
        SDL_SetWindowFullscreen(win, SDL_WINDOW_FULLSCREEN);
    }
    SDL_RenderSetVSync(ren, CFG.vsync);
    if (tex) SDL_SetTextureScaleMode(tex, CFG.smooth ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
    audio_set_volume(CFG.volume / 100.0f);
}

int fe_init(const char *game_dir) {
    snprintf(settings_path, sizeof settings_path, "%s/smb3native.ini", game_dir[0] ? game_dir : ".");
    {   /* fall back to the per-user folder if the game folder is read-only */
        FILE *t = fopen(settings_path, "a");
        if (t) fclose(t);
        else { char *pp = SDL_GetPrefPath("SMB3Native", "SMB3Native"); if (pp) { snprintf(settings_path, sizeof settings_path, "%ssmb3native.ini", pp); SDL_free(pp); } }
    }
    settings_load();
    if (SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) return 0;
    list_modes();
    win = SDL_CreateWindow("Super Mario Bros. 3", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                           CFG.win_w, CFG.win_h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!win) return 0;
    fe_set_icon(win);
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
    if (!ren) ren = SDL_CreateRenderer(win, -1, 0);
    if (!ren) return 0;
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 256, 224);
    ovl = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, OVL_W, OVL_H);
    SDL_SetTextureBlendMode(ovl, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(ovl, SDL_ScaleModeLinear);
    apply_video();
    SDL_GameControllerEventState(SDL_ENABLE);
    return 1;
}

/* where the 256x224 picture goes inside the window */
static SDL_Rect game_rect(int W, int H) {
    SDL_Rect r = {0, 0, W, H};
    double ar = AR_VALUES[CFG.aspect];
    if (ar > 0) {
        int w = W, h = (int)(W / ar + 0.5);
        if (h > H) { h = H; w = (int)(H * ar + 0.5); }
        if (CFG.integer && (CFG.aspect == AR_43 || CFG.aspect == AR_SQUARE)) {   /* whole multiples of 224 lines */
            int k = h / 224;
            if (k >= 1) { h = k * 224; w = (int)(h * ar + 0.5); }
        }
        r.w = w; r.h = h; r.x = (W - w) / 2; r.y = (H - h) / 2;
    }
    return r;
}

/* ---------------------------------------------------------------- menu drawing */
#include "menufont.h"
extern const unsigned char *fe_icon_rgba(void);     /* icon.c: 64x64 RGBA */

static void blend_px(uint32_t *d, uint32_t rgb, unsigned a) {
    if (!a) return;
    uint32_t bg = *d, ba = bg >> 24;
    uint32_t oa = a + ba * (255 - a) / 255;
    if (!oa) return;
    uint32_t r = (((rgb >> 16) & 255) * a + ((bg >> 16) & 255) * ba * (255 - a) / 255) / oa;
    uint32_t g = (((rgb >> 8) & 255) * a + ((bg >> 8) & 255) * ba * (255 - a) / 255) / oa;
    uint32_t b = ((rgb & 255) * a + (bg & 255) * ba * (255 - a) / 255) / oa;
    *d = (oa << 24) | (r << 16) | (g << 8) | b;
}
/* filled rounded rectangle, colour 0xAARRGGBB, soft 1-px edge */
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
static void rect(int x, int y, int w, int h, uint32_t argb) { rrect(x, y, w, h, 0, argb); }
static void rrect_outline(int x, int y, int w, int h, int rad, int t, uint32_t argb, uint32_t inner_bg) {
    rrect(x, y, w, h, rad, argb);
    rrect(x + t, y + t, w - 2 * t, h - 2 * t, rad > t ? rad - t : 0, inner_bg);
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
static void text_r(const MFont *f, int xr, int y, const char *s, uint32_t rgb, unsigned a) { text(f, xr - text_w(f, s), y, s, rgb, a); }
static void text_c(const MFont *f, int xc, int y, const char *s, uint32_t rgb, unsigned a) { text(f, xc - text_w(f, s) / 2, y, s, rgb, a); }
static void tri(int cx, int cy, int size, int dir, uint32_t argb) {     /* dir -1 left, +1 right */
    for (int j = -size; j <= size; j++) {
        int len = size - (j < 0 ? -j : j);
        for (int i = 0; i <= len; i++) {
            int px = cx + dir * (i - size / 2), py = cy + j;
            if (px >= 0 && py >= 0 && px < OVL_W && py < OVL_H) blend_px(&ovl_px[py * OVL_W + px], argb & 0xFFFFFF, argb >> 24);
        }
    }
}
static void disc(int cx, int cy, int r, uint32_t argb) { rrect(cx - r, cy - r, 2 * r, 2 * r, r, argb); }
static void keycap(int x, int y, const char *label, int *advance) {
    int w = text_w(&F_SMALL, label) + 18;
    rrect(x, y, w, 30, 6, 0xFF6A7AA0u);
    rrect(x + 1, y + 1, w - 2, 27, 5, 0xFF141C34u);
    text(&F_SMALL, x + 9, y + 4, label, 0xF0E0C0, 255);
    *advance = w;
}

static int menu_open, menu_tab, menu_sel;
static int quit_requested;
static int mouse_x = -1, mouse_y = -1;
static SDL_Rect menu_dst;                   /* where the canvas is on screen */
static int pads_connected(void);

enum { T_DISPLAY, T_SOUND, T_CONTROLS, T_COUNT };
static const char *TAB_NAMES[T_COUNT] = {"DISPLAY", "SOUND", "CONTROLS"};
enum { MI_DISPLAY, MI_WINSIZE, MI_FSRES, MI_ASPECT, MI_SCALING, MI_INTEGER, MI_VSYNC,
       MI_VOLUME, MI_RESUME, MI_QUIT };
static const int TAB_ITEMS[T_COUNT][10] = {
    {MI_DISPLAY, MI_WINSIZE, MI_FSRES, MI_ASPECT, MI_SCALING, MI_INTEGER, MI_VSYNC, MI_RESUME, MI_QUIT, -1},
    {MI_VOLUME, MI_RESUME, MI_QUIT, -1},
    {MI_RESUME, MI_QUIT, -1},
};
static int tab_count(int t) { int n = 0; while (TAB_ITEMS[t][n] >= 0) n++; return n; }

/* hit areas recorded while drawing, in canvas coordinates */
typedef struct { SDL_Rect r; int kind, index; } Hit;     /* kind 0 row, 1 tab, 2 left arrow, 3 right arrow, 4 slider */
static Hit hits[48];
static int nhits;
static void add_hit(int x, int y, int w, int h, int kind, int index) {
    if (nhits < 48) { hits[nhits].r = (SDL_Rect){x, y, w, h}; hits[nhits].kind = kind; hits[nhits].index = index; nhits++; }
}

static int item_disabled(int it) {
    return (it == MI_WINSIZE && CFG.display != DM_WINDOW) || (it == MI_FSRES && CFG.display != DM_EXCLUSIVE) ||
           (it == MI_INTEGER && !(CFG.aspect == AR_43 || CFG.aspect == AR_SQUARE));
}

#define CARD_X 220
#define CARD_Y 22
#define CARD_W 840
#define CARD_H 676

static void draw_row(int it, int y, int sel, int row_index) {
    char buf[96];
    const char *label = "", *val = NULL, *hint = NULL;
    int kind = 0;               /* 0 choice, 1 toggle, 2 slider, 3 button */
    int on = 0;
    switch (it) {
    case MI_DISPLAY: label = "Display mode"; val = DM_NAMES[CFG.display]; break;
    case MI_WINSIZE: label = "Window size"; snprintf(buf, sizeof buf, "%d x %d", CFG.win_w, CFG.win_h); val = buf; hint = "windowed mode"; break;
    case MI_FSRES: label = "Fullscreen resolution"; snprintf(buf, sizeof buf, "%d x %d", CFG.fs_w, CFG.fs_h); val = buf; hint = "exclusive fullscreen"; break;
    case MI_ASPECT: label = "Aspect ratio"; val = AR_NAMES[CFG.aspect]; break;
    case MI_SCALING: label = "Scaling filter"; val = CFG.smooth ? "Smooth" : "Sharp pixels"; break;
    case MI_INTEGER: label = "Pixel-perfect scaling"; kind = 1; on = CFG.integer; hint = "4:3 and square only"; break;
    case MI_VSYNC: label = "VSync"; kind = 1; on = CFG.vsync; break;
    case MI_VOLUME: label = "Master volume"; kind = 2; break;
    case MI_RESUME: label = "Resume game"; kind = 3; break;
    case MI_QUIT: label = "Quit to desktop"; kind = 3; break;
    }
    int dis = item_disabled(it);
    int x0 = CARD_X + 36, x1 = CARD_X + CARD_W - 36, h = 44;
    add_hit(x0, y, x1 - x0, h, 0, row_index);
    if (kind == 3) {                                     /* buttons */
        int bw = (x1 - x0 - 16) / 2, bx = it == MI_RESUME ? x0 : x0 + bw + 16;
        hits[nhits - 1].r = (SDL_Rect){bx, y, bw, h};
        uint32_t fill = sel ? (it == MI_QUIT ? 0xFF8A1A2Au : 0xFFB07A10u) : 0xFF14203Cu;
        rrect(bx, y, bw, h, 10, sel ? 0xFFFFD050u : 0xFF3A4A70u);
        rrect(bx + 2, y + 2, bw - 4, h - 4, 8, fill);
        text_c(&F_BODY, bx + bw / 2, y + (h - F_BODY.h) / 2, label, sel ? 0xFFFFFF : 0xC8B8A8, 255);
        return;
    }
    if (sel) {
        float pulse = 0.5f + 0.5f * SDL_sinf(SDL_GetTicks() / 260.0f);
        rrect(x0, y, x1 - x0, h, 10, 0xFF14245Au);
        rrect(x0, y, x1 - x0, h, 10, ((uint32_t)(40 + 40 * pulse) << 24) | 0x3060FFu);
        rrect(x0, y + 8, 5, h - 16, 2, 0xFFFFC840u);
    }
    uint32_t lc = dis ? 0x6A5A52 : sel ? 0xFFFFFF : 0xD8CCC0;
    int ty = y + (h - F_BODY.h) / 2;
    text(&F_BODY, x0 + 22, ty, label, lc, 255);
    (void)hint;
    int xr = x1 - 22, cy = y + h / 2;
    if (kind == 0) {
        uint32_t ac = dis ? 0x40FFFFFFu : sel ? 0xFFFFC840u : 0x90A08070u;
        int vw = text_w(&F_BODY, val);
        tri(xr - 6, cy, 7, +1, ac);
        text(&F_BODY, xr - 26 - vw, ty, val, dis ? 0x6A5A52 : sel ? 0xFFD860 : 0xE8DCC8, 255);
        tri(xr - 44 - vw, cy, 7, -1, ac);
        add_hit(xr - 60 - vw, y, 40, h, 2, row_index);
        add_hit(xr - 24, y, 30, h, 3, row_index);
    } else if (kind == 1) {
        int sw = 62, sh = 30, sx = xr - sw, sy = cy - sh / 2;
        rrect(sx, sy, sw, sh, sh / 2, on ? (dis ? 0xFF6A5020u : 0xFFE0A830u) : 0xFF2A3450u);
        disc(on ? sx + sw - sh / 2 : sx + sh / 2, cy, sh / 2 - 4, dis ? 0xFF8A8078u : 0xFFF8F0E0u);
        text_r(&F_SMALL, sx - 12, y + (h - F_SMALL.h) / 2, on ? "On" : "Off", dis ? 0x6A5A52 : 0xB8A898, 255);
    } else if (kind == 2) {
        int tw = 300, tx = xr - tw, th = 8;
        rrect(tx, cy - th / 2, tw, th, 4, 0xFF2A3450u);
        int fw = tw * CFG.volume / 150;
        rrect(tx, cy - th / 2, fw, th, 4, 0xFFE0A830u);
        int mark = tx + tw * 100 / 150;
        rect(mark, cy - 10, 2, 20, 0x80FFFFFFu);
        disc(tx + fw, cy, 11, sel ? 0xFFFFFFFFu : 0xFFE8E0D0u);
        snprintf(buf, sizeof buf, "%d%%", CFG.volume);
        text_r(&F_BODY, tx - 18, ty, buf, sel ? 0xFFD860 : 0xE8DCC8, 255);
        add_hit(tx - 12, y, tw + 24, h, 4, row_index);
    }
}

static void draw_controls_page(int y) {
    static const char *P1[][2] = {{"Move", "W A S D"}, {"Jump (A)", "K / Space"}, {"Run / fire (B)", "J / L-Shift"},
                                  {"Start / pause", "Enter"}, {"Select", "Backspace"}, {"Controller", "1st pad"},
                                  {"Jump / Run", "Cross / Square"}, {"Start / Select", "Options / Share"}};
    static const char *P2[][2] = {{"Move", "Arrow keys"}, {"Jump (A)", "Num 2 / R-Ctrl"}, {"Run / fire (B)", "Num 1 / R-Shift"},
                                  {"Start / pause", "Num Enter"}, {"Select", "Num ."}, {"Controller", "2nd pad"},
                                  {"Run (hold)", "R2 / L2"}, {"Settings", "F12 / PS button"}};
    int cx[2] = {CARD_X + 40, CARD_X + CARD_W / 2 + 14};
    const char *head[2] = {"PLAYER 1  (MARIO)", "PLAYER 2  (LUIGI)"};
    for (int c = 0; c < 2; c++) {
        text(&F_SMALL, cx[c], y, head[c], 0xFFC840, 255);
        rect(cx[c], y + 26, CARD_W / 2 - 54, 2, 0x60D4A020u);
        for (int k = 0; k < 8; k++) {
            int ry = y + 36 + k * 34;
            const char *(*T)[2] = c ? P2 : P1;
            text(&F_SMALL, cx[c] + 4, ry + 5, T[k][0], 0xD8CCC0, 255);
            int adv, kw = text_w(&F_SMALL, T[k][1]) + 18;
            keycap(cx[c] + CARD_W / 2 - 54 - kw, ry, T[k][1], &adv);
        }
    }
    text_c(&F_SMALL, CARD_X + CARD_W / 2, y + 316, "PS4 / Xbox controllers work automatically. Alt+Enter toggles fullscreen.", 0x8A7A6A, 255);
}

static void draw_menu(void) {
    nhits = 0;
    for (int k = 0; k < OVL_W * OVL_H; k++) ovl_px[k] = 0xB0000000u;
    /* card */
    rrect(CARD_X - 2, CARD_Y - 2, CARD_W + 4, CARD_H + 4, 22, 0xFFD4A020u);
    for (int j = 0; j < CARD_H; j++) {             /* vertical gradient body */
        uint32_t t = (uint32_t)j * 255 / CARD_H;
        uint32_t r = 14 - 8 * t / 255, g = 30 - 18 * t / 255, b = 78 - 46 * t / 255;
        int inset = 0;
        if (j < 20) inset = 20 - (int)SDL_sqrtf((float)(400 - (20 - j) * (20 - j)));
        if (j >= CARD_H - 20) { int q = j - (CARD_H - 21); inset = 20 - (int)SDL_sqrtf((float)(400 - q * q)); }
        rect(CARD_X + inset, CARD_Y + j, CARD_W - 2 * inset, 1, 0xFF000000u | (r << 16) | (g << 8) | b);
    }
    rect(CARD_X + 24, CARD_Y + 8, CARD_W - 48, 1, 0x60D4A020u);
    rect(CARD_X + 24, CARD_Y + CARD_H - 9, CARD_W - 48, 1, 0x60D4A020u);
    /* header */
    const unsigned char *ic = fe_icon_rgba();
    for (int j = 0; j < 64; j++) for (int i = 0; i < 64; i++) {
        const unsigned char *p = ic + (j * 64 + i) * 4;
        blend_px(&ovl_px[(CARD_Y + 26 + j) * OVL_W + CARD_X + 36 + i], ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2], p[3]);
    }
    text(&F_TITLE, CARD_X + 116, CARD_Y + 22, "SETTINGS", 0xFFD040, 255);
    text(&F_SMALL, CARD_X + 120, CARD_Y + 74, "Super Mario Bros. 3  -  native Windows edition", 0x9A8A7A, 255);
    /* tabs */
    int tx = CARD_X + 36, ty = CARD_Y + 112;
    for (int t = 0; t < T_COUNT; t++) {
        int w = text_w(&F_BODY, TAB_NAMES[t]) + 44;
        int act = t == menu_tab;
        rrect(tx, ty, w, 42, 10, act ? 0xFFD4A020u : 0xFF152040u);
        if (!act) rrect(tx + 1, ty + 1, w - 2, 40, 9, 0xFF101830u);
        text_c(&F_BODY, tx + w / 2, ty + (42 - F_BODY.h) / 2, TAB_NAMES[t], act ? 0x200800 : 0xB8A898, 255);
        add_hit(tx, ty, w, 42, 1, t);
        tx += w + 10;
    }
    text_r(&F_SMALL, CARD_X + CARD_W - 40, ty + 11, pads_connected() ? "L1 / R1  switch tab" : "Q / E  switch tab", 0x7A6A5A, 255);
    rect(CARD_X + 36, ty + 52, CARD_W - 72, 2, 0x50D4A020u);
    /* rows */
    int n = tab_count(menu_tab), y = ty + 68;
    if (menu_tab == T_CONTROLS) { draw_controls_page(y); y += 400; }
    int buttons_y = CARD_Y + CARD_H - 126;
    for (int i = 0; i < n; i++) {
        int it = TAB_ITEMS[menu_tab][i];
        if (it == MI_RESUME || it == MI_QUIT) { draw_row(it, buttons_y, i == menu_sel, i); continue; }
        draw_row(it, y, i == menu_sel, i);
        y += 48;
    }
    {   /* one-line help for the selected setting */
        static const char *DESC[] = {
            "Borderless fullscreen is recommended. Exclusive uses the resolution below.",
            "Size of the game window (windowed mode).",
            "Screen resolution used in exclusive fullscreen.",
            "Fill screen and 16:9 use the whole screen. 4:3 keeps the original shape.",
            "Sharp keeps crisp pixels. Smooth blends them for a softer look.",
            "Whole-number scaling. Works with 4:3 and square pixels only.",
            "Syncs frames to your monitor to stop tearing.",
            "Music and sound effects. 100% is the original level.",
            "Back to the game.", "Close the game."};
        int it = TAB_ITEMS[menu_tab][menu_sel];
        if (menu_tab != T_CONTROLS)
            text_c(&F_SMALL, CARD_X + CARD_W / 2, buttons_y - 34, DESC[it], 0xB8A898, 255);
    }
    /* footer: key hints */
    int fx = CARD_X + 40, fy = CARD_Y + CARD_H - 58, adv;
    const char *K[][2] = {{"Up / Down", "Select"}, {"Left / Right", "Change"}, {"Enter", "OK"}, {"Esc", "Back"}};
    const char *P[][2] = {{"D-pad", "Select"}, {"Left / Right", "Change"}, {"Cross", "OK"}, {"Circle", "Back"}};
    for (int k = 0; k < 4; k++) {
        const char *(*H)[2] = pads_connected() ? P : K;
        keycap(fx, fy, H[k][0], &adv);
        fx += adv + 8;
        text(&F_SMALL, fx, fy + 4, H[k][1], 0x9A8A7A, 255);
        fx += text_w(&F_SMALL, H[k][1]) + 26;
    }
}

static void menu_change(int dir) {
    int it = TAB_ITEMS[menu_tab][menu_sel];
    switch (it) {
    case MI_DISPLAY: CFG.display = (CFG.display + 3 + dir) % 3; break;
    case MI_WINSIZE: {
        int k = 0;
        for (int j = 0; j < N_WIN_SIZES; j++) if (WIN_SIZES[j][0] == CFG.win_w && WIN_SIZES[j][1] == CFG.win_h) k = j;
        k = (k + N_WIN_SIZES + dir) % N_WIN_SIZES;
        CFG.win_w = WIN_SIZES[k][0]; CFG.win_h = WIN_SIZES[k][1];
        CFG.display = DM_WINDOW;
        break; }
    case MI_FSRES: {
        int k = 0;
        for (int j = 0; j < n_fs_modes; j++) if (fs_modes[j][0] == CFG.fs_w && fs_modes[j][1] == CFG.fs_h) k = j;
        k = (k + n_fs_modes + dir) % n_fs_modes;
        CFG.fs_w = fs_modes[k][0]; CFG.fs_h = fs_modes[k][1];
        CFG.display = DM_EXCLUSIVE;
        break; }
    case MI_ASPECT: CFG.aspect = (CFG.aspect + AR_COUNT + dir) % AR_COUNT; break;
    case MI_SCALING: CFG.smooth = !CFG.smooth; break;
    case MI_INTEGER: if (!item_disabled(it)) CFG.integer = !CFG.integer; break;
    case MI_VSYNC: CFG.vsync = !CFG.vsync; break;
    case MI_VOLUME: CFG.volume += dir * 5; if (CFG.volume < 0) CFG.volume = 0; if (CFG.volume > 150) CFG.volume = 150; break;
    default: return;
    }
    apply_video();
    settings_save();
}
static void menu_activate(void) {
    int it = TAB_ITEMS[menu_tab][menu_sel];
    if (it == MI_RESUME) menu_open = 0;
    else if (it == MI_QUIT) { quit_requested = 1; menu_open = 0; }
    else menu_change(+1);
}
static void set_tab(int t) { menu_tab = (t + T_COUNT) % T_COUNT; menu_sel = 0; }
/* 0 up, 1 down, 2 left, 3 right, 4 ok, 5 back, 6 prev tab, 7 next tab */
static void menu_nav(int a) {
    int n = tab_count(menu_tab);
    int it = TAB_ITEMS[menu_tab][menu_sel];
    switch (a) {
    case 0: menu_sel = (menu_sel + n - 1) % n; break;
    case 1: menu_sel = (menu_sel + 1) % n; break;
    case 2: if (it == MI_QUIT) menu_sel--; else if (it != MI_RESUME) menu_change(-1); break;
    case 3: if (it == MI_RESUME && TAB_ITEMS[menu_tab][menu_sel + 1] == MI_QUIT) menu_sel++; else if (it != MI_QUIT) menu_change(+1); break;
    case 4: menu_activate(); break;
    case 5: menu_open = 0; break;
    case 6: set_tab(menu_tab - 1); break;
    case 7: set_tab(menu_tab + 1); break;
    }
}
/* mouse in window coordinates -> canvas */
static int to_canvas(int wx, int wy, int *cx, int *cy) {
    if (!menu_dst.w || !menu_dst.h) return 0;
    int ow, oh, ww, wh;
    SDL_GetRendererOutputSize(ren, &ow, &oh); SDL_GetWindowSize(win, &ww, &wh);
    float sx = ww ? (float)ow / ww : 1, sy = wh ? (float)oh / wh : 1;     /* high-DPI */
    *cx = (int)((wx * sx - menu_dst.x) * OVL_W / menu_dst.w);
    *cy = (int)((wy * sy - menu_dst.y) * OVL_H / menu_dst.h);
    return 1;
}
static const Hit *hit_at(int cx, int cy, int want_kind) {
    for (int k = nhits - 1; k >= 0; k--) {
        const SDL_Rect *r = &hits[k].r;
        if (cx >= r->x && cy >= r->y && cx < r->x + r->w && cy < r->y + r->h && (want_kind < 0 || hits[k].kind == want_kind)) return &hits[k];
    }
    return NULL;
}
static void menu_mouse(const SDL_Event *e) {
    int cx, cy;
    if (e->type == SDL_MOUSEMOTION) {
        if (!to_canvas(e->motion.x, e->motion.y, &cx, &cy)) return;
        const Hit *h = hit_at(cx, cy, 0);
        if (h) menu_sel = h->index;
        if ((e->motion.state & SDL_BUTTON_LMASK) && (h = hit_at(cx, cy, 4))) {
            const SDL_Rect *r = &h->r;
            CFG.volume = (cx - (r->x + 12)) * 150 / (r->w - 24);
            CFG.volume = CFG.volume < 0 ? 0 : CFG.volume > 150 ? 150 : (CFG.volume + 2) / 5 * 5;
            apply_video(); settings_save();
        }
    } else if (e->type == SDL_MOUSEBUTTONDOWN) {
        if (!to_canvas(e->button.x, e->button.y, &cx, &cy)) return;
        if (e->button.button == SDL_BUTTON_RIGHT) { menu_open = 0; return; }
        if (e->button.button != SDL_BUTTON_LEFT) return;
        const Hit *h;
        if ((h = hit_at(cx, cy, 1))) { set_tab(h->index); return; }
        if ((h = hit_at(cx, cy, 4))) {
            menu_sel = h->index;
            const SDL_Rect *r = &h->r;
            CFG.volume = (cx - (r->x + 12)) * 150 / (r->w - 24);
            CFG.volume = CFG.volume < 0 ? 0 : CFG.volume > 150 ? 150 : (CFG.volume + 2) / 5 * 5;
            apply_video(); settings_save();
            return;
        }
        if ((h = hit_at(cx, cy, 2))) { menu_sel = h->index; menu_change(-1); return; }
        if ((h = hit_at(cx, cy, 3))) { menu_sel = h->index; menu_change(+1); return; }
        if ((h = hit_at(cx, cy, 0))) { menu_sel = h->index; menu_activate(); return; }
    } else if (e->type == SDL_MOUSEWHEEL) {
        if (e->wheel.y > 0) menu_nav(3); else if (e->wheel.y < 0) menu_nav(2);
    }
}

/* small "F12: Settings" hint for the first seconds of play */
static void draw_toast(Uint32 now) {
    for (int k = 0; k < OVL_W * OVL_H; k++) ovl_px[k] = 0;
    unsigned a = now < 4000 ? 255 : (unsigned)(255 - (now - 4000) * 255 / 1500);
    const char *msg = pads_connected() ? "F12 or PS button:  Settings" : "Press F12 for Settings";
    int w = text_w(&F_SMALL, msg) + 36;
    rrect(OVL_W - w - 24, 24, w, 40, 10, ((a * 200 / 255) << 24) | 0x0A1430u);
    rrect(OVL_W - w - 24, 24, 4, 40, 2, (a << 24) | 0xD4A020u);
    text(&F_SMALL, OVL_W - w - 24 + 20, 32, msg, 0xF0E0C0, a);
}

void fe_present(const uint32_t *px) {
    if (px) memcpy(last_px, px, sizeof last_px);
    if (!ren) return;
    int W, H;
    SDL_GetRendererOutputSize(ren, &W, &H);
    SDL_UpdateTexture(tex, NULL, last_px, 256 * 4);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_Rect r = game_rect(W, H);
    SDL_RenderCopy(ren, tex, NULL, &r);
    static Uint32 t_start;
    if (!t_start) t_start = SDL_GetTicks();
    Uint32 since = SDL_GetTicks() - t_start;
    if (menu_open || since < 5500) {
        if (menu_open) draw_menu(); else draw_toast(since);
        SDL_UpdateTexture(ovl, NULL, ovl_px, OVL_W * 4);
        int w = W, h = W * OVL_H / OVL_W;
        if (h > H) { h = H; w = H * OVL_W / OVL_H; }
        menu_dst = (SDL_Rect){(W - w) / 2, (H - h) / 2, w, h};
        if (menu_open) {                       /* dim the whole screen, not just the canvas */
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 120);
            SDL_RenderFillRect(ren, NULL);
        }
        SDL_RenderCopy(ren, ovl, NULL, &menu_dst);
    }
    {   /* debug: MK1_WINSHOT=/dir saves what the window shows, every 35 presents */
        static const char *dir; static int init, n;
        if (!init) { init = 1; dir = getenv("SMB3_WINSHOT"); }
        if (dir && (++n % 35) == 0) {
            uint32_t *buf = malloc((size_t)W * H * 4);
            if (buf && !SDL_RenderReadPixels(ren, NULL, SDL_PIXELFORMAT_ARGB8888, buf, W * 4)) {
                char nm[600]; snprintf(nm, sizeof nm, "%s/win_%05d.ppm", dir, n);
                FILE *f = fopen(nm, "wb");
                if (f) { fprintf(f, "P6\n%d %d\n255\n", W, H);
                    for (int k = 0; k < W * H; k++) { uint8_t c[3] = {(uint8_t)(buf[k] >> 16), (uint8_t)(buf[k] >> 8), (uint8_t)buf[k]}; fwrite(c, 1, 3, f); }
                    fclose(f); }
            }
            free(buf);
        }
    }
    SDL_RenderPresent(ren);
}

/* ---------------------------------------------------------------- input */
/* NES pad bits: A B Select Start Up Down Left Right */
enum { B_A, B_B, B_SELECT, B_START, B_UP, B_DOWN, B_LEFT, B_RIGHT, B_N };
static int held[2][B_N];          /* how many host inputs hold each pad button */
static void sync_pad(int p) {
    uint8_t v = 0;
    for (int b = 0; b < B_N; b++) if (held[p][b]) v |= (uint8_t)(1 << b);
    if ((v & 0x30) == 0x30) v &= ~0x30;          /* the game misbehaves with opposite directions */
    if ((v & 0xC0) == 0xC0) v &= ~0xC0;
    pad_state[p] = v;
}
static void press(int player, int b, int down) {
    int *h = &held[player][b];
    if (down) (*h)++; else if (*h > 0) (*h)--;
    sync_pad(player);
}
static int keys_down[SDL_NUM_SCANCODES];
/* keyboard: player 1 on WASD + J/K, player 2 on the arrows + numpad/right side */
static int kb_key(SDL_Scancode s, int down) {
    if (s < 0 || s >= SDL_NUM_SCANCODES) return 0;
    int p = -1, b = -1;
    switch (s) {
    case SDL_SCANCODE_W: p = 0; b = B_UP; break;
    case SDL_SCANCODE_S: p = 0; b = B_DOWN; break;
    case SDL_SCANCODE_A: p = 0; b = B_LEFT; break;
    case SDL_SCANCODE_D: p = 0; b = B_RIGHT; break;
    case SDL_SCANCODE_K: case SDL_SCANCODE_SPACE: p = 0; b = B_A; break;      /* jump */
    case SDL_SCANCODE_J: case SDL_SCANCODE_LSHIFT: p = 0; b = B_B; break;     /* run / fire */
    case SDL_SCANCODE_RETURN: p = 0; b = B_START; break;
    case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_TAB: p = 0; b = B_SELECT; break;
    case SDL_SCANCODE_UP: p = 1; b = B_UP; break;
    case SDL_SCANCODE_DOWN: p = 1; b = B_DOWN; break;
    case SDL_SCANCODE_LEFT: p = 1; b = B_LEFT; break;
    case SDL_SCANCODE_RIGHT: p = 1; b = B_RIGHT; break;
    case SDL_SCANCODE_KP_2: case SDL_SCANCODE_RCTRL: p = 1; b = B_A; break;
    case SDL_SCANCODE_KP_1: case SDL_SCANCODE_RSHIFT: p = 1; b = B_B; break;
    case SDL_SCANCODE_KP_ENTER: p = 1; b = B_START; break;
    case SDL_SCANCODE_KP_PERIOD: p = 1; b = B_SELECT; break;
    default: return 0;
    }
    if (down == keys_down[s]) return 1;            /* ignore key repeat */
    keys_down[s] = down;
    press(p, b, down);
    return 1;
}

/* controllers: first pad = player 1, second pad = player 2 */
static SDL_GameController *pads[2];
static SDL_JoystickID pad_id[2] = {-1, -1};
static int axis_state[2][4];
static int trig_state[2][2];

static int pad_player(SDL_JoystickID id) {
    for (int k = 0; k < 2; k++) if (pads[k] && pad_id[k] == id) return k;
    return -1;
}
static void pad_added(int index) {
    for (int k = 0; k < 2; k++) if (!pads[k]) {
        pads[k] = SDL_GameControllerOpen(index);
        if (pads[k]) pad_id[k] = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[k]));
        return;
    }
}
static void release_all(int p) {
    for (int b = 0; b < B_N; b++) held[p][b] = 0;
    sync_pad(p);
}
static void pad_removed(SDL_JoystickID id) {
    for (int k = 0; k < 2; k++) if (pads[k] && pad_id[k] == id) {
        release_all(k);
        memset(axis_state[k], 0, sizeof axis_state[k]); memset(trig_state[k], 0, sizeof trig_state[k]);
        SDL_GameControllerClose(pads[k]); pads[k] = NULL; pad_id[k] = -1;
    }
}
static void pad_button(SDL_JoystickID id, int button, int down) {
    int p = pad_player(id);
    if (p < 0) return;
    if (menu_open) {
        if (!down) return;
        switch (button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: menu_nav(0); break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: menu_nav(1); break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: menu_nav(2); break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: menu_nav(3); break;
        case SDL_CONTROLLER_BUTTON_A: menu_nav(4); break;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: menu_nav(6); break;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: menu_nav(7); break;
        case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_GUIDE: case SDL_CONTROLLER_BUTTON_TOUCHPAD: menu_nav(5); break;
        }
        return;
    }
    int b = -1;
    switch (button) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP: b = B_UP; break;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: b = B_DOWN; break;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: b = B_LEFT; break;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: b = B_RIGHT; break;
    case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_B: b = B_A; break;        /* Cross / Circle: jump */
    case SDL_CONTROLLER_BUTTON_X: case SDL_CONTROLLER_BUTTON_Y: b = B_B; break;        /* Square / Triangle: run, fire */
    case SDL_CONTROLLER_BUTTON_START: b = B_START; break;                              /* Options */
    case SDL_CONTROLLER_BUTTON_BACK: b = B_SELECT; break;                              /* Share */
    case SDL_CONTROLLER_BUTTON_GUIDE: case SDL_CONTROLLER_BUTTON_TOUCHPAD:
        if (down) menu_open = 1; return;
    }
    if (b >= 0) press(p, b, down);
}
static void pad_axis(SDL_JoystickID id, int axis, int value) {
    int p = pad_player(id);
    if (p < 0) return;
    const int DZ = 14000;
    if (axis == SDL_CONTROLLER_AXIS_LEFTX || axis == SDL_CONTROLLER_AXIS_LEFTY) {
        int neg = value < -DZ, pos = value > DZ;
        int bn = axis == SDL_CONTROLLER_AXIS_LEFTX ? B_LEFT : B_UP, bp = axis == SDL_CONTROLLER_AXIS_LEFTX ? B_RIGHT : B_DOWN;
        int *sn = &axis_state[p][axis == SDL_CONTROLLER_AXIS_LEFTX ? 0 : 2], *sp = &axis_state[p][axis == SDL_CONTROLLER_AXIS_LEFTX ? 1 : 3];
        if (menu_open) {
            if (neg && !*sn) menu_nav(axis == SDL_CONTROLLER_AXIS_LEFTX ? 2 : 0);
            if (pos && !*sp) menu_nav(axis == SDL_CONTROLLER_AXIS_LEFTX ? 3 : 1);
            *sn = neg; *sp = pos;
            return;
        }
        if (neg != *sn) { *sn = neg; press(p, bn, neg); }
        if (pos != *sp) { *sp = pos; press(p, bp, pos); }
    } else if (axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT || axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) {
        int t = axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT ? 0 : 1;
        int on = value > 12000;
        if (menu_open) { trig_state[p][t] = on; return; }
        if (on != trig_state[p][t]) { trig_state[p][t] = on; press(p, B_B, on); }     /* R2 / L2: run */
    }
}

/* returns 1 if the key was handled by the frontend */
int fe_host_key(SDL_Scancode s, SDL_Keycode sym, int mod, int down) {
    if (down && sym == SDLK_RETURN && (mod & KMOD_ALT)) {
        CFG.display = CFG.display == DM_WINDOW ? DM_BORDERLESS : DM_WINDOW;
        apply_video(); settings_save();
        return 1;
    }
    if (s == SDL_SCANCODE_F12) {
        if (down) menu_open = !menu_open;
        return 1;
    }
    if (menu_open) {
        if (!down) return 1;
        switch (s) {
        case SDL_SCANCODE_UP: case SDL_SCANCODE_W: menu_nav(0); break;
        case SDL_SCANCODE_DOWN: case SDL_SCANCODE_S: menu_nav(1); break;
        case SDL_SCANCODE_LEFT: case SDL_SCANCODE_A: menu_nav(2); break;
        case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_D: menu_nav(3); break;
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_KP_ENTER: menu_nav(4); break;
        case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE: menu_nav(5); break;
        case SDL_SCANCODE_Q: case SDL_SCANCODE_PAGEUP: menu_nav(6); break;
        case SDL_SCANCODE_E: case SDL_SCANCODE_PAGEDOWN: case SDL_SCANCODE_TAB: menu_nav(7); break;
        default: break;
        }
        return 1;
    }
    return kb_key(s, down);
}

static int pads_connected(void) { return pads[0] || pads[1]; }
void fe_event(const SDL_Event *e) {
    if (menu_open && (e->type == SDL_MOUSEMOTION || e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEWHEEL)) { menu_mouse(e); return; }
    switch (e->type) {
    case SDL_CONTROLLERDEVICEADDED: pad_added(e->cdevice.which); break;
    case SDL_CONTROLLERDEVICEREMOVED: pad_removed(e->cdevice.which); break;
    case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP:
        pad_button(e->cbutton.which, e->cbutton.button, e->type == SDL_CONTROLLERBUTTONDOWN); break;
    case SDL_CONTROLLERAXISMOTION: pad_axis(e->caxis.which, e->caxis.axis, e->caxis.value); break;
    case SDL_WINDOWEVENT:
        if (e->window.event == SDL_WINDOWEVENT_FOCUS_LOST) {    /* release everything held */
            memset(keys_down, 0, sizeof keys_down);
            for (int p = 0; p < 2; p++) release_all(p);
        }
        if (e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED && CFG.display == DM_WINDOW) {
            int w, h; SDL_GetWindowSize(win, &w, &h); CFG.win_w = w; CFG.win_h = h; settings_save();
        }
        break;
    }
}

int fe_menu_open(void) { return menu_open; }
int fe_quit_requested(void) { return quit_requested; }
void fe_shutdown(void) { settings_save(); }
