/* Background music for the setup screens: a tiny step sequencer + synth.
 * Both tunes are original compositions written for these installers. */
#include <math.h>

typedef struct {
    const char *name;
    int bpm, bars;
    const char *chords;          /* one chord per bar, space separated: C Am F G Bb C#m ... */
    const char *lead[32];        /* 16 tokens per bar: note (C5, Bb4, F#5), '-' hold, '.' rest */
    const char *drums[4];        /* 16 tokens per bar pattern: k kick, s snare, h hat, t tom, . none */
    const char *drum_order;      /* which drum pattern each bar uses, e.g. "0001..." */
    int style;                   /* 0 chiptune, 1 dark synth */
} Song;

#ifdef GAME_SMB3
static const Song SONG = {
    "Sunny Steps", 150, 16,
    "C Am F G C Am F C F G Em Am Dm G C G",
    {"E5 - G5 - C6 - - - B5 - G5 - E5 - - -", "A5 - - - G5 - E5 - C5 - - - E5 - - -",
     "F5 - A5 - C6 - A5 - G5 - F5 - A5 - - -", "G5 - - - D5 - G5 - B5 - - - . . . .",
     "E5 - G5 - C6 - - - D6 - C6 - B5 - G5 -", "A5 - - - C6 - B5 - A5 - G5 - E5 - - -",
     "F5 - A5 - C6 - - - B5 - - - D6 - - -", "C6 - - - - - - - . . . . G5 - - -",
     "A5 - - - C6 - A5 - F5 - - - A5 - C6 -", "B5 - - - D6 - B5 - G5 - - - . . . .",
     "G5 - - - B5 - G5 - E5 - G5 - B5 - - -", "C6 - - - B5 - A5 - E5 - - - . . . .",
     "F5 - A5 - D6 - - - C6 - A5 - F5 - - -", "G5 - B5 - D6 - - - F6 - - - D6 - B5 -",
     "E6 - - - D6 - C6 - G5 - - - E5 - G5 -", "D6 - - - - - - - B5 - - - G5 - - -"},
    {"k . h . s . h . k . h k s . h .", "k . h . s . h . k . s . s s s s", "k . . . . . . . k . . . . . . .", ""},
    "0000000100000001", 0};
#else
static const Song SONG = {
    "Stone Courtyard", 96, 16,
    "Dm Dm Bb A Dm Dm Gm A Bb C Dm Dm Gm A Dm A",
    {"D5 - - - - - - - A4 - - - - - - -", "F5 - - - E5 - - - D5 - - - - - - -",
     "D5 - - - F5 - - - Bb5 - - - A5 - - -", "A5 - - - - - - - E5 - C#5 - - - - -",
     "D6 - - - C6 - A5 - - - F5 - - - - -", "E5 - F5 - G5 - A5 - - - - - - - - -",
     "Bb5 - - - A5 - G5 - - - D5 - - - - -", "C#6 - - - - - - - A5 - - - E5 - - -",
     "F5 - - - - - D5 - F5 - - - Bb5 - - -", "C6 - - - - - G5 - E5 - - - G5 - - -",
     "A5 - - - F5 - - - D5 - - - F5 - A5 -", "D6 - - - - - - - - - - - . . . .",
     "G5 - - - Bb5 - - - D6 - - - C6 - Bb5 -", "A5 - - - - - - - C#6 - - - E6 - - -",
     "F6 - - - E6 - D6 - A5 - - - F5 - - -", "E5 - - - - - - - C#5 - - - A4 - - -"},
    {"k . . . t . . . k . . . t . . .", "k . . k t . . . k . k . t . s .", "k . . k t . . . k . k . t t s s", ""},
    "0000111211121112", 1};
#endif

#define SR 44100
#define MAXSTEP (32 * 16)
static int lead_note[MAXSTEP], chord_root[32], chord_minor[32];
static char drum_at[MAXSTEP];
static int step_samples, total_steps;

