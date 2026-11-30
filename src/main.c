/* Super Mario Bros. 3 - native recompilation: program entry, ROM loading,
 * frame pacing and audio output. */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nes.h"
#include "frontend.h"
#include "palette.h"
#ifdef _WIN32
#include <windows.h>
#endif

static float volume = 1.0f;
void audio_set_volume(float v) { volume = v; }

static void fatal(const char *msg) {
    fprintf(stderr, "%s\n", msg);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Super Mario Bros. 3", msg, NULL);
    exit(1);
}

static uint8_t *read_file(const char *path, long *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); *size = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc((size_t)*size);
    if (p && fread(p, 1, (size_t)*size, f) != (size_t)*size) { free(p); p = NULL; }
    fclose(f);
    return p;
}

/* the ROM is the user's own file, next to the exe: first .nes that is an MMC3 cartridge */
static uint8_t *find_rom(const char *dir, long *size) {
    static const char *names[] = {"Super Mario Bros. 3.nes", "Super Mario Bros. 3 (USA).nes", "Super Mario Bros. 3 (USA) (Rev 1).nes", "smb3.nes", NULL};
    char path[2048];
    for (int k = 0; names[k]; k++) {
        snprintf(path, sizeof path, "%s%s", dir, names[k]);
        uint8_t *p = read_file(path, size);
        if (p && nes_load(p, *size)) return p;
        free(p);
    }
#ifdef _WIN32
    {
        WIN32_FIND_DATAA fd;
        snprintf(path, sizeof path, "%s*.nes", dir);
        HANDLE h = FindFirstFileA(path, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                char full[2048];
                snprintf(full, sizeof full, "%s%s", dir, fd.cFileName);
                uint8_t *p = read_file(full, size);
                if (p && nes_load(p, *size)) { FindClose(h); return p; }
                free(p);
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        }
    }
#else
    {
        char cmd[2200];
        snprintf(cmd, sizeof cmd, "ls \"%s\" 2>/dev/null", dir[0] ? dir : ".");
        FILE *ls = popen(cmd, "r");
        char line[1024];
        while (ls && fgets(line, sizeof line, ls)) {
            line[strcspn(line, "\r\n")] = 0;
            size_t n = strlen(line);
            if (n < 4 || strcasecmp(line + n - 4, ".nes")) continue;
            snprintf(path, sizeof path, "%s%s", dir, line);
            uint8_t *p = read_file(path, size);
            if (p && nes_load(p, *size)) { pclose(ls); return p; }
            free(p);
        }
        if (ls) pclose(ls);
    }
#endif
    return NULL;
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    if (SDL_Init(SDL_INIT_TIMER | SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER) != 0) fatal(SDL_GetError());
    char dir[1024] = "";
    {
        const char *env = getenv("SMB3_DIR");
        if (env) snprintf(dir, sizeof dir, "%s/", env);
        else { char *b = SDL_GetBasePath(); if (b) { snprintf(dir, sizeof dir, "%s", b); SDL_free(b); } }
    }
    long rom_size = 0;
    uint8_t *rom = find_rom(dir, &rom_size);
    if (!rom) fatal("Could not find the Super Mario Bros. 3 ROM.\n\nPut your own copy of the game's .nes file in the same folder as this program.");
    nes_reset();

    if (!fe_init(dir)) fatal(SDL_GetError());

    SDL_AudioDeviceID dev = 0;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec want = {0}, got;
        want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
        dev = SDL_OpenAudioDevice(NULL, 0, &want, &got, 0);
        if (dev) SDL_PauseAudioDevice(dev, 0);
    }

    static uint32_t rgb[256 * 224];
    static int16_t snd[16384];
    long quit_after = getenv("SMB3_QUIT") ? atol(getenv("SMB3_QUIT")) : 0;
    long frames = 0;
    const double frame_ms = 1000.0 / 60.0988;
    double next = SDL_GetTicks();
    int running = 1;
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) running = 0;
            else if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP)
                fe_host_key(e.key.keysym.scancode, e.key.keysym.sym, e.key.keysym.mod, e.type == SDL_KEYDOWN);
            else fe_event(&e);
        }
        if (fe_quit_requested()) running = 0;
        if (fe_menu_open()) {
            if (dev) SDL_ClearQueuedAudio(dev);
            fe_present(NULL);
            SDL_Delay(15);
            next = SDL_GetTicks();
            continue;
        }
        /* pacing: keep ~3 frames of audio queued; without audio, use the clock */
        int run = 0;
        if (dev) {
            Uint32 q = SDL_GetQueuedAudioSize(dev);
            run = q < 735 * 4 * 3;
            if (q > 735 * 4 * 8) SDL_ClearQueuedAudio(dev);        /* fell far behind: resync */
        } else {
            double now = SDL_GetTicks();
            if (now >= next) { run = 1; next += frame_ms; if (now - next > 100) next = now; }
        }
        if (!run) { SDL_Delay(1); continue; }
        nes_run_frame();
        frames++;
        int n = apu_take_samples(snd, 16384);
        if (dev && n) {
            if (volume != 1.0f) for (int k = 0; k < n; k++) {
                int v = (int)(snd[k] * volume);
                snd[k] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            }
            SDL_QueueAudio(dev, snd, (Uint32)n * 2);
        }
        for (int y = 0; y < 224; y++)
            for (int x = 0; x < 256; x++) rgb[y * 256 + x] = 0xFF000000u | NES_PAL[nes_frame[y + 8][x] & 63];
        fe_present(rgb);
        if (quit_after && frames >= quit_after) running = 0;
        {   /* test hook: SMB3_KEYS=frame:scancode:down,... injects key events */
            static const char *keys; static int init;
            if (!init) { init = 1; keys = getenv("SMB3_KEYS"); }
            for (const char *k = keys; k && *k; ) {
                long f = strtol(k, (char **)&k, 10); if (*k != ':') break; k++;
                long sc = strtol(k, (char **)&k, 10); if (*k != ':') break; k++;
                long dn = strtol(k, (char **)&k, 10);
                if (f == frames) fe_host_key((SDL_Scancode)sc, sc == SDL_SCANCODE_F12 ? SDLK_F12 : 0, 0, (int)dn);
                if (*k == ',') k++; else break;
            }
        }
    }
    fe_shutdown();
    if (getenv("SMB3_STATS")) fprintf(stderr, "frames %ld native %llu interp %llu\n", frames,
                                      (unsigned long long)native_insns, (unsigned long long)interp_insns);
    SDL_Quit();
    free(rom);
    return 0;
}
