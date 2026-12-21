/* Actual FM-1 scanner with a modelled 16-stage 595 chain; no hardware.
 * Checks the latched column word of every tick and prints the logical scan
 * state, for comparison between FM1_INPUT_INCREMENTAL_SHIFT=0 and =1. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../firmware/hal/fm1_gpio.h"
static volatile uint32_t regs[8][16];
#undef FM1_PR
#define FM1_PR(p, r) (regs[(p)][(r) / 4u])
static uint32_t fake_clock, write_cost, chain = 0x5a5au, outputs, rising, latches, stores;
static uint64_t total_rising, total_stores, short_ticks;
static uint32_t fake_ticks(void) { return fake_clock++; }
static void fake_write(uint32_t port, uint32_t value)
{
    uint32_t old = FM1_PR(port, FM1_OUT);
    FM1_PR(port, FM1_OUT) = value;
    fake_clock += write_cost; ++stores;
    if (port == FM1_PA && !(old & 8u) && (value & 8u)) {      /* SRCLK rises: every stage moves */
        if (((old >> 4) & 1u) != ((value >> 4) & 1u)) abort(); /* SER was stable for a whole store */
        chain = ((chain << 1) | ((value >> 4) & 1u)) & 0xffffu;
        ++rising;
    }
    if (port == FM1_PA && !(old & 2u) && (value & 2u)) {      /* RCLK rises: outputs change here only */
        if ((value & ((1u << 9) | (1u << 10))) ||
            (FM1_PR(FM1_PH, FM1_OUT) & ((1u << 6) | (1u << 9)))) abort();   /* lines dark */
        if (value & 8u) abort();                               /* never with the shift clock high */
        outputs = chain; ++latches;
    }
}
#define FM1_INPUT_TICKS() fake_ticks()
#define FM1_INPUT_GPIO_OUT_WRITE(port, value) fake_write((port), (value))
#include "../firmware/hal/fm1_input.h"

static uint32_t rnd_state = 0x1234567u;
static uint32_t rnd(void) { rnd_state = rnd_state * 1664525u + 1013904223u; return rnd_state >> 8; }
static void hex_bytes(const volatile uint8_t *p, uint32_t count)
{
    for (uint32_t i = 0; i < count; ++i) printf("%02x", p[i]);
}
static uint32_t word_of(uint32_t n) { return 0xffffu ^ (1u << n) ^ (n < 2u ? 1u << (11u + n) : 0u); }
static void scenario(uint32_t cost, uint32_t led_mode)
{
    memset((void *)regs, 0, sizeof regs);
    memset((void *)&fm1_in, 0, sizeof fm1_in);
    fm1__tick_col = 0u; write_cost = cost; fm1_led_bg_ns = 2000u;
    fm1_input_init();                                          /* loads 0xffff: no column word yet */
    if (outputs != 0xffffu) abort();
    for (uint32_t t = 0; t < 2200u; ++t) {
        uint32_t p = fm1__tick_col & 0x7fu, n = (p + 1u) % FM1_NCOL;
        if (t % 11u == 0u)                                     /* LEDs change between frames */
            for (uint32_t i = 0; i < FM1_NCOL; ++i) {
                uint32_t r = rnd();
                fm1_led[i] = led_mode ? (r & 0x1eu) & ((r >> 8) & 0x1eu) : 0u;
                fm1_led_mid[i] = led_mode == 2u ? (r >> 5) & (r >> 12) & 0x1eu : 0u;
                fm1_led_dim[i] = led_mode == 2u ? (r >> 9) & (r >> 16) & 0x1eu : 0u;
                fm1_led_bg[i] = led_mode == 2u && (r & 0x800000u) ? 0x10u : 0u;
            }
        if (t == 700u || t == 1403u) {                         /* a blocking scan between ticks */
            fm1_input_scan();
            if (outputs != word_of(FM1_NCOL - 1u)) abort();
        }
        if (t == 1000u) chain = outputs = 0x1234u;             /* a glitch: must heal within one frame */
        uint32_t raw = ((t / 11u) * 13u + p * 7u) & 63u;
        FM1_PR(FM1_PA, FM1_IN) = ~((raw & 1u) | ((raw & 0x1eu) << 4));
        FM1_PR(FM1_PB, FM1_IN) = ~((raw & 0x20u) << 2);
        fake_clock = 0xffffff00u + t * 2400u;
        uint32_t start = fake_clock;
        rising = latches = stores = 0u;
        fm1_input_tick();
        int healing = t >= 1000u && t < 1011u;
        if (latches != 1u || (fm1__tick_col & 0x7fu) != n || fm1_in.raw[p] != raw) abort();
        if (!healing && outputs != word_of(n)) abort();
        if (t == 1010u && outputs != word_of(n)) abort();
        if (rising != 16u && rising != 1u) abort();
#if !FM1_INPUT_INCREMENTAL_SHIFT
        if (rising != 16u) abort();
#else
        if (rising == 1u && (n == 0u || n == 2u)) abort();
#endif
        total_rising += rising; total_stores += stores;
        if (rising == 1u) ++short_ticks;
        (void)start;
        printf("%u:%u:%u:%04x:%08x:%08x:%08x:%08x:%08x:%u:", cost, led_mode, t, healing ? 0u : outputs,
               fm1_in.notes, fm1_in.buttons, fm1_in.pressed, fm1_in.released,
               fm1_in.notes_pressed, fm1_in.frames);
        hex_bytes(fm1_in.raw, FM1_NCOL); putchar(':');
        hex_bytes(fm1_in.cnt, FM1_NKEY); putchar(':');
        hex_bytes(fm1_in.enc_prev, FM1_NENC); putchar(':');
        hex_bytes(fm1_in.enc_last, FM1_NENC); putchar(':');
        hex_bytes(fm1_in.enc_rest, FM1_NENC); putchar(':');
        for (uint32_t k = 0; k < FM1_NENC; ++k)
            printf("%04x%02x%04x", fm1_in.enc_still[k], (uint8_t)fm1_in.enc_sub[k], (uint16_t)fm1_in.enc_steps[k]);
        printf(":%08x:%08x\n", (unsigned)(FM1_PR(FM1_PA, FM1_OUT) & 0x61au), (unsigned)(FM1_PR(FM1_PH, FM1_OUT) & 0x240u));
    }
}
/* Every LED at every level through fm1_led_level: BRIGHT is on in its column's slot in every frame, HALF in one
 * of FM1_HALF_FRAMES, the dim levels never (they are pulses inside the next tick), and no other LED is lit. */
