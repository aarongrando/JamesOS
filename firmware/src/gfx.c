/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Small-canvas renderer (no full framebuffer). Draw text/lines into
 * an off-screen strip, then blit it in one DMA transfer. Pixels are stored
 * byte-swapped (the panel takes RGB565 big-endian). */
#ifndef CV_MAX
#define CV_MAX (240u * 40u)       /* 19,200 B; fits every instrument canvas */
#endif
/* The icon renderer reads pairs. cv_begin also aligns the far end. */
__attribute__((aligned(4)))
#if defined(DINGHY_HOST) || defined(DINGHY_WEB)
static uint16_t cv_store[CV_MAX];                /* Native/browser emulation does not place device RAM sections */
#else
static uint16_t cv_store[CV_MAX] __attribute__((section(".pool")));
#endif
static uint16_t *cv_px = cv_store;
static uint32_t cv_w, cv_h;
/* LCD transfers serialize at lcd_window. Only the most recently submitted
 * pixels can still be in use. A skipped blit (e.g. equal CRC) must leave
 * that range intact even if several more canvases are drawn. */
static uint32_t cv_dma_first, cv_dma_end;
static void cv_submit(uint32_t x, uint32_t y, uint32_t row, uint32_t rows)
{
    const uint16_t *src = cv_px + row * cv_w;
    lcd_blit(x, y + row, cv_w, rows, src);
    cv_dma_first = (uint32_t)(src - cv_store);
    cv_dma_end = cv_dma_first + rows * cv_w;
}
static int32_t cv_oy;            /* y offset for graph drawing */
static int32_t cv_ox;            /* the graph x of canvas column 0 (a part of a wider picture); 0 otherwise */

#define RGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
#define C_BLACK 0x0000u
#define C_WHITE 0xFFFFu              /* accent only: what is being touched / where we are */
/* The screen is five steps of one colour, darkest to brightest, plus white.
 * Palettes are picked in the HOME-hold menu (COLOR). */
typedef struct {
    const char *name;
    uint16_t c[5];
} palette_t;
static const palette_t PALETTES[] = {
    {"GREEN", {RGB(0, 40, 12), RGB(0, 84, 30), RGB(16, 140, 54), RGB(56, 200, 92), RGB(120, 255, 146)}},
    {"AMBER", {RGB(60, 26, 0), RGB(110, 50, 0), RGB(170, 82, 0), RGB(225, 120, 8), RGB(255, 166, 40)}},
    {"CYAN", {RGB(0, 30, 50), RGB(0, 62, 96), RGB(16, 112, 160), RGB(56, 172, 222), RGB(140, 222, 255)}},
    {"RED", {RGB(52, 8, 8), RGB(100, 18, 14), RGB(170, 36, 26), RGB(226, 64, 48), RGB(255, 112, 92)}},
    {"MONO", {RGB(40, 40, 40), RGB(80, 80, 80), RGB(130, 130, 130), RGB(186, 186, 186), RGB(226, 226, 226)}},
    {"DX", {RGB(16, 46, 46), RGB(26, 90, 92), RGB(40, 150, 152), RGB(56, 210, 212), RGB(66, 245, 245)}},   /* sloopDX: cyan */
};
#define NPALETTES (sizeof(PALETTES) / sizeof(PALETTES[0]))
static uint16_t pal[5];
#define C_LINE pal[0]                /* 1 rules, separators */
#define C_DIM pal[1]                 /* 2 inactive, empty steps, units */
#define C_GRAY pal[2]                /* 3 labels */
#define C_AMB pal[3]                 /* 4 secondary text */
#define C_HI pal[4]                  /* 5 values, curves */

static void palette_set(uint32_t i)
{
    uint32_t k;
    for (k = 0; k < 5u; k++)
        pal[k] = PALETTES[i % NPALETTES].c[k];
}

static inline uint16_t swap16(uint32_t c) { return (uint16_t)(((c >> 8) & 0xFFu) | ((c & 0xFFu) << 8)); }

static uint16_t cv_background;
/* Sliced drawing (instrument_ui.c br_draw_pass_with): the last cv_held rows of the canvas, bound for screen
 * (cv_held_x, cv_held_y + cv_h - cv_held), are still to be sent; a later pass sends them. */
static uint16_t cv_held, cv_held_x, cv_held_y;
/* Up to four disjoint runs packed in place in one canvas. The
 * current run always uses cv_held, including while a previous DMA reads.
 * A nonzero queue length therefore also blocks the storage scratch loan. */
