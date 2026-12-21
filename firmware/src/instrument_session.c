/* SPDX-License-Identifier: GPL-3.0-only */
#include <stddef.h>
#define BR_V17_NAMES 0
#define BR_V17_RUNTIME 1
#include "instrument_session_v17.h"
#include "smk37_play_save.h"

typedef struct { uint8_t b[BR_V17_TOTAL_LEN]; } br_session_t;
_Static_assert(sizeof(br_session_t) == 3584u, "v17 session length");
_Static_assert(sizeof(br_session_t) <= 4084u, "session fits settings sector");

extern volatile uint8_t br_midi_channels[7];
extern volatile uint8_t br_midi_clock_enabled;
extern volatile uint8_t br_midi_clock_out, br_midi_clock_hand;
static void br_monitor_set(uint32_t on);
static uint32_t br_restore_preset(uint32_t part, uint32_t preset);
static uint32_t br_monitor_on(void);
#if BR_PRODUCT_SMK37
/* Defined in instrument_ui.c (included after this file): the play settings. */
static void br_smk_play_settings_get(br_play_settings_t *s);
static void br_smk_play_settings_set(const br_play_settings_t *s);
#endif
#if defined(__ELF__) && !defined(DINGHY_HOST) && !defined(DINGHY_WEB)
static br_session_t br_pending_save __attribute__((section(".pool"), aligned(4)));
static br_session_t br_loaded __attribute__((section(".pool"), aligned(4)));
#else
static br_session_t br_pending_save __attribute__((aligned(4))),
    br_loaded __attribute__((aligned(4)));
#endif
static uint8_t br_save_pending;
/* The chord block (docs/SESSION-CHORD-BLOCK.md): 192 little-endian u16, [part][step], the chord bits of
 * each ON synth step. It stages a SAVE and receives the block at boot. */
#define BR_CHORD_BLOCK_BYTES (BR_SYNTH_PARTS * BR_STEPS * 2u)
static uint8_t br_pending_chords[BR_CHORD_BLOCK_BYTES] __attribute__((aligned(4)));
/* br_legacy_migration_pending stays 0: no legacy record is ever adopted (kept
 * for the SAVE-protection status bits). br_invalid_session_pending: the settings
 * sector holds bytes that are not a v17 session; ordinary SAVE must not erase
 * them. */
static uint8_t br_legacy_migration_pending, br_invalid_session_pending;

static uint32_t br_session_legacy_migration_pending(void)
{ return br_legacy_migration_pending != 0u; }

static uint32_t br_session_save_blocked(void)
{ return br_legacy_migration_pending != 0u || br_invalid_session_pending != 0u; }

/* Project scratch is independent of protected settings flash. */
static uint32_t br_pattern_session_scratch_blocked(void)
{
#if defined(FM1_PATTERN_DEVICE) && FM1_PATTERN_DEVICE && defined(FM1_PATTERN_V16_ONLY) && FM1_PATTERN_V16_ONLY
    return br_legacy_migration_pending != 0u;
#else
    return br_session_save_blocked();
#endif
}

/* ---- Row bindings: one per table row, in table order. ---- */
enum { BR_VB_NONE, BR_VB_PART, BR_VB_PEND, BR_VB_SEQDEF, BR_VB_RECQ, BR_VB_MASTER, BR_VB_KIT,
       BR_VB_PUNCH, BR_VB_MIDI, BR_VB_BPM, BR_VB_SWING, BR_VB_UIPART, BR_VB_OCTAVE, BR_VB_ARPON,
       BR_VB_LEVELER, BR_VB_FADER_LINK, BR_VB_SPECIAL };
enum { BR_VW_U8, BR_VW_S8, BR_VW_U16, BR_VW_WORD };        /* width of the runtime home */
enum { BR_VS_POLY, BR_VS_MONITOR, BR_VS_REVERB_TYPE, BR_VS_PRESET, BR_VS_VOICE, BR_VS_LANE_MUTE, BR_VS_PLAY_A, BR_VS_PLAY_B,
       BR_VS_CHORD_STYLE, BR_VS_CHORD_EXT, BR_VS_CHORD_SECRETS, BR_VS_GLOBAL_LFO_SYNC, BR_VS_CLOCK };
typedef struct { uint8_t base, type; uint16_t off; } br_v17_bind_t; /* type: width | element stride << 2 */
#define BR_VBIND(b, w, o, stride) { (uint8_t)(b), (uint8_t)((w) | (stride) << 2), (uint16_t)(o) }
#define BR_VPART(m) BR_VBIND(BR_VB_PART, BR_VW_WORD, offsetof(br_part_t, m), 0)
#define BR_VMASTER(m) BR_VBIND(BR_VB_MASTER, BR_VW_WORD, offsetof(br_master_t, m), 0)
#define BR_VKIT(m, stride) BR_VBIND(BR_VB_KIT, BR_VW_WORD, offsetof(br_part_t, m), stride)
#define BR_VPEND(m) BR_VBIND(BR_VB_PEND, BR_VW_U8, offsetof(br_part_pending_t, m), 0)
#define BR_VPUNCH(m) BR_VBIND(BR_VB_PUNCH, BR_VW_U8, offsetof(br_punch_cfg_t, m), 0)
#define BR_VSPECIAL(id) BR_VBIND(BR_VB_SPECIAL, 0, id, 0)
#define BR_VNONE BR_VBIND(BR_VB_NONE, 0, 0, 0)
typedef __typeof__(br_ui.seq_default[0][0]) br_seq_default_t;
#define BR_VSEQDEF(lane, m, w) BR_VBIND(BR_VB_SEQDEF, w, \
    (BR_DRUM_PART * ((lane) ? 1u : 0u)) * sizeof br_ui.seq_default[0] + (lane) * sizeof(br_seq_default_t) + \
    offsetof(br_seq_default_t, m), (lane) ? sizeof(br_seq_default_t) : 0u)
