/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef BRAIDS_INSTRUMENT_H
#define BRAIDS_INSTRUMENT_H
#include <stddef.h>
#include <string.h>
#include <stdint.h>
#include "br_shared_inline.h"
#include "instrument_failure_job_profile.h"
#include "instrument_modules.h"
#include "midi_out_schedule.h"
#include "../hal/fm1_audio_block.h"
#include "../product.h"

/* In the ordered clock queue only, clear F2's status bit for position zero.
 * This cannot alias a wire status. Other positions still require a seek. */
#define BR_CLOCK_SPP_ZERO 0x72u
static inline uint8_t br_clock_message(uint8_t status, uint8_t d1, uint8_t d2)
{
    return status == 0xF2u && !(d1 | d2) ? BR_CLOCK_SPP_ZERO : status;
}

#ifndef BR_FX_GLOBAL_DELAY
#define BR_FX_GLOBAL_DELAY 0
#endif
#if BR_FX_GLOBAL_DELAY != 0 && BR_FX_GLOBAL_DELAY != 1
#error "BR_FX_GLOBAL_DELAY must be 0 or 1"
#endif

/* Private fixed-eight foreground planner prototype. Off unless explicitly enabled. */
#ifndef BR_AUDIO_FOREGROUND_FIXED8_PLAN
#define BR_AUDIO_FOREGROUND_FIXED8_PLAN 0
#endif
#if BR_AUDIO_FOREGROUND_FIXED8_PLAN != 0 && BR_AUDIO_FOREGROUND_FIXED8_PLAN != 1
#error "BR_AUDIO_FOREGROUND_FIXED8_PLAN must be 0 or 1"
#endif
#if BR_AUDIO_FOREGROUND_FIXED8_PLAN
void br_audio_fixed8_foreground_service(void);
void br_audio_fixed8_foreground_invalidate(void);
#endif

/* Private diagnostic-only extension. Off in normal builds. */
#ifndef BR_AUDIO_FUSION_JOB_ROW_PAGE_DIAG
#define BR_AUDIO_FUSION_JOB_ROW_PAGE_DIAG 0
#endif

/* Excludes experimental cross-block FX overlap modes 1–3 while retaining
 * the ordinary pipeline-mode-0 source/fusion path. Candidate builds may opt
 * in to this smaller firmware profile explicitly. */
#ifndef BR_AUDIO_FUSION_ONLY_BUILD
#define BR_AUDIO_FUSION_ONLY_BUILD 1
#endif
#include "idle_stage_ticks.h"
#ifndef BR_AUDIO_FUSION_FOUR_WAY_KIT
#define BR_AUDIO_FUSION_FOUR_WAY_KIT 1
#endif
#ifndef BR_AUDIO_FUSION_ACTIVITY_EWMA
#define BR_AUDIO_FUSION_ACTIVITY_EWMA 1
#endif

#define BR_PARTS 4u
#define BR_BPM_MIN 60u
#define BR_BPM_MAX 240u
#define BR_BPM_STORED_MAX 280u /* Earlier extended-range projects remain readable. */
#define BR_SWING_MAX 77u /* (128 + 77) / 256 rounds to 80% */
#define BR_SYNTH_PARTS 3u
/* MIDI pitch bend and MPE (midi_mpe.h; defined in instrument_audio.c; the foreground writes, audio reads). */
#include "midi_mpe.h"
extern volatile uint8_t br_mpe_part;                       /* 0 = off, 1..3 = that synth track is the MPE zone */
extern volatile int16_t br_mpe_bend_q7[BR_MPE_CHANNELS];   /* per-note bend of channels 2..16 */
extern volatile uint8_t br_mpe_pressure[BR_MPE_CHANNELS], br_mpe_slide[BR_MPE_CHANNELS];
extern volatile int32_t br_midi_bend_q7[BR_SYNTH_PARTS];   /* whole-track bend: channel bend, or MPE channel 1 */
#if BR_CAP_WHEELS
/* SMK-37 mod wheel (defined in instrument_audio.c; written by the foreground only, read by the audio side). */
#include "smk37/smk37_wheel.h"
extern volatile int32_t br_smk_bend_q7[BR_SYNTH_PARTS];
extern volatile uint8_t br_smk_mod_wheel[BR_SYNTH_PARTS];   /* the selected synth track's wheel, 0..127 */
extern volatile uint8_t br_smk_wheel_amount;     /* the wheel, 0..127, whatever the track: for the global targets */
extern volatile uint8_t br_smk_wheel_target;
#endif
#define BR_DRUM_PART 3u
#define BR_DRUM_LANES 4u
#define BR_DRUM_HIT_MASK 0x0fu
#define BR_DRUM_ALL_MASK BR_DRUM_HIT_MASK
#define BR_DRUM_CHOICE_MASK 0xffu
#define BR_STEPS 64u
#define BR_STEP_LENGTH_MAX (BR_STEPS * 16u)
#define BR_BANK_STEPS 16u
#define BR_BANKS (BR_STEPS / BR_BANK_STEPS)
#define BR_BLOCK BR_AUDIO_BLOCK_FRAMES
/* A played note (MIDI in, keys, pads) sounds this long after it arrived, whatever the foreground was
 * doing meanwhile (instrument_audio.c br_engine_note_arrival). Notes reach the foreground later than
 * this only behind a longer stall; those start at the next block, as every note did before. */
#ifndef BR_NOTE_DELAY_MS
#define BR_NOTE_DELAY_MS 6u
#endif
#define BR_FIRST_PLAITS 52u
#define BR_PLAITS_MODEL_COUNT 24u
#ifndef BR_ENABLE_PLAITS
#if defined(DINGHY_HOST) || defined(DINGHY_WEB)
#define BR_ENABLE_PLAITS 1
#else
#define BR_ENABLE_PLAITS 0
#endif
#endif
#define BR_KIT_PLAITS 76u
#define BR_PRESET_COUNT (BR_FIRST_PLAITS + (BR_ENABLE_PLAITS ? BR_PLAITS_MODEL_COUNT + 1u : 0u))
#define BR_FIRST_KIT 48u
/* Ids 48 to 51 are retired or reserved: never selectable on any track, kept so that saved preset ids
 * stay stable. 48 was the Braids kit and 49/50 the sample kits; a saved project that names one of them
 * loads with the Plaits kit (instrument_session.c br_restore_preset). The drum track has one engine. */
enum { BR_KIT_RETIRED_BRAIDS = 48, BR_KIT_808, BR_KIT_909, BR_PRESET_RESERVED };
BR_SHARED_INLINE int br_is_kit(uint32_t preset)
{ return BR_ENABLE_PLAITS && preset == BR_KIT_PLAITS; }
BR_SHARED_INLINE int br_is_plaits(uint32_t preset)
{ return preset >= BR_FIRST_PLAITS && preset < BR_FIRST_PLAITS + BR_PLAITS_MODEL_COUNT; }
/* A saved destination can be valid but unused by the selected engine. Share
 * this contract between target menus, modulation and the inactive fast path.
 * Never renumber or rewrite saved destinations when switching sounds. */
BR_SHARED_INLINE uint32_t br_mod_target_supported(uint32_t preset, uint32_t target)
{
    if (!br_mod_target_active(target)) return 0u;
    if (target == BR_TARGET_KIT_GATE) return br_is_kit(preset);
    if (br_target_is_arp(target)) return br_is_plaits(preset);
    if (target == BR_TARGET_PAN) return br_is_plaits(preset);
#if BR_MODEL_MOD
    if (target == BR_TARGET_MODEL) return br_is_plaits(preset);
#endif
    if (target == BR_TARGET_HARMONICS)
        return br_is_plaits(preset) || preset == BR_KIT_PLAITS;
    if (target == BR_TARGET_OUTPUT) return br_is_plaits(preset);
    if (target == BR_TARGET_COLOR)
        return preset != BR_KIT_808 && preset != BR_KIT_909;
    return 1u;
}
/* Track roles are invariant across UI, MIDI, session restore, and audio. */
BR_SHARED_INLINE int br_preset_allowed_on_part(uint32_t part, uint32_t preset)
{ return part < BR_PARTS && preset < BR_PRESET_COUNT &&
    (part == BR_DRUM_PART ? br_is_kit(preset) : (BR_ENABLE_PLAITS && br_is_plaits(preset))); }
static inline uint32_t br_default_part_preset(uint32_t part)
{ return part == BR_DRUM_PART ? BR_KIT_PLAITS : BR_FIRST_PLAITS; }
/* Existing voice IDs 0..11 and their lane assignments remain stable. Each lane has four sounds: IDs
 * lane * 2 and lane * 2 + 1, then 8 + lane, then 12 + lane. */
enum { BR_DRUM_KCK1, BR_DRUM_KCK2, BR_DRUM_SNAR, BR_DRUM_CLAP,
       BR_DRUM_OPEN, BR_DRUM_CLOS, BR_DRUM_CYMB, BR_DRUM_PERC,
       BR_DRUM_KCK3, BR_DRUM_RIM, BR_DRUM_PEDL, BR_DRUM_TOM,
       BR_DRUM_KCK4, BR_DRUM_BRSH, BR_DRUM_SHKR, BR_DRUM_BELL,
       BR_DRUM_VOICE_COUNT };