typedef struct { uint16_t offset; uint8_t x, y, w, h; } cv_window;
static cv_window cv_windows[4];
static uint8_t cv_next, cv_count;
static void cv_advance(void)
{
    const cv_window *v = &cv_windows[cv_next++];
    cv_px = cv_store + v->offset;
    cv_held_x = v->x; cv_held_y = v->y;
    cv_w = v->w; cv_h = cv_held = v->h;
    if (cv_next == cv_count) cv_next = cv_count = 0;
}
static void cv_send_held(uint32_t rows)       /* the next `rows` held rows (all when more are asked) */
{
    uint32_t r0 = cv_h - cv_held;
    if (rows > cv_held) rows = cv_held;
    if (!rows) return;
    cv_submit(cv_held_x, cv_held_y, r0, rows);
    cv_held = (uint16_t)(cv_held - rows);
    if (!cv_held && cv_count) cv_advance();
}
/* A synchronous foreground transaction may reuse the strip only between
 * drawing passes. Never discard held rows or lend bytes still owned by DMA.
 * The next cv_begin initializes every pixel it can send. */
static uint8_t *cv_idle_scratch(uint32_t n)
{
    if (n > sizeof cv_store || cv_held) return 0;
    if (cv_dma_end) { lcd_sync(); cv_dma_end = 0u; }
    return (uint8_t *)cv_store;
}
static void cv_begin(uint32_t w, uint32_t h, uint16_t bg)
{
    uint32_t i, n;
    if (w * h > CV_MAX)
        h = CV_MAX / w;
    while (cv_held) cv_send_held(CV_MAX);  /* synchronous takeover drains the whole canvas */
    /* Draw at either end of the existing strip buffer while DMA reads the
     * other end. Wait only if neither gap fits, including full-screen art. */
    n = w * h;
    cv_px = cv_store;
    if (cv_dma_end && n > cv_dma_first) {
        uint32_t tail = (CV_MAX - n) & ~3u;
        if (tail >= cv_dma_end) cv_px += tail;
        else { lcd_sync(); cv_dma_end = 0u; }
    }
    cv_w = w;
    cv_h = h;
    cv_background = bg;
    /* A whole icon can be cleared before its first band. The FM-1's
     * memset uses four word stores per iteration on a black canvas. */
    if (bg == C_BLACK) { memset(cv_px, 0, n * sizeof *cv_px); return; }
    for (i = 0; i < n; i++)
        cv_px[i] = swap16(bg);
}

static void cv_blit(uint32_t x, uint32_t y) { cv_submit(x, y, 0u, cv_h); }

/* canvas rows r0 .. cv_h-1 only, to screen row y + r0 */
static void cv_blit_from(uint32_t x, uint32_t y, uint32_t r0)
{
    if (r0 < cv_h)
        cv_submit(x, y, r0, cv_h - r0);
}

static inline void cv_pset(int32_t x, int32_t y, uint16_t c)
{
    y += cv_oy; x -= cv_ox;
    if ((uint32_t)x < cv_w && (uint32_t)y < cv_h)
        cv_px[(uint32_t)y * cv_w + (uint32_t)x] = swap16(c);
}

static void cv_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    int32_t x1 = x + w - cv_ox, y1 = y + h + cv_oy, i;
    uint16_t sc = swap16(c);
    y += cv_oy; x -= cv_ox;                 /* clipped once, then filled row by row */
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    if (x1 > (int32_t)cv_w)
        x1 = (int32_t)cv_w;
    if (y1 > (int32_t)cv_h)
        y1 = (int32_t)cv_h;
    for (; y < y1; y++)
        for (i = x; i < x1; i++)
            cv_px[(uint32_t)y * cv_w + (uint32_t)i] = sc;
}

static void cv_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c)
{
    int32_t dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int32_t dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int32_t err = dx + dy, guard = 2000;
    while (guard--) {                       /* bounded: a line is never longer than 480 px */
        int32_t e2 = 2 * err;               /* both tests use the same error value */
        cv_pset(x0, y0, c);
        if (x0 == x1 && y0 == y1)
            break;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

#include "gfx_hd.h"
#include "gfx_hd_text.h"

/* one-shot: text in a box, cleared to black, blitted; the interface's own letterforms (gfx_hd_text.h) */
static void draw_text_box(uint32_t x, uint32_t y, uint32_t w, uint32_t scale, const char *s,
                          uint16_t c, int align)
{
    int32_t tw = hd_text_width_scaled(s, (int32_t)scale), tx = 0, saved_oy = cv_oy, saved_ox = cv_ox;
    cv_begin(w, 8u * scale, C_BLACK);
    if (align == 1)
        tx = ((int32_t)w - tw) / 2;
    else if (align == 2)
        tx = (int32_t)w - tw;
    /* One-shot screens may interrupt a strip-based draw. They always use
     * local canvas coordinates, regardless of the interrupted strip offset. */
    cv_oy = 0;
    cv_ox = 0;
    hd_text(tx, 0, s, c, (int32_t)scale);
    cv_oy = saved_oy;
    cv_ox = saved_ox;
    cv_blit(x, y);
    lcd_sync();                     /* one-shots (boot, crash, UBOOT, update) finish here */
}
