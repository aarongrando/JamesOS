/* SPDX-License-Identifier: GPL-3.0-only */
/* Every control picture in its states, one 64 x 78 tile each (the picture at 60 px, its name under it), written
 * as one PPM: tools/icon_gallery.py builds this for the HD and the pixel pictures and lays them side by side.
 * Host only; no hardware. */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main

#define TILE_W 64
#define TILE_H 78
#define COLS 8
struct shot { const char *name; uint32_t kind, q, variant, phase, look; };   /* look: 0 track 1, 1 global, 2 kit, 3 track 2 */
enum { SEQ_TILE = 1000, FX_TILE, VOICE_PIC, MODEL_BANK, EMPTY_SLOT, FILTER_MARK };
#define A(a) ((uint32_t)((a) + 127) << 8)
#define CT(k, at, ho, re) ((k) | (at) << 2 | (ho) << 9 | (re) << 16)
static const struct shot shots[] = {
    /* HOME */
    {"TIMBRE 0", BR_WIDGET_TIMBRE, 0, 0, 0, 0}, {"TIMBRE 45", BR_WIDGET_TIMBRE, 57, 0, 0, 0},
    {"TIMBRE 100 lit", BR_WIDGET_TIMBRE, 127, 0, 9, 0}, {"TIMBRE kit", BR_WIDGET_TIMBRE, 76, 0, 4, 2},
    {"HARM 0", BR_WIDGET_HARMONICS, 0, 0, 0, 0}, {"HARM 50", BR_WIDGET_HARMONICS, 64, 0, 0, 0},
    {"HARM 100 play", BR_WIDGET_HARMONICS, 127, 0, 7, 0}, {"HARM T2", BR_WIDGET_HARMONICS, 90, 0, 3, 3},
    {"MORPH 0", BR_WIDGET_COLOR, 0, 0, 0, 0}, {"MORPH 6", BR_WIDGET_COLOR, 8, 0, 0, 0},
    {"MORPH 50 play", BR_WIDGET_COLOR, 64, 0, 20, 0}, {"MORPH 100 play", BR_WIDGET_COLOR, 127, 0, 43, 0},
    {"MIX 0", BR_WIDGET_MIX, 0, 0, 0, 0}, {"MIX 50", BR_WIDGET_MIX, 64, 0, 0, 0},
    {"MIX 100", BR_WIDGET_MIX, 127, 0, 0, 0}, {"MIX global", BR_WIDGET_MIX, 40, 0, 0, 1},
    {"GATE 0", BR_WIDGET_GATE, 0, 0, 0, 2}, {"GATE 40", BR_WIDGET_GATE, 50, 0, 0, 2},
    {"GATE 100", BR_WIDGET_GATE, 127, 0, 0, 2}, {"GATE open", BR_WIDGET_GATE, 0, 1, 0, 2},
    {"SNAP 0", BR_WIDGET_SNAP, 0, 0, 0, 2}, {"SNAP 50", BR_WIDGET_SNAP, 64, 0, 0, 2}, {"SNAP 100", BR_WIDGET_SNAP, 127, 0, 0, 2},
    {"TUNE 0", BR_WIDGET_TUNE, 0, 12, 0, 0}, {"TUNE +5", BR_WIDGET_TUNE, 0, 17, 0, 0}, {"TUNE +12", BR_WIDGET_TUNE, 0, 24, 0, 0},
    {"TUNE -7", BR_WIDGET_TUNE, 0, 5, 0, 0}, {"TUNE -12", BR_WIDGET_TUNE, 0, 0, 0, 0},
    /* generic */
    {"POT 0", BR_WIDGET_POT, 0, 0, 0, 0}, {"POT 50", BR_WIDGET_POT, 64, 0, 0, 0}, {"POT 100", BR_WIDGET_POT, 127, 0, 0, 1},
    {"FADER 60", BR_WIDGET_FADER, 76, 0, 0, 0},
    /* MOD DEPTHS */
    {"MODAT timbre -", BR_WIDGET_MOD_ATTEN, 20, 0, 0, 0}, {"MODAT timbre 0", BR_WIDGET_MOD_ATTEN, 64, 0, 0, 0},
    {"MODAT timbre +", BR_WIDGET_MOD_ATTEN, 127, 0, 5, 0}, {"MODAT harm", BR_WIDGET_MOD_ATTEN, 100, 1, 0, 0},
    {"MODAT morph", BR_WIDGET_MOD_ATTEN, 110, 2, 12, 0}, {"MODAT morph 0", BR_WIDGET_MOD_ATTEN, 64, 2, 0, 0},
    {"MODAT pitch", BR_WIDGET_MOD_ATTEN, 30, 3, 6, 0}, {"MODAT pitch 0", BR_WIDGET_MOD_ATTEN, 64, 3, 0, 0},
    /* envelopes */
    {"ADSR all", BR_WIDGET_ADSR, 96, 4, 0, 0}, {"ADSR attack", BR_WIDGET_ADSR, 96, 0, 0, 0},
    {"ADSR decay", BR_WIDGET_ADSR, 96, 1, 0, 0}, {"ADSR release", BR_WIDGET_ADSR, 96, 3, 0, 0},
    {"ADSR fast", BR_WIDGET_ADSR, 96, 4, 1, 0}, {"ADSR slow", BR_WIDGET_ADSR, 96, 4, 2, 0}, {"ADSR gate", BR_WIDGET_ADSR, 96, 4, 3, 0},
    {"ENVAMT -100", BR_WIDGET_ENV_AMOUNT, 0, A(-127), 0, 0}, {"ENVAMT -30", BR_WIDGET_ENV_AMOUNT, 0, A(-40), 0, 0},
    {"ENVAMT 0", BR_WIDGET_ENV_AMOUNT, 0, A(0), 0, 0}, {"ENVAMT +38", BR_WIDGET_ENV_AMOUNT, 0, A(48), 0, 0},
    {"ENVAMT +100", BR_WIDGET_ENV_AMOUNT, 0, A(127), 0, 0},
    {"LOOP off", BR_WIDGET_ENV_MODE, 0, 0, 0, 0}, {"LOOP on", BR_WIDGET_ENV_MODE, 127, 0, 0, 0},
    {"RETRIG off", BR_WIDGET_ENV_MODE, 0, 1, 0, 0}, {"RETRIG on", BR_WIDGET_ENV_MODE, 127, 1, 0, 0},
    {"KEYTRK off", BR_WIDGET_KEYTRACK, 0, 0, 0, 0}, {"KEYTRK on", BR_WIDGET_KEYTRACK, 127, 0, 0, 0},
    {"KEY source", BR_WIDGET_KEYTRACK, 96, 0, 0, 0},
    {"SMOOTH 0", BR_WIDGET_SMOOTH, 0, 0, 0, 1}, {"SMOOTH 50", BR_WIDGET_SMOOTH, 64, 0, 0, 1}, {"SMOOTH 100", BR_WIDGET_SMOOTH, 127, 0, 0, 1},
    {"FILT target", BR_WIDGET_FILTER_TARGET, 0, 0, 0, 0}, {"RESO target", BR_WIDGET_RESONANCE_TARGET, 0, 0, 0, 0},
    {"KEYSW off", BR_WIDGET_MONITOR, 0, 0, 0, 0}, {"KEYSW on", BR_WIDGET_MONITOR, 0, 3, 0, 0},
    {"MONITOR on", BR_WIDGET_MONITOR, 0, 1, 0, 1}, {"MONITOR red", BR_WIDGET_MONITOR, 0, 2, 0, 1},
    /* LFO, PATCH */
    {"WAVE sine", BR_WIDGET_WAVE, 100, 0, 0, 0}, {"WAVE tri", BR_WIDGET_WAVE, 100, 1, 0, 0},
    {"WAVE saw", BR_WIDGET_WAVE, 100, 2, 0, 0}, {"WAVE square", BR_WIDGET_WAVE, 100, 3, 0, 0},
    {"WAVE s&h", BR_WIDGET_WAVE, 100, 4, 0, 0}, {"WAVE sine ph", BR_WIDGET_WAVE, 127, 0, 20, 1},
    {"ORBIT slow", BR_WIDGET_ORBIT, 0, BR_ORBIT_LFO, 0, 0}, {"ORBIT mid", BR_WIDGET_ORBIT, 64, BR_ORBIT_LFO, 40, 0},
    {"ORBIT fast", BR_WIDGET_ORBIT, 127, BR_ORBIT_LFO, 90, 0}, {"ORBIT lfo1", BR_WIDGET_ORBIT, 0, BR_ORBIT_TARGET_LFO1, 0, 0},
    {"ORBIT lfo2", BR_WIDGET_ORBIT, 0, BR_ORBIT_TARGET_LFO2, 0, 0}, {"ORBIT global", BR_WIDGET_ORBIT, 64, BR_PIXEL_ICONS ? BR_ORBIT_GLOBAL_LFO : BR_ORBIT_LFO, 40, 0},
    {"ORBIT own 1", BR_WIDGET_ORBIT, 64, BR_PIXEL_ICONS ? BR_ORBIT_LFO1 : BR_ORBIT_LFO, 40, 0},
    {"ORBIT own 2", BR_WIDGET_ORBIT, 64, BR_PIXEL_ICONS ? BR_ORBIT_LFO2 : BR_ORBIT_LFO, 40, 0},
    {"DEPTH 0", BR_WIDGET_LFO_DEPTH, 0, 0, 0, 0}, {"DEPTH 50", BR_WIDGET_LFO_DEPTH, 64, 0, 20, 0},
    {"DEPTH 100", BR_WIDGET_LFO_DEPTH, 127, 0, 96, 0},
    {"AMOUNT -100", BR_WIDGET_LFO_DEPTH, 0, A(-127) | 1u, 0, 0}, {"AMOUNT 0", BR_WIDGET_LFO_DEPTH, 0, A(0) | 1u, 0, 0},
    {"AMOUNT +45", BR_WIDGET_LFO_DEPTH, 0, A(57) | 1u, 0, 0}, {"AMOUNT +100", BR_WIDGET_LFO_DEPTH, 0, A(127) | 1u, 0, 0},
    {"PATCH off", BR_WIDGET_PATCH_OFF, 0, 0, 0, 0}, {"ENABLE off", BR_WIDGET_ENABLE, 0, 0, 0, 0}, {"ENABLE on", BR_WIDGET_ENABLE, 127, 0, 0, 0},
    {"SRC osc", BR_WIDGET_FOLLOWER, 0, 0, 0, 0}, {"SRC mix", BR_WIDGET_FOLLOWER, 0, 1, 0, 0},
    {"SRC gate", BR_WIDGET_GATE_SOURCE, 0, 0, 0, 0}, {"SRC velocity", BR_WIDGET_VELOCITY, 0, 0, 0, 0},
    {"SEND drive 0", BR_WIDGET_SEND, 0, BR_SEND_DRIVE, 0, 0}, {"SEND delay 50", BR_WIDGET_SEND, 64, BR_SEND_DELAY, 0, 0},
    {"SEND mod 100", BR_WIDGET_SEND, 127, BR_SEND_MOD, 0, 0}, {"SEND reverb 70", BR_WIDGET_SEND, 90, BR_SEND_REVERB, 0, 0},
    /* FX */
    {"OVERDRIVE", BR_WIDGET_FX_ENGINE, 0, 0, 0, 0}, {"DISTORT", BR_WIDGET_FX_ENGINE, 0, 1, 0, 0}, {"FUZZ", BR_WIDGET_FX_ENGINE, 0, 2, 0, 0},
    {"GAIN od 0", BR_WIDGET_DRIVE_GAIN, 0, 0, 0, 0}, {"GAIN od 50", BR_WIDGET_DRIVE_GAIN, 64, 0, 0, 0},
    {"GAIN od 100", BR_WIDGET_DRIVE_GAIN, 127, 0, 0, 0}, {"GAIN dist 80", BR_WIDGET_DRIVE_GAIN, 100, 1, 0, 0},
    {"GAIN fuzz 80", BR_WIDGET_DRIVE_GAIN, 100, 2, 0, 0},
    {"TONE 0", BR_WIDGET_TONE, 0, 0, 0, 0}, {"TONE 50", BR_WIDGET_TONE, 64, 0, 0, 0}, {"TONE 100", BR_WIDGET_TONE, 127, 0, 0, 0},
    {"BIAS 0", BR_WIDGET_DRIVE_BIAS, 0, 0, 0, 0}, {"BIAS 50", BR_WIDGET_DRIVE_BIAS, 64, 0, 0, 0}, {"BIAS 100", BR_WIDGET_DRIVE_BIAS, 127, 0, 0, 0},
    {"CHORUS", BR_WIDGET_FX_ENGINE, 0, 3u << 8 | 0u, 0, 0}, {"FLANGER", BR_WIDGET_FX_ENGINE, 0, 3u << 8 | 1u, 0, 0},
    {"PHASER", BR_WIDGET_FX_ENGINE, 0, 3u << 8 | 2u, 0, 0}, {"VIBRATO", BR_WIDGET_FX_ENGINE, 0, 3u << 8 | 3u, 0, 0},
    {"ST DEPTH 0", BR_WIDGET_STEREO_DEPTH, 0, 0, 0, 0}, {"ST DEPTH 30", BR_WIDGET_STEREO_DEPTH, 39, 0, 0, 0},
    {"ST DEPTH 100", BR_WIDGET_STEREO_DEPTH, 127, 0, 0, 0},
    {"MODFB 0", BR_WIDGET_MOD_FEEDBACK, 0, 0, 0, 0}, {"MODFB 50", BR_WIDGET_MOD_FEEDBACK, 64, 0, 0, 0}, {"MODFB 100", BR_WIDGET_MOD_FEEDBACK, 127, 0, 0, 0},
    {"DIGITAL", BR_WIDGET_FX_ENGINE, 0, 1u << 8 | 0u, 0, 1}, {"TAPE", BR_WIDGET_FX_ENGINE, 0, 1u << 8 | 1u, 0, 1},
    {"MULTITAP", BR_WIDGET_FX_ENGINE, 0, 1u << 8 | 2u, 0, 1}, {"GLITCH", BR_WIDGET_FX_ENGINE, 0, 1u << 8 | 3u, 0, 1},
    {"DELAY 1/4", BR_WIDGET_DELAY, 64, 10, 0, 1}, {"DELAY 1/8D play", BR_WIDGET_DELAY, 100, 9, 30, 1},
    {"DELAY 1/16T", BR_WIDGET_DELAY, 30, 2, 0, 1}, {"DELAY 1/32", BR_WIDGET_DELAY, 127, 1, 70, 1},
    {"DELAY 1/2", BR_WIDGET_DELAY, 64, 13, 0, 1}, {"DELAY 1 BAR", BR_WIDGET_DELAY, 64, 15, 0, 1},
    {"FEEDBK 10", BR_WIDGET_ECHO, 13, 0, 0, 1}, {"FEEDBK 35", BR_WIDGET_ECHO, 45, 0, 0, 1}, {"FEEDBK 100", BR_WIDGET_ECHO, 127, 0, 0, 1},
    {"ROOM", BR_WIDGET_FX_ENGINE, 0, 2u << 8 | 0u, 0, 1}, {"HALL", BR_WIDGET_FX_ENGINE, 0, 2u << 8 | 1u, 0, 1}, {"SPACE", BR_WIDGET_FX_ENGINE, 0, 2u << 8 | 2u, 0, 1},
    {"SIZE 0", BR_WIDGET_REVERB, 0, 0, 0, 1}, {"SIZE 50", BR_WIDGET_REVERB, 64, 0, 0, 1}, {"SIZE 100", BR_WIDGET_REVERB, 127, 0, 0, 1},
    {"DECAY 0", BR_WIDGET_TAIL, 0, 0, 0, 1}, {"DECAY 50", BR_WIDGET_TAIL, 64, 0, 0, 1}, {"DECAY 100", BR_WIDGET_TAIL, 127, 0, 0, 1},
    {"PRE auto 12", BR_WIDGET_PRE_DELAY, 0, 12u << 8, 0, 1}, {"PRE auto 60", BR_WIDGET_PRE_DELAY, 0, 60u << 8, 0, 1},
    {"PRE 1/32", BR_WIDGET_PRE_DELAY, 0, 5, 0, 1}, {"PRE 1/16", BR_WIDGET_PRE_DELAY, 0, 8, 0, 1}, {"PRE 1/8", BR_WIDGET_PRE_DELAY, 0, 11, 0, 1},
    /* PUNCH */
    {"LOOP 1/4", BR_WIDGET_LOOP_LEN, 0, PGB_PUNCH | 0u, 0, 1}, {"LOOP 1/8", BR_WIDGET_LOOP_LEN, 0, PGB_PUNCH | 1u, 0, 1},
    {"LOOP 1/16", BR_WIDGET_LOOP_LEN, 0, PGB_PUNCH | 2u, 0, 1}, {"LOOP 1/32", BR_WIDGET_LOOP_LEN, 0, PGB_PUNCH | 3u, 0, 1},
    {"ECHO 1/32", BR_WIDGET_ECHO, 0, PGB_PUNCH | 0u << 8, 0, 1}, {"ECHO 1/16", BR_WIDGET_ECHO, 0, PGB_PUNCH | 1u << 8, 0, 1},
    {"ECHO 1/8", BR_WIDGET_ECHO, 0, PGB_PUNCH | 2u << 8, 0, 1}, {"ECHO 1/8D", BR_WIDGET_ECHO, 0, PGB_PUNCH | 3u << 8, 0, 1},
    {"ECHO fb 80", BR_WIDGET_ECHO, 100, PGB_PUNCH | PGB_PAGE2 | 1u << 8, 0, 1},
    {"PFILT lp", BR_WIDGET_PUNCH_FILTER, 0, PGB_PUNCH | 0u << 16, 0, 1}, {"PFILT hp", BR_WIDGET_PUNCH_FILTER, 0, PGB_PUNCH | 1u << 16, 0, 1},
    {"PFILT lp sweep", BR_WIDGET_PUNCH_FILTER, 0, PGB_PUNCH | 2u << 16, 0, 1}, {"PFILT hp sweep", BR_WIDGET_PUNCH_FILTER, 0, PGB_PUNCH | 3u << 16, 0, 1},
    {"PFILT amt 30", BR_WIDGET_PUNCH_FILTER, 40, PGB_PUNCH | PGB_PAGE2, 0, 1}, {"PFILT amt 90", BR_WIDGET_PUNCH_FILTER, 115, PGB_PUNCH | PGB_PAGE2 | 1u << 16, 0, 1},
    {"TREM 1/4", BR_WIDGET_TREMOLO, 0, PGB_PUNCH | 0u << 24 | 31u << 10, 0, 1}, {"TREM 1/8", BR_WIDGET_TREMOLO, 0, PGB_PUNCH | 1u << 24 | 31u << 10, 0, 1},
    {"TREM 1/16", BR_WIDGET_TREMOLO, 0, PGB_PUNCH | 2u << 24 | 20u << 10, 0, 1}, {"TREM 1/32", BR_WIDGET_TREMOLO, 0, PGB_PUNCH | 3u << 24 | 31u << 10, 0, 1},
    {"TREM depth 0", BR_WIDGET_TREMOLO, 0, PGB_PUNCH | PGB_PAGE2 | 2u << 24, 0, 1}, {"TREM depth 50", BR_WIDGET_TREMOLO, 64, PGB_PUNCH | PGB_PAGE2 | 2u << 24, 0, 1},
    {"TREM depth 100", BR_WIDGET_TREMOLO, 127, PGB_PUNCH | PGB_PAGE2 | 2u << 24, 0, 1},
    /* GLOBAL */
    {"BPM stop", BR_WIDGET_BPM, 50, 0, 0, 1}, {"BPM play a", BR_WIDGET_BPM, 50, 0, 5, 1}, {"BPM play b", BR_WIDGET_BPM, 127, 0, 28, 1},
    {"SWING 0", BR_WIDGET_SWING, 0, 0, 0, 1}, {"SWING 50", BR_WIDGET_SWING, 64, 0, 0, 1}, {"SWING 100", BR_WIDGET_SWING, 127, 0, 0, 1},
    {"CLOCK off", BR_WIDGET_CLOCK_SOURCE, 0, 0, 0, 1}, {"CLOCK usb", BR_WIDGET_CLOCK_SOURCE, 127, 0, 0, 1},
    {"MONITOR off", BR_WIDGET_MONITOR, 0, 0, 0, 1},
    {"PAN left", BR_WIDGET_TRACK_PAN, 0, 0, 0, 1}, {"PAN centre", BR_WIDGET_TRACK_PAN, 64, 1, 0, 1},
    {"PAN right", BR_WIDGET_TRACK_PAN, 127, 2, 0, 1}, {"PAN kit", BR_WIDGET_TRACK_PAN, 90, 3, 0, 1},
    {"HEAT bit", BR_WIDGET_HEAT, 0, BR_HEAT_BIT, 0, 1}, {"HEAT bit play", BR_WIDGET_HEAT, 0, BR_HEAT_BIT, 70, 1},
    {"HEAT sat", BR_WIDGET_HEAT, 0, BR_HEAT_SAT, 0, 1}, {"HEAT wow", BR_WIDGET_HEAT, 0, BR_HEAT_WOW, 0, 1}, {"HEAT wow play", BR_WIDGET_HEAT, 0, BR_HEAT_WOW, 37, 1},
    {"HAMT bit 0", BR_WIDGET_HEAT_AMOUNT, 0, BR_HEAT_BIT, 0, 1}, {"HAMT bit 50", BR_WIDGET_HEAT_AMOUNT, 64, BR_HEAT_BIT, 0, 1},
    {"HAMT bit 100", BR_WIDGET_HEAT_AMOUNT, 127, BR_HEAT_BIT, 0, 1}, {"HAMT sat 50", BR_WIDGET_HEAT_AMOUNT, 64, BR_HEAT_SAT, 0, 1},
    {"HAMT sat 100", BR_WIDGET_HEAT_AMOUNT, 127, BR_HEAT_SAT, 0, 1}, {"HAMT wow 50", BR_WIDGET_HEAT_AMOUNT, 64, BR_HEAT_WOW, 0, 1},
    {"HAMT wow 100", BR_WIDGET_HEAT_AMOUNT, 127, BR_HEAT_WOW, 0, 1},
    {"COMP off", BR_WIDGET_COMP_SOURCE, 0, BR_COMP_OFF, 0, 1}, {"COMP all", BR_WIDGET_COMP_SOURCE, 0, BR_COMP_ALL, 0, 1},
    {"COMP t1", BR_WIDGET_COMP_SOURCE, 0, BR_COMP_TRACK_1, 0, 1}, {"COMP kick", BR_WIDGET_COMP_SOURCE, 0, BR_COMP_DRUM_1, 0, 1},
    {"THRESH -30", BR_WIDGET_COMP_CURVE, 20, 1, 0, 1}, {"THRESH -12", BR_WIDGET_COMP_CURVE, 80, 1, 0, 1}, {"THRESH 0", BR_WIDGET_COMP_CURVE, 127, 1, 0, 1},
    {"RATIO 1.5", BR_WIDGET_COMP_CURVE, 0, 2, 0, 1}, {"RATIO 4", BR_WIDGET_COMP_CURVE, 60, 2, 0, 1}, {"RATIO 20", BR_WIDGET_COMP_CURVE, 127, 2, 0, 1},
    {"MAKEUP 0", BR_WIDGET_COMP_CURVE, 0, 3, 0, 1}, {"MAKEUP 6", BR_WIDGET_COMP_CURVE, 64, 3, 0, 1}, {"MAKEUP 12", BR_WIDGET_COMP_CURVE, 127, 3, 0, 1},
    {"CTIME attack", BR_WIDGET_COMP_TIME, 0, CT(0u, 20u, 40u, 60u), 0, 1}, {"CTIME hold", BR_WIDGET_COMP_TIME, 0, CT(1u, 20u, 40u, 60u), 0, 1},
    {"CTIME release", BR_WIDGET_COMP_TIME, 0, CT(2u, 20u, 40u, 60u), 0, 1}, {"CTIME min", BR_WIDGET_COMP_TIME, 0, CT(0u, 0u, 0u, 0u), 0, 1},
    {"CTIME max", BR_WIDGET_COMP_TIME, 0, CT(2u, 127u, 127u, 127u), 0, 1},
    {"MIDI off", BR_WIDGET_MIDI_CHANNEL, 0, 0u | 0u << 8, 0, 1}, {"MIDI ch1 t1", BR_WIDGET_MIDI_CHANNEL, 0, 1u | 0u << 8, 0, 1},
    {"MIDI ch6 t2", BR_WIDGET_MIDI_CHANNEL, 0, 6u | 1u << 8, 0, 1}, {"MIDI ch16 t3", BR_WIDGET_MIDI_CHANNEL, 0, 16u | 2u << 8, 0, 1},
    {"MIDI ch10 d2", BR_WIDGET_MIDI_CHANNEL, 0, 10u | 4u << 8, 0, 1}, {"MIDI off d4", BR_WIDGET_MIDI_CHANNEL, 0, 0u | 6u << 8, 0, 1},
    /* SEQ, ARP */
    {"STEPS 1", BR_WIDGET_STEPS, 0, 1, 0, 0}, {"STEPS 16", BR_WIDGET_STEPS, 0, 16, 0, 0}, {"STEPS 33", BR_WIDGET_STEPS, 0, 33, 0, 0}, {"STEPS 64", BR_WIDGET_STEPS, 0, 64, 0, 0},
    {"SPEED 1/8", BR_WIDGET_SPEED, 0, 0, 0, 0}, {"SPEED 1/16", BR_WIDGET_SPEED, 0, 1, 0, 0}, {"SPEED 1/32", BR_WIDGET_SPEED, 0, 2, 0, 0},
    {"QUANT step", BR_WIDGET_QUANTIZE, 0, 0, 0, 0}, {"QUANT off", BR_WIDGET_QUANTIZE, 0, 1, 0, 0}, {"QUANT 1/8", BR_WIDGET_QUANTIZE, 0, 2, 0, 0},
    {"QUANT 1/16", BR_WIDGET_QUANTIZE, 0, 3, 0, 0}, {"QUANT 1/32", BR_WIDGET_QUANTIZE, 0, 4, 0, 0}, {"QUANT 1/64", BR_WIDGET_QUANTIZE, 0, 5, 0, 0},
    {"QUANT 1/128", BR_WIDGET_QUANTIZE, 0, 6, 0, 0},
    {"ARP up", BR_WIDGET_ARP_MODE, 0, 0, 0, 0}, {"ARP down", BR_WIDGET_ARP_MODE, 0, 1, 0, 0}, {"ARP mode 2", BR_WIDGET_ARP_MODE, 0, 2, 0, 0},
    {"ARP mode 3", BR_WIDGET_ARP_MODE, 0, 3, 0, 0}, {"ARP mode 4", BR_WIDGET_ARP_MODE, 0, 4, 0, 0},
    {"RATE 0", BR_WIDGET_ARP_RATE, 0, 0, 0, 0}, {"RATE 1", BR_WIDGET_ARP_RATE, 0, 1, 0, 0}, {"RATE 2", BR_WIDGET_ARP_RATE, 0, 2, 0, 0},
    {"RATE 3", BR_WIDGET_ARP_RATE, 0, 3, 0, 0}, {"RATE 4", BR_WIDGET_ARP_RATE, 0, 4, 0, 0},
    {"OCT 1", BR_WIDGET_OCTAVES, 0, 1, 0, 0}, {"OCT 2", BR_WIDGET_OCTAVES, 0, 2, 0, 0}, {"OCT 4", BR_WIDGET_OCTAVES, 0, 4, 0, 0},
    {"AGATE 5", BR_WIDGET_ARP_GATE, 0, 6, 0, 0}, {"AGATE 50", BR_WIDGET_ARP_GATE, 0, 64, 0, 0}, {"AGATE 100", BR_WIDGET_ARP_GATE, 0, 127, 0, 0},
    /* sequencer step tiles: kind SEQ_TILE, q = knob (0 note, 1 length, 2 velocity, 3 condition), variant = value, phase = q of the range */
    {"tile NOTE C", SEQ_TILE, 0, 60, 64, 0}, {"tile NOTE F#", SEQ_TILE, 0, 66, 100, 0},
    {"tile LEN 4/16", SEQ_TILE, 1, 4, 0, 0}, {"tile LEN 1", SEQ_TILE, 1, 16, 0, 0}, {"tile LEN 9", SEQ_TILE, 1, 24, 0, 0},
    {"tile LEN tail", SEQ_TILE, 1, 0, 0, 2},
    {"tile VEL 0", SEQ_TILE, 2, 0, 0, 0}, {"tile VEL 60", SEQ_TILE, 2, 76, 76, 0}, {"tile VEL 127", SEQ_TILE, 2, 127, 127, 0},
    {"tile ALWAYS", SEQ_TILE, 3, 0, 0, 0}, {"tile 25%", SEQ_TILE, 3, 25, 0, 0}, {"tile 75%", SEQ_TILE, 3, 75, 0, 0},
    {"tile FIRST", SEQ_TILE, 3, BR_STEP_COND_FIRST, 0, 0}, {"tile NOT FIRST", SEQ_TILE, 3, BR_STEP_COND_NOT_FIRST, 0, 0},
    {"tile PRE", SEQ_TILE, 3, BR_STEP_COND_NOT_FIRST + 1, 0, 0}, {"tile NOT PRE", SEQ_TILE, 3, BR_STEP_COND_NOT_FIRST + 2, 0, 0},
    {"tile NEI", SEQ_TILE, 3, BR_STEP_COND_NEI, 0, 0}, {"tile NOT NEI", SEQ_TILE, 3, BR_STEP_COND_NOT_NEI, 0, 0},
    {"tile FILL", SEQ_TILE, 3, BR_STEP_COND_FILL, 0, 0}, {"tile NO FILL", SEQ_TILE, 3, BR_STEP_COND_NOT_FILL, 0, 0},
    {"tile 1:2", SEQ_TILE, 3, BR_STEP_COND_AB_BASE + 1, 0, 0}, {"tile 2:4", SEQ_TILE, 3, BR_STEP_COND_AB_BASE + 7, 0, 0},
    {"tile 3:8", SEQ_TILE, 3, BR_STEP_COND_AB_BASE + 30, 0, 0},
    /* the effect tiles of FX / SENDS */
    /* the VOICE page (q = knob, variant = value, phase = position 0..127), the engine bank, the empty slot */
    {"PORTA 0", VOICE_PIC, 0, 0, 0, 0}, {"PORTA 60", VOICE_PIC, 0, 0, 76, 0},
    {"GLIDE off", VOICE_PIC, 1, 0, 0, 0}, {"GLIDE on", VOICE_PIC, 1, 1, 0, 0}, {"GLIDE legato", VOICE_PIC, 1, 2, 0, 0},
    {"AMP gate (lpg)", VOICE_PIC, 2, 1, 0, 0}, {"GATE LEN 20", VOICE_PIC, 3, 0, 25, 0}, {"GATE LEN 100", VOICE_PIC, 3, 0, 127, 0},
    {"ENGINE target", MODEL_BANK, 40, 0, 0, 0}, {"FILT lfo mark", FILTER_MARK, 90, 0, 0, 0}, {"RESO lfo mark", FILTER_MARK, 30, 1, 0, 1},
    {"EMPTY slot", EMPTY_SLOT, 0, 0, 0, 0},
    {"fx DRIVE", FX_TILE, 0, 0, 0, 0}, {"fx DELAY", FX_TILE, 1, 0, 0, 1}, {"fx MOD", FX_TILE, 2, 0, 0, 0}, {"fx REVERB", FX_TILE, 3, 0, 0, 1},
};

