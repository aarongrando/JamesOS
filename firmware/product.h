/* SPDX-License-Identifier: GPL-3.0-only */
/* Product selection: one switch for FM-1 (the default) and SMK-37 Pro.
 *
 * Select the product with exactly one compiler define:
 *     -DBR_PRODUCT=BR_PRODUCT_ID_FM1      (also the default when nothing is passed)
 *     -DBR_PRODUCT=BR_PRODUCT_ID_SMK37
 * tools/build.py --target {fm1,smk37} passes it, and force-includes this header into
 * every C/C++ translation unit (-include firmware/product.h). Host builds do not
 * force-include it: a source file that tests a product macro also includes it itself
 * ("../product.h" from src/, hal/ or loader/).
 *
 */
#ifndef BR_PRODUCT_H
#define BR_PRODUCT_H

#define BR_PRODUCT_ID_FM1   1
#define BR_PRODUCT_ID_SMK37 2

#if defined(BR_PRODUCT_FM1) || defined(BR_PRODUCT_SMK37)
#error "select the product with -DBR_PRODUCT=BR_PRODUCT_ID_FM1 or BR_PRODUCT_ID_SMK37, not by defining BR_PRODUCT_FM1/BR_PRODUCT_SMK37"
#endif
#if defined(BR_CAP_PADS) || defined(BR_CAP_FADERS) || defined(BR_CAP_WHEELS) || \
    defined(BR_CAP_VELOCITY) || defined(BR_CAP_DIN_MIDI) || defined(BR_CAP_SUPPLY396)
#error "hardware capabilities follow from BR_PRODUCT; do not define BR_CAP_* (except BR_CAP_POLY) on the command line"
#endif

#ifndef BR_PRODUCT
#define BR_PRODUCT BR_PRODUCT_ID_FM1
#endif

#if BR_PRODUCT == BR_PRODUCT_ID_FM1
#define BR_PRODUCT_FM1   1
#define BR_PRODUCT_SMK37 0
#elif BR_PRODUCT == BR_PRODUCT_ID_SMK37
#define BR_PRODUCT_FM1   0
#define BR_PRODUCT_SMK37 1
#else
#error "unknown BR_PRODUCT: use BR_PRODUCT_ID_FM1 or BR_PRODUCT_ID_SMK37"
#endif

/* ---- identity and layout data (values as built today in each source tree) ---- */
#if BR_PRODUCT_SMK37
#define BR_PRODUCT_NAME              "SMK-37 Pro"
#define BR_PRODUCT_IDENTITY_PREFIX   "SMK-37 Pro_"            /* app identity: prefix + digits */
#define BR_PRODUCT_RESCUE_IDENTITY   "SMK-37 Pro_000"
#define BR_PRODUCT_LOADER_IDENTITY   "ota-SMK-37 Pro_9260001" /* loader.c FELUCCA_ID */
#define BR_PRODUCT_LOADER_RECORD     "ota-SMK-37 Pro_016"     /* ota.c parm record name */
#define BR_PRODUCT_APP_NAME          "JAMESOS-K"
#define BR_PRODUCT_SETTINGS_MAGIC    0x4B534F4Au              /* "JOSK" */
#define BR_PRODUCT_PLAY_KEYS         37u
#define BR_PRODUCT_APP_SLOT          0x97400u                 /* XIP length, app.bin slot */
#define BR_PRODUCT_APP_WINDOW_END    0x9D000u                 /* app window 0x4000..end */
#else
#define BR_PRODUCT_NAME              "FM-1"
#define BR_PRODUCT_IDENTITY_PREFIX   "FM-1_"
#define BR_PRODUCT_RESCUE_IDENTITY   "FM-1_000"
#define BR_PRODUCT_LOADER_IDENTITY   "ota-FM-1_904"
#define BR_PRODUCT_LOADER_RECORD     "ota-FM-1_015"
#define BR_PRODUCT_APP_NAME          "JAMESOS"
#define BR_PRODUCT_SETTINGS_MAGIC    0x59474E44u              /* "DNGY" */
#define BR_PRODUCT_PLAY_KEYS         27u
#define BR_PRODUCT_APP_SLOT          0x8DFBCu
#define BR_PRODUCT_APP_WINDOW_END    0x93000u
#endif

