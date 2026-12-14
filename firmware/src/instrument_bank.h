/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef BR_INSTRUMENT_BANK_H
#define BR_INSTRUMENT_BANK_H
#include <stdint.h>

/* SEL sound bank: 128 curated sounds for the synth tracks. A bank entry
 * writes only existing sound and modulation fields, so the session format is
 * unchanged. Values are the spec's 0-127 numbers (assets/presets/bank.json). */
#define BR_BANK_COUNT 128u

/* Keep name pointers and model IDs directly addressable. Repeated parameter
 * groups live once in flash and are read only when applying a sound. */
typedef struct { uint8_t f, q; } br_bank_filter_t;
typedef struct { uint8_t a, d, s, r, aux, voice_mode; } br_bank_amp_t;
typedef struct { uint8_t dly, drive; } br_bank_send_t;
typedef struct { uint8_t target, rate, depth; } br_bank_lfo_t;
typedef struct { uint8_t target; int8_t amount; uint8_t decay; } br_bank_env_t;

typedef struct {
    char name[11];
    uint8_t model, h, t, m;          /* Plaits model, harmonics, timbre, morph */
    uint8_t filter, amp, send;       /* indices into the generated tables */
    uint8_t rev;                     /* reverb send, 0..127 */
    uint8_t lfo, env;                /* LFO 1 and modulation envelope indices */
} br_bank_t;

#include "instrument_bank_data.inc"

static inline const char *br_bank_category(uint32_t n)
{
    if (n < 32u) return "FAVORITES";
    if (n < 41u) return "BASS";
    if (n < 52u) return "ACID/BASS";
    if (n < 61u) return "FRENCH";
    if (n < 73u) return "LEADS";
    if (n < 87u) return "KEYS";
    if (n < 98u) return "PADS";
    if (n < 113u) return "ARPS/PLUCK";
    return "ORGANS/FX";
}

/* The fields a bank entry rewrites. Taking and restoring this much leaves the
 * track's level, tune, pan, mute, gate and routing alone. */
typedef struct {
    uint32_t preset, harmonics, aux, timbre, color, filter, resonance, keytrack, voice_mode;
    int32_t filter_env_depth;
    uint32_t attack, decay, sustain, release, delay, reverb, drive;
    uint32_t timbre_mod, fm_mod, morph_mod, harmonics_mod;
    uint32_t env_attack, env_decay, env_sustain, env_release, env_target;
    int32_t env_amount;
    br_lfo_config_t lfo[BR_LFOS];
} br_bank_state_t;

static inline void br_bank_take(br_bank_state_t *s, const volatile br_sound_t *k,
                                const volatile br_mod_config_t *m)
{
    uint32_t i;
    s->preset = k->preset; s->harmonics = k->plaits_harmonics; s->aux = k->plaits_aux; s->voice_mode = k->voice_mode;
    s->timbre = k->timbre; s->color = k->color; s->filter = k->filter;
    s->resonance = k->filter_resonance; s->keytrack = k->filter_keytrack;
    s->filter_env_depth = k->filter_env_depth;
    s->attack = k->attack; s->decay = k->decay; s->sustain = k->sustain;
    s->release = k->release; s->delay = k->delay; s->reverb = k->reverb; s->drive = k->drive;
    s->timbre_mod = k->timbre_mod; s->fm_mod = k->fm_mod; s->morph_mod = k->morph_mod; s->harmonics_mod = k->harmonics_mod;
    s->env_attack = m->attack; s->env_decay = m->decay; s->env_sustain = m->sustain;
    s->env_release = m->release; s->env_target = m->target; s->env_amount = m->amount;
    for (i = 0u; i < BR_LFOS; ++i) {
        s->lfo[i].wave = m->lfo[i].wave; s->lfo[i].rate = m->lfo[i].rate;
        s->lfo[i].depth = m->lfo[i].depth; s->lfo[i].target = m->lfo[i].target;
    }
}

static inline void br_bank_put(const br_bank_state_t *s, volatile br_sound_t *k,
                               volatile br_mod_config_t *m)
{
    uint32_t i;
    k->preset = s->preset; k->plaits_harmonics = s->harmonics; k->plaits_aux = s->aux; k->voice_mode = s->voice_mode;
    k->timbre = s->timbre; k->color = s->color; k->filter = s->filter;
    k->filter_resonance = s->resonance; k->filter_keytrack = s->keytrack;
    k->filter_env_depth = s->filter_env_depth;
    k->attack = s->attack; k->decay = s->decay; k->sustain = s->sustain;
    k->release = s->release; k->delay = s->delay; k->reverb = s->reverb; k->drive = s->drive;
    k->timbre_mod = s->timbre_mod; k->fm_mod = s->fm_mod; k->morph_mod = s->morph_mod; k->harmonics_mod = s->harmonics_mod;
    m->attack = s->env_attack; m->decay = s->env_decay; m->sustain = s->env_sustain;
    m->release = s->env_release; m->target = s->env_target; m->amount = s->env_amount;
    for (i = 0u; i < BR_LFOS; ++i) {
        m->lfo[i].wave = s->lfo[i].wave; m->lfo[i].rate = s->lfo[i].rate;
        m->lfo[i].depth = s->lfo[i].depth; m->lfo[i].target = s->lfo[i].target;
    }
}