#define BR_DRUM_LANE_CHOICES 4u
static inline uint32_t br_drum_lane_choice(uint32_t choices, uint32_t lane)
{ return lane < BR_DRUM_LANES ? (choices >> (lane * 2u)) & 3u : 0u; }
static inline uint32_t br_drum_set_lane_choice(uint32_t choices, uint32_t lane, uint32_t choice)
{
    uint32_t shift;
    if (lane >= BR_DRUM_LANES) return choices & BR_DRUM_CHOICE_MASK;
    shift = lane * 2u;
    choice &= 3u;
    return ((choices & ~(3u << shift)) | (choice << shift)) & BR_DRUM_CHOICE_MASK;
}
/* The sound a lane plays for one of its four choices. */
static inline uint32_t br_drum_lane_voice(uint32_t lane, uint32_t choice)
{ return choice < 2u ? lane * 2u + choice : BR_DRUM_KCK3 + (choice - 2u) * BR_DRUM_LANES + lane; }
static inline uint32_t br_drum_voice_id(uint32_t choices, uint32_t lane)
{
    if (lane >= BR_DRUM_LANES) return BR_DRUM_KCK1;
    return br_drum_lane_voice(lane, br_drum_lane_choice(choices, lane));
}
static inline uint32_t br_drum_voice_lane(uint32_t voice_id)
{ return voice_id < 8u ? voice_id / 2u : (voice_id < BR_DRUM_VOICE_COUNT ? voice_id & 3u : 0u); }
/* Which of its lane's four choices a sound is. */
static inline uint32_t br_drum_voice_choice(uint32_t voice_id)
{ return voice_id < 8u ? voice_id & 1u : 2u + ((voice_id - 8u) >> 2u); }

/* A step's own sound: bits 6-7 of its retrig byte. 0 plays the lane's sound; 1..3 pick the lane's other
 * three sounds in order. */
#define BR_STEP_SOUND_MASK 0xc0u
static inline uint32_t br_drum_step_choice(uint32_t lane_choice, uint32_t retrig)
{
    uint32_t code = (retrig >> 6u) & 3u;
    return !code ? lane_choice : code - 1u < lane_choice ? code - 1u : code;
}
static inline uint32_t br_drum_step_code(uint32_t lane_choice, uint32_t choice)
{ return choice == lane_choice ? 0u : choice < lane_choice ? choice + 1u : choice; }

/* Per-lane shaping, on top of the kit's own knobs. Each of the three words holds one signed byte per
 * lane (lane 0 in the low byte): PITCH in semitones, DECAY and TONE in steps. Zero leaves the lane
 * exactly where the kit's knobs put it. */
#define BR_DRUM_LANE_TUNE_MAX 24
#define BR_DRUM_LANE_STEP_MAX 5
static inline int32_t br_drum_lane_shape(uint32_t word, uint32_t lane)
{ return (int8_t)(word >> ((lane & 3u) * 8u)); }
static inline uint32_t br_drum_set_lane_shape(uint32_t word, uint32_t lane, int32_t value)
{
    uint32_t shift = (lane & 3u) * 8u;
    return (word & ~(0xffu << shift)) | (((uint32_t)value & 0xffu) << shift);
}

typedef struct {
    uint32_t preset, timbre, color;
    int32_t tune;
    uint32_t level, attack, decay, sustain, release;
    uint32_t drive, delay, reverb, mute;
    uint32_t filter;
    uint32_t filter_resonance;
    uint32_t filter_keytrack; /* 0..127: 0 off, 127 = 1 octave per octave */
    int32_t filter_env_depth; /* -127..127: mod envelope -> cutoff, besides its own TARGET */
    uint32_t timbre_mod, fm_mod, morph_mod;
    uint32_t drum_snap;
    uint32_t plaits_harmonics, plaits_aux;
    uint32_t pan;
    uint32_t gate; /* post-ADSR maximum voice duration; BR_GATE_OPEN bypasses it */
    uint32_t drum_voice_mask; /* low eight bits: two-bit voice choice per lane */
    uint32_t drum_key_lane; /* audio-block snapshot, 0..3, derived from compressor source */
    uint32_t voice_mode; /* 0: inherit older project's global setting, 1: mono, 2: poly */
    uint32_t harmonics_mod; /* 0: legacy unity; 1..128: attenuverter value + 1 */
    /* Per synth track: portamento, glide_mode, amp_mode, lpg_gate. The kit never glides and its amp_mode
     * stays 0, so it keeps its per-lane shaping (br_drum_lane_shape()) in the three words that leaves
     * unread; zero is neutral for both uses. */
    union { uint32_t portamento, drum_lane_tune; };
    union { uint32_t glide_mode, drum_lane_decay; };
    uint32_t amp_mode;
    union { uint32_t lpg_gate, drum_lane_tone; };
} br_sound_t;

/* Finite legacy gate values retain the existing note-length response.
 * Ten milliseconds to about three seconds, with finer control at the short end. */
static inline uint32_t br_note_length_samples(uint32_t value)
{
    if (value > 127u) value = 127u;
#if FM1_AUDIO_RATE_HZ != 44100u
    return (uint32_t)((((uint64_t)441u + (uint64_t)value * value * 8u) *
                       FM1_AUDIO_RATE_HZ + 22050u) / 44100u);
#else
    return 441u + value * value * 8u;
#endif
}
#define BR_GATE_OPEN 128u
#define BR_GATE_FADE ((64u * FM1_AUDIO_RATE_HZ + 22050u) / 44100u)
static inline uint32_t br_gate_samples(uint32_t value)
{ return value >= BR_GATE_OPEN ? 0u : br_note_length_samples(value); }

/* Each field is one atomic word. Revision brackets sound loads; audio takes only
 * complete even revisions. The main loop alone writes controls and steps. */
typedef struct {
    volatile uint32_t revision;
    volatile br_sound_t sound;
    volatile br_mod_config_t mod;
    volatile br_fx_config_t fx;
    volatile uint32_t lane_level[BR_DRUM_LANES];
    volatile uint32_t step[BR_STEPS];
    volatile uint32_t length, division;
    /* Arpeggiator (synth tracks): mode, rate index, octaves 1..4, gate 1..127,
     * latch and follow-swing flags, repeats 1..4. */
    volatile uint32_t arp_mode, arp_rate, arp_octaves, arp_gate;
    volatile uint32_t arp_latch, arp_swing, arp_repeat;
} br_part_t;

enum { BR_ARP_UP, BR_ARP_DOWN, BR_ARP_UP_DOWN, BR_ARP_RANDOM, BR_ARP_AS_PLAYED, BR_ARP_MODES };
#define BR_ARP_RATES 5u           /* 1/8, 1/8T, 1/16, 1/16T, 1/32 */
#define BR_ARP_MAX_NOTES 8u
#define BR_ARP_MAX_OCTAVES 4u
#define BR_ARP_MAX_REPEAT 4u
#define BR_ARP_REC_SLOTS 32u
/* Held keys for one track, published by the main loop: seq is odd while the
 * main loop writes and even when the contents are consistent. */
typedef struct {
    volatile uint32_t seq;
    volatile uint8_t count, notes[BR_ARP_MAX_NOTES];
} br_arp_keys_t;
/* An arp note start/stop with the sequencer position it happened at. */
typedef struct {
    uint8_t part, note, on;
    uint32_t clock, step, elapsed, duration, unit;
} br_arp_rec_t;
static inline void br_arp_part_defaults(br_part_t *p)
{
    p->arp_mode = BR_ARP_UP; p->arp_rate = 2u; p->arp_octaves = 1u; p->arp_gate = 64u;
    p->arp_latch = 0u; p->arp_swing = 1u; p->arp_repeat = 1u;
}

/* A step can hold kit lanes or one pitched note. Its single-word publication
 * avoids partially edited notes in the interrupt. The save format uses 2 bytes. */
#define BR_STEP_HIT(s) ((uint32_t)(s) & BR_DRUM_ALL_MASK)
#define BR_STEP_ACC(s) (((uint32_t)(s) >> 8) & BR_DRUM_ALL_MASK)
#define BR_STEP_NOTE(s) (((uint32_t)(s) >> 16) & 127u)
#define BR_STEP_VEL(s) (((uint32_t)(s) >> 23) & 127u)
#define BR_STEP_ON (1u << 30)
#define BR_STEP_TIE (1u << 31)
#define BR_NOTE_STEP(note, vel) (BR_STEP_ON | ((uint32_t)(note) & 127u) << 16 | ((uint32_t)(vel) & 127u) << 23)
/* Chord steps (synth tracks only). Bits 0-14 of a synth step word, which hold the kit lane and accent
 * masks on the drum track and were always zero on synth tracks, carry up to three more notes as 5-bit
 * offsets in semitones above the step note (1..31; 0 = no note), ascending and packed from bit 0. The
 * step note is the lowest note of the chord, so changing it moves the whole chord. Bit 15 stays zero.
 * Copy, shift, clear, pattern switching and project files carry the word as it is; the live session's
 * record keeps 2 bytes per step, so SAVE stores these bits in a block after it (docs/SESSION-CHORD-BLOCK.md). */
#define BR_STEP_CHORD_MASK 0x7fffu
#define BR_STEP_CHORD_EXTRA 3u
#define BR_STEP_CHORD_NOTES (1u + BR_STEP_CHORD_EXTRA)
#define BR_STEP_CHORD_SPAN 31u
#define BR_STEP_CHORD_OFFSET(s, k) (((uint32_t)(s) >> (5u * (k))) & 31u)
#ifndef BR_CHORD_VOICE
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
#define BR_CHORD_VOICE 1
#else
#define BR_CHORD_VOICE 0
#endif
#endif
/* The foreground lets new chord voices start while the audio load stays under BR_CHORD_VOICE_LOAD_MAX, one
 * per BR_CHORD_VOICE_COST of room. The load is a peak that follows each half's time at once when it rises and
 * falls back towards it over about 128 ms, or the average if higher. Measured on the SMK-37, 22 Nov 2026: a
 * voice is 6,800 to 22,400 ticks of work (most engines 13,000 to 18,000); with both cores busy and the tracks
 * shared evenly between them it adds about 7,000 to 8,000 to the half. */