/* ---- hardware capabilities (fixed per product) ---- */
#define BR_CAP_PADS       BR_PRODUCT_SMK37   /* 16 RGB pads, LEDs on SPI1 */
#define BR_CAP_FADERS     BR_PRODUCT_SMK37
#define BR_CAP_WHEELS     BR_PRODUCT_SMK37   /* pitch bend and mod wheel */
#define BR_CAP_VELOCITY   BR_PRODUCT_SMK37   /* velocity-sensing keys */
#define BR_CAP_DIN_MIDI   BR_PRODUCT_FM1     /* UART (DIN) MIDI */
#define BR_CAP_SUPPLY396  1                  /* 396 MHz supply step at boot (vendor360); SMK-37: only from the qualified 396 entry state */

/* ---- what every instrument build has ----
 * These were build options passed on the command line for each release (several under names ending in
 * EXPERIMENT) until 1.0. The instrument build now gets them here: tools/build.py defines BR_INSTRUMENT_BUILD
 * for it and nothing else does. Host tests choose these one by one, and some define FM1_DEVICE or
 * FM1_PATTERN_DEVICE to compile device paths, which is why neither of those is the condition. */
#if defined(BR_INSTRUMENT_BUILD)
#ifndef RV2_LINE_STRUCT
#define RV2_LINE_STRUCT 1                /* reverb delay lines as one struct */
#endif
#ifndef BR_MODEL_MOD
#define BR_MODEL_MOD 1                   /* MODEL as a modulation target */
#endif
#ifndef FM1_PATTERN_DELETE
#define FM1_PATTERN_DELETE 1             /* delete a saved project */
#endif
#ifndef FM1_PATTERN_DELETE_PROTOCOL
#define FM1_PATTERN_DELETE_PROTOCOL 1    /* ... and over USB */
#endif
#ifndef FM1_MBOOT_RUNTIME_396
#define FM1_MBOOT_RUNTIME_396 1          /* the 396 MHz supply step is taken at start-up by the application */
#endif
/* The audio configuration of the 25 Nov 2026 load work: the global delay, and the effect, kit and Plaits paths
 * measured with it. Both products. Each is still a switch so a host test can build either side. */
#ifndef BR_FX_GLOBAL_DELAY
#define BR_FX_GLOBAL_DELAY 1   /* one delay shared by all tracks, with a send per track */
#endif
#ifndef BR_FX_METER_SCAN_SPECIALIZE
#define BR_FX_METER_SCAN_SPECIALIZE 0
#endif
#ifndef BR_FX_GR_FIXED_ROWS
#define BR_FX_GR_FIXED_ROWS 1
#endif
#ifndef BR_COMP_INCLUDED_ROW_HOIST
#define BR_COMP_INCLUDED_ROW_HOIST 1
#endif
#ifndef BR_AUDIO_KIT_BYPASS_KEY_ELISION
#define BR_AUDIO_KIT_BYPASS_KEY_ELISION 1
#endif
#ifndef BR_AUDIO_KIT_FINALIZE_SINGLE_KEY
#define BR_AUDIO_KIT_FINALIZE_SINGLE_KEY 1
#endif
#ifndef BR_AUDIO_SHARED_FX_LONGEST_READY
#define BR_AUDIO_SHARED_FX_LONGEST_READY 1
#endif
#ifndef BR_FX_STREAM_COALESCE_READY
#define BR_FX_STREAM_COALESCE_READY 1
#endif
#ifndef BR_FX_MASTER_SKIP_CENTER_LADDER
#define BR_FX_MASTER_SKIP_CENTER_LADDER 1
#endif
#ifndef BR_FX_MASTER_CENTER_WOW_XIP
#define BR_FX_MASTER_CENTER_WOW_XIP 1
#endif
#ifndef BR_FX_CANCEL_ENTRY_XIP
#define BR_FX_CANCEL_ENTRY_XIP 1
#endif
#ifndef BR_FX_STREAM_METER_AFTER_PUBLISH
#define BR_FX_STREAM_METER_AFTER_PUBLISH 1
#endif
/* The Plaits engine switches of both units are the package's device profile (firmware/plaits is a
 * submodule): change them there. */