static void levels(void)
{
    for (uint32_t id = 0; id < FM1_LED_COUNT; ++id)
        for (uint32_t level = FM1_LED_OFF; level <= FM1_LED_BRIGHT; ++level) {
            uint8_t col = 0u, row = 0u;
            uint32_t lit = 0u, layers = 0u;
            memset((void *)regs, 0, sizeof regs);
            memset((void *)&fm1_in, 0, sizeof fm1_in);
            memset(fm1_led_rows, 0, sizeof fm1_led_rows);
            fm1__tick_col = 0u; write_cost = 1u; fm1_led_bg_ns = 0u;
            fm1_input_init();
            if (!fm1_led_position(id, &col, &row)) abort();
            fm1_led_bg[col] = (uint8_t)(1u << row);
            fm1_led_level(id, (fm1_led_level_t)((level + 2u) % 5u));   /* a level before: it must be replaced */
            fm1_led_level(id, (fm1_led_level_t)level);
            for (uint32_t i = 0; i < sizeof fm1_led_rows; ++i) layers += ((const uint8_t *)fm1_led_rows)[i] != 0u;
            if (layers != (level != FM1_LED_OFF)) abort();             /* one layer, the backlight bit gone */
            for (uint32_t t = 0; t < 11u * 4u * FM1_HALF_FRAMES; ++t) {
                uint32_t n = ((fm1__tick_col & 0x7fu) + 1u) % FM1_NCOL;
                fake_clock = t * 2400u;
                fm1_input_tick();
                uint32_t pa = FM1_PR(FM1_PA, FM1_OUT) & 0x600u, ph = FM1_PR(FM1_PH, FM1_OUT) & 0x240u, m = 1u << row;
                if (!pa && !ph) continue;
                if (n != col || pa != (m & 6u) << 8 || ph != ((m & 8u) << 3 | (m & 16u) << 5)) abort();
                ++lit;
            }
            if (lit != (level == FM1_LED_BRIGHT ? 4u * FM1_HALF_FRAMES : level == FM1_LED_HALF ? 4u : 0u)) abort();
        }
}
int main(void)
{
    levels();
    for (uint32_t mode = 0; mode < 3u; ++mode) { scenario(1u, mode); scenario(8u, mode); }
    fprintf(stderr, "%llu %llu %llu\n", (unsigned long long)total_rising,
            (unsigned long long)total_stores, (unsigned long long)short_ticks);
    return ferror(stdout) ? 1 : 0;
}