#ifndef BR_CHORD_VOICE_LOAD_MAX
#define BR_CHORD_VOICE_LOAD_MAX 100000u      /* 72 % of the 139,319-tick half (owner chose safety over notes, 22 Nov 2026: at 110000 the worst half reached 93 %) */
#endif
#ifndef BR_CHORD_VOICE_COST
#define BR_CHORD_VOICE_COST 8000u            /* block time per voice with both cores busy (SMK-37 3225) */
#endif
/* Opt-in only. When no whole allowance remains, bits 6 and 7 carry
 * warm engine allowances in the same atomic reading. */
#ifndef BR_CHORD_WARM_SPARE
#define BR_CHORD_WARM_SPARE 0
#endif
#if BR_CHORD_WARM_SPARE
#define BR_CHORD_SPARE_CHIP 128u
#define BR_CHORD_SPARE_FOLDER 64u
#define BR_CHORD_WHOLE_MASK 63u
#else
#define BR_CHORD_WHOLE_MASK 255u
#endif
/* The room word the foreground writes (br_chord_voice_room), read by the audio side once a block:
 *   bits 0-7   whole slots allowed by the reading, plus the optional hint above;
 *   bits 8-15  the count of blocks that overran since boot (its low byte; 0x61 does not clear it): when it
 *              moves, a chord voice is faded out, the unit's way out;
 *   bits 16-31 a millisecond stamp that wraps every 32.768 seconds (0: none, as on the host, where every block counts
 *              as a new reading). A voice that has started is taken as in the reading only once a new
 *              reading has come, so a reading that stops arriving lets no more voices in. */
#define BR_CHORD_ROOM(count, overruns, stamp) \
    (((uint32_t)(count) & 255u) | (((uint32_t)(overruns) & 255u) << 8) | (((uint32_t)(stamp) & 0xffffu) << 16))
static inline uint32_t br_chord_room_reading(uint32_t *peak, uint32_t last, uint32_t average,
                                             uint32_t overruns_boot, uint32_t ms)
{
    if (last > *peak) *peak = last;
    else *peak -= (*peak - last) >> 7;
    uint32_t load = *peak > average ? *peak : average;
    uint32_t room = load < BR_CHORD_VOICE_LOAD_MAX ? (BR_CHORD_VOICE_LOAD_MAX - load) / BR_CHORD_VOICE_COST : 0u;
    uint32_t word = BR_CHORD_ROOM(room > 7u ? 7u : room, overruns_boot, ms | 0x8000u);
#if BR_CHORD_WARM_SPARE && BR_CHORD_VOICE_COST == 8000u && BR_CHORD_VOICE_LOAD_MAX == 100000u
    if (!room && last && average) {
        if (load <= BR_CHORD_VOICE_LOAD_MAX - 6000u) word |= BR_CHORD_SPARE_CHIP;
        if (load <= BR_CHORD_VOICE_LOAD_MAX - 7500u) word |= BR_CHORD_SPARE_FOLDER;
    }
#endif
    return word;
}
#define BR_CHORD_DIAG_WORDS 13u

/* Per-trigger metadata is separate from the packed step word so a kit step
 * can carry independent values for each of its four lanes. Pitched length
 * zero means one step; kit length zero preserves the natural one-shot tail.
 * Positive values are sixteenths of a step.
 * A kit pitch is MIDI note 36..84 (C2..C6), with 255 selecting C4. A kit
 * voice override is hidden compatibility metadata; 255 inherits its lane's
 * global preset choice. */
#define BR_STEP_LENGTH_DEFAULT 16u
#define BR_STEP_PITCH_DEFAULT 60u
enum {
    BR_STEP_COND_ALWAYS = 0,
    BR_STEP_COND_PROB_BASE = 1, /* 1..100: trigger probability in percent */
    BR_STEP_COND_FIRST = 101,
    BR_STEP_COND_NOT_FIRST = 102,
    BR_STEP_COND_PRE = 103,
    BR_STEP_COND_NOT_PRE = 104,
    BR_STEP_COND_NEI = 105,
    BR_STEP_COND_NOT_NEI = 106,
    BR_STEP_COND_FILL = 107,
    BR_STEP_COND_NOT_FILL = 108,
    BR_STEP_COND_AB_BASE = 109,
    BR_STEP_COND_COUNT = 145
};
extern volatile uint16_t br_seq_synth_length[BR_SYNTH_PARTS][BR_STEPS];
extern volatile uint8_t br_seq_synth_condition[BR_SYNTH_PARTS][BR_STEPS];
extern volatile uint8_t br_seq_synth_note[BR_SYNTH_PARTS][BR_STEPS];
extern volatile uint8_t br_seq_synth_velocity[BR_SYNTH_PARTS][BR_STEPS];
extern volatile uint16_t br_seq_kit_length[BR_STEPS][BR_DRUM_LANES];
extern volatile uint8_t br_seq_kit_condition[BR_STEPS][BR_DRUM_LANES];
extern volatile uint8_t br_seq_kit_velocity[BR_STEPS][BR_DRUM_LANES];
/* The pattern's parameter locks. (These 256 bytes were the retired per-step drum voice; they travel with
 * the pattern everywhere it goes: snapshots, the pattern bank, project files.) 63 entries of one
 * little-endian word: bits 0-5 step, 6-7 track, 8-10 slot, 16-31 the value; 0xffffffff is a free entry
 * (and what a new pattern holds). The 64th word is BR_PLOCK_MAGIC when the block holds locks; anything
 * else (a new pattern, an old pattern's voice numbers) means none.
 * Slots are HOME's two pages, knob by knob: TIMBRE, HARMONICS, MORPH, OSC MIX (the kit: GATE), FILTER,
 * RESONANCE, ENV DEPTH, KEY TRACK. A lock sets the track's parameter when its step comes round, whether
 * or not the step plays a note, and the parameter stays there until another lock or a knob moves it. */
extern volatile uint8_t br_seq_kit_note[BR_STEPS][BR_DRUM_LANES];
#define BR_PLOCK_SLOTS 8u
#define BR_PLOCK_MAX 63u
#define BR_PLOCK_MAGIC 0x4b434f4cu
#define BR_PLOCK_KEY(part, step) ((step) | (part) << 6u)
#define BR_PLOCK_LIVE ((uint32_t *)(void *)br_seq_kit_note)
extern volatile uint32_t br_plock_fired;   /* counts the steps whose locks playback has applied */
/* (instrument_audio.c) The parameter of `slot` in a track's sound. */
volatile uint32_t *br_plock_field(volatile br_sound_t *s, uint32_t part, uint32_t slot);
/* The slots locked at `key`, as a mask; with a sound, sets them in it. */
uint32_t br_plock_apply(const uint32_t *t, uint32_t key, volatile br_sound_t *s);
/* Lock `slot` at `key` to `value` (its low 16 bits). 0 when all 63 entries are taken. */
uint32_t br_plock_put(uint32_t *t, uint32_t key, uint32_t slot, uint32_t value);
/* Remove the locks whose key matches under `mask`: 0xff one step of one track, 0xc0 a whole track. */
void br_plock_clear(uint32_t *t, uint32_t key, uint32_t mask);
extern volatile uint8_t br_seq_kit_pitch[BR_STEPS][BR_DRUM_LANES];
/* Retrigger byte: low three bits extra hits, next three bits note spacing. */
#define BR_RETRIG_COUNT_MAX 7u
#define BR_RETRIG_RATE_COUNT 8u
extern volatile uint8_t br_seq_kit_retrig[BR_STEPS][BR_DRUM_LANES];
/* Signed offsets are expressed in 1/128-note units. */
enum { BR_TIME_QUANT_STEP, BR_TIME_QUANT_OFF, BR_TIME_QUANT_8,
       BR_TIME_QUANT_16, BR_TIME_QUANT_32, BR_TIME_QUANT_64,
       BR_TIME_QUANT_128, BR_TIME_QUANT_COUNT };
extern volatile int8_t br_seq_synth_micro[BR_SYNTH_PARTS][BR_STEPS];
extern volatile int8_t br_seq_kit_micro[BR_STEPS][BR_DRUM_LANES];
extern volatile uint8_t br_seq_record_quantize[BR_PARTS];
static inline int32_t br_step_micro_get(uint32_t part, uint32_t step, uint32_t lane)
{
    if (part >= BR_PARTS || step >= BR_STEPS) return 0;
    if (part == BR_DRUM_PART) return lane < BR_DRUM_LANES ? br_seq_kit_micro[step][lane] : 0;
    return lane == 0u ? br_seq_synth_micro[part][step] : 0;
}
static inline void br_step_micro_set(uint32_t part, uint32_t step, uint32_t lane, int32_t offset)
{
    if (part >= BR_PARTS || step >= BR_STEPS) return;
    if (offset < -16) offset = -16;
    if (offset > 15) offset = 15;
    if (part == BR_DRUM_PART) { if (lane < BR_DRUM_LANES) br_seq_kit_micro[step][lane] = (int8_t)offset; }
    else if (!lane) br_seq_synth_micro[part][step] = (int8_t)offset;
}

extern volatile uint32_t br_fill_active;
extern volatile uint8_t br_global_lfo_sync_div;   /* 0 free, 1..16 synced division + 1: instrument_audio.c */
extern volatile uint32_t br_song_next, br_song_live, br_song_take, br_song_ahead;   /* song block state: instrument_audio.c */
/* The foreground owns pattern selection. The audio interrupt publishes
 * the accepted transport and waits if the first song step is not ready. */