static const br_v17_bind_t br_v17_binds[BR_V17_ROW_COUNT] = {
    /* GLOBAL */
    BR_VBIND(BR_VB_BPM, BR_VW_WORD, 0, 0), BR_VBIND(BR_VB_SWING, BR_VW_WORD, 0, 0),
    BR_VBIND(BR_VB_UIPART, BR_VW_WORD, 0, 0), BR_VBIND(BR_VB_OCTAVE, BR_VW_S8, 0, 0),
    BR_VBIND(BR_VB_ARPON, BR_VW_WORD, 0, 0), BR_VSPECIAL(BR_VS_POLY), BR_VSPECIAL(BR_VS_MONITOR),
    BR_VSPECIAL(BR_VS_CLOCK),
    BR_VBIND(BR_VB_MIDI, BR_VW_U8, 0, 0), BR_VBIND(BR_VB_MIDI, BR_VW_U8, 1, 0), BR_VBIND(BR_VB_MIDI, BR_VW_U8, 2, 0),
    BR_VBIND(BR_VB_MIDI, BR_VW_U8, 3, 0), BR_VBIND(BR_VB_MIDI, BR_VW_U8, 4, 0), BR_VBIND(BR_VB_MIDI, BR_VW_U8, 5, 0),
    BR_VBIND(BR_VB_MIDI, BR_VW_U8, 6, 0), BR_VBIND(BR_VB_FADER_LINK, BR_VW_U8, 0, 0),
    BR_VMASTER(global_lfo.wave), BR_VMASTER(global_lfo.rate),
    BR_VMASTER(global_lfo.depth), BR_VMASTER(global_lfo.target),
    /* MASTER */
    BR_VMASTER(fx.filter), BR_VMASTER(fx.resonance), BR_VMASTER(fx.env_depth), BR_VMASTER(fx.smooth),
    BR_VMASTER(fx.heat_type), BR_VMASTER(fx.heat_amount),
    BR_VMASTER(comp.source), BR_VMASTER(comp.threshold), BR_VMASTER(comp.ratio), BR_VMASTER(comp.makeup),
    BR_VMASTER(comp.attack), BR_VMASTER(comp.release), BR_VMASTER(comp.hold), BR_VMASTER(comp.mix),
    BR_VBIND(BR_VB_LEVELER, BR_VW_U8, 0, 0), BR_VSPECIAL(BR_VS_REVERB_TYPE),
    BR_VMASTER(reverb_size), BR_VMASTER(reverb_decay),
    BR_VBIND(BR_VB_MASTER, BR_VW_U8, offsetof(br_master_t, reverb_extra) + 0u, 0),
    BR_VBIND(BR_VB_MASTER, BR_VW_U8, offsetof(br_master_t, reverb_extra) + 1u, 0),
    BR_VBIND(BR_VB_MASTER, BR_VW_U8, offsetof(br_master_t, reverb_extra) + 2u, 0),
    BR_VBIND(BR_VB_MASTER, BR_VW_U8, offsetof(br_master_t, reverb_extra) + 3u, 0),
    BR_VBIND(BR_VB_MASTER, BR_VW_U8, offsetof(br_master_t, reverb_extra) + 4u, 0),
    BR_VBIND(BR_VB_MASTER, BR_VW_U8, offsetof(br_master_t, reverb_manual), 0),
    BR_VBIND(BR_VB_MASTER, BR_VW_WORD, offsetof(br_master_t, global_route[0].source), sizeof(br_route_config_t)),
    BR_VBIND(BR_VB_MASTER, BR_VW_WORD, offsetof(br_master_t, global_route[0].target), sizeof(br_route_config_t)),
    BR_VBIND(BR_VB_MASTER, BR_VW_WORD, offsetof(br_master_t, global_route[0].amount), sizeof(br_route_config_t)),
    BR_VBIND(BR_VB_MASTER, BR_VW_WORD, offsetof(br_master_t, global_route[0].enabled), sizeof(br_route_config_t)),
    /* TRACKS (one block per track) */
    BR_VSPECIAL(BR_VS_PRESET), BR_VPART(sound.timbre), BR_VPART(sound.color), BR_VPART(sound.plaits_harmonics),
    BR_VPART(sound.plaits_aux), BR_VPART(sound.tune), BR_VPART(sound.level), BR_VPART(sound.pan),
    BR_VPART(sound.mute), BR_VPART(sound.attack), BR_VPART(sound.decay), BR_VPART(sound.sustain),
    BR_VPART(sound.release), BR_VPART(sound.filter), BR_VPART(sound.filter_resonance),
    BR_VPART(sound.filter_keytrack), BR_VPART(sound.filter_env_depth), BR_VPART(sound.timbre_mod),
    BR_VPART(sound.fm_mod), BR_VPART(sound.morph_mod),
    BR_VPART(mod.attack), BR_VPART(mod.decay), BR_VPART(mod.sustain), BR_VPART(mod.release),
    BR_VPART(mod.amount), BR_VPART(mod.target), BR_VPART(mod.loop), BR_VPART(mod.retrigger),
    BR_VPART(mod.lfo[0].wave), BR_VPART(mod.lfo[0].rate), BR_VPART(mod.lfo[0].depth), BR_VPART(mod.lfo[0].target),
    BR_VPEND(lfo_sync[0]), BR_VPEND(lfo_division[0]), BR_VPEND(lfo_key_reset[0]), BR_VPEND(lfo_fade_in[0]),
    BR_VPART(mod.lfo[1].wave), BR_VPART(mod.lfo[1].rate), BR_VPART(mod.lfo[1].depth), BR_VPART(mod.lfo[1].target),
    BR_VPEND(lfo_sync[1]), BR_VPEND(lfo_division[1]), BR_VPEND(lfo_key_reset[1]), BR_VPEND(lfo_fade_in[1]),
    BR_VBIND(BR_VB_PART, BR_VW_WORD, offsetof(br_part_t, mod.route[0].source), sizeof(br_route_config_t)),
    BR_VBIND(BR_VB_PART, BR_VW_WORD, offsetof(br_part_t, mod.route[0].target), sizeof(br_route_config_t)),
    BR_VBIND(BR_VB_PART, BR_VW_WORD, offsetof(br_part_t, mod.route[0].amount), sizeof(br_route_config_t)),
    BR_VBIND(BR_VB_PART, BR_VW_WORD, offsetof(br_part_t, mod.route[0].enabled), sizeof(br_route_config_t)),
    BR_VPART(sound.drive), BR_VPART(fx.drive_mode), BR_VPART(fx.drive_gain), BR_VPART(fx.drive_tone),
    BR_VPART(sound.delay), BR_VPART(fx.delay_engine), BR_VPART(fx.delay_time), BR_VPART(fx.delay_feedback),
    BR_VPEND(delay_width), BR_VPEND(delay_tone), BR_VPEND(delay_wow_rate),
    BR_VPART(sound.reverb), BR_VPART(fx.mod_mix), BR_VPART(fx.mod_engine), BR_VPART(fx.mod_rate),
    BR_VPART(fx.mod_depth), BR_VPEND(mod_feedback),
    BR_VPART(length), BR_VPART(division), BR_VBIND(BR_VB_RECQ, BR_VW_U8, 0, 0),
    BR_VPART(arp_mode), BR_VPART(arp_rate), BR_VPART(arp_octaves), BR_VPART(arp_gate),
    BR_VPART(arp_latch), BR_VPART(arp_swing), BR_VPART(arp_repeat),
    BR_VSEQDEF(0, note, BR_VW_U8), BR_VSEQDEF(0, length, BR_VW_U16), BR_VSEQDEF(0, velocity, BR_VW_U8),
    BR_VSEQDEF(0, condition, BR_VW_U8), BR_VPART(sound.voice_mode), BR_VPART(sound.harmonics_mod), BR_VPEND(delay_short), BR_VPEND(drive_bias),
    /* KIT (lanes 0..3 of the kit track) */
    BR_VSPECIAL(BR_VS_VOICE), BR_VKIT(lane_level[0], sizeof(uint32_t)), BR_VSPECIAL(BR_VS_LANE_MUTE),
    BR_VKIT(sound.gate, 0), BR_VKIT(sound.drum_snap, 0),
    /* v22: the four old punch-mode bytes. br_punch_cfg's mode fields are no longer saved (the punch keys pick
     * the mode live); they keep their compiled defaults and the old bytes are ignored on read. */
    BR_VSPECIAL(BR_VS_CHORD_STYLE), BR_VSPECIAL(BR_VS_CHORD_EXT), BR_VSPECIAL(BR_VS_CHORD_SECRETS), BR_VSPECIAL(BR_VS_GLOBAL_LFO_SYNC),
    BR_VPUNCH(echo_fb), BR_VPUNCH(filter_amount), BR_VPUNCH(trem_depth),
    BR_VSEQDEF(1, note, BR_VW_U8), BR_VSEQDEF(1, length, BR_VW_U16), BR_VSEQDEF(1, velocity, BR_VW_U8),
    BR_VSEQDEF(1, condition, BR_VW_U8), BR_VNONE,
    BR_VSPECIAL(BR_VS_PLAY_A), BR_VSPECIAL(BR_VS_PLAY_B),
};
_Static_assert(sizeof br_v17_binds / sizeof br_v17_binds[0] == BR_V17_ROW_COUNT, "one binding per table row");

/* The TEMPO screen's POLY switch exists where instrument_ui.c's BR_POLY_UI is 1. */
#if ((defined(FM1_DEVICE) && defined(FM1_PATTERN_TARGET) && FM1_PATTERN_TARGET) || \
     (defined(DINGHY_HOST) && defined(BR_SPLIT_AUDIO)))
#define BR_POLY_OFF_HOME br_poly_user_off
#else
static uint8_t br_poly_saved_off;   /* no polyphony in this build: kept so the setting survives */
#define BR_POLY_OFF_HOME br_poly_saved_off
#endif
/* SMK-37 Pro "fader link" (smk37_fader_logic.h): 1 = fader 1 sets T1 and T2, fader 2 is
 * ignored in the track-level bank. Saved in GLOBAL; the FM-1 saves and restores it and never reads it. */
static uint8_t br_smk_fader_link;
static const uint8_t br_reverb_type_id[3] = {BR_REVERB_ROOM, BR_REVERB_HALL, BR_REVERB_SPACE};

static volatile uint8_t *br_v17_home(const br_v17_bind_t *b, uint32_t rep, uint32_t k)
{
    volatile uint8_t *p;
    uint32_t stride = 0u;
    switch (b->base) {
    case BR_VB_PART: p = (volatile uint8_t *)&br_part[0]; stride = sizeof(br_part_t); break;
    case BR_VB_PEND: p = (volatile uint8_t *)&br_part_pending[0]; stride = sizeof(br_part_pending_t); break;
    case BR_VB_SEQDEF: p = (volatile uint8_t *)&br_ui.seq_default[0][0]; stride = sizeof br_ui.seq_default[0]; break;
    case BR_VB_RECQ: p = (volatile uint8_t *)&br_seq_record_quantize[0]; stride = 1u; break;
    case BR_VB_MASTER: p = (volatile uint8_t *)&br_master; break;
    case BR_VB_KIT: p = (volatile uint8_t *)&br_part[BR_DRUM_PART]; break;
    case BR_VB_PUNCH: p = (volatile uint8_t *)&br_punch_cfg; break;
    case BR_VB_MIDI: p = br_midi_channels; break;
    case BR_VB_BPM: p = (volatile uint8_t *)&br_bpm; break;
    case BR_VB_SWING: p = (volatile uint8_t *)&br_swing; break;
    case BR_VB_UIPART: p = (volatile uint8_t *)&br_ui.part; break;
    case BR_VB_OCTAVE: p = (volatile uint8_t *)&br_ui.octave; break;
    case BR_VB_ARPON: p = (volatile uint8_t *)&br_arp_on; break;
    case BR_VB_FADER_LINK: p = &br_smk_fader_link; break;
    default: p = &br_leveler_on; break;                    /* BR_VB_LEVELER */
    }
    return p + rep * stride + b->off + k * (uint32_t)(b->type >> 2);
}

/* ---- Capture ---- */
static uint32_t br_v17_clamps;    /* values clamped by the last capture or restore */

static uint32_t br_v17_play_byte(uint32_t which)   /* 0 play_a, 1 play_b, 2 chord_style, 3 chord_ext_add, 4 chord_secrets */
{
    uint8_t a = 0u, b = 0u, c[3] = {0u, 0u, 0u};
#if BR_PRODUCT_SMK37
    br_play_settings_t s;
    br_play_defaults(&s);
    br_smk_play_settings_get(&s);
    br_play_pack(&s, &a, &b, &br_v17_clamps);
    br_play_chord_pack(&s, c, &br_v17_clamps);
#endif
    return which == 0u ? a : which == 1u ? b : c[which - 2u];
}

