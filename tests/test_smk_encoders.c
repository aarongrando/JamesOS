/* SPDX-License-Identifier: GPL-3.0-only */
/* The SMK scan and the host take path, driven through the real contact map.
 * One click is one complete cycle. Never turn again to make an assertion pass. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SMK_SCAN
#define FM1_INLINE static inline
#define FM1_NENC 8u
static struct {
    uint8_t raw[16], enc_last[FM1_NENC], enc_hist[FM1_NENC];
    int16_t enc_cnt[FM1_NENC], enc_steps[FM1_NENC];
} fm1_in;
static uint32_t fm1__lock(void) { return 0; }
static void fm1__unlock(uint32_t old) { (void)old; }
#include "smk_encoder_scan.h"

static void contact(unsigned k, int phase)
{
    static const uint8_t sequence[] = {0, 2, 3, 1};
    unsigned state = sequence[(unsigned)phase & 3u];
    for (unsigned b = 0; b < 2; b++) {
        unsigned code = SMK_ENCC[k][b], column = code >> 4, mask = 1u << (code & 15);
        fm1_in.raw[column] = (fm1_in.raw[column] & ~mask) | ((state >> b) & 1u ? mask : 0);
    }
}
static void sample(unsigned k, int phase, unsigned frames)
{
    contact(k, phase);
    while (frames--) smk__encoders();
}
static void start(unsigned k, int pos)
{
    memset(&fm1_in, 0, sizeof fm1_in);
    memset(fm1_in.enc_last, 0xff, sizeof fm1_in.enc_last);
    sample(k, pos, 4);
}
static int take(unsigned k)
{
    static const unsigned control[8] = {8, 9, 10, 11, 2, 3, 4, 5};
    int n = fm1_enc_take(control[k]);
    assert(fm1_enc_take(control[k]) == 0);
    return n;
}
static void click(unsigned k, int pos, int d)
{
    for (int i = 1; i <= 4; i++) sample(k, pos + d*i, 2);
}

int main(void)
{
    for (unsigned k = 0; k < FM1_NENC; k++)
        for (int pos = 0; pos < 4; pos++)
            for (int d = -1; d <= 1; d += 2) {
                start(k, pos);
                assert(take(k) == 0);
                click(k, pos, d);
                if (take(k) != d) {
                    fprintf(stderr, "K%u missed its first complete click at phase %d, direction %d\n", k+1, pos, d);
                    return 1;
                }
                click(k, pos, d);
                assert(take(k) == d);
                click(k, pos, -d);
                assert(take(k) == -d);
                for (unsigned j = 0; j < FM1_NENC; j++) assert(take(j) == 0);

                /* One sample of noise, a half turn back to rest, then a bounced click. */
                sample(k, pos+d, 1);
                sample(k, pos, 3);
                for (int i = 1; i <= 2; i++) sample(k, pos+d*i, 3);
                for (int i = 1; i >= 0; i--) sample(k, pos+d*i, 3);
                assert(take(k) == 0);
                for (int i = 1; i <= 4; i++) {
                    sample(k, pos+d*i, 3);
                    sample(k, pos+d*(i-1), 2);
                    sample(k, pos+d*i, 2);
                }
                assert(take(k) == d);
                click(k, pos, -d);
                assert(take(k) == -d);
            }
    start(0, 0);
    for (int i = 1; i <= 12; i++) {
        for (unsigned k = 0; k < FM1_NENC; k++) contact(k, (k & 1) ? i : -i);
        smk__encoders();
        smk__encoders();
    }
    for (unsigned k = 0; k < FM1_NENC; k++) assert(take(k) == ((k & 1) ? 3 : -3));
    puts("smk knobs: first clicks, reversals, bounce and simultaneous turns passed on all eight");
    return 0;
}
