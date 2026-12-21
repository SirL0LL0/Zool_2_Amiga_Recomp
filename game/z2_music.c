/* z2_music.c - a ProTracker module player (M.K., 4 channels, 31 samples), to have music and sound effects together
 * on the floppy versions ("MUSIC AND FX" in the options, as on the CD32).
 *
 * On the floppies Zool 2 plays either its music or its effects on Paula's 4 channels.  The world's module is loaded
 * at MUSIC_AD anyway (also in effects mode): the game stays in effects mode and this player, in C, plays the module,
 * added to Paula's output (amiga_paula.c, g_amiga_audio_extra).
 *
 * Timing as on the Amiga with the CIA: one tick every 2.5/BPM seconds (125 BPM = 50 a second), "speed" ticks per row.
 * PAL periods (clock 3,546,895 Hz), channels 0 and 3 on the left, 1 and 2 on the right.  Effects: ProTracker's 0-F and
 * E0-EF (except E0, the filter, and E8).  Inherited from the Zool 1 port. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define FREQ        48000
#define CLOCK_PAL   3546895.0

typedef struct { const int8_t *data; uint32_t len, loop, loop_len; int fine, vol; } sample_t;

typedef struct {
    const sample_t *c;
    double pos, step;
    int period, vol, fine;
    int note_period;                 /* the note's period (for arpeggio and vibrato) */
    int porta_target, porta_speed;        /* 3xx */
    int vib_pos, vib_speed, vib_depth;   /* 4xy */
    int trem_pos, trem_speed, trem_depth;
    int loop_row, loop_count;        /* E6x */
    int delay, cut;              /* EDx, ECx */
    int eff, par;
    int offset;
    int pending_note, pending_sample;     /* for EDx */
    int trem_vol;
} channel_t;

static uint8_t *s_mod;
static size_t s_n;
static sample_t s_samples[32];
static channel_t s_ch[4];
static int s_orders, s_max_pattern, s_active;
static int s_order, s_row, s_tick, s_speed, s_bpm;
static int s_jump_order, s_jump_row, s_pattern_delay;
static double s_samples_per_tick, s_rest;
static int s_paused;                     /* held where it is */
static int s_volume = 75;              /* percent of Paula's level, not to cover the effects */

/* ProTracker's vibrato table (0-255, half a wave) */
static const uint8_t s_vib[32] = {
    0, 24, 49, 74, 97, 120, 141, 161, 180, 197, 212, 224, 235, 244, 250, 253,
    255, 253, 250, 244, 235, 224, 212, 197, 180, 161, 141, 120, 97, 74, 49, 24 };

/* ProTracker's periods for finetune 0 (C-1 .. B-3) */
static const int s_periods[36] = {
    856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453,
    428, 404, 381, 360, 339, 320, 302, 285, 269, 254, 240, 226,
    214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113 };

static int fine_period(int period, int fine) {
    if (!fine || period <= 0) return period;
    /* finetune -8..7 = eighths of a semitone */
    return (int)lround(period * pow(2.0, -fine / 96.0));
}

static int period_index(int period) {
    int best = 0;
    for (int i = 1; i < 36; i++) if (abs(s_periods[i] - period) < abs(s_periods[best] - period)) best = i;
    return best;
}

static void set_step(channel_t *c, int period) {
    if (period < 28) period = 28;
    c->step = CLOCK_PAL / period / FREQ;
}

void z2_music_stop(void) { s_active = 0; free(s_mod); s_mod = NULL; }
int z2_music_active(void) { return s_active; }
void z2_music_volume(int percent) { s_volume = percent; }

/* 1 = a valid module, started (the data are copied) */
void z2_music_restart(void);
int z2_music_start(const uint8_t *mod, size_t n) {
    z2_music_stop();
    if (n < 1084 || memcmp(mod + 1080, "M.K.", 4)) return 0;
    s_mod = malloc(n);
    if (!s_mod) return 0;
    memcpy(s_mod, mod, n);
    s_n = n;
    s_orders = s_mod[950];
    if (s_orders < 1 || s_orders > 128) { z2_music_stop(); return 0; }
    s_max_pattern = 0;
    for (int i = 0; i < 128; i++) if (s_mod[952 + i] > s_max_pattern) s_max_pattern = s_mod[952 + i];
    size_t data = 1084 + (size_t)(s_max_pattern + 1) * 1024;
    memset(s_samples, 0, sizeof s_samples);
    for (int i = 1; i <= 31; i++) {
        const uint8_t *h = s_mod + 20 + 30 * (i - 1);
        sample_t *c = &s_samples[i];
        c->len = (uint32_t)(h[22] << 8 | h[23]) * 2;
        c->fine = (h[24] & 15) >= 8 ? (h[24] & 15) - 16 : (h[24] & 15);
        c->vol = h[25] > 64 ? 64 : h[25];
        c->loop = (uint32_t)(h[26] << 8 | h[27]) * 2;
        c->loop_len = (uint32_t)(h[28] << 8 | h[29]) * 2;
        if (data + c->len > n) c->len = data < n ? (uint32_t)(n - data) : 0;
        c->data = (const int8_t *)(s_mod + data);
        if (c->loop + c->loop_len > c->len) c->loop_len = c->loop < c->len ? c->len - c->loop : 0;
        data += (size_t)(h[22] << 8 | h[23]) * 2;
    }
    z2_music_restart();
    s_active = 1;
    return 1;
}