/* The state a bank entry stands for. The spec's cutoff runs 0..127 with 127
 * open; the track's filter control is bipolar (0..63 low-pass, 64 open). */
static inline void br_bank_state(const br_bank_t *b, br_bank_state_t *s)
{
    uint32_t i;
    const br_bank_filter_t *filter = &br_bank_filters[b->filter];
    const br_bank_amp_t *amp = &br_bank_amps[b->amp];
    const br_bank_send_t *send = &br_bank_sends[b->send];
    const br_bank_lfo_t *lfo = &br_bank_lfos[b->lfo];
    const br_bank_env_t *env = &br_bank_envs[b->env];
    s->preset = BR_FIRST_PLAITS + b->model; s->harmonics = b->h; s->aux = amp->aux; s->voice_mode = amp->voice_mode;
    s->timbre = b->t; s->color = b->m;
    s->filter = filter->f >= 127u ? 64u : (uint32_t)(filter->f >> 1);
    s->resonance = filter->q; s->keytrack = 0u; s->filter_env_depth = 0;
    s->attack = amp->a; s->decay = amp->d; s->sustain = amp->s; s->release = amp->r;
    s->delay = send->dly; s->reverb = b->rev; s->drive = send->drive;
    s->timbre_mod = s->fm_mod = s->morph_mod = 64u;   /* neutral modulation scale */
    s->harmonics_mod = 0u;
    s->env_attack = 5u; s->env_decay = env->decay; s->env_sustain = 0u; s->env_release = 61u;
    s->env_target = env->target ? env->target : BR_TARGET_FILTER;
    s->env_amount = env->target ? env->amount : 0;
    for (i = 0u; i < BR_LFOS; ++i) {
        s->lfo[i].wave = BR_WAVE_SINE; s->lfo[i].rate = 102u + 7u * i;
        s->lfo[i].depth = 0u; s->lfo[i].target = BR_TARGET_OFF;
    }
    if (lfo->target) {
        s->lfo[0].target = lfo->target; s->lfo[0].rate = lfo->rate;
        s->lfo[0].depth = lfo->depth;
    }
}

/* Kit patches use existing saved controls; no new preset IDs or session bytes.
 * They leave the pattern, lane assignments, mix, routing and effects untouched. */
#define BR_KIT_BANK_COUNT 9u
#define BR_KIT_BANK_80S 3u   /* "80S KIT" */
#define BR_KIT_BANK_90S 6u   /* "90S KIT" */
typedef struct {
    char name[11];
    uint8_t preset, timbre, color, harmonics, decay, snap;
    int8_t tune;
} br_kit_patch_t;
static const br_kit_patch_t br_kit_bank[BR_KIT_BANK_COUNT] = {
    /* DECAY rests at 64 in every patch. Until the kit's DECAY was moved to the engines' own decay it
     * shifted HARMONICS one for one, so each patch's old DECAY offset is folded into its HARMONICS here
     * (PLAITS LOW: 35 + (95 - 64) = 66): the kicks, snare, clap and open hat sound as they did. */
    {"PLAITS",     BR_KIT_PLAITS, 64, 64, 64, 64, 64, 0},
    {"PLAITS LOW", BR_KIT_PLAITS, 34, 38, 66, 64, 40,-5},
    {"PLAITS AIR", BR_KIT_PLAITS,104,105, 80, 64,105, 5},
    {"80S KIT",    BR_KIT_PLAITS, 42, 40, 68, 64, 45, -3},
    {"80S DEEP",   BR_KIT_PLAITS, 32, 34, 66, 64, 35, -5},
    {"80S BRIGHT", BR_KIT_PLAITS, 64, 68, 62, 64, 70, 0},
    {"90S KIT",    BR_KIT_PLAITS, 76, 82, 84, 64, 92, 0},
    {"90S DEEP",   BR_KIT_PLAITS, 55, 60, 90, 64, 70, -3},
    {"90S BRIGHT", BR_KIT_PLAITS,100,105, 96, 64,110, 3},
};
typedef struct { uint32_t preset, timbre, color, harmonics, decay, snap; int32_t tune; } br_kit_bank_state_t;
static inline void br_kit_bank_take(br_kit_bank_state_t *s, const volatile br_sound_t *k)
{
    s->preset=k->preset; s->timbre=k->timbre; s->color=k->color;
    s->harmonics=k->plaits_harmonics; s->decay=k->decay; s->snap=k->drum_snap; s->tune=k->tune;
}
static inline void br_kit_bank_put(const br_kit_bank_state_t *s, volatile br_sound_t *k)
{
    k->preset=s->preset; k->timbre=s->timbre; k->color=s->color;
    k->plaits_harmonics=s->harmonics; k->decay=s->decay; k->drum_snap=s->snap; k->tune=s->tune;
}
static inline void br_kit_bank_apply(const br_kit_patch_t *b, volatile br_sound_t *k)
{
    br_kit_bank_state_t s = {b->preset,b->timbre,b->color,b->harmonics,b->decay,b->snap,b->tune};
    br_kit_bank_put(&s,k);
}
static inline const char *br_sel_entry_name(uint32_t part, uint32_t entry)
{ return part == BR_DRUM_PART ? br_kit_bank[entry].name : br_bank[entry].name; }