enum { BR_SONG_READY, BR_SONG_WAIT, BR_SONG_SELECTING };
extern volatile uint8_t br_song_wait, br_song_midi;

#ifdef BR_SPLIT_AUDIO
#define BR_AUDIO_API
void br_fx_meter_enable(uint32_t enabled);
uint32_t br_fx_meter_read(uint32_t part);
void br_audio_kit_meter_enable(uint32_t enabled);
uint32_t br_audio_kit_meter_read(uint32_t lane);
uint32_t br_audio_kit_meter_epoch(void);
extern br_part_t br_part[BR_PARTS];
extern volatile uint32_t br_bpm, br_swing, br_playing, br_transport_phase;
extern volatile uint8_t br_midi_channels[7], br_midi_clock_enabled, br_midi_clock_active;
extern volatile uint8_t br_midi_clock_out, br_midi_clock_hand;
#if BR_MIDI_SEQ_OUT
extern fm1_midi_out_schedule_t br_midi_out_schedule;
#endif
extern volatile uint32_t br_midi_clock_bpm;
extern volatile uint32_t br_midi_clock_generation;
extern volatile uint32_t br_solo_mask, br_global_beat;
extern volatile uint32_t br_kit_mute_mask, br_kit_solo_mask;
extern volatile uint32_t br_step_pos[BR_PARTS];
extern volatile uint32_t br_quiet_part[BR_PARTS];
extern volatile uint32_t br_arp_on;
/* Chord voices (instrument_audio.c): how many new voices the foreground's load check lets start. */
extern volatile uint32_t br_chord_voice_room;
#if BR_CHORD_VOICE
void br_chord_voice_snapshot(uint32_t words[BR_CHORD_DIAG_WORDS]);   /* diagnostic 0xBE */
#endif
extern volatile uint32_t br_gf_kick;
/* Punch-in FX: the effect now held (BR_PUNCH_*), the loop slice setting, the
 * live mode of that effect (the cfg field's numbering), and the borrowed echo buffer: the audio engine
 * chooses the echo's delay line with the chord voices' loans in view (br_engine_punch_echo_line). */
extern volatile uint32_t br_punch_effect, br_punch_loop_len, br_punch_mode;
int16_t *br_fx_echo_line(uint32_t lines, uint32_t *samples);
void br_fx_echo_release(void);
int16_t *br_engine_punch_echo_line(uint32_t *samples);
void br_engine_punch_echo_end(void);
extern br_arp_keys_t br_arp_keys[BR_SYNTH_PARTS];
extern volatile br_arp_rec_t br_arp_rec[BR_ARP_REC_SLOTS];
extern volatile uint32_t br_arp_rec_write, br_arp_rec_read;
extern volatile uint32_t br_comp_reduction_q15;
extern volatile uint32_t br_ready;
#else
#define BR_AUDIO_API static
static br_part_t br_part[BR_PARTS];
static volatile uint32_t br_bpm = 120, br_swing, br_playing;
static volatile uint8_t br_midi_channels[7] = {1,2,3,4,5,6,7};
static volatile uint8_t br_midi_clock_enabled, br_midi_clock_active;
static volatile uint8_t br_midi_clock_out, br_midi_clock_hand;
#if BR_MIDI_SEQ_OUT
static fm1_midi_out_schedule_t br_midi_out_schedule;
#endif
static volatile uint32_t br_midi_clock_bpm;
static volatile uint32_t br_midi_clock_generation;
static volatile uint32_t br_transport_phase;
static volatile uint32_t br_solo_mask, br_global_beat;
static volatile uint32_t br_kit_mute_mask, br_kit_solo_mask;
static volatile uint32_t br_step_pos[BR_PARTS];
static volatile uint32_t br_quiet_part[BR_PARTS];
static volatile uint32_t br_arp_on;
static volatile uint32_t br_chord_voice_room = 3u;
static volatile uint32_t br_gf_kick;
static volatile uint32_t br_punch_effect, br_punch_loop_len, br_punch_mode;
static int16_t *br_fx_echo_line(uint32_t lines, uint32_t *samples);
static void br_fx_echo_release(void);
static int16_t *br_engine_punch_echo_line(uint32_t *samples);
static void br_engine_punch_echo_end(void);
static br_arp_keys_t br_arp_keys[BR_SYNTH_PARTS];
static volatile br_arp_rec_t br_arp_rec[BR_ARP_REC_SLOTS];
static volatile uint32_t br_arp_rec_write, br_arp_rec_read;
#endif

static inline uint32_t br_step_length_get(uint32_t part, uint32_t step, uint32_t lane)
{
    if (part >= BR_PARTS || step >= BR_STEPS) return 0u;
    if (part == BR_DRUM_PART) {
        if (lane >= BR_DRUM_LANES) return 0u;
        return br_seq_kit_length[step][lane];
    }
    if (lane != 0u) return 0u;
    return br_seq_synth_length[part][step] ? br_seq_synth_length[part][step] :
        BR_STEP_LENGTH_DEFAULT;
}

static inline void br_step_length_set(uint32_t part, uint32_t step, uint32_t lane,
                                      uint32_t length)
{
    if (part >= BR_PARTS || step >= BR_STEPS) return;
    if (length > BR_STEP_LENGTH_MAX) length = BR_STEP_LENGTH_MAX;
    if (part == BR_DRUM_PART) {
        if (lane < BR_DRUM_LANES) br_seq_kit_length[step][lane] = (uint16_t)length;
    } else if (lane == 0u) br_seq_synth_length[part][step] = (uint16_t)length;
}

static inline uint32_t br_step_condition_get(uint32_t part, uint32_t step, uint32_t lane)
{
    if (part >= BR_PARTS || step >= BR_STEPS) return BR_STEP_COND_ALWAYS;
    if (part == BR_DRUM_PART) {
        if (lane >= BR_DRUM_LANES) return BR_STEP_COND_ALWAYS;
        return br_seq_kit_condition[step][lane];
    }
    return lane == 0u ? br_seq_synth_condition[part][step] : BR_STEP_COND_ALWAYS;
}

static inline void br_step_condition_set(uint32_t part, uint32_t step, uint32_t lane,
                                         uint32_t condition)
{
    if (part >= BR_PARTS || step >= BR_STEPS) return;
    if (condition >= BR_STEP_COND_COUNT) condition = BR_STEP_COND_ALWAYS;
    if (part == BR_DRUM_PART) {
        if (lane < BR_DRUM_LANES) br_seq_kit_condition[step][lane] = (uint8_t)condition;
    } else if (lane == 0u) br_seq_synth_condition[part][step] = (uint8_t)condition;
}

static inline uint32_t br_step_note_get(uint32_t part, uint32_t step, uint32_t lane)
{
    if (part >= BR_PARTS || step >= BR_STEPS) return 0u;
    if (part == BR_DRUM_PART) {
        if (lane >= BR_DRUM_LANES) return 0u;
        return br_seq_kit_pitch[step][lane] >= 36u &&
               br_seq_kit_pitch[step][lane] <= 84u ?
            br_seq_kit_pitch[step][lane] : BR_STEP_PITCH_DEFAULT;
    }
    if (lane != 0u) return 0u;
    if (br_part[part].step[step] & BR_STEP_ON)
        return BR_STEP_NOTE(br_part[part].step[step]);
    return br_seq_synth_note[part][step] < 128u ?
        br_seq_synth_note[part][step] : 60u;
}

static inline void br_step_note_set(uint32_t part, uint32_t step, uint32_t lane,
                                    uint32_t note)
{
    if (part >= BR_PARTS || step >= BR_STEPS) return;
    if (part == BR_DRUM_PART) {
        if (lane >= BR_DRUM_LANES) return;
        if (note < 36u) note = 36u;
        if (note > 84u) note = 84u;
        br_seq_kit_pitch[step][lane] = (uint8_t)note;
    } else if (lane == 0u) {
        if (br_part[part].step[step] & BR_STEP_ON) {
            uint32_t word = br_part[part].step[step];
            br_part[part].step[step] = (word & ~(127u << 16)) | ((note & 127u) << 16);
        } else br_seq_synth_note[part][step] = (uint8_t)(note & 127u);
    }
}

static inline uint32_t br_step_velocity_get(uint32_t part, uint32_t step, uint32_t lane)
{
    if (part >= BR_PARTS || step >= BR_STEPS) return 0u;
    if (part == BR_DRUM_PART)
        return lane < BR_DRUM_LANES ? br_seq_kit_velocity[step][lane] : 0u;
    if (lane != 0u) return 0u;
    if (br_part[part].step[step] & BR_STEP_ON)
        return BR_STEP_VEL(br_part[part].step[step]);
    return br_seq_synth_velocity[part][step] < 128u ?
        br_seq_synth_velocity[part][step] : 100u;
}

static inline void br_step_velocity_set(uint32_t part, uint32_t step, uint32_t lane,
                                        uint32_t velocity)
{
    if (part >= BR_PARTS || step >= BR_STEPS) return;
    if (velocity > 127u) velocity = 127u;
    if (part == BR_DRUM_PART) {
        if (lane < BR_DRUM_LANES) br_seq_kit_velocity[step][lane] = (uint8_t)velocity;
    } else if (lane == 0u) {
        if (br_part[part].step[step] & BR_STEP_ON) {
            uint32_t word = br_part[part].step[step];
            br_part[part].step[step] = (word & ~(127u << 23)) | (velocity << 23);
        }
        br_seq_synth_velocity[part][step] = (uint8_t)velocity;
    }
}

