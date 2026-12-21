/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef BR_USB_TRACK_H
#define BR_USB_TRACK_H
#include <stdint.h>

/* Optional single-part USB recording on the ordinary stereo endpoints. */
#ifndef BR_USB_TRACK_CAPTURE
#define BR_USB_TRACK_CAPTURE 0
#endif
#if BR_USB_TRACK_CAPTURE
typedef struct {
    /* Borrowed only between a completed mix and that block's USB tap on CPU0.
     * A selected track with neither view is silent, never the folded mix. */
    const int32_t (*stereo)[2];
    const int32_t *mono;
    uint8_t source;                /* audio IRQ latch, 0 mix, 1..3 synth, 4 kit */
    volatile uint8_t request;      /* foreground, never part of a saved project */
} br_usb_track_t;
extern br_usb_track_t br_usb_track;

static inline void br_usb_track_release(void)
{
    br_usb_track.mono = 0;
    br_usb_track.stereo = 0;
}
#endif
#endif