/* Browser state for one visit to the SEL page. `base` is what the track holds
 * when it is left without loading: the sound it had on entry, or the last
 * sound loaded. `loaded` says the
 * shown sound has been kept (SEL pressed on it). */
typedef struct {
    uint8_t active;                  /* a visit is open: `base` is valid */
    uint8_t part;
    uint8_t cursor[BR_PARTS];               /* highlighted entry per synth track */
    uint8_t top[BR_PARTS];                  /* first of the five listed entries */
    uint8_t shown;                   /* the highlighted entry is on the track */
    uint8_t loaded;                  /* the shown entry was confirmed */
    uint32_t knob_ms;                /* when knob 1 last moved the cursor (lights its chip) */
    br_bank_state_t base;
    br_kit_bank_state_t kit_base;
} br_sel_t;

#define BR_SEL_ROWS 5u
/* The list scrolls only when the cursor walks off its top or bottom row. */
static inline uint32_t br_sel_top(uint32_t top, uint32_t cursor)
{
    if (cursor < top) top = cursor;
    else if (cursor >= top + BR_SEL_ROWS) top = cursor - (BR_SEL_ROWS - 1u);
    return top > BR_BANK_COUNT - BR_SEL_ROWS ? BR_BANK_COUNT - BR_SEL_ROWS : top;
}

static inline uint32_t br_sel_wrap(uint32_t cursor, int32_t turn)
{
    int32_t at = ((int32_t)cursor + turn % (int32_t)BR_BANK_COUNT) % (int32_t)BR_BANK_COUNT;
    return (uint32_t)(at < 0 ? at + (int32_t)BR_BANK_COUNT : at);
}

/* Put the highlighted entry on the track so the keys, and a running sequence,
 * play it. Opens the visit on first use. */
static inline void br_sel_show(br_sel_t *s, uint32_t part, volatile br_sound_t *k,
                               volatile br_mod_config_t *m)
{
    br_bank_state_t entry;
    if (!s->active) { if (part == BR_DRUM_PART) br_kit_bank_take(&s->kit_base, k); else br_bank_take(&s->base, k, m); s->active = 1u; s->part = (uint8_t)part; }
    if (part == BR_DRUM_PART) br_kit_bank_apply(&br_kit_bank[s->cursor[part]], k);
    else { br_bank_state(&br_bank[s->cursor[part]], &entry); br_bank_put(&entry, k, m); }
    s->shown = 1u; s->loaded = 0u;
}

/* Put back what the visit found (or last loaded) and close it. */
static inline void br_sel_leave(br_sel_t *s, volatile br_sound_t *k, volatile br_mod_config_t *m)
{
    if (s->active && s->shown) { if (s->part == BR_DRUM_PART) br_kit_bank_put(&s->kit_base, k); else br_bank_put(&s->base, k, m); }
    s->active = s->shown = s->loaded = 0u;
}

/* Keep the shown entry as the base for subsequent previews. */
static inline uint32_t br_sel_load(br_sel_t *s, const volatile br_sound_t *k,
                                   const volatile br_mod_config_t *m)
{
    if (!s->active || !s->shown) return 0u;
    if (s->part == BR_DRUM_PART) br_kit_bank_take(&s->kit_base, k);
    else br_bank_take(&s->base, k, m);
    s->loaded = 1u;
    return 1u;
}

#endif