static inline void br_step_trigger_init(uint32_t part, uint32_t step, uint32_t lane)
{
    /* A caller may have edited metadata on an inactive step. Activation must
     * preserve those choices; br_step_trigger_clear() resets metadata. */
    (void)part;
    (void)step;
    (void)lane;
}

static inline void br_step_trigger_clear(uint32_t part, uint32_t step, uint32_t lane)
{
    if (part >= BR_PARTS || step >= BR_STEPS) return;
    if (part == BR_DRUM_PART) {
        uint32_t word;
        if (lane >= BR_DRUM_LANES) return;
        word = br_part[part].step[step];
        word &= ~((1u << lane) | (1u << (lane + 8u)));
        br_part[part].step[step] = word;
        br_seq_kit_retrig[step][lane] = 0u;
        br_seq_kit_pitch[step][lane] = 255u;
        br_seq_kit_micro[step][lane] = 0;
        br_seq_kit_velocity[step][lane] = 100u;
        br_step_length_set(part, step, lane, 0u);
        br_step_condition_set(part, step, lane, BR_STEP_COND_ALWAYS);
    } else if (lane == 0u) {
        br_part[part].step[step] = 0u;
        br_seq_synth_note[part][step] = 255u;
        br_seq_synth_micro[part][step] = 0;
        br_seq_synth_velocity[part][step] = 255u;
        br_step_length_set(part, step, lane, 0u);
        br_step_condition_set(part, step, lane, BR_STEP_COND_ALWAYS);
    }
}

/* ---- Chord steps (layout at BR_STEP_CHORD_MASK). The word helpers are pure; the step helpers edit a
 * synth track's live step in one store, and callers publish it as for any other step edit. */
enum { BR_CHORD_ADDED, BR_CHORD_REMOVED, BR_CHORD_UNCHANGED, BR_CHORD_FULL, BR_CHORD_WIDE };

/* The step's notes, lowest first, leaving out any above 127. Returns how many; 0 for an off step. */
static inline uint32_t br_chord_word_notes(uint32_t word, uint8_t notes[BR_STEP_CHORD_NOTES])
{
    uint32_t root = BR_STEP_NOTE(word), n = 0u, k;
    if (!(word & BR_STEP_ON)) return 0u;
    notes[n++] = (uint8_t)root;
    for (k = 0u; k < BR_STEP_CHORD_EXTRA; ++k) {
        uint32_t off = BR_STEP_CHORD_OFFSET(word, k);
        if (off && root + off <= 127u) notes[n++] = (uint8_t)(root + off);
    }
    return n;
}

/* 1 when the chord bits are canonical: zero on an off step; otherwise offsets distinct and ascending,
 * packed from bit 0, bit 15 clear. Loaders clear the chord bits of a step that fails this. */
static inline uint32_t br_chord_word_valid(uint32_t word)
{
    uint32_t k, last = 0u;
    if (!(word & BR_STEP_ON)) return (word & 0xffffu) == 0u;
    if (word & 0x8000u) return 0u;
    for (k = 0u; k < BR_STEP_CHORD_EXTRA; ++k) {
        uint32_t off = BR_STEP_CHORD_OFFSET(word, k);
        if (!off) { last = 32u; continue; }
        if (off <= last) return 0u;
        last = off;
    }
    return 1u;
}

/* One note: the step note becomes `note` and the chord bits are cleared. */
static inline uint32_t br_chord_word_single(uint32_t word, uint32_t note)
{
    return (word & ~(BR_STEP_CHORD_MASK | (127u << 16))) | ((note & 127u) << 16);
}

/* Toggles `note` in an on step's chord. A new note is added and becomes the step note when it is the
 * lowest; a note already there is removed and the lowest remaining note becomes the step note. The last
 * note is never removed (UNCHANGED). Refused, word untouched: a fifth note (FULL), or a chord wider than
 * BR_STEP_CHORD_SPAN semitones (WIDE). The result is canonical (br_chord_word_valid). */
static inline uint32_t br_chord_word_toggle(uint32_t *word, uint32_t note)
{
    uint8_t notes[BR_STEP_CHORD_NOTES + 1u];
    uint32_t n, i, j, found = 255u, w = *word, chord = 0u;
    if (!(w & BR_STEP_ON) || note > 127u) return BR_CHORD_UNCHANGED;
    n = br_chord_word_notes(w, notes);
    for (i = 0u; i < n; ++i) if (notes[i] == note) found = i;
    if (found != 255u) {
        if (n == 1u) return BR_CHORD_UNCHANGED;
        for (i = found; i + 1u < n; ++i) notes[i] = notes[i + 1u];
        --n;
    } else {
        if (n >= BR_STEP_CHORD_NOTES) return BR_CHORD_FULL;
        notes[n++] = (uint8_t)note;
    }
    for (i = 1u; i < n; ++i)
        for (j = i; j > 0u && notes[j - 1u] > notes[j]; --j) {
            uint8_t t = notes[j]; notes[j] = notes[j - 1u]; notes[j - 1u] = t;
        }
    if ((uint32_t)(notes[n - 1u] - notes[0]) > BR_STEP_CHORD_SPAN) return BR_CHORD_WIDE;
    for (i = 1u; i < n; ++i) chord |= (uint32_t)(notes[i] - notes[0]) << (5u * (i - 1u));
    *word = br_chord_word_single(w, notes[0]) | chord;
    return found != 255u ? BR_CHORD_REMOVED : BR_CHORD_ADDED;
}

static inline uint32_t br_step_chord_notes(uint32_t part, uint32_t step, uint8_t notes[BR_STEP_CHORD_NOTES])
{
    if (part >= BR_SYNTH_PARTS || step >= BR_STEPS) return 0u;
    return br_chord_word_notes(br_part[part].step[step], notes);
}

static inline uint32_t br_step_chord_toggle(uint32_t part, uint32_t step, uint32_t note)
{
    uint32_t word, result;
    if (part >= BR_SYNTH_PARTS || step >= BR_STEPS) return BR_CHORD_UNCHANGED;
    word = br_part[part].step[step];
    result = br_chord_word_toggle(&word, note);
    if (result == BR_CHORD_ADDED || result == BR_CHORD_REMOVED) br_part[part].step[step] = word;
    return result;
}

#ifdef BR_SPLIT_AUDIO
#define BR_AUDIO_JOB_SOURCE 0u
#define BR_AUDIO_JOB_FUSED_TRACK 1u
#define BR_AUDIO_JOB_KIT_FINALIZE 2u
#define BR_AUDIO_JOB_KIND_COUNT 3u   /* kinds the timing diagnostics count */
/* A synth track split in two: its source and post (at the track's own index),
 * then its effects as a tail job that depends on it. */
#define BR_AUDIO_JOB_TRACK_SOURCE 3u
#define BR_AUDIO_JOB_TRACK_FX 4u
/* A full standard block can run both shared returns as one independent job. */
#define BR_AUDIO_JOB_SHARED_REVERB 5u
#define BR_AUDIO_JOB_KIND_LIMIT 6u
#define BR_AUDIO_JOB_TIMING_CORE_COUNT 2u
typedef struct {
    uint32_t part;
    uint32_t frames;
    int32_t *output;
    uint32_t lane_mask; /* 0xff for a whole source, a fixed kit partition otherwise. */
    int32_t *key;
    uint32_t predecessor; /* UINT32_MAX or the chunk that must finish first. */
    uint32_t predecessor2; /* optional second predecessor for a kit merge. */
    uint32_t predecessor3; /* optional third predecessor for a four-lane merge. */
    uint32_t predecessor4; /* optional fourth predecessor for a four-lane merge. */
    uint32_t kind;
    uint32_t cost_hint;
    uint32_t duration_ticks; /* last completed job duration; separate from state. */
    uint32_t executor_core;
    uint32_t affinity_core;
    uint32_t fixed_plan_core;
    uint32_t fixed_plan_order;
    volatile uint32_t state; /* 0 pending, 1 claimed, 2 complete. */
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG
    uint32_t failure_profile_start_tick;
    uint32_t failure_profile_flags;
#endif
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
    uint32_t failure_profile_stage_flags;
    uint32_t failure_profile_stage_start_tick;
    uint32_t failure_profile_source_ticks;
    uint32_t failure_profile_merge_ticks;
    uint32_t failure_profile_post_ticks;
    uint32_t failure_profile_fx_ticks;
#endif
#if BR_AUDIO_FAILURE_JOB_FX_SUBSTAGE_PROFILE_DIAG
    br_audio_fx_substage_trace_t failure_profile_fx_substage;
#endif
#if BR_AUDIO_FAILURE_JOB_MODEL_SUBSTAGE_PROFILE_DIAG
    br_audio_model_substage_trace_t failure_profile_model_substage;
#endif
#if BR_AUDIO_FUSION_ACTIVITY_EWMA
    uint32_t activity_class; /* sealed on CPU0 before worker publication */
#endif
} br_audio_source_job_t;
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
#define BR_AUDIO_MAX_SOURCE_JOBS (BR_PARTS * 5u)
#else
#define BR_AUDIO_MAX_SOURCE_JOBS (BR_PARTS * 4u)
#endif
typedef struct {
    volatile uint8_t lock;
    volatile uint32_t count;
    volatile uint32_t completed;
    uint32_t deadline_tick;
    volatile uint32_t fixed_plan_active;
    volatile uint32_t fixed_plan_count[2];
    volatile uint32_t fixed_plan_cursor[2];
    volatile uint32_t fixed_plan_completed[2];
} br_audio_source_queue_t;
/* Stable, CPU0-sealed timing for the latest fully joined fused source queue.
 * Values are T4 ticks on device; only the optional timing diagnostic build
 * collects them. The kind indices match BR_AUDIO_JOB_* above. */