int main(int argc, char **argv)
{
    static const uint32_t envs[4][4] = {{40u, 60u, 80u, 50u}, {0u, 40u, 110u, 30u}, {127u, 127u, 60u, 127u}, {0u, 0u, 127u, 0u}};
    uint32_t n = sizeof shots / sizeof shots[0], rows = (n + COLS - 1u) / COLS, W = COLS * TILE_W, H = rows * TILE_H;
    uint8_t *img = calloc(W * H, 3u);
    FILE *f;
    if (argc < 2 || !img) return 2;
    host_init_resources();
    br_app_init(); fm1_ms = 5000; br_intro_until = 0;
    for (uint32_t i = 0; i < n; ++i) {
        const struct shot *s = &shots[i];
        uint32_t ox = (i % COLS) * TILE_W, oy = (i / COLS) * TILE_H;
        br_ui.part = s->look == 2u ? BR_DRUM_PART : s->look == 3u ? 1u : 0u;
        br_ui.page = s->look == 1u ? BR_PAGE_MIX : BR_PAGE_HOME;
        br_ui_accent = s->look == 1u ? BR_GLOBAL_ACC : br_track_color(br_ui.part);
        for (uint32_t pass = 0; pass < 2u; ++pass) {              /* the picture, then its name */
            cv_begin(TILE_W, pass ? TILE_H - 64u : 64u, BR_BACKGROUND); cv_oy = 0; cv_ox = 0;
            if (pass) {
                char name[24]; uint32_t c = 0;
                for (; s->name[c] && c < 23u; ++c) name[c] = (char)(s->name[c] >= 'a' && s->name[c] <= 'z' ? s->name[c] - 32 : s->name[c]);
                name[c] = 0;
                br_widget_text(2, 2, name, BR_DIM);
            }
            else if (s->kind == SEQ_TILE) pgd_seq_tile(s->q, (int32_t)s->variant, s->kind == SEQ_TILE && s->q == 2u ? s->variant : s->phase, s->look == 2u ? 0 : 1);
            else if (s->kind == FX_TILE) br_fx_icon(16, 22, s->q, BR_ACC);
            else if (s->kind >= VOICE_PIC) {          /* (drawn at the card's own place: rows 12..71 of a 60 px column) */
                static br_control_t c;
                c.value = (int32_t)s->variant; c.label = "X";
                cv_ox = -2; cv_oy = -10;
                if (s->kind == VOICE_PIC) br_voice_icon(s->q, &c, s->phase);
                else if (s->kind == MODEL_BANK) br_lfo_target_icon(0u, 0u, s->q);
                else if (s->kind == FILTER_MARK) br_lfo_filter_icon(s->variant, s->q);
                else br_draw_empty_param(10, 22, 40);
                cv_ox = 0; cv_oy = 0;
            }
            else br_widget_draw(s->kind, 2, 2, 60, s->q, s->variant, envs[s->kind == BR_WIDGET_ADSR ? s->phase & 3u : 0u], s->phase);
            for (uint32_t y = 0; y < cv_h; ++y)
                for (uint32_t x = 0; x < cv_w; ++x) {
                    uint16_t c = swap16(cv_px[y * cv_w + x]);
                    uint8_t *p = &img[((oy + (pass ? 64u : 0u) + y) * W + ox + x) * 3u];
                    p[0] = (uint8_t)((c >> 11) * 255u / 31u); p[1] = (uint8_t)(((c >> 5) & 63u) * 255u / 63u); p[2] = (uint8_t)((c & 31u) * 255u / 31u);
                }
        }
    }
    f = fopen(argv[1], "wb");
    if (!f) return 2;
    fprintf(f, "P6\n%u %u\n255\n", W, H);
    fwrite(img, 3u, W * H, f);
    fclose(f);
    printf("%u pictures, %u x %u\n", n, W, H);
    return 0;
}