/* The runtime value of row `row`, element k, track rep. */
static int32_t br_v17_get(uint32_t row, uint32_t rep, uint32_t k)
{
    const br_v17_bind_t *b = &br_v17_binds[row];
    volatile uint8_t *p;
    if (b->base == BR_VB_SPECIAL) {
        switch (b->off) {
        case BR_VS_POLY: return !BR_POLY_OFF_HOME;
        case BR_VS_MONITOR: return (int32_t)br_monitor_on();
        case BR_VS_REVERB_TYPE:
            return br_master.reverb_engine == BR_REVERB_HALL ? 1 :
                br_master.reverb_engine == BR_REVERB_SPACE || br_master.reverb_engine == BR_REVERB_ETHEREAL ? 2 : 0;
        case BR_VS_PRESET: return (int32_t)br_part[rep].sound.preset;
        case BR_VS_VOICE:   /* v23: the lane's sound with its PITCH above it */
            return (int32_t)br_v23_voice_byte(br_drum_lane_choice(br_part[BR_DRUM_PART].sound.drum_voice_mask, k),
                br_drum_lane_shape(br_part[BR_DRUM_PART].sound.drum_lane_tune, k));
        case BR_VS_PLAY_A: case BR_VS_PLAY_B: return (int32_t)br_v17_play_byte(b->off == BR_VS_PLAY_B);
        case BR_VS_CHORD_STYLE: case BR_VS_CHORD_EXT: case BR_VS_CHORD_SECRETS:
            return (int32_t)br_v17_play_byte(2u + (b->off - BR_VS_CHORD_STYLE));
        case BR_VS_GLOBAL_LFO_SYNC: return (int32_t)br_global_lfo_sync_div;
        case BR_VS_CLOCK: return br_midi_clock_enabled ? 1 : 0;   /* SEND and CLOCK are saved in their bits (BR_V17_CLOCK_SEND_BIT, _HAND_BIT): 1.0 takes a 2 here for 1 */
        default:   /* BR_VS_LANE_MUTE; v23: the lane's DECAY and TONE above the mute */
            return (int32_t)br_v23_mute_byte(br_kit_mute_mask >> k,
                br_drum_lane_shape(br_part[BR_DRUM_PART].sound.drum_lane_decay, k),
                br_drum_lane_shape(br_part[BR_DRUM_PART].sound.drum_lane_tone, k));
        }
    }
    p = br_v17_home(b, rep, k);
    switch (b->type & 3u) {
    case BR_VW_U8: return *p;
    case BR_VW_S8: return *(volatile int8_t *)&p[0];
    case BR_VW_U16: return *(volatile uint16_t *)&p[0];
    default: return *(volatile int32_t *)&p[0];
    }
}

static void br_v17_set(uint32_t row, uint32_t rep, uint32_t k, int32_t v)
{
    const br_v17_bind_t *b = &br_v17_binds[row];
    volatile uint8_t *p;
    if (b->base == BR_VB_SPECIAL) {
        switch (b->off) {
        case BR_VS_POLY: BR_POLY_OFF_HOME = (uint8_t)!v; break;
        case BR_VS_MONITOR: br_monitor_set((uint32_t)v); break;
        case BR_VS_REVERB_TYPE: br_master.reverb_engine = br_reverb_type_id[v]; break;
        case BR_VS_PRESET: {
            /* The track takes the preset's whole sound first; every saved field
             * that follows overwrites its part of it. */
            br_sound_t sound;
            br_preset_sound(br_restore_preset(rep, (uint32_t)v), &sound);
            br_part[rep].sound = sound;
            break;
        }
        case BR_VS_VOICE: {
            volatile br_sound_t *kit = &br_part[BR_DRUM_PART].sound;
            kit->drum_voice_mask = br_drum_set_lane_choice(kit->drum_voice_mask, k, (uint32_t)v);
            kit->drum_lane_tune = br_drum_set_lane_shape(kit->drum_lane_tune, k, br_v23_tune((uint32_t)v));
            break;
        }
        case BR_VS_PLAY_A: case BR_VS_PLAY_B: case BR_VS_CHORD_STYLE: case BR_VS_CHORD_EXT: case BR_VS_CHORD_SECRETS:
            break;   /* applied together after the walk, see br_restore */
        case BR_VS_GLOBAL_LFO_SYNC: br_global_lfo_sync_div = (uint8_t)v; break;
        case BR_VS_CLOCK:   /* 2: a record of a 1.1 build up to 3575; CLOCK comes from its bit after the walk */
            br_midi_clock_enabled = (uint8_t)(v == 1); br_midi_clock_out = (uint8_t)(v == 2); br_midi_clock_hand = 0u; break;
        default: {
            volatile br_sound_t *kit = &br_part[BR_DRUM_PART].sound;
            br_kit_mute_mask = (br_kit_mute_mask & ~(1u << k)) | (((uint32_t)v & 1u) << k);
            kit->drum_lane_decay = br_drum_set_lane_shape(kit->drum_lane_decay, k, br_v23_shape((uint32_t)v, 0u));
            kit->drum_lane_tone = br_drum_set_lane_shape(kit->drum_lane_tone, k, br_v23_shape((uint32_t)v, 1u));
            break;
        }
        }
        return;
    }
    p = br_v17_home(b, rep, k);
    switch (b->type & 3u) {
    case BR_VW_U8: case BR_VW_S8: *p = (uint8_t)v; break;
    case BR_VW_U16: *(volatile uint16_t *)&p[0] = (uint16_t)v; break;
    default: *(volatile int32_t *)&p[0] = v; break;
    }
}

/* Persisted records keep the complete 77-ID catalog across target builds.
 * The drum track has one engine: a record that names a retired kit (Braids 48,
 * 80S 49, 90S 50) loads with the Plaits kit and keeps its saved knob values. */
static uint32_t br_restore_preset(uint32_t part, uint32_t preset)
{
    if (part == BR_DRUM_PART && preset >= BR_KIT_RETIRED_BRAIDS && preset <= BR_KIT_909)
        return BR_KIT_PLAITS;
#if !BR_ENABLE_PLAITS
    if (preset >= BR_FIRST_PLAITS && preset < BR_FIRST_PLAITS + BR_PLAITS_MODEL_COUNT) return 0u;
#endif
    return preset;
}

/* The on-disk catalog decides, not the models compiled into this image. */
static int br_session_preset_role_valid(uint32_t part, uint32_t preset)
{
    if (part < BR_SYNTH_PARTS) return br_is_plaits(preset);
    return (preset >= BR_KIT_RETIRED_BRAIDS && preset <= BR_KIT_909) || preset == BR_KIT_PLAITS;
}

/* ---- Structure ---- */
typedef struct { const uint8_t *p[BR_V17_SEC_PATTERN + 1u]; uint16_t len[BR_V17_SEC_PATTERN + 1u]; } br_v17_found_t;

static uint32_t br_v17_rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

/* Locate the known sections of a v17 record without changing anything.
 * Structural errors reject the record (BR_V17_ERR_*); the codec rules apply:
 * unknown sections and trailing bytes are skipped. */
static int br_v17_scan(const uint8_t *in, uint32_t len, br_v17_found_t *f)
{
    uint32_t header_len, count, total, at, i;
    memset(f, 0, sizeof *f);
    if (!in || len < BR_V17_HEADER_LEN) return BR_V17_ERR_SHORT;
    if ((br_v17_rd16(in) | br_v17_rd16(in + 2) << 16) != BR_V17_MAGIC) return BR_V17_ERR_MAGIC;
    if (br_v17_rd16(in + 4) != BR_V17_VERSION && br_v17_rd16(in + 4) != BR_V22_VERSION && br_v17_rd16(in + 4) != BR_V21_VERSION && br_v17_rd16(in + 4) != BR_V20_VERSION && br_v17_rd16(in + 4) != BR_V19_VERSION && br_v17_rd16(in + 4) != BR_V18_VERSION && br_v17_rd16(in + 4) != BR_V17_LEGACY_VERSION) return BR_V17_ERR_VERSION;
    header_len = in[6]; count = in[7]; total = br_v17_rd16(in + 8);
    if (header_len < BR_V17_HEADER_LEN) return BR_V17_ERR_HEADER;
    if (total > len || total < header_len) return BR_V17_ERR_TOTAL;
    for (at = header_len, i = 0u; i < count; ++i) {
        uint32_t id, slen;
        if (total - at < BR_V17_SECTION_HEADER_LEN) return BR_V17_ERR_SECTION;
        id = in[at]; slen = br_v17_rd16(in + at + 2);
        at += BR_V17_SECTION_HEADER_LEN;
        if (total - at < slen) return BR_V17_ERR_SECTION;
        if (id >= BR_V17_SEC_GLOBAL && id <= BR_V17_SEC_PATTERN) {
            if (f->p[id]) return BR_V17_ERR_DUPLICATE;
            if (id == BR_V17_SEC_TRACKS && slen % BR_V17_TRACKS) return BR_V17_ERR_TRACKS;
            f->p[id] = in + at; f->len[id] = (uint16_t)slen;
        }
        at += slen;
    }
    return BR_V17_OK;
}

/* Byte offset of a row's first element inside one block, and its wire size. */
static uint32_t br_v17_row_at(uint32_t sec, uint32_t row, uint32_t *size)
{
    uint32_t i, at = 0u;
    for (i = br_v17_sections[sec].first_row; i < row; ++i)
        at += br_v17_rows[i].count * br_v17_range_size(&br_v17_ranges[br_v17_rows[i].range]);
    *size = br_v17_range_size(&br_v17_ranges[br_v17_rows[row].range]);
    return at;
}
#define BR_V17_TRACK_ROW(m) (BR_V17_GLOBAL_ROW_COUNT + BR_V17_MASTER_ROW_COUNT + (m))
/* Table row numbers by name, e.g. BR_V17_ROW(T, seq_length), BR_V17_ROW(M, filter). */
#define BR_V17_ROW_G(n) (BR_V17_GROW_##n)
#define BR_V17_ROW_M(n) (BR_V17_GLOBAL_ROW_COUNT + BR_V17_MROW_##n)
#define BR_V17_ROW_T(n) BR_V17_TRACK_ROW(BR_V17_TROW_##n)
#define BR_V17_ROW_K(n) (BR_V17_GLOBAL_ROW_COUNT + BR_V17_MASTER_ROW_COUNT + BR_V17_TRACK_ROW_COUNT + BR_V17_KROW_##n)
#define BR_V17_ROW(sec, n) BR_V17_ROW_##sec(n)
/* Where a field sits in a record this firmware writes (tests poke records). */
static uint32_t br_v17_wire_at(uint32_t row, uint32_t rep, uint32_t k)
{
    uint32_t sec = 0u, at = BR_V17_HEADER_LEN + BR_V17_SECTION_HEADER_LEN, size;
    while (sec + 1u < BR_V17_FIELD_SECTIONS && row >= br_v17_sections[sec + 1u].first_row) {
        at += (uint32_t)br_v17_sections[sec].len * br_v17_sections[sec].repeat + BR_V17_SECTION_HEADER_LEN;
        ++sec;
    }
    at += rep * br_v17_sections[sec].len + br_v17_row_at(sec, row, &size);
    return at + k * size;
}