typedef struct {
    uint32_t version;
    uint32_t generation;
    uint32_t valid;
    uint32_t frames;
    uint32_t job_count;
    uint32_t completed;
    uint32_t queue_wall_ticks;
    uint32_t core_ticks[BR_AUDIO_JOB_TIMING_CORE_COUNT];
    uint32_t core_jobs[BR_AUDIO_JOB_TIMING_CORE_COUNT];
    uint32_t kind_ticks[BR_AUDIO_JOB_TIMING_CORE_COUNT][BR_AUDIO_JOB_KIND_COUNT];
    uint32_t kind_jobs[BR_AUDIO_JOB_TIMING_CORE_COUNT][BR_AUDIO_JOB_KIND_COUNT];
    uint32_t part_ticks[BR_AUDIO_JOB_TIMING_CORE_COUNT][BR_PARTS];
    uint32_t part_jobs[BR_AUDIO_JOB_TIMING_CORE_COUNT][BR_PARTS];
#if BR_AUDIO_FIXED8_PLAN_DIAGNOSTIC_V2
    uint32_t fixed8_ready_queue_makespan_ticks;
    uint32_t fixed8_predicted_makespan_ticks;
    uint32_t fixed8_plan_active;
    uint32_t fixed8_rejection_reason;
    uint32_t fixed8_prepare_ticks;
#endif
#if BR_AUDIO_FUSION_JOB_ROW_PAGE_DIAG
    uint32_t job_row_count; /* captured rows, capped at eight */
    struct {
        uint32_t meta;
        uint32_t cost_hint_core0;
        uint32_t cost_hint_core1;
        uint32_t duration_ticks;
    } job_rows[8];
#endif
} br_audio_source_job_timing_t;
#if BR_AUDIO_FUSION_JOB_ROW_PAGE_DIAG
#if BR_AUDIO_FIXED8_PLAN_DIAGNOSTIC_V2
#define BR_AUDIO_SOURCE_JOB_TIMING_WORDS 77u
#else
#define BR_AUDIO_SOURCE_JOB_TIMING_WORDS 72u
#endif
#elif BR_AUDIO_FIXED8_PLAN_DIAGNOSTIC_V2
#define BR_AUDIO_SOURCE_JOB_TIMING_WORDS 44u
#else
#define BR_AUDIO_SOURCE_JOB_TIMING_WORDS 39u
#endif
void br_audio_source_job_timing_snapshot(br_audio_source_job_timing_t *out);
#if BR_AUDIO_FUSION_JOB_ROW_PAGE_DIAG
/* Foreground diagnostic page reads never spin indefinitely on a live writer. */
uint32_t br_audio_source_job_timing_snapshot_bounded(
    br_audio_source_job_timing_t *out, uint32_t max_attempts);
#endif
/* Called with audio IRQs masked together with the existing audio metric reset. */
void br_audio_source_job_timing_reset(void);
/* Stage attribution for the same retained peak queue. Each count word packs a
 * four-bit source-job count (low nibble) and FX-job count (high nibble). */
typedef struct {
    uint32_t version;
    uint32_t generation;
    uint32_t valid;
    uint32_t frames;
    uint32_t job_count;
    uint32_t completed;
    uint32_t queue_wall_ticks;
    uint32_t core_mask;
    uint32_t source_ticks[BR_AUDIO_JOB_TIMING_CORE_COUNT][BR_PARTS];
    uint32_t fx_ticks[BR_AUDIO_JOB_TIMING_CORE_COUNT][BR_PARTS];
    uint32_t packed_jobs[BR_AUDIO_JOB_TIMING_CORE_COUNT][BR_PARTS];
} br_audio_source_stage_timing_t;
#define BR_AUDIO_SOURCE_STAGE_TIMING_WORDS 32u
void br_audio_source_stage_timing_snapshot(br_audio_source_stage_timing_t *out);
typedef struct {
    uint32_t count;
    uint32_t job_index[BR_AUDIO_MAX_SOURCE_JOBS];
} br_audio_source_batch_t;
/* Internal callback used by the audio-source worker. CPU0 prepares all
 * events and controls first; each job owns one part's DSP state and bus row. */
uint32_t br_audio_worker_sources(void *opaque_job);
/* Fixed, whitelisted CPU1 task. It accepts only the resident source queue and
 * indexes the static source-job table; callers cannot submit function pointers. */
uint32_t br_audio_worker_source_batch(void *opaque_batch);
uint32_t br_audio_worker_source_queue_context_valid(void *opaque_queue);
uint32_t br_engine_source_mode_get(void);
void br_engine_source_mode_set(uint32_t mode);
uint32_t br_engine_source_fx_fusion_get(void);
void br_engine_source_fx_fusion_set(uint32_t enabled);
void br_audio_source_diagnostic_snapshot(uint32_t out[4]);
#if defined(FM1_DEVICE) || defined(BR_DIAGNOSTIC_TEST)
void br_audio_source_cost_diagnostic_snapshot(uint32_t out[8]);
#endif
#if defined(FM1_DEVICE)
void fm1_audio_cpu1_join_clear(void);
void fm1_audio_cpu1_join_mark(uint32_t tick);
#endif
uint32_t br_fx_worker_track_batch(void *opaque_batch);
#if !BR_AUDIO_FUSION_ONLY_BUILD
uint32_t br_fx_worker_hybrid_batch(void *opaque_context);
#endif
uint32_t br_fx_fusion_prepare(int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n);
#if BR_AUDIO_FAILURE_JOB_FX_SUBSTAGE_PROFILE_DIAG
void br_fx_fusion_process_track(uint32_t part, const int32_t *input,
                                uint32_t n,
                                br_audio_fx_substage_trace_t *trace);
#else
void br_fx_fusion_process_track(uint32_t part, const int32_t *input, uint32_t n);
#endif
void br_fx_fusion_cancel(void);
/* Called only after the source worker has joined. This repeats the exact
 * bus/frame/track completion checks used by br_fx_process. */
uint32_t br_fx_fusion_complete(int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n);
uint32_t br_fx_fusion_matches_mask(int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n,
                                   uint32_t expected_mask);
uint32_t br_fx_fusion_cost(uint32_t part);
/* The shared job marks both returns as separate so track 3 skips them.
 * The worker runs reverb before delay, using the previous block's sends. */
uint32_t br_fx_shared_delay_runs(void);
void br_fx_fusion_shared_delay_separate(void);
void br_fx_fusion_shared_delay(uint32_t n);
uint32_t br_fx_shared_delay_cost(void);
uint32_t br_fx_shared_reverb_runs(void);
void br_fx_shared_reverb_separate(void);
void br_fx_fusion_shared_reverb(uint32_t n);
uint32_t br_fx_shared_reverb_cost(void);
#if defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)
extern volatile uint32_t br_audio_source_worker_fault;
extern volatile uint32_t br_audio_fault_site[3];
/* Fault sites (0xB2 words 18 and 19): the CPU0/CPU1 source join, a CPU0-only
 * source queue, the CPU1 master-FX stream, the CPU1 track-FX batch. */
enum { BR_AUDIO_FAULT_SOURCE_JOIN = 1u, BR_AUDIO_FAULT_CPU0_QUEUE = 2u,
       BR_AUDIO_FAULT_STREAM = 3u, BR_AUDIO_FAULT_FX_BATCH = 4u };
#define BR_AUDIO_FAULT_SITE(n) do { \
    if (!br_audio_fault_site[0]) br_audio_fault_site[0] = (n); \
    br_audio_fault_site[1] = (n); } while (0)
#else
#define BR_AUDIO_FAULT_SITE(n) ((void)0)
#endif
#endif

enum {
    BR_SELECT_MASTER_FILTER, BR_SELECT_MASTER_DISTORTION, /* retired saved ID */
    BR_SELECT_MASTER_SATURATION, BR_SELECT_MASTER_WOW,
    BR_SELECT_TEMPO, BR_SELECT_TRACK_LEVEL, BR_SELECT_MASTER_COMP, BR_SELECT_COUNT
};
enum {
    BR_COMP_OFF, BR_COMP_ALL, BR_COMP_TRACK_1, BR_COMP_TRACK_2,
    BR_COMP_TRACK_3, BR_COMP_DRUM_1, BR_COMP_DRUM_2, BR_COMP_DRUM_3,
    BR_COMP_DRUM_4, BR_COMP_SOURCE_COUNT
};
typedef struct {
    uint32_t source, threshold, ratio, makeup, attack, release, hold, mix;
} br_compressor_config_t;
/* Threshold is -48..0 dB, ratio selects 1/2/3/4/6/8/12/20:1, makeup
 * is 0..24 dB. Timing and parallel mix use the usual 0..127 knob range. */
/* Preserve the old numeric T4 source as the first drum-lane source. */
#define BR_COMP_TRACK_4 BR_COMP_DRUM_1
static inline __attribute__((always_inline)) uint32_t br_comp_source_part(uint32_t source)
{ return source >= BR_COMP_DRUM_1 && source <= BR_COMP_DRUM_4 ? BR_DRUM_PART :
    source >= BR_COMP_TRACK_1 && source <= BR_COMP_TRACK_3 ? source - BR_COMP_TRACK_1 : BR_PARTS; }