/* the tune from the start */
void z2_music_restart(void) {
    memset(s_ch, 0, sizeof s_ch);
    s_order = s_row = 0;
    s_tick = 0;
    s_speed = 6;
    s_bpm = 125;
    s_jump_order = s_jump_row = -1;
    s_pattern_delay = 0;
    s_samples_per_tick = FREQ * 2.5 / s_bpm;
    s_rest = 0;
}

void z2_music_pause(int on) { s_paused = on; }

static void note_on(channel_t *ch, int smp, int period, int eff, int par) {
    if (smp) {
        ch->c = &s_samples[smp];
        ch->vol = ch->c->vol;
        ch->fine = ch->c->fine;
    }
    if (period && eff != 3 && eff != 5) {
        if (eff == 0xE && (par >> 4) == 5) ch->fine = (par & 15) >= 8 ? (par & 15) - 16 : (par & 15);
        ch->note_period = fine_period(period, ch->fine);
        ch->period = ch->note_period;
        ch->pos = 0;
        if (eff == 9) {
            if (par) ch->offset = par;
            ch->pos = ch->offset * 256.0;
        }
        if (!(ch->vib_speed & 0x80)) ch->vib_pos = 0;
        ch->trem_pos = 0;
    } else if (period) {
        ch->porta_target = fine_period(period, ch->fine);
    }
}

static void row(void) {
    const uint8_t *p = s_mod + 1084 + (size_t)s_mod[952 + s_order] * 1024 + (size_t)s_row * 16;
    for (int n = 0; n < 4; n++, p += 4) {
        channel_t *ch = &s_ch[n];
        int smp = (p[0] & 0xF0) | (p[2] >> 4);
        int period = (p[0] & 0x0F) << 8 | p[1];
        int eff = p[2] & 0x0F, par = p[3];
        ch->eff = eff; ch->par = par;
        ch->trem_vol = 0;
        if (smp > 31) smp = 0;
        if (eff == 0xE && (par >> 4) == 0xD && (par & 15)) {      /* EDx: the note after x ticks */
            ch->delay = par & 15; ch->pending_note = period; ch->pending_sample = smp;
            continue;
        }
        ch->delay = 0;
        note_on(ch, smp, period, eff, par);
        switch (eff) {
        case 0x3: if (par) ch->porta_speed = par; if (period) ch->porta_target = fine_period(period, ch->fine); break;
        case 0x4: if (par & 0x0F) ch->vib_depth = par & 15; if (par & 0xF0) ch->vib_speed = par >> 4; break;
        case 0x7: if (par & 0x0F) ch->trem_depth = par & 15; if (par & 0xF0) ch->trem_speed = par >> 4; break;
        case 0xB: s_jump_order = par; s_jump_row = 0; break;
        case 0xC: ch->vol = par > 64 ? 64 : par; break;
        case 0xD: s_jump_row = (par >> 4) * 10 + (par & 15); if (s_jump_order < 0) s_jump_order = s_order + 1; break;
        case 0xE:
            switch (par >> 4) {
            case 0x1: ch->period -= par & 15; if (ch->period < 113) ch->period = 113; break;
            case 0x2: ch->period += par & 15; if (ch->period > 856) ch->period = 856; break;
            case 0x6:
                if (!(par & 15)) ch->loop_row = s_row;
                else {
                    if (!ch->loop_count) ch->loop_count = par & 15; else ch->loop_count--;
                    if (ch->loop_count) { s_jump_order = s_order; s_jump_row = ch->loop_row; }
                }
                break;
            case 0xA: ch->vol += par & 15; if (ch->vol > 64) ch->vol = 64; break;
            case 0xB: ch->vol -= par & 15; if (ch->vol < 0) ch->vol = 0; break;
            case 0xC: ch->cut = par & 15; if (!ch->cut) ch->vol = 0; break;
            case 0xE: s_pattern_delay = par & 15; break;
            }
            break;
        case 0xF:
            if (par == 0) break;
            if (par < 32) s_speed = par;
            else { s_bpm = par; s_samples_per_tick = FREQ * 2.5 / s_bpm; }
            break;
        }
    }
}

static void volume_slide(channel_t *ch, int par) {
    if (par & 0xF0) ch->vol += par >> 4; else ch->vol -= par & 15;
    if (ch->vol < 0) ch->vol = 0;
    if (ch->vol > 64) ch->vol = 64;
}