/* A record is valid when its structure is and each track's preset (when the
 * record holds it) suits the track's role. Field values are never a reason to
 * reject: out-of-range values are clamped on restore. */
static int br_session_bytes_valid(const uint8_t *in, uint32_t len)
{
    br_v17_found_t f;
    uint32_t t, stride;
    if (br_v17_scan(in, len, &f) != BR_V17_OK) return 0;
    stride = f.len[BR_V17_SEC_TRACKS] / BR_V17_TRACKS;
    for (t = 0u; f.p[BR_V17_SEC_TRACKS] && stride && t < BR_V17_TRACKS; ++t)
        if (!br_session_preset_role_valid(t, f.p[BR_V17_SEC_TRACKS][t * stride])) return 0;
    return 1;
}
static int br_session_valid(const br_session_t *s)
{ return s && br_session_bytes_valid(s->b, sizeof s->b); }

static void br_v17_put(uint8_t *at, uint32_t v, uint32_t n) { at[0] = (uint8_t)v; if (n == 2u) at[1] = (uint8_t)(v >> 8); }

static uint8_t *br_v17_section_header(uint8_t *at, uint32_t id, uint32_t len)
{
    at[0] = (uint8_t)id; at[1] = BR_V17_SECTION_VERSION; br_v17_put(at + 2, len, 2u);
    return at + BR_V17_SECTION_HEADER_LEN;
}

static uint32_t br_session_timed_length(uint16_t length, int8_t offset)
{ return (uint32_t)(length & 0x7ffu) | (((uint32_t)(uint8_t)offset & 31u) << 11); }
static int8_t br_session_micro(uint32_t packed)
{ uint32_t bits = (packed >> 11) & 31u; return (int8_t)(bits >= 16u ? (int32_t)bits - 32 : (int32_t)bits); }

/* The live pattern in the PATTERN section's wire order. */
static void br_v17_capture_pattern(uint8_t *o)
{
    uint32_t p, i, l;
    for (p = 0u; p < BR_SYNTH_PARTS; ++p)
        for (i = 0u; i < BR_STEPS; ++i, o += 2) {
            uint32_t step = br_part[p].step[i];
            o[0] = step & BR_STEP_ON ? (uint8_t)(BR_STEP_NOTE(step) + 1u) : 0u;
            o[1] = (uint8_t)(BR_STEP_VEL(step) | (step & BR_STEP_TIE ? 128u : 0u));
        }
    for (i = 0u; i < BR_STEPS; ++i, o += 2) {
        uint32_t step = br_part[BR_DRUM_PART].step[i];
        o[0] = (uint8_t)BR_STEP_HIT(step); o[1] = (uint8_t)BR_STEP_ACC(step);
    }
    for (p = 0u; p < BR_SYNTH_PARTS; ++p)
        for (i = 0u; i < BR_STEPS; ++i, o += 2)
            br_v17_put(o, br_session_timed_length(br_seq_synth_length[p][i], br_seq_synth_micro[p][i]), 2u);
    memcpy(o, (const void *)br_seq_synth_condition, 192u); o += 192;
    memcpy(o, (const void *)br_seq_synth_note, 192u); o += 192;
    memcpy(o, (const void *)br_seq_synth_velocity, 192u); o += 192;
    for (i = 0u; i < BR_STEPS; ++i)
        for (l = 0u; l < BR_DRUM_LANES; ++l, o += 2)
            br_v17_put(o, br_session_timed_length(br_seq_kit_length[i][l], br_seq_kit_micro[i][l]), 2u);
    memcpy(o, (const void *)br_seq_kit_condition, 256u); o += 256;
    memcpy(o, (const void *)br_seq_kit_velocity, 256u); o += 256;
    memcpy(o, (const void *)br_seq_kit_pitch, 256u); o += 256;
    memcpy(o, (const void *)br_seq_kit_retrig, 256u);
}
_Static_assert(sizeof br_seq_synth_condition == 192u && sizeof br_seq_kit_condition == 256u &&
               sizeof br_seq_kit_retrig == 256u, "pattern arrays match the PATTERN section");

/* Bring the PATTERN section into range (the same rules as the codec). */
static uint8_t *br_v17_pattern_block_fix(uint8_t *p, unsigned b)
{
    const br_v17_pattern_block_t *k = &br_v17_pattern_blocks[b];
    for (uint32_t at = 0; at < k->bytes; at += k->elem) {
        uint32_t v = k->elem == 2u ? br_v17_rd16(p + at) : p[at], w = br_v17_pattern_fix(k->rule, v);
        if (w != v) { ++br_v17_clamps; br_v17_put(p + at, w, k->elem); }
    }
    return p + k->bytes;
}

static void br_v17_pattern_bytes_fix(uint8_t *p)
{
    for (unsigned b = 0; b < BR_V17_PATTERN_BLOCK_COUNT; ++b)
        p = br_v17_pattern_block_fix(p, b);
}

/* The header and the four field sections of a record at b. Returns where its PATTERN section starts. */
static uint8_t *br_capture_fields(uint8_t *b)
{
    uint8_t *o;
    uint32_t sec, rep, i, k;
    br_v17_clamps = 0u;
    o = b;
    br_v17_put(o, BR_V17_MAGIC & 0xffffu, 2u); br_v17_put(o + 2, BR_V17_MAGIC >> 16, 2u);
    br_v17_put(o + 4, BR_V17_VERSION, 2u); o[6] = BR_V17_HEADER_LEN; o[7] = 5u;
    br_v17_put(o + 8, BR_V17_TOTAL_LEN, 2u); br_v17_put(o + 10, 0u, 2u);
    o += BR_V17_HEADER_LEN;
    for (sec = 0u; sec < BR_V17_FIELD_SECTIONS; ++sec) {
        const br_v17_section_t *d = &br_v17_sections[sec];
        o = br_v17_section_header(o, d->id, (uint32_t)d->len * d->repeat);
        for (rep = 0u; rep < d->repeat; ++rep)
            for (i = d->first_row; i < (uint32_t)d->first_row + d->rows; ++i) {
                const br_v17_range_t *r = &br_v17_ranges[br_v17_rows[i].range];
                uint32_t n = br_v17_range_size(r);
                for (k = 0u; k < br_v17_rows[i].count; ++k, o += n)
                    br_v17_put(o, (uint32_t)(br_v17_rows[i].range == BR_V17_R_SPARE ? 0 :
                        br_v17_clamp(br_v17_get(i, rep, k), r, &br_v17_clamps)), n);
            }
    }
    /* v18 stores the two panel patches per track in the unused upper bits of
     * the eight existing route-enable bytes. Each patch takes 19 bits. */
    /* The eight one-byte BOOLs are adjacent. Walk the row table once,
     * outside all 152 bit stores, and advance by the track stride. */
    const uint32_t routes = br_v17_wire_at(BR_V17_ROW(T, route_enabled), 0u, 0u);
    for (uint32_t part = 0u; part < BR_PARTS; ++part) {
        uint32_t base = routes + part * BR_V17_TRACK_BYTES;
        uint32_t bit = 0u;
        for (uint32_t slot = 0u; slot < 2u; ++slot) {
            const volatile br_route_config_t *patch = &br_part[part].mod.route[BR_ROUTES + slot];
            uint32_t packed = (patch->source & 31u) | ((patch->target & 31u) << 5u) |
                (((uint32_t)patch->amount & 255u) << 10u) | ((patch->enabled & 1u) << 18u);
            for (uint32_t n = 0u; n < 19u; ++n, ++bit) {
                uint32_t pos = base + bit / 7u;
                b[pos] |= (uint8_t)(((packed >> n) & 1u) << (1u + bit % 7u));
            }
        }
    }
#if BR_USB_AUDIO_FULL
    /* USB AUDIO = FULL: the first bit after track 1's two patches (BR_V17_USB_FULL_BIT). */
    if (fm1_usb_audio_full)
        b[routes + BR_V17_USB_FULL_BIT / 7u] |=
            (uint8_t)(1u << (1u + BR_V17_USB_FULL_BIT % 7u));
#endif
    /* CLOCK SOURCE = SEND USB: the next bit (BR_V17_CLOCK_SEND_BIT); the clock row holds 0. */
    if (br_midi_clock_out && !br_midi_clock_enabled)
        b[routes + BR_V17_CLOCK_SEND_BIT / 7u] |=
            (uint8_t)(1u << (1u + BR_V17_CLOCK_SEND_BIT % 7u));
    /* CLOCK SOURCE = CLOCK: the bit after it (BR_V17_CLOCK_HAND_BIT), with the clock row at 1: 1.0 and earlier
     * 1.1 builds read CLOCK/PLAY, the nearest they have. */
    if (br_midi_clock_hand && br_midi_clock_enabled)
        b[routes + BR_V17_CLOCK_HAND_BIT / 7u] |=
            (uint8_t)(1u << (1u + BR_V17_CLOCK_HAND_BIT % 7u));
    for (uint32_t part = 0u; part < BR_SYNTH_PARTS; ++part) {
        uint32_t at = br_v17_wire_at(BR_V17_ROW(K, spare_kit), 0u, part * 2u);
        uint32_t amount = br_part[part].sound.portamento, mode = br_part[part].sound.glide_mode, amp = br_part[part].sound.amp_mode, gate = br_part[part].sound.lpg_gate;
        b[at] = (uint8_t)(amount > 100u ? 100u : amount);
        b[at + 1u] = (uint8_t)((mode > 2u ? 2u : mode) | ((amp ? 1u : 0u) << 2u) | ((gate > 31u ? 31u : gate) << 3u));
    }
    return o;
}