static inline __attribute__((always_inline)) uint32_t br_comp_source_drum_lane(uint32_t source)
{ return source >= BR_COMP_DRUM_1 && source <= BR_COMP_DRUM_4 ? source - BR_COMP_DRUM_1 : 0u; }
#define BR_COMP_DEFAULTS {BR_COMP_OFF, 18u, 3u, 0u, 12u, 40u, 0u, 127u}
enum { BR_HEAT_BIT, BR_HEAT_SAT, BR_HEAT_WOW, BR_HEAT_COUNT };
/* Legacy fields remain for migration, never as independent active processors.
 * New controls select exactly one HEAT engine and one amount. */
typedef struct {
    uint32_t filter, resonance;
    uint32_t heat_type, heat_amount;
    /* Keep the retired smooth field for saved project compatibility. */
    int32_t env_depth;
    uint32_t smooth;
    uint32_t filter_snap_generation; /* transient; never serialized */
} br_master_fx_t;
typedef struct {
    volatile uint32_t revision;
    volatile br_master_fx_t fx;
    volatile br_compressor_config_t comp;
    /* The one shared reverb: engine id (BR_REVERB_ROOM/HALL/SPACE), SIZE and
     * DECAY. Plain words, read once per block by br_gr_prepare. */
    volatile uint32_t reverb_engine, reverb_size, reverb_decay;
    /* Its five optional controls (BR_REVERB_X_*: pre-delay, tone, mod depth, low
     * cut, width), each 0..127, used only while its bit in reverb_manual is set;
     * otherwise the reverb derives it from TYPE/SIZE/DECAY (rv2 RV2_DERIVE). */
    volatile uint8_t reverb_extra[5];
    volatile uint8_t reverb_manual;
    volatile br_lfo_config_t global_lfo;
    volatile br_route_config_t global_route[BR_GLOBAL_ROUTES];
} br_master_t;
enum { BR_REVERB_X_PREDELAY, BR_REVERB_X_TONE, BR_REVERB_X_MOD, BR_REVERB_X_LOW_CUT, BR_REVERB_X_WIDTH };
#define BR_REVERB_EXTRA_DEFAULTS {32u, 64u, 64u, 0u, 127u}
#define BR_MASTER_DEFAULTS {0, {64, 0, BR_HEAT_BIT, 0, 0, 0, 0}, BR_COMP_DEFAULTS, BR_REVERB_ROOM, 0, 64, \
    BR_REVERB_EXTRA_DEFAULTS, 0u, {BR_WAVE_SINE, 102u, 0u, BR_TARGET_OFF}, {{0}}}
/* Saved settings without a screen control yet. The delay engine reads delay
 * width (ping-pong), tone and wow rate from here; the engine does not act yet
 * on LFO sync, division, key reset and fade-in, MOD feedback, or (master) the
 * leveler switch. */
typedef struct {
    uint8_t lfo_sync[BR_LFOS], lfo_division[BR_LFOS], lfo_key_reset[BR_LFOS], lfo_fade_in[BR_LFOS];
    uint8_t delay_width, delay_tone, delay_wow_rate, mod_feedback, delay_short, drive_bias;
} br_part_pending_t;
#ifndef BR_FX_DELAY_WIDTH_DEFAULT
#define BR_FX_DELAY_WIDTH_DEFAULT 0u   /* a trial build sets -DBR_FX_DELAY_WIDTH_DEFAULT=127 */
#endif
/* delay: width (ping-pong) 0, tone 127 = open, wow rate 64 = 0.6 Hz */
#define BR_PART_PENDING_DEFAULTS {{0u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}, BR_FX_DELAY_WIDTH_DEFAULT, 127u, 64u, 0u, 0u, 0u}
 #ifdef BR_SPLIT_AUDIO
extern br_master_t br_master;
extern br_part_pending_t br_part_pending[BR_PARTS];
extern uint8_t br_leveler_on;
extern br_compressor_config_t br_source_compressor;
extern uint32_t br_source_compressor_revision;
#else
static br_master_t br_master = BR_MASTER_DEFAULTS;
static br_part_pending_t br_part_pending[BR_PARTS] = {BR_PART_PENDING_DEFAULTS, BR_PART_PENDING_DEFAULTS, BR_PART_PENDING_DEFAULTS, BR_PART_PENDING_DEFAULTS};
static uint8_t br_leveler_on;
static br_compressor_config_t br_source_compressor = BR_COMP_DEFAULTS;
static uint32_t br_source_compressor_revision = 0xffffffffu;
#endif

/* One immutable block's controls, captured after source preparation and
 * consumed by the next block's FX pass in the optional 32-frame pipeline. */
typedef struct {
    br_sound_t sound[BR_PARTS];
    br_fx_config_t fx[BR_PARTS];
    br_master_fx_t master_fx;
    br_compressor_config_t compressor;
    uint32_t revision;
    uint8_t reverb_size, reverb_decay, reverb_lfo_active;
} br_pipeline_controls_t;
typedef struct {
    int32_t bus[BR_PARTS][BR_BLOCK];
    int32_t key[BR_PARTS][BR_BLOCK];
    br_pipeline_controls_t controls;
    uint32_t frames, valid;
} br_pipeline_frame_t;

/* In a single in-flight block the frozen detector selects at most one kit
 * lane. Synth detectors read their bus. Keep separate source and post-gain
 * rows so that only the kit finalizer can publish the finished detector.
 * The experimental overlapping pipeline retains its per-part keys. */
#ifndef BR_AUDIO_COMPACT_SCRATCH
#define BR_AUDIO_COMPACT_SCRATCH BR_AUDIO_FUSION_ONLY_BUILD
#endif
#if BR_AUDIO_COMPACT_SCRATCH && !BR_AUDIO_FUSION_ONLY_BUILD
#error "compact audio scratch requires a single in-flight block"
#endif
#if BR_AUDIO_COMPACT_SCRATCH
#define BR_COMP_KEY_ROWS 1u
/* The four-way source already has one unsaturated row per lane. */
#define BR_KIT_KEY_ROWS (BR_AUDIO_FUSION_FOUR_WAY_KIT ? 0u : 1u)
#define BR_FX_SCRATCH_ROWS 2u
#else
#define BR_COMP_KEY_ROWS BR_PARTS
#define BR_KIT_KEY_ROWS BR_AUDIO_KIT_JOB_LANES
#define BR_FX_SCRATCH_ROWS BR_PARTS
#endif
#ifdef BR_SPLIT_AUDIO
extern int32_t br_comp_key[BR_COMP_KEY_ROWS][BR_BLOCK];
#elif defined(__ELF__) && !defined(DINGHY_HOST) && !defined(DINGHY_WEB)
static int32_t br_comp_key[BR_COMP_KEY_ROWS][BR_BLOCK] __attribute__((section(".pool")));
#else
static int32_t br_comp_key[BR_COMP_KEY_ROWS][BR_BLOCK];
#endif

static inline int32_t *br_comp_key_row(uint32_t part)
{
    return br_comp_key[BR_AUDIO_COMPACT_SCRATCH ? 0u : part];
}

/* Audio owner: original BRAIDS adapter and compact drum state live in its pool.
 * Main-loop note methods enqueue events; render is the sole DSP-state writer. */
#ifdef BR_SPLIT_AUDIO
void br_engine_init(void);
void br_engine_render(int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n);
void br_engine_post_join_finish(void);
uint32_t br_engine_late_drop_get(void);
void br_audio_late_drop_snapshot(uint32_t out[9]);
void br_audio_late_drop_reset(void);
void br_engine_pipeline_begin(br_pipeline_frame_t *previous, int32_t *out, uint32_t n);
/* 1 = output complete/safe; 0 = failed but worker is contained and output
 * cleared; 2 = worker ownership could not be revoked, so output must not be
 * touched or reused. */
uint32_t br_engine_pipeline_finish(void);
uint32_t br_engine_pipeline_capture(br_pipeline_frame_t *current,
                                    int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n);
