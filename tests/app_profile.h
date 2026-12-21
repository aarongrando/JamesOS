/* SPDX-License-Identifier: GPL-3.0-only */
/* Assert after including both real app units, so an earlier default or a
 * later test header cannot silently compile a different feature set. */
#if defined(BR_TEST_INSTRUMENT_AUDIO)
#if !BR_SPLIT_AUDIO || !BR_AUDIO_FUSION_ONLY_BUILD || !BR_CAP_POLY || \
    !BR_MIDI_CLOCK || !BR_FX_GLOBAL_DELAY || !BR_MODEL_MOD || !BR_AUDIO_FOREGROUND_FIXED8_PLAN
#error "The instrument profile needs split audio, fusion, polyphony, MIDI clock, global delay, MODEL and fixed8"
#endif
#endif