static uint8_t *br_capture_prefix(uint8_t *bytes)
{
    return br_v17_section_header(br_capture_fields(bytes), BR_V17_SEC_PATTERN, BR_V17_PATTERN_BYTES);
}

static int br_capture(br_session_t *s)
{
    uint8_t *o;
    if (!s) return 0;
    o = br_capture_prefix(s->b);
    br_v17_capture_pattern(o);
    br_v17_pattern_bytes_fix(o);
    return 1;
}

/* ---- Restore ---- */
static uint32_t br_v17_pattern_element(const uint8_t *in, uint32_t len, uint32_t block_at, uint32_t b, uint32_t e)
{
    const br_v17_pattern_block_t *k = &br_v17_pattern_blocks[b];
    uint32_t at = block_at + e * k->elem, v, w;
    if (!in || at + k->elem > len) v = k->elem == 2u ? (uint32_t)k->def * 257u : k->def;
    else v = k->elem == 2u ? br_v17_rd16(in + at) : in[at];
    w = br_v17_pattern_fix(k->rule, v);
    if (w != v) ++br_v17_clamps;
    return w;
}

static void br_v17_restore_pattern(const uint8_t *in, uint32_t len)
{
    uint32_t p, i, l, b, at = 0u, off[BR_V17_PATTERN_BLOCK_COUNT];
    /* Element `e` of block `b`: from the record when it holds it, else the
     * block's default; always brought into range. */
#define BR_V17_PAT(bk, e) br_v17_pattern_element(in, len, off[bk], bk, e)
    for (b = 0u; b < BR_V17_PATTERN_BLOCK_COUNT; ++b) { off[b] = at; at += br_v17_pattern_blocks[b].bytes; }
    for (p = 0u; p < BR_SYNTH_PARTS; ++p)
        for (i = 0u; i < BR_STEPS; ++i) {
            uint32_t w = BR_V17_PAT(0u, p * BR_STEPS + i), a = w & 255u, v = w >> 8;
            br_part[p].step[i] = a ? BR_NOTE_STEP(a - 1u, v & 127u) | (v & 128u ? BR_STEP_TIE : 0u) : 0u;
            w = BR_V17_PAT(2u, p * BR_STEPS + i);
            br_seq_synth_length[p][i] = (uint16_t)(w & 0x7ffu); br_seq_synth_micro[p][i] = br_session_micro(w);
            br_seq_synth_condition[p][i] = (uint8_t)BR_V17_PAT(3u, p * BR_STEPS + i);
            br_seq_synth_note[p][i] = (uint8_t)BR_V17_PAT(4u, p * BR_STEPS + i);
            br_seq_synth_velocity[p][i] = (uint8_t)BR_V17_PAT(5u, p * BR_STEPS + i);
        }
    for (i = 0u; i < BR_STEPS; ++i) {
        uint32_t w = BR_V17_PAT(1u, i);
        br_part[BR_DRUM_PART].step[i] = (w & 255u) | (w >> 8) << 8;
        for (l = 0u; l < BR_DRUM_LANES; ++l) {
            uint32_t e = i * BR_DRUM_LANES + l;
            w = BR_V17_PAT(6u, e);
            br_seq_kit_length[i][l] = (uint16_t)(w & 0x7ffu); br_seq_kit_micro[i][l] = br_session_micro(w);
            br_seq_kit_condition[i][l] = (uint8_t)BR_V17_PAT(7u, e);
            br_seq_kit_velocity[i][l] = (uint8_t)BR_V17_PAT(8u, e);
            br_seq_kit_pitch[i][l] = (uint8_t)BR_V17_PAT(9u, e);
            br_seq_kit_retrig[i][l] = (uint8_t)BR_V17_PAT(10u, e);
            br_seq_kit_note[i][l] = 255u;   /* retired per-step voice override */
        }
    }
#undef BR_V17_PAT
}

/* Restore a record. A record that fails validation changes nothing. Fields
 * the record does not hold take their table defaults; values out of range
 * are clamped (counted in br_v17_clamps). */