static void tone_porta(channel_t *ch) {
    if (!ch->porta_target) return;
    if (ch->period < ch->porta_target) { ch->period += ch->porta_speed; if (ch->period > ch->porta_target) ch->period = ch->porta_target; }
    else if (ch->period > ch->porta_target) { ch->period -= ch->porta_speed; if (ch->period < ch->porta_target) ch->period = ch->porta_target; }
    ch->note_period = ch->period;
}

static int vibrato(channel_t *ch) {
    int d = s_vib[ch->vib_pos & 31] * ch->vib_depth / 128;
    if (ch->vib_pos & 32) d = -d;
    ch->vib_pos = (ch->vib_pos + ch->vib_speed) & 63;
    return d;
}

/* the effects of the ticks after the first */
static void tick_effects(void) {
    for (int n = 0; n < 4; n++) {
        channel_t *ch = &s_ch[n];
        int par = ch->par;
        if (ch->delay && s_tick == ch->delay) {
            note_on(ch, ch->pending_sample, ch->pending_note, 0, 0);
            ch->delay = 0;
        }
        switch (ch->eff) {
        case 0x1: ch->period -= par; if (ch->period < 113) ch->period = 113; ch->note_period = ch->period; break;
        case 0x2: ch->period += par; if (ch->period > 856) ch->period = 856; ch->note_period = ch->period; break;
        case 0x3: tone_porta(ch); break;
        case 0x5: tone_porta(ch); volume_slide(ch, par); break;
        case 0x6: volume_slide(ch, par); break;
        case 0x7: {
            int d = s_vib[ch->trem_pos & 31] * ch->trem_depth / 64;
            ch->trem_vol = (ch->trem_pos & 32) ? -d : d;
            ch->trem_pos = (ch->trem_pos + ch->trem_speed) & 63;
            break;
        }
        case 0xA: volume_slide(ch, par); break;
        case 0xE:
            if ((par >> 4) == 0x9 && (par & 15) && s_tick % (par & 15) == 0) ch->pos = 0;
            if ((par >> 4) == 0xC && s_tick == (par & 15)) ch->vol = 0;
            break;
        }
    }
}

/* the period played in this tick (arpeggio and vibrato do not change the note's) */
static int played_period(channel_t *ch) {
    int p = ch->period;
    if (ch->eff == 0 && ch->par) {
        int k = s_tick % 3, semi = k == 1 ? ch->par >> 4 : k == 2 ? ch->par & 15 : 0;
        if (semi) {
            int i = period_index(ch->note_period) + semi;
            if (i > 35) i = 35;
            p = fine_period(s_periods[i], ch->fine);
        }
    }
    if (ch->eff == 0x4 || ch->eff == 0x6) p += vibrato(ch);
    return p;
}

static void next_tick(void) {
    if (s_tick == 0) {
        if (s_pattern_delay) { s_pattern_delay--; }
        else row();
    } else tick_effects();
    for (int n = 0; n < 4; n++) set_step(&s_ch[n], played_period(&s_ch[n]));
    if (++s_tick >= s_speed) {
        s_tick = 0;
        if (s_pattern_delay) return;
        if (s_jump_order >= 0) {
            s_order = s_jump_order;
            s_row = s_jump_row >= 0 && s_jump_row < 64 ? s_jump_row : 0;
            s_jump_order = s_jump_row = -1;
        } else if (++s_row >= 64) { s_row = 0; s_order++; }
        if (s_order >= s_orders) s_order = 0;           /* the tune starts again */
    }
}

/* adds n stereo samples (48 kHz) to buf; total_volume = percent of the game's volume */
void z2_music_mix(int16_t *buf, int n, int total_volume) {
    if (!s_active || s_paused) return;
    for (int k = 0; k < n; k++) {
        if (s_rest <= 0) { next_tick(); s_rest += s_samples_per_tick; }
        s_rest -= 1.0;
        int left = 0, right = 0;
        for (int c = 0; c < 4; c++) {
            channel_t *ch = &s_ch[c];
            if (!ch->c || !ch->c->len) continue;
            uint32_t i = (uint32_t)ch->pos;
            if (i >= ch->c->len) {
                if (ch->c->loop_len > 2) {
                    ch->pos = ch->c->loop + fmod(ch->pos - ch->c->loop, (double)ch->c->loop_len);
                    i = (uint32_t)ch->pos;
                } else continue;
            }
            int v = ch->vol + ch->trem_vol;
            if (v < 0) v = 0;
            if (v > 64) v = 64;
            int s = ch->c->data[i] * v;
            if (c == 0 || c == 3) left += s; else right += s;
            ch->pos += ch->step;
        }
        long l = buf[2 * k] + (long)left * 2 * s_volume / 100 * total_volume / 100;
        long r = buf[2 * k + 1] + (long)right * 2 * s_volume / 100 * total_volume / 100;
        buf[2 * k] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
        buf[2 * k + 1] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
    }
}