static int parse_note(const char *t) {     /* "C#5" -> MIDI number, -1 rest, -2 hold */
    if (t[0] == '-') return -2;
    if (t[0] == '.') return -1;
    static const int base[7] = {9, 11, 0, 2, 4, 5, 7};   /* A B C D E F G */
    int n = base[t[0] - 'A'], i = 1;
    if (t[i] == '#') { n++; i++; } else if (t[i] == 'b') { n--; i++; }
    return n + 12 * (atoi(t + i) + 1);
}
static void music_build(void) {
    step_samples = SR * 60 / SONG.bpm / 4;
    total_steps = SONG.bars * 16;
    const char *c = SONG.chords;
    for (int b = 0; b < SONG.bars; b++) {
        while (*c == ' ') c++;
        static const int base[7] = {9, 11, 0, 2, 4, 5, 7};
        int r = base[*c - 'A']; c++;
        if (*c == '#') { r++; c++; } else if (*c == 'b') { r--; c++; }
        chord_minor[b] = *c == 'm'; if (*c == 'm') c++;
        chord_root[b] = (r + 12) % 12;
        const char *t = SONG.lead[b];
        for (int s = 0; s < 16; s++) {
            while (*t == ' ') t++;
            char tok[8]; int k = 0;
            while (*t && *t != ' ' && k < 7) tok[k++] = *t++;
            tok[k] = 0;
            lead_note[b * 16 + s] = k ? parse_note(tok) : -1;
        }
        const char *d = SONG.drums[SONG.drum_order[b] - '0'];
        for (int s = 0; s < 16; s++) {
            while (*d == ' ') d++;
            drum_at[b * 16 + s] = *d ? *d : '.';
            if (*d) d++;
        }
    }
}
static float mtof(int n) { return 440.0f * powf(2.0f, (n - 69) / 12.0f); }

/* synth state */
static double ph_lead, ph_harm, ph_bass, ph_pad[3], vib;
static float env_lead, env_harm, env_bass, lp_bass, lp_pad, lp_lead;
static int cur_lead = -1, cur_harm = -1, cur_bass = -1;
static float drum_t[4] = {9, 9, 9, 9};
static uint32_t noise = 0x12345;
static long sample_pos;
static float master = 0, master_target = 0.20f;
static int music_on = 1;
static SDL_AudioDeviceID music_dev;

static float nz(void) { noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5; return (int32_t)noise / 2147483648.0f; }
static float sq(double ph, float duty) { return (ph - floor(ph)) < duty ? 1.0f : -1.0f; }
static float tri(double ph) { double f = ph - floor(ph); return (float)(f < 0.5 ? 4 * f - 1 : 3 - 4 * f); }
static float saw(double ph) { return (float)(2 * (ph - floor(ph)) - 1); }

static float chord_tone(int bar, int which, int octave) {   /* which: 0 root, 1 third, 2 fifth */
    int iv = which == 0 ? 0 : which == 1 ? (chord_minor[bar] ? 3 : 4) : 7;
    return mtof(chord_root[bar] + iv + 12 * (octave + 1));
}

