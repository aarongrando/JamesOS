/* SPDX-License-Identifier: GPL-3.0-only */
/* Include with the fixture's host options and renamed main already defined.
 * Historical runs still use the original monolithic app. */
#if defined(BR_TEST_INSTRUMENT_AUDIO)
#define BR_SPLIT_AUDIO 1
#endif
#include "../firmware/src/dinghy.c"
#if defined(BR_TEST_INSTRUMENT_AUDIO)
#include "../firmware/src/instrument_audio_unit.c"
#include "app_profile.h"
#endif