static int br_restore_bytes(const uint8_t *in, uint32_t len)
{
    br_v17_found_t f;
    uint32_t sec, rep, i, k, p, old_kit = 0u;
    if (!br_session_bytes_valid(in, len) || br_v17_scan(in, len, &f) != BR_V17_OK) return 0;
    if (f.p[BR_V17_SEC_TRACKS] && f.len[BR_V17_SEC_TRACKS] / BR_V17_TRACKS)
        old_kit = f.p[BR_V17_SEC_TRACKS][BR_DRUM_PART * (f.len[BR_V17_SEC_TRACKS] / BR_V17_TRACKS)];
    br_v17_clamps = 0u;
    br_midi_before_session_restore();
    br_solo_mask = 0u; br_kit_solo_mask = 0u;
    for (p = 0u; p < BR_PARTS; ++p) br_part[p].revision++;
    br_master.revision++;
    for (sec = 0u; sec < BR_V17_FIELD_SECTIONS; ++sec) {
        const br_v17_section_t *d = &br_v17_sections[sec];
        const uint8_t *src = f.p[d->id];
        uint32_t stride = src ? f.len[d->id] / d->repeat : 0u;
        for (rep = 0u; rep < d->repeat; ++rep) {
            uint32_t at = 0u, slot = 0u;
            for (i = d->first_row; i < (uint32_t)d->first_row + d->rows; ++i) {
                const br_v17_range_t *r = &br_v17_ranges[br_v17_rows[i].range];
                uint32_t n = br_v17_range_size(r);
                for (k = 0u; k < br_v17_rows[i].count; ++k, ++slot, at += n) {
                    int32_t v = br_v17_rows[i].def;
                    if (br_v17_rows[i].range == BR_V17_R_SPARE) continue;
                    if (i >= BR_V17_ROW(K, chord_style) && i <= BR_V17_ROW(K, chord_secrets)) continue;   /* v22, applied after the walk */
                    if (sec == 2u && rep == BR_V17_KIT_TRACK) {
                        uint32_t o;
                        for (o = 0u; o < BR_V17_KIT_DEFAULT_COUNT; ++o)
                            if (br_v17_kit_defaults[o].slot == slot) v = br_v17_kit_defaults[o].value;
                    }
                    /* v22: before v22 this byte was a dead punch mode: the GLOBAL LFO runs free, nothing clamps */
                    if (i == BR_V17_ROW(K, global_lfo_sync) && br_v17_rd16(in + 4) < BR_V22_VERSION) { br_v17_set(i, rep, k, 0); continue; }
                    if (at + n <= stride) {
                        const uint8_t *q = src + rep * stride + at;
                        v = (int32_t)(n == 2u ? br_v17_rd16(q) : q[0]);
                        if (r->min < 0) v = n == 2u ? (int16_t)(uint16_t)v : (int8_t)(uint8_t)v;
                    }
                    if (br_v17_rd16(in + 4) >= BR_V18_VERSION && i == BR_V17_ROW(T, route_enabled)) v &= 1;
                    if (i == BR_V17_ROW(K, voice_choice) || i == BR_V17_ROW(K, lane_mute)) {
                        /* before v23 the byte held only the sound (0..2) or the mute; since v23 the lane's shaping too */
                        int32_t top = i == BR_V17_ROW(K, voice_choice) ? 2 : 1;
                        int32_t y = br_v17_rd16(in + 4) < BR_V17_VERSION ? (v > top ? top : v) :
                            (int32_t)(i == BR_V17_ROW(K, voice_choice) ? br_v23_voice_fix((uint32_t)v) : br_v23_mute_fix((uint32_t)v));
                        if (y != v) ++br_v17_clamps;
                        v = y;
                    }
                    if (br_v17_rd16(in + 4) < BR_V19_VERSION &&
                        (i == BR_V17_ROW(T, timbre_mod) || i == BR_V17_ROW(T, pitch_mod) || i == BR_V17_ROW(T, morph_mod))) {
                        if (at + n > stride) v = 127;
                        v = (int32_t)br_v19_from_old_mod((uint32_t)br_v17_clamp(v, r, &br_v17_clamps));
                    } else if (br_v17_rd16(in + 4) < BR_V19_VERSION && i == BR_V17_ROW(T, harmonics_mod) && v) {
                        v = (int32_t)(1u + br_v19_from_old_mod((uint32_t)br_v17_clamp(v, r, &br_v17_clamps) - 1u));
                    }
                    br_v17_set(i, rep, k, br_v17_clamp(v, r, &br_v17_clamps));
                }
            }
        }
    }
    for (p = 0u; p < BR_SYNTH_PARTS; ++p) {
        uint32_t amount = 0u, mode = 0u, amp = 0u, gate = 0u, size;
        uint32_t at = br_v17_row_at(3u, BR_V17_ROW(K, spare_kit), &size) + p * 2u;
        if (br_v17_rd16(in + 4) >= BR_V19_VERSION && f.p[BR_V17_SEC_KIT] && at + 1u < f.len[BR_V17_SEC_KIT]) {
            amount = f.p[BR_V17_SEC_KIT][at];
            mode = f.p[BR_V17_SEC_KIT][at + 1u] & 3u;
            amp = (f.p[BR_V17_SEC_KIT][at + 1u] >> 2u) & 1u;
            if (br_v17_rd16(in + 4) >= BR_V20_VERSION) gate = f.p[BR_V17_SEC_KIT][at + 1u] >> 3u;
            else if (f.p[BR_V17_SEC_KIT][at + 1u] & 0xf8u) ++br_v17_clamps;
            if (amount > 100u || mode > 2u) ++br_v17_clamps;
        }
        br_part[p].sound.portamento = amount > 100u ? 100u : amount;
        br_part[p].sound.glide_mode = mode > 2u ? 2u : mode;
        br_part[p].sound.amp_mode = amp;
        br_part[p].sound.lpg_gate = gate;
    }
    {   /* v21: the play settings. Older records (and a record without a KIT section) take the defaults;
         * stray non-zero bytes where they were spare count as clamps. FM-1: read, never applied. */
        uint32_t size, at = br_v17_row_at(3u, BR_V17_ROW(K, play_a), &size);
        uint8_t a = 0u, b = 0u;
        br_play_settings_t ps;
        if (f.p[BR_V17_SEC_KIT] && at + 1u < f.len[BR_V17_SEC_KIT]) {
            a = f.p[BR_V17_SEC_KIT][at]; b = f.p[BR_V17_SEC_KIT][at + 1u];
            if (br_v17_rd16(in + 4) < BR_V21_VERSION) {
                if (a) ++br_v17_clamps;
                if (b) ++br_v17_clamps;
                a = b = 0u;
            }
        }
        br_play_unpack(a, b, &ps, &br_v17_clamps);
        {   /* v22: chord style, extension pads, secret chords. Before v22 these bytes were the dead punch modes
             * (0..3 are legitimate there): ignored, the settings take their defaults, no clamp. */
            uint32_t cat = br_v17_row_at(3u, BR_V17_ROW(K, chord_style), &size);
            uint8_t c[3] = {0u, 0u, 0u};
            if (br_v17_rd16(in + 4) >= BR_V22_VERSION && f.p[BR_V17_SEC_KIT] && cat + 2u < f.len[BR_V17_SEC_KIT])
                memcpy(c, f.p[BR_V17_SEC_KIT] + cat, 3u);
            br_play_chord_unpack(c, &ps, &br_v17_clamps);
        }
#if BR_PRODUCT_SMK37
        br_smk_play_settings_set(&ps);
#else
        (void)ps;
#endif
    }
#if BR_USB_AUDIO_FULL
#if BR_USB_TRACK_CAPTURE
    br_usb_track.request = 0u;     /* loading a project ends a temporary recording selection */
#endif
    {   /* USB AUDIO: MASTER unless the record holds the bit (a record saved by 1.0 never does) */
        uint32_t size, at = br_v17_row_at(2u, BR_V17_ROW(T, route_enabled), &size) + BR_V17_USB_FULL_BIT / 7u;
        uint32_t stride = f.len[BR_V17_SEC_TRACKS] / BR_V17_TRACKS;
        fm1_usb_audio_full = (uint8_t)(br_v17_rd16(in + 4) >= BR_V18_VERSION && f.p[BR_V17_SEC_TRACKS] && at < stride &&
            ((f.p[BR_V17_SEC_TRACKS][at] >> (1u + BR_V17_USB_FULL_BIT % 7u)) & 1u));
    }
#endif
    {   /* CLOCK SOURCE = SEND USB: its bit, with the clock row at off (the row's own 2 was applied in the walk) */
        uint32_t size, at = br_v17_row_at(2u, BR_V17_ROW(T, route_enabled), &size) + BR_V17_CLOCK_SEND_BIT / 7u;
        uint32_t stride = f.len[BR_V17_SEC_TRACKS] / BR_V17_TRACKS;
        if (br_v17_rd16(in + 4) >= BR_V18_VERSION && f.p[BR_V17_SEC_TRACKS] && at < stride && !br_midi_clock_enabled &&
            ((f.p[BR_V17_SEC_TRACKS][at] >> (1u + BR_V17_CLOCK_SEND_BIT % 7u)) & 1u)) br_midi_clock_out = 1u;
    }
    {   /* CLOCK SOURCE = CLOCK: its bit, with the clock row at 1 */
        uint32_t size, at = br_v17_row_at(2u, BR_V17_ROW(T, route_enabled), &size) + BR_V17_CLOCK_HAND_BIT / 7u;
        uint32_t stride = f.len[BR_V17_SEC_TRACKS] / BR_V17_TRACKS;
        if (br_v17_rd16(in + 4) >= BR_V18_VERSION && f.p[BR_V17_SEC_TRACKS] && at < stride && br_midi_clock_enabled &&
            ((f.p[BR_V17_SEC_TRACKS][at] >> (1u + BR_V17_CLOCK_HAND_BIT % 7u)) & 1u)) br_midi_clock_hand = 1u;
    }
    for (p = 0u; p < BR_PARTS; ++p) {
        for (i = 0u; i < 2u; ++i) {
            volatile br_route_config_t *patch = &br_part[p].mod.route[BR_ROUTES + i];
            if (br_v17_rd16(in + 4) == BR_V17_LEGACY_VERSION) {
                patch->source = br_master.global_route[i].source;
                patch->target = br_master.global_route[i].target;
                patch->amount = br_master.global_route[i].amount;
                patch->enabled = br_master.global_route[i].enabled;
            } else {
                uint32_t packed = 0u, size, at = br_v17_row_at(2u, BR_V17_ROW(T, route_enabled), &size);
                uint32_t stride = f.len[BR_V17_SEC_TRACKS] / BR_V17_TRACKS;
                for (uint32_t n = 0u; n < 19u; ++n) {
                    uint32_t bit = i * 19u + n, byte = at + bit / 7u;
                    if (f.p[BR_V17_SEC_TRACKS] && byte < stride)
                        packed |= ((uint32_t)(f.p[BR_V17_SEC_TRACKS][p * stride + byte] >> (1u + bit % 7u)) & 1u) << n;
                }
                patch->source = br_v17_clamp((int32_t)(packed & 31u), &br_v17_ranges[BR_V17_R_SOURCE], &br_v17_clamps);
                patch->target = br_v17_clamp((int32_t)((packed >> 5u) & 31u), &br_v17_ranges[BR_V17_R_TARGET], &br_v17_clamps);
                patch->amount = br_v17_clamp((int8_t)((packed >> 10u) & 255u), &br_v17_ranges[BR_V17_R_S7], &br_v17_clamps);
                patch->enabled = (packed >> 18u) & 1u;
            }
            if (!br_mod_source_active(patch->source)) patch->source = BR_SOURCE_OFF;
        }
    }
    if (old_kit == BR_KIT_808 || old_kit == BR_KIT_909) {
#if BR_ENABLE_PLAITS
        br_kit_bank_apply(&br_kit_bank[old_kit == BR_KIT_808 ? BR_KIT_BANK_80S : BR_KIT_BANK_90S], &br_part[BR_DRUM_PART].sound);
        br_message(old_kit == BR_KIT_808 ? "80S KIT NOW SYNTH" : "90S KIT NOW SYNTH");
#endif
        br_ui.message_until += 2000u;
    } else if (old_kit == BR_KIT_RETIRED_BRAIDS) {
        /* The saved knob values stay; only the engine behind them changed. */
        br_message("BRAIDS KIT NOW PLAITS");
        br_ui.message_until += 2000u;
    }
    /* Retired route source (old LFO 3) never reaches the engine. */
    for (p = 0u; p < BR_PARTS; ++p)
        for (i = 0u; i < BR_ROUTES; ++i)
            if (!br_mod_source_active(br_part[p].mod.route[i].source)) br_part[p].mod.route[i].source = BR_SOURCE_OFF;
    br_v17_restore_pattern(f.p[BR_V17_SEC_PATTERN], f.len[BR_V17_SEC_PATTERN]);
    RING_PUBLISH();
    for (p = 0u; p < BR_PARTS; ++p) br_part[p].revision++;
    br_master.revision++;
    if (br_ui.cursor >= br_part[br_ui.part].length) br_ui.cursor = br_part[br_ui.part].length - 1u;
    br_ui.step_bank = br_ui.cursor / BR_BANK_STEPS;
    br_ui.redraw = 1;
    return 1;
}
static int br_restore(const br_session_t *s)
{ return s && br_restore_bytes(s->b, sizeof s->b); }

/* ---- The saved sounds ----
 * OCT- + SAVE puts every track's sound back as the project holds it, while the sequencer goes on. The
 * project store is read only while nothing plays or rings, so the part of the record that holds the
 * sounds is kept here from every save and load: its first 572 bytes, the header and the GLOBAL, MASTER,
 * TRACKS and KIT sections, as br_capture writes them. */
enum { BR_SAVED_SOUND_BYTES = BR_V17_TOTAL_LEN - BR_V17_SECTION_HEADER_LEN - BR_V17_PATTERN_BYTES };
static uint8_t br_saved_sound[BR_SAVED_SOUND_BYTES];

/* Call where the live settings are the saved ones: after a save, a load, a new project, the start. */
static void br_saved_sound_take(void)
{
    uint32_t clamps = br_v17_clamps;
    (void)br_capture_fields(br_saved_sound);
    br_v17_clamps = clamps;
}

/* The rows a reload puts back: what the sound, envelope, LFO, PATCH, effect, mixer level and arpeggiator
 * controls set, for the tracks, the kit and the master. Not the steps, a track's length and speed, the
 * step defaults, mutes, tempo and swing, the voice mode, arpeggiator latch, MIDI or the play settings. */
static uint32_t br_saved_sound_row(uint32_t i)
{
    if (i < BR_V17_ROW(G, global_lfo_wave)) return 0u;
    if (i < BR_V17_ROW(T, preset)) return 1u;               /* the GLOBAL LFO and every MASTER row */
    if (i < BR_V17_ROW(K, voice_choice))
        return i != BR_V17_ROW(T, mute) && i != BR_V17_ROW(T, arp_latch) && i != BR_V17_ROW(T, voice_mode) &&
            !(i >= BR_V17_ROW(T, seq_length) && i <= BR_V17_ROW(T, rec_quantize)) &&
            !(i >= BR_V17_ROW(T, seq_def_note) && i <= BR_V17_ROW(T, seq_def_condition));
    return i == BR_V17_ROW(K, voice_choice) || i == BR_V17_ROW(K, lane_level) || i == BR_V17_ROW(K, kit_gate) ||
        i == BR_V17_ROW(K, lane_mute) ||   /* for the lanes' DECAY and TONE; br_saved_sound_part keeps the mutes */
        i == BR_V17_ROW(K, drum_snap) || i == BR_V17_ROW(K, global_lfo_sync) ||
        (i >= BR_V17_ROW(K, punch_echo_feedback) && i <= BR_V17_ROW(K, punch_trem_depth));
}