static void synth(float *out, int n) {
    for (int i = 0; i < n; i++, sample_pos++) {
        long step = (sample_pos / step_samples) % total_steps;
        int bar = (int)(step / 16), s16 = (int)(step % 16);
        int new_step = sample_pos % step_samples == 0;
        float t_in_step = (float)(sample_pos % step_samples) / SR;
        if (new_step) {
            int ln = lead_note[step];
            if (ln >= 0) { cur_lead = ln; env_lead = 1.0f; }
            else if (ln == -1) cur_lead = -1;
            char d = drum_at[step];
            if (d == 'k') drum_t[0] = 0; else if (d == 's') drum_t[1] = 0; else if (d == 'h') drum_t[2] = 0; else if (d == 't') drum_t[3] = 0;
            if (SONG.style == 0) {
                static const int arp[4] = {0, 1, 2, 1};
                if (s16 % 2 == 0) { cur_harm = s16 / 2; env_harm = 1.0f; }
                static const int bpat[16] = {0, -1, 12, -1, 7, -1, 12, -1, 0, -1, 12, -1, 7, -1, 12, -1};
                if (bpat[s16] >= 0) { cur_bass = chord_root[bar] + 36 + bpat[s16] + (bpat[s16] == 7 ? 0 : 0); env_bass = 1.0f; }
                (void)arp;
            } else {
                static const int bpat[16] = {0, -2, -1, 0, 0, -2, -1, 0, 0, -2, -1, 0, 12, -2, 10, -2};
                if (bpat[s16] >= 0) { cur_bass = chord_root[bar] + 36 + bpat[s16]; env_bass = 1.0f; }
                else if (bpat[s16] == -1) env_bass *= 0.3f;
            }
        }
        float v = 0;
        vib += 5.5 / SR;
        if (SONG.style == 0) {
            /* lead: 25% pulse, plucky decay to a sustain */
            if (cur_lead >= 0) {
                ph_lead += mtof(cur_lead) * (1 + 0.004 * sin(vib * 6.283)) / SR;
                env_lead = env_lead * 0.99993f; float e = 0.35f + 0.65f * env_lead;
                v += 0.16f * e * sq(ph_lead, 0.25f);
            }
            /* harmony: 8th-note chord arpeggio on a 50% pulse, quiet */
            if (cur_harm >= 0) {
                static const int arp[8] = {0, 1, 2, 1, 0, 1, 2, 1};
                ph_harm += chord_tone(bar, arp[cur_harm & 7], 4) / SR;
                env_harm *= 0.99985f;
                v += 0.06f * env_harm * sq(ph_harm, 0.5f);
            }
            /* bass: triangle */
            if (cur_bass >= 0) { ph_bass += mtof(cur_bass) / SR; env_bass *= 0.99995f; v += 0.22f * (0.5f + 0.5f * env_bass) * tri(ph_bass); }
            /* drums: noise based, like a console */
            if (drum_t[0] < 0.12f) { float f = 120 * expf(-drum_t[0] * 40); static double kp; kp += f / SR; v += 0.30f * expf(-drum_t[0] * 30) * tri(kp); }
            if (drum_t[1] < 0.15f) v += 0.14f * expf(-drum_t[1] * 28) * nz();
            if (drum_t[2] < 0.04f) v += 0.05f * expf(-drum_t[2] * 90) * (noise & 1 ? 1 : -1) * (nz() > 0 ? 1.0f : -1.0f);
        } else {
            /* pad: three detuned saws through a slow low-pass, swelling each bar */
            float bar_t = (float)((sample_pos % ((long)step_samples * 16))) / (float)(step_samples * 16);
            float swell = 0.55f + 0.45f * sinf(bar_t * 3.14159f);
            float pad = 0;
            for (int k = 0; k < 3; k++) { ph_pad[k] += chord_tone(bar, k, 3) * (1 + (k - 1) * 0.003) / SR; pad += saw(ph_pad[k]) + saw(ph_pad[k] * 1.004); }
            lp_pad += (pad - lp_pad) * 0.035f;
            v += 0.045f * swell * lp_pad;
            /* bass: filtered saw, gallop rhythm */
            if (cur_bass >= 0) {
                ph_bass += mtof(cur_bass) / SR; env_bass *= 0.99990f;
                float raw = saw(ph_bass) + 0.5f * sq(ph_bass * 0.5, 0.5f);
                lp_bass += (raw - lp_bass) * (0.04f + 0.10f * env_bass);
                v += 0.20f * (0.35f + 0.65f * env_bass) * lp_bass;
            }
            /* lead: hollow square with vibrato, soft attack, through a low-pass */
            if (cur_lead >= 0) {
                float vibd = t_in_step > 0.05f ? 0.006f : 0.0f;
                ph_lead += mtof(cur_lead) * (1 + vibd * sin(vib * 6.283)) / SR;
                float raw = 0.6f * sq(ph_lead, 0.5f) + 0.4f * tri(ph_lead * 2);
                lp_lead += (raw - lp_lead) * 0.12f;
                env_lead = env_lead * 0.99997f;
                v += 0.10f * (0.45f + 0.55f * env_lead) * lp_lead;
            }
            /* percussion: deep kick, big tom, gated snare */
            if (drum_t[0] < 0.35f) { float f = 55 + 90 * expf(-drum_t[0] * 30); static double kp; kp += f / SR; v += 0.42f * expf(-drum_t[0] * 9) * sinf((float)(kp * 6.283)); }
            if (drum_t[3] < 0.5f) { float f = 70 + 40 * expf(-drum_t[3] * 12); static double tp; tp += f / SR; v += 0.30f * expf(-drum_t[3] * 6) * sinf((float)(tp * 6.283)) + 0.03f * expf(-drum_t[3] * 30) * nz(); }
            if (drum_t[1] < 0.2f) v += 0.12f * expf(-drum_t[1] * 18) * nz();
        }
        for (int k = 0; k < 4; k++) drum_t[k] += 1.0f / SR;
        master += (master_target * music_on - master) * 0.00003f;     /* slow fade in / out */
        float o = v * master * 2.2f;
        o = o > 1 ? 1 : o < -1 ? -1 : o;
        out[2 * i] = o; out[2 * i + 1] = o;
    }
}
static void SDLCALL music_cb(void *u, Uint8 *stream, int len) { (void)u; synth((float *)stream, len / 8); }
static void music_start(void) {
    music_build();
    if (getenv("SETUP_NOMUSIC")) return;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) return;
    SDL_AudioSpec want = {0}, got;
    want.freq = SR; want.format = AUDIO_F32SYS; want.channels = 2; want.samples = 2048; want.callback = music_cb;
    music_dev = SDL_OpenAudioDevice(NULL, 0, &want, &got, 0);
    if (music_dev) SDL_PauseAudioDevice(music_dev, 0);
}
static void music_toggle(void) {
    if (music_dev) SDL_LockAudioDevice(music_dev);
    music_on ^= 1;
    if (music_dev) SDL_UnlockAudioDevice(music_dev);
}
static void music_stop(void) { if (music_dev) { SDL_CloseAudioDevice(music_dev); music_dev = 0; } }