#include "plaits/profiles/fm1_smk37.h"
#ifndef FM1_PATTERN_RAW_EXPORT
#define FM1_PATTERN_RAW_EXPORT 1         /* raw project export for the Editor (both products from 1.0) */
#endif
#endif

/* ---- polyphony: part of every build of both products ----
 * It was a build option (BR_CAP_POLY, BR_POLY_SCHEDULER) until 29 Nov 2026, when the build without it was
 * retired and its conditionals removed from the firmware. Both names stay defined as 1 for tools and tests
 * that read them. A command line that still asks for polyphony is accepted; one that asks for a build
 * without it is an error. */
#if (defined(BR_CAP_POLY) && BR_CAP_POLY != 1) || (defined(BR_POLY_SCHEDULER) && BR_POLY_SCHEDULER != 1)
#error "the build without polyphony was removed (BR_CAP_POLY / BR_POLY_SCHEDULER must be 1 or absent)"
#endif
#ifndef BR_CAP_POLY
#define BR_CAP_POLY 1          /* fixed; nothing in the firmware tests it any more */
#endif
#ifndef BR_POLY_SCHEDULER
#define BR_POLY_SCHEDULER 1    /* fixed, as above */
#endif

/* ---- screen reader adapter (firmware/src/instrument_reader.h, docs/SCREEN-READER.md) ----
 * Default on for both products. -DBR_CAP_READER=0 leaves it out completely: every line of it
 * (and of its hooks in dinghy.c and platform.c) is inside #if BR_CAP_READER. */
#ifndef BR_CAP_READER
#define BR_CAP_READER 1
#endif
#if BR_CAP_READER != 0 && BR_CAP_READER != 1
#error "BR_CAP_READER must be 0 or 1"
#endif

/* BR_POLY_SUPPORT: always 1. JamesOS no longer tests it; the Plaits package (firmware/plaits) still does,
 * for its compact voice state, and gets it from here through firmware/plaits_port/plaits_port.h.
 * Do not define it on the command line. */
#ifdef BR_POLY_SUPPORT
#error "BR_POLY_SUPPORT is fixed at 1; do not define it"
#endif
#define BR_POLY_SUPPORT 1

/* BR_POLY_SIZE_CONSTRAINED: 1 for the FM-1, whose HD
 * image does not fit the app slot without size measures. It selects them and nothing
 * else: BR_POLY_COLD below (control-rate and per-event code compiled for size, out of
 * line) and the per-source optimisation overrides in tools/build.py (keyed to the same
 * configuration). The SMK-37 keeps its code generation byte for byte. Do not define it on the command line.
 *
 * BR_POLY_COLD marks a function that runs per event or per control block, never per
 * sample: noinline keeps it out of the -O3 render function it would be inlined into,
 * minsize compiles it for size. Empty unless BR_POLY_SIZE_CONSTRAINED. */
#if defined(BR_POLY_SIZE_CONSTRAINED) || defined(BR_POLY_COLD)
#error "BR_POLY_SIZE_CONSTRAINED and BR_POLY_COLD follow from BR_PRODUCT; do not define them"
#endif
#if BR_PRODUCT_FM1
#define BR_POLY_SIZE_CONSTRAINED 1
#if defined(__clang__)
#define BR_POLY_COLD __attribute__((noinline, minsize))
#else
#define BR_POLY_COLD __attribute__((noinline))
#endif
#else
#define BR_POLY_SIZE_CONSTRAINED 0
#define BR_POLY_COLD
#endif

#endif /* BR_PRODUCT_H */