/* One block of a field section, as br_restore_bytes walks a record this firmware wrote. */
static void br_saved_sound_rows(uint32_t sec, uint32_t rep)
{
    const br_v17_section_t *d = &br_v17_sections[sec];
    const uint8_t *q = br_saved_sound + br_v17_wire_at(d->first_row, rep, 0u);
    uint32_t i, k;
    for (i = d->first_row; i < (uint32_t)d->first_row + d->rows; ++i) {
        const br_v17_range_t *r = &br_v17_ranges[br_v17_rows[i].range];
        uint32_t n = br_v17_range_size(r);
        for (k = 0u; k < br_v17_rows[i].count; ++k, q += n) {
            int32_t v;
            if (br_v17_rows[i].range == BR_V17_R_SPARE || !br_saved_sound_row(i)) continue;
            v = (int32_t)(n == 2u ? br_v17_rd16(q) : q[0]);
            if (r->min < 0) v = n == 2u ? (int16_t)(uint16_t)v : (int8_t)(uint8_t)v;
            if (i == BR_V17_ROW(T, route_enabled)) v &= 1;   /* its upper bits hold the two PATCH slots */
            br_v17_set(i, rep, k, br_v17_clamp(v, r, 0));
        }
    }
}

/* One track. The caller holds a foreground mutation; the track's mute and voice mode stay as they are. */
static void br_saved_sound_part(uint32_t p)
{
    const uint8_t *e = br_saved_sound + br_v17_wire_at(BR_V17_ROW(T, route_enabled), p, 0u);
    uint32_t mute = br_part[p].sound.mute, voice = br_part[p].sound.voice_mode, i, n;
    br_part[p].revision++;
    br_saved_sound_rows(2u, p);      /* the preset's whole sound first, then each saved field, as a load does */
    br_part[p].sound.mute = mute; br_part[p].sound.voice_mode = voice;
    for (i = 0u; i < 2u; ++i) {
        volatile br_route_config_t *patch = &br_part[p].mod.route[BR_ROUTES + i];
        uint32_t packed = 0u;
        for (n = 0u; n < 19u; ++n) {
            uint32_t bit = i * 19u + n;
            packed |= ((uint32_t)(e[bit / 7u] >> (1u + bit % 7u)) & 1u) << n;
        }
        patch->source = br_v17_clamp((int32_t)(packed & 31u), &br_v17_ranges[BR_V17_R_SOURCE], 0);
        patch->target = br_v17_clamp((int32_t)((packed >> 5u) & 31u), &br_v17_ranges[BR_V17_R_TARGET], 0);
        patch->amount = br_v17_clamp((int8_t)((packed >> 10u) & 255u), &br_v17_ranges[BR_V17_R_S7], 0);
        patch->enabled = (packed >> 18u) & 1u;
        if (!br_mod_source_active(patch->source)) patch->source = BR_SOURCE_OFF;
    }
    if (p < BR_SYNTH_PARTS) {
        const uint8_t *g = br_saved_sound + br_v17_wire_at(BR_V17_ROW(K, spare_kit), 0u, p * 2u);
        br_part[p].sound.portamento = g[0];
        br_part[p].sound.glide_mode = g[1] & 3u;
        br_part[p].sound.amp_mode = (g[1] >> 2u) & 1u;
        br_part[p].sound.lpg_gate = g[1] >> 3u;
    } else {   /* the kit's lanes with its track, so no block hears half a kit */
        uint32_t mutes = br_kit_mute_mask;
        br_saved_sound_rows(3u, 0u);
        br_kit_mute_mask = mutes;
    }
    RING_PUBLISH(); br_part[p].revision++;
}

/* The GLOBAL LFO and the master effects. The caller holds a foreground mutation. */
static void br_saved_sound_master(void)
{
    br_master.revision++;
    br_saved_sound_rows(0u, 0u);
    br_saved_sound_rows(1u, 0u);
    RING_PUBLISH(); br_master.revision++;
}

static void br_step_metadata_clear(void)
{
    uint32_t step, lane;
    memset((void *)br_seq_synth_micro, 0, sizeof br_seq_synth_micro);
    memset((void *)br_seq_kit_micro, 0, sizeof br_seq_kit_micro);
    memset((void *)br_seq_kit_retrig, 0, sizeof br_seq_kit_retrig);
    memset((void *)br_seq_record_quantize, 0, sizeof br_seq_record_quantize);
    memset((void *)br_seq_synth_length, 0, sizeof br_seq_synth_length);
    memset((void *)br_seq_synth_condition, 0, sizeof br_seq_synth_condition);
    memset((void *)br_seq_synth_note, 255, sizeof br_seq_synth_note);
    memset((void *)br_seq_synth_velocity, 255, sizeof br_seq_synth_velocity);
    memset((void *)br_seq_kit_length, 0, sizeof br_seq_kit_length);
    memset((void *)br_seq_kit_condition, 0, sizeof br_seq_kit_condition);
    memset((void *)br_seq_kit_note, 255, sizeof br_seq_kit_note);
    memset((void *)br_seq_kit_pitch, 255, sizeof br_seq_kit_pitch);
    for (step = 0u; step < BR_STEPS; ++step)
        for (lane = 0u; lane < BR_DRUM_LANES; ++lane)
            br_seq_kit_velocity[step][lane] = 100u;
}

/* settings_load() intentionally has a simple 0/nonzero contract. If no known
 * record parsed, inspect only the settings header to distinguish a truly
 * erased sector from a nonempty/corrupt or unknown record. Fail closed when
 * flash status cannot be read; an ordinary SAVE must not erase uncertain data. */
static uint32_t br_session_settings_header_nonempty(void)
{
#if defined(DINGHY_HOST)
#if defined(FM1_PATTERN_V16_ONLY) && FM1_PATTERN_V16_ONLY
    uint32_t i;
    for (i=0u;i<sizeof host_store;i++) if (host_store[i]!=0u) return 1u;
    return 0u;
#else
    return host_store[0] != 0u;
#endif
#elif defined(FM1_DEVICE)
#if defined(FM1_PATTERN_V16_ONLY) && FM1_PATTERN_V16_ONLY
    uint32_t words[16], off, i;
    if (br_engine_pipeline_uncontained_fault_get() || !flash_ok) return 1u;
    for (off=0u;off<0x1000u;off+=sizeof words) {
        if (st_read(SETTINGS_AT+off,words,sizeof words)) return 1u;
        for (i=0u;i<16u;i++) if (words[i]!=0xFFFFFFFFu) return 1u;
    }
    return 0u;
#else
    uint32_t header[3] = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu};
    if (br_engine_pipeline_uncontained_fault_get() || !flash_ok ||
        st_read(SETTINGS_AT, header, sizeof header)) return 1u;
    /* A blank settings record has an erased 12-byte header. Inspect all three
     * words so a torn/nonempty header with an erased magic word still blocks
     * ordinary SAVE. Payload bytes behind a completely erased header are not
     * addressable as a valid record and are outside this header-only check. */
    return header[0] != 0xFFFFFFFFu || header[1] != 0xFFFFFFFFu ||
        header[2] != 0xFFFFFFFFu;
#endif
#else
    return 0u;
#endif
}

/* ORs the loaded chord block into the restored step words. Only ON steps take a chord, and a word that
 * is not canonical afterwards loses its chord bits. Published like the step edits of br_restore_bytes. */
static void br_chord_block_apply(void)
{
    uint32_t p, i, c, w;
    for (p = 0u; p < BR_SYNTH_PARTS; ++p) {
        for (i = 0u; i < BR_STEPS; ++i) {
            const uint8_t *b = br_pending_chords + 2u * (p * BR_STEPS + i);
            c = (uint32_t)(b[0] | b[1] << 8) & BR_STEP_CHORD_MASK;
            w = br_part[p].step[i];
            if (!c || !(w & BR_STEP_ON)) continue;
            w |= c;
            if (!br_chord_word_valid(w)) w &= ~BR_STEP_CHORD_MASK;
            br_part[p].step[i] = w;
        }
    }
    RING_PUBLISH();
    for (p = 0u; p < BR_PARTS; ++p) br_part[p].revision++;
    br_ui.redraw = 1;
}