void br_engine_pipeline_reset(void);
void br_engine_pipeline_source_deadline_set(uint32_t absolute_tick);
void br_engine_pipeline_source_deadline_clear(void);
uint32_t br_engine_pipeline_mode_get(void);
uint32_t br_engine_pipeline_uncontained_fault_get(void);
uint32_t br_engine_pipeline_mode_set(uint32_t mode);
uint32_t br_engine_pipeline_generation_get(void);
#if BR_CAP_WHEELS && defined(FM1_DEVICE)
extern volatile int32_t br_smk_bend_q7[BR_SYNTH_PARTS];
extern volatile uint8_t br_smk_mod_wheel[BR_SYNTH_PARTS];
#endif
void br_engine_note_on(uint32_t part, uint32_t note, uint32_t velocity);
void br_engine_note_off(uint32_t part, uint32_t note);
void br_engine_note_on_tagged(uint32_t part, uint32_t note, uint32_t velocity, uint32_t tag);
void br_engine_note_off_tagged(uint32_t part, uint32_t note, uint32_t tag);
/* Legacy global POLY setting: inherited by tracks restored from older sessions. */
#ifdef BR_SPLIT_AUDIO
extern volatile uint8_t br_poly_user_off;
#else
static volatile uint8_t br_poly_user_off;
#endif
uint32_t br_poly_live_ready(uint32_t part);
uint32_t br_engine_midi_room(void);
void br_engine_midi_transport(uint8_t status);
uint32_t br_engine_metro_frames(void);      /* frames into the current beat (metronome_click.h) */
uint32_t br_engine_quarter_frames(void);    /* frames per quarter note at the current tempo */
void br_engine_note_arrival(uint32_t tick);
void br_engine_note_arrival_end(void);
void br_engine_note_clock(uint32_t tick);
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
void br_engine_clock_diag_snapshot(uint32_t out[23]);
uint32_t br_engine_clock_stop_word(void);   /* why a followed clock stopped the transport (midi_clock_diag.h) */
void br_engine_clock_dma_edge(uint32_t tick, uint32_t half, uint32_t lead_frames);
void br_engine_clock_dma_invalid(void);
void br_engine_clock_midi_event(uint8_t status, uint32_t tick, uint32_t generation);
uint32_t br_engine_clock_hand_start(void);
void br_engine_clock_source_changed(uint32_t tick);
#endif
uint32_t br_engine_record_clock(uint32_t part);
uint32_t br_engine_step_duration(uint32_t part, uint32_t step);
void br_engine_part_off(uint32_t part);
void br_engine_all_off(void);
int br_engine_quiet(void);
uint32_t br_engine_paused_mutes(void);
const char *br_preset_name(uint32_t preset);
void br_preset_sound(uint32_t preset, br_sound_t *sound);
void br_fx_init(void);
void br_fx_warm_controls_quiescent(void);
void br_fx_process(int32_t bus[BR_PARTS][BR_BLOCK], int32_t *out, uint32_t n);
void br_fx_set_serial_mode(uint32_t enabled);
uint32_t br_fx_serial_mode_get(void);
int br_fx_quiet(void);
uint32_t br_fx_delay_samples(uint32_t value);
uint32_t br_fx_delay_note_index(uint32_t stored);
uint32_t br_fx_delay_note_store(uint32_t index);
uint32_t br_fx_delay_choice(uint32_t stored, uint32_t short_note);
uint32_t br_fx_delay_choice_samples(uint32_t choice);
void br_fx_delay_choice_set(uint32_t choice, uint32_t *stored, uint8_t *short_note);
uint32_t br_mod_rate_inc(uint32_t rate);   /* MOD RATE 0..127 -> LFO phase step per 44.1 kHz sample */
uint32_t br_mod_depth_span(uint32_t engine, uint32_t depth, uint32_t rate);  /* delay sweep, 44.1 kHz samples */
uint32_t br_mod_depth_cents(uint32_t engine, uint32_t depth, uint32_t rate); /* CHORUS / VIBRATO deviation */
int32_t br_clip(int32_t x, int32_t low, int32_t high);
uint32_t br_time_samples(uint32_t value, uint32_t decay_curve); /* 0: attack, else decay/release */
uint32_t br_lpg_release_samples(void);
uint32_t br_lpg_gate_samples(uint32_t value);
uint32_t br_lfo_rate_hz_q20(uint32_t rate_q8);   /* LFO rate, v in Q8 -> Hz in Q20 */
uint32_t br_lfo_sync_sixteenths(uint32_t division);   /* a synced LFO's cycle in sixteenth notes, division 0..15 */
uint32_t br_audio_lfo_phase(uint32_t part, uint32_t lfo);
uint32_t br_audio_global_lfo_phase(void);
uint32_t br_audio_global_lfo_target_value(uint32_t target, uint32_t base, uint32_t maximum);
#if BR_MODEL_MOD
uint32_t br_audio_model_target(uint32_t part, uint32_t fallback);
#endif
void br_engine_record_position(uint32_t part, uint32_t *step, uint32_t *elapsed, uint32_t *duration, uint32_t *unit);
void br_engine_record_skip(uint32_t part, uint32_t step, uint32_t lane);
int32_t br_audio_patch_value(uint32_t part, uint32_t slot);
int32_t br_comp_threshold_db(uint32_t value);
uint32_t br_comp_attack_samples(uint32_t value);
uint32_t br_comp_release_samples(uint32_t value);
uint32_t br_comp_hold_samples(uint32_t value);
#else
/* The single-file fallback profile has no source/FX overlap pipeline. Keep
 * dinghy's shared audio callback linkable with the selector safely off. */
static inline void br_engine_pipeline_begin(br_pipeline_frame_t *previous,
                                             int32_t *out, uint32_t n)
{ (void)previous; (void)out; (void)n; }
static inline uint32_t br_engine_pipeline_finish(void) { return 1u; }
static inline uint32_t br_engine_pipeline_capture(br_pipeline_frame_t *current,
                                                   int32_t bus[BR_PARTS][BR_BLOCK],
                                                   uint32_t n)
{ (void)current; (void)bus; (void)n; return 0u; }
static inline void br_engine_pipeline_reset(void) { }
static inline uint32_t br_engine_pipeline_mode_get(void) { return 0u; }
uint32_t br_engine_pipeline_uncontained_fault_get(void);
static inline uint32_t br_engine_pipeline_mode_set(uint32_t mode)
{ (void)mode; return 0u; }
static inline uint32_t br_engine_pipeline_generation_get(void) { return 0u; }
static void br_engine_init(void);
static void br_engine_render(int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n);
static void br_engine_post_join_finish(void);
static inline uint32_t br_engine_late_drop_get(void) { return 0u; }
static inline void br_audio_late_drop_snapshot(uint32_t out[9])
{ for (uint32_t i = 0u; i < 9u; ++i) out[i] = 0u; }
static inline void br_audio_late_drop_reset(void) { }
static void br_engine_note_on(uint32_t part, uint32_t note, uint32_t velocity);
static void br_engine_note_off(uint32_t part, uint32_t note);
static void br_engine_note_on_tagged(uint32_t part, uint32_t note, uint32_t velocity, uint32_t tag);
static void br_engine_note_off_tagged(uint32_t part, uint32_t note, uint32_t tag);
static uint32_t br_engine_midi_room(void);
static void br_engine_midi_transport(uint8_t status);
static uint32_t br_engine_metro_frames(void);
static uint32_t br_engine_quarter_frames(void);
static void br_engine_note_arrival(uint32_t tick);
static void br_engine_note_arrival_end(void);
static void br_engine_note_clock(uint32_t tick);
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
static void br_engine_clock_diag_snapshot(uint32_t out[23]);
static uint32_t br_engine_clock_stop_word(void);
static void br_engine_clock_dma_edge(uint32_t tick, uint32_t half, uint32_t lead_frames);
static void br_engine_clock_dma_invalid(void);
static void br_engine_clock_midi_event(uint8_t status, uint32_t tick, uint32_t generation);
static uint32_t br_engine_clock_hand_start(void);
static void br_engine_clock_source_changed(uint32_t tick);
#endif
static uint32_t br_engine_record_clock(uint32_t part);
static uint32_t br_engine_step_duration(uint32_t part, uint32_t step);
static void br_engine_part_off(uint32_t part);
static void br_engine_all_off(void);
static int br_engine_quiet(void);
static uint32_t br_engine_paused_mutes(void);
static void br_fx_warm_controls_quiescent(void);
static int br_fx_quiet(void);
static const char *br_preset_name(uint32_t preset);
static void br_preset_sound(uint32_t preset, br_sound_t *sound);
#endif

/* Clear volatile key-down recording state after startup or session restore. */
void br_ui_recording_state_reset(void);

#if !BR_AUDIO_FUSION_ONLY_BUILD
void br_fx_capture_pipeline_controls(br_pipeline_controls_t *controls);
void br_fx_process_pipeline(int32_t bus[BR_PARTS][BR_BLOCK],
                            int32_t keys[BR_PARTS][BR_BLOCK],
                            const br_pipeline_controls_t *controls,
                            int32_t *out, uint32_t n);
uint32_t br_fx_process_pipeline_reverse_start(int32_t bus[BR_PARTS][BR_BLOCK],
    int32_t keys[BR_PARTS][BR_BLOCK], const br_pipeline_controls_t *controls,
    int32_t *out, uint32_t n);
uint32_t br_fx_process_pipeline_hybrid_start(
    int32_t bus[BR_PARTS][BR_BLOCK], int32_t keys[BR_PARTS][BR_BLOCK],
    const br_pipeline_controls_t *controls, int32_t *out, uint32_t n,
    uint32_t fx_valid, void *source_queue);
uint32_t br_fx_process_pipeline_reverse_finish(int32_t *out, uint32_t n,
                                                uint32_t timeout_ticks);
#endif

#endif

#if defined(FM1_DEVICE)
extern volatile uint32_t br_diagnostic_synth_ticks;
/* Absolute T4 stamps through the serial tail of the current half (0 = not
 * reached), read by the platform at ACK for diagnostic command 0xC8. */
#define BR_TAIL_FX_START 0u
#define BR_TAIL_MIX_END 1u
#define BR_TAIL_WAIT_END 2u
#define BR_TAIL_FX_END 3u
#define BR_TAIL_COMMIT_START 4u
#define BR_TAIL_COMMIT_END 5u
#define BR_TAIL_STAMPS 6u
extern volatile uint32_t br_tail_stamp[BR_TAIL_STAMPS];
/* Sub-stamps between the CPU1 join and the FX stage, read via 0xCA:
 * validation done, scheduler history done, diagnostics/predictor done,
 * modulation start, modulation done. */
#define BR_GAP_STAMPS 5u
extern volatile uint32_t br_gap_stamp[BR_GAP_STAMPS];
/* Shared-reverb job: blocks run, guard hits, last and worst job ticks (0xCD). */
extern volatile uint32_t br_gr_stats[8];
/* The app passes the block's output gain before the FX stage; when CPU1's
 * master-FX stream also applies it, the platform skips its own scaling. */
extern volatile int32_t br_fx_output_gain_q12;
extern volatile uint32_t br_fx_output_scale_request, br_fx_output_prescaled;
#endif

#if defined(FM1_DEVICE) || defined(BR_DIAGNOSTIC_TEST)
BR_AUDIO_API uint32_t br_fx_bounded_pole_benchmark(uint32_t mode, uint32_t seed);
#endif