static void br_load_session(void)
{
    uint32_t got = 0u;
    br_legacy_migration_pending = 0u;
    br_invalid_session_pending = 0u;
#if !defined(FM1_PATTERN_V16_ONLY) || !FM1_PATTERN_V16_ONLY
    br_step_metadata_clear();
#endif
    memset(&br_loaded, 0, sizeof br_loaded);
    if (!settings_load_parts(&br_loaded, sizeof br_loaded, br_pending_chords, sizeof br_pending_chords, &got)) {
        if (!br_restore(&br_loaded)) br_invalid_session_pending = 1u;
        else if (got == sizeof br_pending_chords) br_chord_block_apply();
        return;
    }
    if (br_session_settings_header_nonempty()) br_invalid_session_pending = 1u;
#if defined(FM1_PATTERN_V16_ONLY) && FM1_PATTERN_V16_ONLY
    /* A rejected record must leave the current live take intact. Blank
     * settings still require the usual fresh-session metadata defaults. */
    if (!br_session_save_blocked()) br_step_metadata_clear();
#endif
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static int br_save_capture_copy(void)
{
    uint32_t p, i;
    /* br_loaded is no longer needed once migration is accepted. SAVE is
     * blocked while legacy bytes must be preserved, so it can stage a
     * validated capture without a 3.5 KiB automatic session object. */
#if BR_FROZEN_SAVE && defined(FM1_DEVICE)
    if (br_frozen.slot_plus_one) return 0;
#endif
    if (br_session_save_blocked() || !br_capture(&br_loaded)) return 0;
    br_pending_save = br_loaded;
    for (p = 0u; p < BR_SYNTH_PARTS; ++p)
        for (i = 0u; i < BR_STEPS; ++i) {
            uint32_t w = br_part[p].step[i], c = w & BR_STEP_ON ? w & BR_STEP_CHORD_MASK : 0u;
            br_pending_chords[2u * (p * BR_STEPS + i)] = (uint8_t)c;
            br_pending_chords[2u * (p * BR_STEPS + i) + 1u] = (uint8_t)(c >> 8);
        }
    return 1;
}

static void br_save_poll(void)
{
    if (br_save_pending && br_session_save_blocked()) {
        br_save_pending = 0u;
        br_message("CONVERT FIRST");
        return;
    }
    if (br_save_pending && !br_playing && br_engine_quiet() && br_fx_quiet()) {
        uint32_t i, any = 0u;
        int rc;
        for (i = 0u; i < sizeof br_pending_chords; ++i) any |= br_pending_chords[i];
        /* A chord-free SAVE keeps the plain record, which older firmware reads. */
        rc = any ? settings_save_parts(&br_pending_save, sizeof br_pending_save, br_pending_chords, sizeof br_pending_chords)
                 : settings_save(&br_pending_save, sizeof br_pending_save);
        if (!rc) br_message("SESSION SAVED");
        else br_message("SAVE FAILED");
        br_save_pending = 0;
    }
}

#if defined(BR_PATTERN_SESSION_LOAN) && BR_PATTERN_SESSION_LOAN
static unsigned br_pattern_loan_mask;
static int br_pattern_exact_loan(const void *p,size_t n,unsigned bit,const br_session_t *owner)
{ return (br_pattern_loan_mask&bit) && p==owner && n==sizeof *owner; }
#else
static int br_pattern_exact_loan(const void *p,size_t n,unsigned bit,const br_session_t *owner)
{ (void)p;(void)n;(void)bit;(void)owner;return 0; }
#endif
#if defined(BR_PATTERN_BANK) && BR_PATTERN_BANK && (!defined(FM1_DEVICE) || (defined(FM1_PATTERN_TARGET) && FM1_PATTERN_TARGET))
/* bridge to the actual legacy-session capture/validation path.
 * The caller must quiesce audio and foreground edits for the transaction. */
static br_session_t *br_pattern_session_scratch;
static int br_pattern_session_overlap(const void *a,size_t an,const void *b,size_t bn)
{ uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return an&&bn&&(x<=y?y-x<an:x-y<bn); }
int br_pattern_session_bind(void *scratch,size_t n)
{ br_pattern_session_scratch=0;if(!scratch||n<sizeof(br_session_t)||((uintptr_t)scratch%_Alignof(br_session_t))||(br_pattern_session_overlap(scratch,n,&br_pending_save,sizeof br_pending_save)&&!br_pattern_exact_loan(scratch,n,2u,&br_pending_save))||(br_pattern_session_overlap(scratch,n,&br_loaded,sizeof br_loaded)&&!br_pattern_exact_loan(scratch,n,1u,&br_loaded)))return 0;br_pattern_session_scratch=scratch;return 1; }
#include "pattern_snapshot.h"
/* A TRACKS field of track t from a scanned record (its default when absent). */
static uint32_t br_pattern_track_field(const br_v17_found_t *f,uint32_t t,uint32_t row)
{
 uint32_t size,at=br_v17_row_at(2u,row,&size),stride=f->len[BR_V17_SEC_TRACKS]/BR_V17_TRACKS;
 const br_v17_range_t *r=&br_v17_ranges[br_v17_rows[row].range];
 int32_t v=br_v17_rows[row].def;
 if(f->p[BR_V17_SEC_TRACKS]&&at+size<=stride)v=(int32_t)f->p[BR_V17_SEC_TRACKS][t*stride+at];
 return (uint32_t)br_v17_clamp(v,r,0);
}
/* Decode the v17 pattern fields without restoring the engine or touching MIDI,
 * transport, voices or control state. Scratch and output must be disjoint. */
int br_pattern_session_snapshot(const uint8_t *in,size_t n,br_pattern_snapshot *out)
{
 br_session_t *s=br_pattern_session_scratch;br_v17_found_t f;uint32_t p,i,l,b,at=0u,off[BR_V17_PATTERN_BLOCK_COUNT],saved=br_v17_clamps;const uint8_t *pat;uint32_t plen;
 if(!s||!in||!out||n!=sizeof *s||br_pattern_session_overlap(in,n,s,sizeof *s)||br_pattern_session_overlap(out,sizeof *out,s,sizeof *s)||br_pattern_session_overlap(in,n,out,sizeof *out))return 0;
 memcpy(s,in,sizeof *s);if(!br_session_valid(s)||br_v17_scan(s->b,sizeof s->b,&f)!=BR_V17_OK)return 0;memset(out,0,sizeof *out);
 pat=f.p[BR_V17_SEC_PATTERN];plen=f.len[BR_V17_SEC_PATTERN];
 for(b=0u;b<BR_V17_PATTERN_BLOCK_COUNT;++b){off[b]=at;at+=br_v17_pattern_blocks[b].bytes;}
#define BR_PS_PAT(bk,e) br_v17_pattern_element(pat,plen,off[bk],bk,e)
 for(p=0;p<BR_PARTS;p++){out->length[p]=br_pattern_track_field(&f,p,BR_V17_TRACK_ROW(BR_V17_TROW_seq_length));out->division[p]=br_pattern_track_field(&f,p,BR_V17_TRACK_ROW(BR_V17_TROW_seq_speed));}
 for(p=0;p<BR_SYNTH_PARTS;p++)for(i=0;i<BR_STEPS;i++){uint32_t w=BR_PS_PAT(0u,p*BR_STEPS+i),a=w&255u,v=w>>8;out->step[p][i]=a?(BR_NOTE_STEP(a-1u,v&127u)|(v&128u?BR_STEP_TIE:0u)):0u;w=BR_PS_PAT(2u,p*BR_STEPS+i);out->synth_length[p][i]=(uint16_t)(w&0x7ffu);out->synth_micro[p][i]=br_session_micro(w);out->synth_condition[p][i]=(uint8_t)BR_PS_PAT(3u,p*BR_STEPS+i);out->synth_note[p][i]=(uint8_t)BR_PS_PAT(4u,p*BR_STEPS+i);out->synth_velocity[p][i]=(uint8_t)BR_PS_PAT(5u,p*BR_STEPS+i);}
 for(i=0;i<BR_STEPS;i++){out->step[BR_DRUM_PART][i]=BR_PS_PAT(1u,i);for(l=0;l<BR_DRUM_LANES;l++){uint32_t e=i*BR_DRUM_LANES+l,w=BR_PS_PAT(6u,e);out->kit_length[i][l]=(uint16_t)(w&0x7ffu);out->kit_micro[i][l]=br_session_micro(w);out->kit_condition[i][l]=(uint8_t)BR_PS_PAT(7u,e);out->kit_velocity[i][l]=(uint8_t)BR_PS_PAT(8u,e);out->kit_note[i][l]=255u;out->kit_pitch[i][l]=(uint8_t)BR_PS_PAT(9u,e);out->kit_retrig[i][l]=(uint8_t)BR_PS_PAT(10u,e);}}
#undef BR_PS_PAT
 br_v17_clamps=saved;
 return 1;
}
int br_pattern_session_capture(uint8_t *out,size_t n)
{ if(!br_pattern_session_scratch||!out||n!=sizeof(br_session_t)||br_pattern_session_overlap(out,n,br_pattern_session_scratch,sizeof(br_session_t))||!br_capture(br_pattern_session_scratch))return 0;memcpy(out,br_pattern_session_scratch,sizeof(br_session_t));return 1; }
int br_pattern_session_validate(const uint8_t *in,size_t n,void *context)
{ (void)context;if(!br_pattern_session_scratch||!in||n!=sizeof(br_session_t)||br_pattern_session_overlap(in,n,br_pattern_session_scratch,sizeof(br_session_t)))return 0;memcpy(br_pattern_session_scratch,in,sizeof(br_session_t));return br_session_valid(br_pattern_session_scratch); }
int br_pattern_session_restore(const uint8_t *in,size_t n)
{ if(!br_pattern_session_scratch||!in||n!=sizeof(br_session_t)||br_pattern_session_overlap(in,n,br_pattern_session_scratch,sizeof(br_session_t)))return 0;memcpy(br_pattern_session_scratch,in,sizeof(br_session_t));return br_restore(br_pattern_session_scratch); }
#endif
#if defined(BR_PATTERN_SESSION_LOAN) && BR_PATTERN_SESSION_LOAN
#include "pattern_session_loan.h"
int br_pattern_session_loan_acquire(unsigned mask,int (*exclusive)(void *),void *context,void **loaded,void **pending,size_t *bytes)
{
 if(!mask||(mask&~3u)||!exclusive||!exclusive(context)||!loaded||!pending||!bytes||br_pattern_loan_mask||br_save_pending||br_pattern_session_scratch_blocked())return 0;
 br_pattern_loan_mask=mask;*loaded=(mask&FM1_SESSION_LOAN_LOADED)?&br_loaded:0;*pending=(mask&FM1_SESSION_LOAN_PENDING)?&br_pending_save:0;*bytes=sizeof(br_session_t);return 1;
}
void br_pattern_session_loan_release(void){
#if defined(BR_PATTERN_BANK) && BR_PATTERN_BANK && (!defined(FM1_DEVICE) || (defined(FM1_PATTERN_TARGET) && FM1_PATTERN_TARGET))
 if(br_pattern_session_scratch&&((br_pattern_loan_mask&1u&&br_pattern_session_scratch==&br_loaded)||(br_pattern_loan_mask&2u&&br_pattern_session_scratch==&br_pending_save)))br_pattern_session_scratch=0;
#endif
 br_pattern_loan_mask=0;
}
#endif
