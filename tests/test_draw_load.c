/* Draw load: how many pixel bytes the main loop sends, per pass and per frame, and that a frame sent in
 * slices (br_draw_pass_with) leaves the same screen as one full redraw. The real app loop runs once per host
 * millisecond with audio as the ISR would render it; input goes in as tests/host.c injects it. */
#define DINGHY_HOST 1
#define UI_REFRESH_TEST_COUNTERS 1
#define UI_TEST_LCD_DMA 1
#define UI_HOME_DOT_WATCH 1
static unsigned draw_load_busy(void);
#define BR_LCD_PENDING() draw_load_busy()
/* The pass time bound (BR_PASS_TICKS) in play: every question a region asks costs 0.7 ms of a made-up clock,
 * so a pass ends after a few regions and frames are cut at many more places than bytes alone would cut them. */
static unsigned draw_load_clock;
#define BR_DRAW_NOW() ((uint32_t)(draw_load_clock += 16800u))
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>

static uint32_t owed, tap, fails;
static uint64_t pass_worst, tot, frame_worst, frame_now;
static uint16_t shot[240 * 240];

#define CHECK(c, ...) do { if (!(c)) { ++fails; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static void pass(void)                          /* one loop pass, without time passing */
{
    ui_test_lcd_pixel_bytes = 0;
    br_app_tick();
    uint64_t b = ui_test_lcd_pixel_bytes;
    tot += b;
    if (b > pass_worst) pass_worst = b;
    frame_now = b ? frame_now + b : 0;
    if (frame_now > frame_worst) frame_worst = frame_now;
}
static void tick(void)                          /* one host millisecond: audio, then one pass */
{
    static int32_t blk[2 * 256];
    fm1_ms++;
    if (tap) { fm1_in.buttons &= ~tap; host_released |= tap; tap = 0; }
    owed += 48000u;
    while (owed >= 1000u * 256u) { owed -= 1000u * 256u; memset(blk, 0, sizeof blk); app_audio(blk, 256); }
    pass();
}
static void run_ms(uint32_t n) { while (n--) tick(); }
static void btn(uint32_t b) { fm1_in.buttons |= 1u << b; host_pressed |= 1u << b; tick(); tap = 1u << b; tick(); }

/* Finish the frame now (time stands still), then compare with a full, unsliced redraw at the same moment. */
static uint32_t settle_and_compare(const char *what)
{
    uint32_t n = 0;
    fm1_ms += BR_CHART_MS;                      /* the filter chart follows a moving knob at most every BR_CHART_MS: let that pass */
    while ((br_draw_more || br_ui.redraw) && n < 400u) { pass(); ++n; }
    br_ui.redraw = 1u;                          /* one more frame begun now: moving pictures at this moment */
    while ((br_draw_more || br_ui.redraw) && n < 800u) { pass(); ++n; }
    CHECK(n < 800u, "%s: the frame never finished", what);
    memcpy(shot, fb, sizeof shot);
    br_draw_layout_old = 0xffffffffu; br_ui.redraw = 1u; br_draw();
    {
        uint32_t x0 = 240, y0 = 240, x1 = 0, y1 = 0;
        for (uint32_t i = 0; i < 240u * 240u; ++i)
            if (shot[i] != fb[i]) {
                uint32_t x = i % 240u, y = i / 240u;
                if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
            }
        if (x0 < 240u) {
            CHECK(0, "%s (page %u screen %u track %u): the sliced screen differs from a full redraw in x %u..%u, y %u..%u",
                  what, br_ui.page, br_ui.screen[br_ui.page], br_ui.part, x0, x1, y0, y1);
            if (getenv("DRAW_LOAD_DUMP")) {
                FILE *f = fopen(getenv("DRAW_LOAD_DUMP"), "wb");
                fprintf(f, "P6\n480 240\n255\n");
                for (uint32_t y = 0; y < 240u; ++y) for (uint32_t x = 0; x < 480u; ++x) {
                    uint16_t c = x < 240u ? shot[y * 240u + x] : fb[y * 240u + x - 240u];
                    uint8_t rgb[3] = {(uint8_t)((c >> 11) << 3), (uint8_t)(((c >> 5) & 63u) << 2), (uint8_t)((c & 31u) << 3)};
                    fwrite(rgb, 1, 3, f);
                }
                fclose(f);
            }
            return 0;
        }
    }
    return 1;
}

static uint32_t rng = 12345u;
static uint32_t rnd(uint32_t n) { rng = rng * 1103515245u + 12345u; return (rng >> 8) % n; }

static void fuzz(uint32_t steps)
{
    static const uint8_t buttons[] = {0, 1, 2, 2, 3, 4, 4, 5, 5, 6, 7, 8, 8, 10, 11, 11, 12};   /* not SAVE */
    char what[64];
    for (uint32_t i = 0; i < steps; ++i) {
        uint32_t a = rnd(10);
        if (a < 4) { host_encoder[2u + rnd(4)] += (int32_t)rnd(5) - 2; snprintf(what, sizeof what, "step %u knob", i); }
        else if (a < 6) { btn(buttons[rnd(sizeof buttons)]); snprintf(what, sizeof what, "step %u button", i); }
        else if (a < 7) { uint32_t k = rnd(27); if (fm1_in.notes >> k & 1u) fm1_in.notes &= ~(1u << k);
                          else { host_note_pressed |= 1u << k; fm1_in.notes |= 1u << k; }
                          snprintf(what, sizeof what, "step %u key", i); }
        else if (a < 8) { host_encoder[1] += rnd(2) ? 1 : -1; snprintf(what, sizeof what, "step %u track", i); }
        else { run_ms(1u + rnd(300)); snprintf(what, sizeof what, "step %u time", i); }
        tick();
        if (!settle_and_compare(what)) return;
    }
}

/* Bytes per frame over `ms` of the current scene: average (per BR_FRAME_MS) and the worst frame. */
static void measure(uint32_t ms, uint64_t *avg, uint64_t *worst)
{
    tot = frame_worst = frame_now = 0;
    run_ms(ms);
    /* Normalize to the original 42 ms budget even during fast motion. */
    *avg = tot * BR_FRAME_MS / ms; *worst = frame_worst;
}
static void scene(uint32_t page, uint32_t screen, uint32_t part)
{
    fm1_in.notes = 0; if (br_playing) btn(12);
    br_ui.part = part; br_ui.page = page; br_ui.screen[page] = screen; br_ui.redraw = 1;
    run_ms(800);
}

/* The second canvas is skipped. The third still must not clobber the
 * first, and a full-size canvas must wait if it would overlap. */
static void dma_reuse(void)
{
    cv_begin(60, 62, C_WHITE);
    cv_submit(0, 0, 0, cv_h);
    cv_begin(60, 62, C_BLACK);
    cv_begin(240, 10, BR_DIM);
    CHECK(host_lcd_count, "two small canvases unnecessarily waited for DMA");
    cv_submit(0, 0, 0, cv_h);
    cv_begin(240, 40, C_WHITE);
    CHECK(!host_lcd_count, "full-size canvas reused active DMA memory");
    CHECK(host_lcd_overlap, "no overlapped transfers");
    cv_submit(0, 0, 0, 4);
    cv_held = 1;
    CHECK(!cv_idle_scratch(3584) && cv_held && host_lcd_count,
          "storage borrowed a canvas with rows still to send");
    cv_send_held(1);
    CHECK(!cv_idle_scratch(sizeof cv_store + 1), "oversized loan");
    uint8_t *bytes = cv_idle_scratch(3584);
    CHECK(bytes && !host_lcd_count && !cv_dma_end, "storage reused active DMA bytes");
    memset(bytes, 0x5a, 3584);
    cv_begin(240, 40, C_WHITE);
    for (unsigned i=0;i<240*40;i++)
        CHECK(cv_px[i]==0xffff, "storage bytes leaked onto screen");
}

static void blank_art(void) {}

/* Exercise the black-span map through the real slicing and DMA machinery.
 * The reference writes the full rectangles, including every skipped pixel. */
static uint32_t checked_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                             uint32_t ink, uint32_t remaining)
{
    ui_test_lcd_pixel_bytes = ui_test_lcd_blits = 0;
    br_pass.on = 1u; br_pass.more = 0u;
    br_pass.sent = BR_PASS_BYTES - remaining;
    cv_begin(w, h, C_BLACK);
    for (uint32_t r = 0; r < h; ++r) {
        for (uint32_t c = 0; c < w; ++c) {
            uint16_t color = ink && c == ink - 1u && r == h / 2u ? 0x1234u : 0u;
            cv_px[r * w + c] = swap16(color);
            shot[(y + r) * 240u + x + c] = color;
        }
    }
    br_canvas_send(x, y);
    CHECK(ui_test_lcd_pixel_bytes <= remaining, "black trim overfilled the first pass");
    br_pass.on = 0u; br_pass.sent = 0u;
    uint32_t total = ui_test_lcd_pixel_bytes;
    while (cv_held) {
        ui_test_lcd_pixel_bytes = 0;
        br_draw_pass_with(blank_art);
        CHECK(ui_test_lcd_pixel_bytes <= BR_PASS_BYTES, "black trim overfilled a later pass");
        total += ui_test_lcd_pixel_bytes;
    }
    lcd_sync();
    CHECK(!memcmp(shot, fb, sizeof shot), "black trim differs at %u,%u size %ux%u ink %u", x, y, w, h, ink);
    return total;
}

static void motion_budget(void)
{
    br_ui.page = BR_PAGE_HOME;
    CHECK(br_frame_interval() == BR_FRAME_MS, "quiet screen ran fast");
    br_playing = 1;
    br_motion_load(79, 100, 0);
    CHECK(br_frame_interval() == 16 && BR_CHART_MS == 16, "unexpected motion limit");
    br_motion_load(80, 100, 0);
    CHECK(br_frame_interval() == BR_FRAME_MS && BR_CHART_MS == 50, "load ignored");
    for (int cycle = 0; cycle < 2; ++cycle) {
        br_motion_load(70, 100, 0);
        br_motion_load(70, 100, 0);
        CHECK(br_frame_interval() == BR_FRAME_MS, "motion resumed too soon");
        if (!cycle) br_motion_load(71, 100, 0);
    }
    br_motion_load(70, 100, 0);
    CHECK(br_frame_interval() == 16, "motion did not recover");
    br_motion_load(20, 100, 1);
    CHECK(br_frame_interval() == BR_FRAME_MS, "overrun ignored");
    br_motion_hold = br_playing = 0;
    br_ui.page = BR_PAGE_LFO;
    CHECK(br_frame_interval() == 16, "stopped LFO ran slowly");
    br_ui.page = BR_PAGE_HOME;
}

static void queued_curve(void)
{
    br_pass.epoch += 0x9e3779b9u;
    cv_begin(60, 62, C_BLACK);
    br_curve_blit(0);
    lcd_sync();
    memcpy(shot, fb, sizeof shot);
    for (unsigned takeover = 0; takeover < 2; ++takeover) {
        cv_begin(60, 62, C_BLACK);
        for (unsigned i = 0; i < 4; ++i) {
            unsigned x = i * 19, y = i * 16 + 1;
            uint16_t ink = takeover ? 0 : BR_GLOBAL_ACC;
            cv_px[y * 60 + x] = swap16(ink);
            shot[(86 + y) * 240 + x] = ink;
        }
        br_pass.on = 1; br_pass.sent = BR_PASS_BYTES; br_pass.more = 0;
        ui_test_lcd_pixel_bytes = 0;
        br_curve_blit(0);
        br_pass.on = br_pass.sent = 0;
        CHECK(cv_held && cv_count == 4 && br_pass.more && !cv_idle_scratch(3584),
              "four graph regions must own the canvas together");
        host_note_pressed = 1;
        CHECK(br_draw_pass_with(blank_art) && ui_test_lcd_pixel_bytes == 32u,
              "graph did not yield between windows");
        host_note_pressed = 0;
        if (takeover) cv_begin(240, 40, C_BLACK);
        else br_draw_pass_with(blank_art);
        lcd_sync();
        CHECK(!cv_held && !cv_count && ui_test_lcd_pixel_bytes == 128u &&
              !memcmp(shot, fb, sizeof shot), "graph queue lost pixels (takeover %u)", takeover);
    }
    br_pass.epoch += 0x9e3779b9u;
}

static void black_trim(void)
{
    lcd_sync();
    memcpy(shot, fb, sizeof shot);
    /* Prime the whole band through three DMA passes, then skip a black repeat. */
    checked_rect(0, 38, 240, 36, 0, BR_PASS_BYTES);
    CHECK(!checked_rect(0, 38, 240, 36, 0, BR_PASS_BYTES), "empty route badge resent");
    CHECK(checked_rect(0, 38, 240, 36, 127, 0) == 20u, "deferred cell did not stay tight");
    CHECK(checked_rect(0, 38, 240, 36, 0, BR_PASS_BYTES) == 20u, "old badge not erased tightly");
    /* A narrow mark crossing an edge invalidates both cells, even if its
     * light is on just one side. Cover each edge of the display too. */
    checked_rect(19, 53, 2, 1, 2, BR_PASS_BYTES);
    CHECK(checked_rect(0, 38, 240, 36, 0, BR_PASS_BYTES) == 40u, "cross-cell mark lost");
    for (uint32_t c = 1; c <= 240; ++c)
        checked_rect(0, 38, 240, 36, c, c % 2 ? 0u : BR_PASS_BYTES);
    checked_rect(0, 38, 240, 36, 0, BR_PASS_BYTES);
    /* Both margins may coincide with header or cue rows. */
    checked_rect(0, 32, 60, 60, 0, 6600u);
    checked_rect(0, 31, 60, 2, 1, 0u);
    checked_rect(0, 32, 60, 60, 0, 0u);
    checked_rect(180, 156, 60, 60, 0, 0u);
    checked_rect(180, 214, 60, 3, 60, 100u);
    checked_rect(180, 156, 60, 60, 0, 0u);
}

/* An event can land after the band was drawn, while its predecessor
 * still owns the wire. The simulated transfer completes on poll three
 * unless an event arrives or mode 4 simulates a stalled SPI. */
static unsigned dma_mode, dma_polls;
static unsigned draw_load_busy(void)
{
    if (!dma_mode || !host_lcd_count) return 0;
    if (++dma_polls == 2u) {
        if (dma_mode == 2u) host_note_pressed = 1u;
        if (dma_mode == 3u) ++mq_w;
    }
    return dma_mode == 4u || dma_polls < 3u;
}
static void input_during_dma(void)
{
    for (unsigned mode = 1u; mode <= 4u; ++mode) {
        uint32_t interrupt = mode == 2u || mode == 3u;
        uint32_t rows = interrupt ? 62u : 10u;
        cv_begin(60, 10, C_BLACK);
        cv_submit(0, 0, 0, cv_h);
        cv_begin(60, rows, C_WHITE);
        ui_test_lcd_pixel_bytes = ui_test_lcd_blits = 0;
        br_pass.on = br_pass.drawn = 1u;
        br_pass.sent = 1200u; br_pass.more = 0u; br_pass.t0 = BR_DRAW_NOW();
        dma_mode = mode; dma_polls = 0;
        br_canvas_send(0, 10);
        br_pass.on = 0u; br_pass.sent = 0u;
        if (mode == 4u) {
            CHECK(dma_polls == 3u && cv_held && br_pass.more && !ui_test_lcd_blits,
                  "busy DMA did not return to the foreground with an intact canvas");
            for (unsigned n = 0; n < 256u && cv_held; ++n) br_draw_pass_with(blank_art);
        }
        dma_mode = 0;
        if (!interrupt) {
            CHECK(dma_polls == (mode == 1u ? 3u : 3u * 256u) && !cv_held && !br_pass.more,
                  "DMA wait %u did not return to the driver", mode);
        } else {
            CHECK(dma_polls == 2u && br_pass.more && cv_held == rows &&
                  !ui_test_lcd_blits, "DMA wait %u failed to yield", mode);
            CHECK(!cv_idle_scratch(3584) && host_lcd_count == 600u, "held strip lent to storage");
            CHECK(mode != 2u || host_note_pressed, "note consumed in renderer");
            CHECK(mode != 3u || mq_w != mq_r, "MIDI consumed in renderer");
            host_note_pressed = 0; mq_w = mq_r;
            CHECK(br_draw_pass_with(blank_art) && cv_held == 2u &&
                  ui_test_lcd_pixel_bytes == BR_PASS_BYTES, "held strip crossed pass limit");
            CHECK(!br_draw_pass_with(blank_art) && !cv_held, "held rows did not drain");
        }
        lcd_sync();
        CHECK(ui_test_lcd_pixel_bytes == rows * 120u && ui_test_lcd_blits == (interrupt ? 2u : 1u),
              "lost or repeated transfer in mode %u", mode);
        for (uint32_t y = 10u; y < 10u + rows; ++y)
            CHECK(fb[y * 240u] == C_WHITE && fb[y * 240u + 59u] == C_WHITE, "lost row %u", y);
    }
}

/* Include blank runs, a single lit pixel at each position, dense
 * strips, an unaligned start and every possible tail length. */
static void strip_hash(void)
{
    _Alignas(4) uint16_t pixels[241];
    for (unsigned pattern = 0; pattern <= 13u; ++pattern) {
        for (unsigned i = 0; i < 241; ++i)
            pixels[i] = pattern == 13u || i % 12u == pattern ? (uint16_t)(i * 157u + 31u) : 0u;
        for (unsigned offset = 0; offset <= 1; ++offset) {
            uint32_t seed = 0x9e3779b9u * pattern + offset, want = seed;
            for (unsigned n = 0; n <= 240; ++n) {
                if (n) want = (want ^ pixels[offset + n - 1u]) * 16777619u;
                CHECK(br_pixel_hash(seed, pixels + offset, n) == want,
                      "strip hash pattern %u offset %u length %u", pattern, offset, n);
            }
        }
    }
}

/* Two consecutive animation updates must not restore the old checksum.
 * The next full band with the old artwork has to overwrite the mark. */
static void repeated_marks(void)
{
    br_anim_t a;
    unsigned band = 1;
    while (br_card_band[band + 1] <= 42) ++band;
    uint32_t crc[BR_CARD_BANDS] = {0};
    void (*saved)(void) = br_art;
    br_art = blank_art;
    memset(&a, 0xff, sizeof a);
    cv_begin(60, 10, C_WHITE);
    br_crc_blit(60, 116, &crc[band]);
    lcd_sync();
    uint16_t base = fb[116u * 240u + 106u];
    for (unsigned i = 0; i < 2; ++i) {
        a.dirty[0][0] = 46; a.dirty[0][2] = 47;
        a.dirty[0][1] = 42; a.dirty[0][3] = 43;
        CHECK(br_anim_paint(&a, 60, 74, crc, BR_CARD_BANDS), "missing mark");
    }
    lcd_sync();
    CHECK(fb[116u * 240u + 106u] != base, "mark did not change the artwork");
    cv_begin(60, 10, C_WHITE);
    br_crc_blit(60, 116, &crc[band]);
    lcd_sync();
    CHECK(fb[116u * 240u + 106u] == base, "even mark count left stale artwork");
    br_art = saved;
}

#if BR_PIXEL_ICONS
/* The two-column shortcut must follow the pen's exact tie rule in both
 * directions, including lines clipped at either edge of the canvas. */
static void adjacent_columns(void)
{
    for (int32_t a = -1; a <= 30; ++a) for (int32_t b = -1; b <= 30; ++b) {
        cv_begin(4, 60, C_BLACK);
        pa_pen_begin(BR_ACC); pa_pen_line(0, a, 1, b); pa_pen_end();
        memcpy(shot, cv_px, 240u * sizeof *shot);
        cv_begin(4, 60, C_BLACK);
        pa_line(0, 2 * a, 2, 2 * b, BR_ACC);
        CHECK(!memcmp(shot, cv_px, 240u * sizeof *shot), "column join from %d to %d", a, b);
    }
}

/* Returning to the same tempo at a different beat must not also paint a
 * stale metronome mark on top of the freshly drawn picture bands. */
static void metronome_return(void)
{
    uint32_t old[2] = {0};
    uint8_t next[2] = {0};
    br_ui.part = 0;
    for (uint32_t i = 0; i < 3u; ++i) {
        br_ui.page = i == 1u ? BR_PAGE_HOME : BR_PAGE_MIX;
        br_ui.screen[br_ui.page] = i == 1u ? 0u : 2u;
        br_ui_accent = i == 1u ? br_track_color(0) : BR_GLOBAL_ACC;
        br_control_t c = br_control(0);
        memset(br_band_crc, 0, sizeof br_band_crc);
        ui_test_lcd_pixel_bytes = 0;
        br_draw_control(0, &c, br_control_widget(0, &c), "", i == 1u ? 0u : 1u + i * 4u,
                        0, old, next, br_ui.page, 1u);
        CHECK(ui_test_lcd_pixel_bytes == 7200u, "tempo return %u: %llu bytes", i,
              (unsigned long long)ui_test_lcd_pixel_bytes);
    }
}

/* A target can take the place of its matching HOME card. Sharing the
 * still picture must cost no writes. A phase jump then repaints only
 * marks, and must leave the same pixels as a fresh draw of the card. */
static void moving_target(uint32_t k)
{
    uint32_t bars = k == 1u, page = bars ? BR_PAGE_ENV : BR_PAGE_LFO;
    uint32_t kind = bars ? BR_WIDGET_HARMONICS : BR_WIDGET_COLOR;
    uint32_t first = (BR_PARAM_STANDARD_BODY_Y + BR_PARAM_ICON_Y) * 240u + k * 60u;
    uint32_t old[2] = {0};
    uint8_t next[2] = {0};
    br_ui.part = 0;
    br_ui_accent = br_track_color(0);
    br_ui.screen[BR_PAGE_HOME] = 0;
    br_ui.screen[page] = bars ? 2u : 0u;
    if (bars) br_part[0].mod.target = BR_TARGET_HARMONICS;
    else br_part[0].mod.lfo[0].target = BR_TARGET_COLOR;
    for (uint32_t q = 0; q < 128u; ++q) {
        if (bars) br_part[0].sound.plaits_harmonics = q;
        else br_part[0].sound.color = q;
        br_ui.page = BR_PAGE_HOME;
        br_control_t c = br_control(k);
        CHECK(br_control_widget(k, &c) == kind, "HOME widget %u unavailable", k);
        br_draw_control(k, &c, kind, "", 0, 0, old, next, 1000u + q, 1u);
        br_ui.page = page;
        c = br_control(k);
        CHECK(br_control_widget(k, &c) == kind, "target %u unavailable", k);
        for (uint32_t step = 0; step < 128u; ++step) {
            uint32_t phase = (step * 37u) & 127u;
            ui_test_lcd_pixel_bytes = 0;
            br_draw_control(k, &c, kind, "", phase, 0, old, next, 2000u + q, 1u);
            if (!step) CHECK(!ui_test_lcd_pixel_bytes, "%s redundant transfer at %u", c.label, q);
            for (uint32_t y = 0; y < 60u; ++y)
                memcpy(shot + y * 60u, fb + first + y * 240u, 60u * sizeof *shot);
            /* The raw widget has no light. Check every foreground pixel,
             * then compare the entire clipped draw to the complete art. */
            cv_begin(60, 60, BR_BACKGROUND);
            br_widget_draw(kind, 0, 0, 60, q, 0, 0, phase);
            for (uint32_t i = 0; i < 3600u; ++i) {
                if (cv_px[i] && shot[i] != swap16(cv_px[i])) {
                    CHECK(0, "%s %u phase %u altered pixel %u", c.label, q, phase, i);
                    return;
                }
            }
            br_anim_t saved = br_anim[k];
            uint32_t fresh[2] = {0};
            uint8_t start[2] = {0};
            uint32_t *crc = br_band_crc + k * BR_CARD_BANDS;
            memset(crc, 0, BR_CARD_BANDS * sizeof *crc);
            br_draw_control(k, &c, kind, "", phase, 0, fresh, start, 3000u + q, 1u);
            br_anim[k] = saved;
            for (uint32_t y = 0; y < 60u; ++y) {
                if (memcmp(shot + y * 60u, fb + first + y * 240u, 60u * sizeof *shot)) {
                    CHECK(0, "%s %u phase %u differs from full draw at row %u", c.label, q, phase, y);
                    return;
                }
            }
        }
    }
    lcd_sync();
}

/* The small marks in a control can occupy only one pixel of a cell.
 * Leave all four pixels alone, even at the ends of a band. */
static void protect_detail(void)
{
    static const unsigned offset[] = {0, 1, 60, 61};
    for (uint32_t i = 0; i < 4; ++i) {
        cv_begin(60, 10, C_BLACK);
        for (uint32_t j = 0; j < 4; ++j)
            cv_px[2 + offset[j]] = cv_px[536 + offset[j]] = swap16(C_WHITE);
        cv_px[offset[i]] = cv_px[538 + offset[i]] = swap16(BR_DIM);
        memcpy(shot, cv_px, 600u * sizeof *shot);
        br_light_icon(BR_WIDGET_POT);
        for (uint32_t j = 0; j < 4; ++j) {
            CHECK(shot[offset[j]] == cv_px[offset[j]], "left edge: %u/%u", i, j);
            CHECK(shot[538 + offset[j]] == cv_px[538 + offset[j]], "right edge: %u/%u", i, j);
        }
        CHECK(cv_px[4], "missing light beside a highlight");
    }
}

static uint16_t curve_tint(uint16_t colour, int distance)
{
    uint16_t tint = BR_WELL_BG;
    for (int i = 0; i < 3; ++i) {
        int shift = i == 0 ? 11 : i == 1 ? 5 : 0, mask = i == 1 ? 63 : 31;
        int key = (colour >> shift) & mask;
        int add = distance == 1 ? key / 4 + key / 8 : key / (1 << distance);
        tint += add << shift;
    }
    return tint;
}

/* Move a single emitting cell across every row boundary, right up to
 * the corners. Measure distance to its closest physical pixel, not the
 * cell centre. This also catches row wrapping at the left and right. */
static void bloom_cell(uint16_t colour, uint32_t hue, unsigned first)
{
    static const int columns[] = {0, 2, 28, 56, 58};
    for (unsigned k = 0; k < sizeof columns / sizeof *columns; ++k) {
        int left = columns[k];
        for (int top = 0; top < 60; top += 2) {
            cv_begin(60, 60, C_BLACK);
            pa_cell(left / 2, top / 2, colour);
            br_light_icon(BR_WIDGET_TONE);
            for (int y = 0; y < 60; ++y) {
                for (int x = 0; x < 60; ++x) {
                    int dx = x < left ? left - x : x > left + 1 ? x - left - 1 : 0;
                    int dy = y < top ? top - y : y > top + 1 ? y - top - 1 : 0;
                    int d2 = dx * dx + dy * dy;
                    uint16_t wanted = !d2 ? colour : d2 > 16 ? C_BLACK :
                        br_card_hue[hue][first + (d2 == 1 ? 0 : d2 <= 4 ? 1 : d2 <= 9 ? 2 : 3)];
                    if (swap16(cv_px[y * 60 + x]) != wanted) {
                        CHECK(0, "bloom %u from %d,%d at %d,%d", hue, left, top, x, y);
                        return;
                    }
                }
            }
        }
    }
}

/* A narrow gap can receive light from both sides. Preserve the
 * stronger tint regardless of which edge was visited first. */
static void bloom_overlap(void)
{
    for (unsigned gap = 2; gap <= 10; gap += 2) {
        cv_begin(60, 10, C_BLACK);
        pa_cell(10, 2, br_track_color(0));
        pa_cell(11 + gap / 2, 2, BR_GLOBAL_ACC);
        br_light_icon(BR_WIDGET_SEND);
        for (unsigned i = 0; i < gap; ++i) {
            unsigned near_left = i < gap / 2, d = near_left ? i : gap - i - 1;
            uint16_t want = d >= 4 ? C_BLACK : br_card_hue[near_left ? 0 : BR_PARTS][d];
            CHECK(swap16(cv_px[4 * 60 + 22 + i]) == want, "overlap gap %u offset %u", gap, i);
        }
    }
}

static int bloom_tint(uint32_t hue, uint16_t c)
{
    for (unsigned i = 0; i <= BR_BLOOM_RADIUS; ++i)
        if (br_card_hue[hue][i] == c) return 1;
    return 0;
}

static void bloom_edges(void)
{
    static const unsigned offsets[] = {0, 1, 60, 61};
    uint16_t accent = br_ui_accent;
    uint32_t part = br_ui.part;
    bloom_overlap();
    bloom_cell(C_WHITE, BR_LIGHT_WHITE, 0);
    bloom_cell(RGB(0, 196, 200), BR_LIGHT_CYAN, 0);
    /* The inactive MOD FX SEND target on T3 starts one step down.
     * Its fourth pixel still carries light, including at the corners. */
    bloom_cell(RGB(40, 72, 96), 2, 1);
    for (unsigned p = 0; p <= BR_LIGHT_CYAN; ++p) {
        /* The outer taps rely on distinct brightness ranges. Check
         * them independently in RGB space, after RGB565 rounding. */
        for (unsigned i = 0; i <= BR_BLOOM_RADIUS; ++i) {
            uint16_t c = br_card_hue[p][i];
            unsigned r = (c >> 11) * 8, g = ((c >> 5) & 63) * 4, b = (c & 31) * 8;
            unsigned peak = r > g ? r : g;
            if (b > peak) peak = b;
            unsigned floor = i ? 128u >> i : 72u;
            CHECK(peak >= floor && peak < (i ? 256u >> i : 144u), "bloom %u step %u peak %u", p, i, peak);
            if (i) {
                uint16_t prior = br_card_hue[p][i - 1];
                CHECK(c != prior && r <= (prior >> 11) * 8u && g <= ((prior >> 5) & 63) * 4u &&
                      b <= (prior & 31) * 8u, "bloom %u step %u must fade", p, i);
            }
        }
    }
    for (uint32_t p = 0; p <= BR_PARTS; ++p) {
        uint16_t colour = br_palette_color(p, 0);
        bloom_cell(colour, p, 0);
        const uint16_t *ramp = br_card_hue[p];
        for (int i = 0; i < 3; ++i) {
            int shift = i == 0 ? 11 : i == 1 ? 5 : 0, mask = i == 1 ? 63 : 31;
            int key = (colour >> shift) & mask, side = (ramp[0] >> shift) & mask;
            CHECK(side >= key / 3 && side <= (key * 3 + 4) / 5,
                  "bloom %u channel %d", p, i);
        }

        /* Read the curve back channel by channel so a carry between RGB565
         * channels or a brighter outer row fails independently of the LUT. */
        const int16_t lo[] = {3};
        br_ui_accent = colour;
        cv_begin(60, 10, BR_WELL_BG);
        cv_px[5 * 60 + 29] = swap16(BR_DIM);
        br_curve_light(lo, 14, 1);
        for (int y = 0; y < 10; ++y) {
            for (int x = 0; x < 60; ++x) {
                uint16_t wanted = BR_WELL_BG;
                if ((x == 28 || x == 29) && (y >= 2 && y <= 5)) {
                    wanted = curve_tint(colour, 6 - y);
                }
                if (x == 29 && y == 5) wanted = BR_DIM;
                CHECK(swap16(cv_px[y * 60 + x]) == wanted, "curve %u at %d,%d", p, x, y);
            }
        }
    }
    /* A grey rail and white type are not blocks of emitting ink. */
    cv_begin(60, 10, C_BLACK);
    for (uint32_t i = 0; i < 4; ++i) cv_px[268 + offsets[i]] = swap16(BR_DIM);
    cv_px[8] = cv_px[9] = swap16(C_WHITE);
    memcpy(shot, cv_px, 600u * sizeof *shot);
    br_light_icon(BR_WIDGET_DELAY);
    CHECK(!memcmp(shot, cv_px, 600u * sizeof *shot), "halo on text or guide");

    /* Exercise the artwork used for LFO targets. The reverb send is
     * gold even on a track page. A local effect keeps its track tint. */
    for (uint32_t p = 0; p < BR_PARTS; ++p) {
        br_ui.part = p;
        br_ui_accent = br_track_color(p);
        for (uint32_t v = BR_SEND_DRIVE; v <= BR_SEND_REVERB; ++v) {
            uint32_t hue = v == BR_SEND_REVERB || (BR_FX_GLOBAL_DELAY && v == BR_SEND_DELAY) ? BR_PARTS : p;
            cv_begin(60, 60, C_BLACK);
            br_widget_draw(BR_WIDGET_SEND, 0, 0, 60, 127, v, 0, 0);
            memcpy(shot, cv_px, 3600u * sizeof *shot);
            br_light_icon(BR_WIDGET_SEND);
            uint32_t wrong = 0, lit = 0;
            for (uint32_t i = 0; i < 3600u; ++i) {
                uint16_t c = swap16(cv_px[i]);
                if (shot[i]) wrong += cv_px[i] != shot[i];
                else if (c && !bloom_tint(BR_LIGHT_WHITE, c)) {
                    wrong += !bloom_tint(hue, c);
                    ++lit;
                }
            }
            CHECK(lit && !wrong, "track %u send %u: %u lit, %u wrong", p, v, lit, wrong);
        }
    }
    br_ui_accent = accent;
    br_ui.part = part;
}

/* The TIMBRE glint is a single cell over a coloured crest. A phase
 * step only sends that cell, so its light must be the same as before. */
static void crest_light(void)
{
    uint16_t accent = br_ui_accent;
    uint32_t part = br_ui.part, page = br_ui.page;
    for (uint32_t p = 0; p <= BR_PARTS; ++p) {
        br_ui.page = p == BR_PARTS ? BR_PAGE_MIX : BR_PAGE_LFO;
        br_ui.part = p == BR_PARTS ? 0u : p;
        br_ui_accent = br_palette_color(p, 0);
        for (uint32_t q = 0; q < 128; q += 7) {
            for (uint32_t phase = 0; phase < 128; ++phase) {
                cv_begin(60, 60, C_BLACK);
                br_widget_draw(BR_WIDGET_TIMBRE, 0, 0, 60, q, 0, 0, phase);
                br_light_icon(BR_WIDGET_TIMBRE);
                if (!phase) memcpy(shot, cv_px, 3600u * sizeof *shot);
                for (uint32_t i = 0; i < 3600; ++i) {
                    if (cv_px[i] == shot[i] || cv_px[i] == swap16(C_WHITE)) continue;
                    CHECK(0, "TIMBRE background changed on track %u q %u phase %u at %u", p, q, phase, i);
                    break;
                }
            }
        }
    }
    br_ui_accent = accent;
    br_ui.part = part;
    br_ui.page = page;
}

/* Exercise the regular card path outside HOME. A jump must restore the
 * entire old mark, even in a different band. Compare with a clean draw. */
static void control_light(void)
{
    static const uint8_t cases[][3] = {
        {BR_PAGE_FX, BR_FX_DRIVE, 1}, {BR_PAGE_FX, BR_FX_MOD, 1},
        {BR_PAGE_MIX, 2, 0}, {BR_PAGE_MIX, 3, 2}, {BR_PAGE_MIX, 6, 0},
        {BR_PAGE_LFO, 0, 3}, {BR_PAGE_ROUTE, 0, 2}, {BR_PAGE_PATTERN, 0, 1}
    };
    br_ui.part = 0;
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        uint32_t page = cases[i][0], k = cases[i][2];
        br_ui.page = page; br_ui.screen[page] = cases[i][1];
        br_ui_accent = page == BR_PAGE_MIX ? BR_GLOBAL_ACC : br_track_color(0);
        br_control_t c = br_control(k);
        if (!c.label[0] || c.high <= c.low) {
            CHECK(0, "missing control %u/%u/%u", page, cases[i][1], k);
            continue;
        }
        c.value = c.low + (c.high - c.low) * 2 / 3;
        uint32_t kind = br_control_widget(k, &c), first = 240u * (BR_PARAM_STANDARD_BODY_Y + BR_PARAM_ICON_Y) + 60u * k;
        uint32_t q = (uint32_t)((c.value - c.low) * 127 / (c.high - c.low));
        uint32_t variant = br_control_widget_variant(k, &c, kind), env[4] = {0};
        br_param_env(k, &c, kind, env);
        uint32_t old[2] = {0}, *crc = br_band_crc + k * BR_CARD_BANDS;
        uint8_t next[2] = {0};
        memset(crc, 0, BR_CARD_BANDS * sizeof *crc);
        for (uint32_t step = 0; step < 16u; ++step) {
            uint32_t phase = (step * 37u) & 127u, lit = 0, changed = 0;
            br_draw_control(k, &c, kind, "", phase, 0, old, next, 4000u + i, 1u);
            lcd_sync();
            cv_begin(60, 60, BR_BACKGROUND);
            br_widget_draw(kind, 0, 0, 60, q, variant, env, phase);
            for (uint32_t j = 0; j < 3600u; ++j) {
                shot[j] = fb[first + j / 60u * 240u + j % 60u];
                if (cv_px[j]) changed += shot[j] != swap16(cv_px[j]);
                else lit += shot[j] != C_BLACK;
            }
            CHECK(lit && !changed, "%s phase %u: %u altered, %u lit", c.label, phase, changed, lit);
            br_anim_t saved = br_anim[k];
            uint32_t fresh[2] = {0}, sums[BR_CARD_BANDS];
            uint8_t start[2] = {0};
            memcpy(sums, crc, sizeof sums); memset(crc, 0, sizeof sums);
            br_draw_control(k, &c, kind, "", phase, 0, fresh, start, 5000u + i, 1u);
            lcd_sync();
            br_anim[k] = saved; memcpy(crc, sums, sizeof sums);
            for (uint32_t y = 0; y < 60u; ++y)
                CHECK(!memcmp(shot + y * 60u, fb + first + y * 240u, 60u * sizeof *shot),
                      "%s phase %u differs from a complete draw in row %u", c.label, phase, y);
        }
    }
}

/* The split filter, envelope and compressor layouts bypass the
 * regular control path. Look for the intended light in each icon area. */
static void light_layouts(void)
{
    static const uint8_t cases[][7] = {
        /* page, screen, left, top, width, height, palette */
        {BR_PAGE_HOME, 1, 120, 86, 60, 60, 0},
        {BR_PAGE_MIX, 1, 120, 86, 60, 60, BR_PARTS},
        {BR_PAGE_MIX, 5, 180, 86, 60, 60, BR_PARTS},
        {BR_PAGE_HOME, 1, 0, 86, 120, 62, 0},
        {BR_PAGE_ENV, 0, 0, 86, 240, 62, 0},
        {BR_PAGE_ENV, 1, 0, 86, 240, 62, 0},
        {BR_PAGE_MIX, 1, 0, 86, 120, 62, BR_PARTS},
        {BR_PAGE_MIX, 5, 0, 86, 180, 62, BR_PARTS}
    };
    int32_t track_depth = br_part[0].sound.filter_env_depth, global_depth = br_master.fx.env_depth;
    br_part[0].sound.filter_env_depth = 91;
    br_master.fx.env_depth = 91;
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        const uint8_t *v = cases[i];
        scene(v[0], v[1], 0);
        lcd_sync();
        uint32_t lit = 0;
        uint16_t wanted = v[4] > 60u ?
            curve_tint(br_palette_color(v[6], 0), 1) : br_card_hue[v[6]][1];
        for (uint32_t y = v[3]; y < v[3] + v[5]; ++y)
            for (uint32_t x = v[2]; x < v[2] + v[4]; ++x)
                lit += fb[240u * y + x] == wanted;
        CHECK(lit >= 8u, "missing light on page %u screen %u", v[0], v[1]);
    }
    br_part[0].sound.filter_env_depth = track_depth;
    br_master.fx.env_depth = global_depth;
    scene(BR_PAGE_HOME, 0, 0);
}

/* No light in the margins of the sequencer tiles, over the SOUNDS
 * dial, or behind the header badges on a track-coloured surface. */
static void clean_labels(void)
{
    unsigned dirty = 0;
    scene(BR_PAGE_SEQ, 0, 0);
    lcd_sync();
    for (unsigned k = 0; k < 4; ++k)
        for (unsigned y = 158; y < 190; ++y)
            for (unsigned x = 0; x < 54; ++x)
                if (x < 10 || x >= 44)
                    dirty += fb[240 * y + 4 + 60 * k + x] != BR_BACKGROUND;
    CHECK(!dirty, "light around sequencer tiles: %u pixels", dirty);

    scene(BR_PAGE_SCALE, 0, 0);
    lcd_sync();
    dirty = 0;
    for (unsigned y = 74; y < 90; ++y)
        for (unsigned x = 4; x < 24; ++x)
            dirty += bloom_tint(0, fb[240 * y + x]);
    CHECK(!dirty, "light behind SOUNDS dial: %u pixels", dirty);

    for (unsigned p = 0; p < BR_PARTS; ++p) {
        uint16_t bg = br_track_background(p);
        cv_begin(68, 24, bg);
        br_global_badge(6, 2);
        br_draw_plaits_icon_at(BR_FIRST_PLAITS + 8 * (p % 3), 40, 2);
        dirty = 0;
        for (int y = 0; y < 24; ++y)
            for (int x = 0; x < 68; ++x)
                if (y < 2 || y >= 22 || x < 6 || (x >= 36 && x < 40) || x >= 60)
                    dirty += hd_get(x, y) != bg;
        CHECK(!dirty, "header %u: %u pixels outside badges", p, dirty);
    }
    scene(BR_PAGE_HOME, 0, 0);
}

/* A tempo tick repaints only the pendulum. Its box and the full 48-pixel
 * header chunks must agree with a single draw on each track background. */
static void header_crops(void)
{
    static const uint8_t spans[][2] = {
        {0,48}, {48,48}, {96,48}, {144,48}, {192,48}, {196,16}, {198,11}
    };
    uint32_t phase = br_transport_phase, beat = br_global_beat;
    for (unsigned p = 0; p < BR_PARTS; ++p) {
        scene(p == 1 ? BR_PAGE_MIX : BR_PAGE_HOME, 0, p);
        lcd_sync();
        br_playing = 1;
        for (unsigned i = 0; i < 32; ++i) {
            br_transport_phase = (i & 15) * 8;
            br_global_beat = i >> 4;
            cv_begin(240, 24, br_track_background(p));
            br_header_art();
            memcpy(shot, cv_px, 240 * 24 * sizeof *shot);
            for (unsigned j = 0; j < sizeof spans / sizeof *spans; ++j) {
                unsigned x = spans[j][0], w = spans[j][1];
                cv_begin(w, 24, br_track_background(p));
                cv_ox = (int32_t)x;
                br_header_art();
                cv_ox = 0;
                for (unsigned y = 0; y < 24; ++y)
                    CHECK(!memcmp(cv_px + w * y, shot + 240 * y + x, w * sizeof *shot),
                          "header %u phase %u changed in crop %u at row %u", p, i, x, y);
            }
        }
        br_playing = 0;
    }
    br_transport_phase = phase; br_global_beat = beat;
    scene(BR_PAGE_HOME, 0, 0);
}

/* Check the face independently of the ink. A raised rim, an inset
 * highlight and a shaded base must all fit inside the original bounds. */
static void raised_label(unsigned x, unsigned y, uint16_t face)
{
    unsigned dirty = 0;
    for (unsigned j = 6; j < 24; ++j) {
        const uint16_t *top = fb + 240 * y + x + j;
        dirty += top[0] != hd_lighten(face, 120u) || top[240] != hd_lighten(face, 138u) ||
                 top[19 * 240] != hd_darken(face, 120u);
    }
    CHECK(!dirty, "label rim at %u,%u: %u broken columns", x, y, dirty);
}

/* Compare against the strip itself, including the selected strip's gradient.
 * All three sets of labels must leave the corners and margins intact. */
static void strip_labels(void)
{
    for (unsigned drum = 0; drum < 2; ++drum) {
        scene(drum ? BR_PAGE_ROUTE : BR_PAGE_MIX, drum ? 3 : 0, drum ? BR_DRUM_PART : 0);
        lcd_sync();
        for (unsigned k = 0; k < 4; ++k) {
            cv_begin(54, 30, BR_BACKGROUND);
            if (k == (drum ? br_ui.lane : br_ui.part)) hds_panel(0, 176);
            raised_label(16 + 60 * k, 40, br_track_color(drum ? BR_DRUM_PART : k));
            unsigned dirty = 0, ink = 0;
            for (int y = 0; y < 30; ++y) {
                for (int x = 0; x < 54; ++x) {
                    uint16_t pixel = fb[(34 + y) * 240 + 4 + 60 * k + x];
                    if (x < 12 || x >= 42 || y < 6 || y >= 26 ||
                        ((x == 12 || x == 41) && (y <= 7 || y >= 24)))
                        dirty += pixel != hd_get(x, y);
                    else ink += pixel != hd_get(x, y);
                }
            }
            CHECK(!dirty && ink > 400, "label %u/%u: %u stray pixels, %u ink", drum, k, dirty, ink);
        }
    }
    scene(BR_PAGE_FX, BR_FX_SENDS, 0);
    lcd_sync();
    for (unsigned k = 0; k < 4; ++k) {
        unsigned send = br_fx_send_of_knob(k);
        cv_begin(54, 30, BR_BACKGROUND);
        if (k == br_active_knob()) {
            cv_oy = -146;
            hds_panel(0, BR_FX_SEND_STRIP_H - 2);
            cv_oy = 0;
        }
        uint16_t face = br_fx_send_global(send) ? BR_GLOBAL_ACC : br_track_color(0);
        raised_label(16 + 60 * k, 188, face);
        br_fx_icon(12, 6, send, face);
        for (int y = 0; y < 30; ++y)
            for (int x = 0; x < 54; ++x)
                if (fb[(182 + y) * 240 + 4 + 60 * k + x] != hd_get(x, y)) {
                    CHECK(0, "FX label %u changed at %d,%d", k, x, y);
                    return;
                }
    }
    scene(BR_PAGE_HOME, 0, 0);
}

/* A changing corner must update even at the end of a two-row tile.
 * A fresh epoch must restore a whole column after a layout change. */
static void curve_windows(void)
{
    const uint32_t edge[] = {0, 3, 4, 31, 55, 56, 59};
    br_pass.epoch += 0x9e3779b9u;
    for (uint32_t i = 0; i < 4; ++i) {
        uint32_t start = 86u * 240u + i * 60u;
        uint16_t pixels[60 * 62] = {0};
        for (uint32_t step = 0; step <= 62u; ++step) {
            if (step) pixels[(step - 1u) * 60u + edge[step % 7u]] = swap16(BR_GLOBAL_ACC);
            cv_begin(60, 62, C_BLACK);
            memcpy(cv_px, pixels, sizeof pixels);
            ui_test_lcd_pixel_bytes = 0;
            br_curve_blit(i);
            lcd_sync();
            CHECK(ui_test_lcd_pixel_bytes == (step ? (step > 60u ? 16u : 32u) : sizeof pixels),
                  "curve %u step %u window %llu bytes", i, step, (unsigned long long)ui_test_lcd_pixel_bytes);
            for (uint32_t y = 0; y < 62; ++y)
                for (uint32_t x = 0; x < 60; ++x)
                    if (fb[start + y * 240u + x] != swap16(pixels[y * 60u + x])) {
                        CHECK(0, "curve %u step %u stale pixel at %u,%u", i, step, x, y);
                        return;
                    }
        }
        cv_begin(60, 62, C_BLACK);
        memcpy(cv_px, pixels, sizeof pixels);
        ui_test_lcd_pixel_bytes = 0;
        br_curve_blit(i);
        CHECK(!ui_test_lcd_pixel_bytes, "unchanged curve %u was resent", i);
    }
    br_pass.epoch += 0x9e3779b9u;
}

/* Compare the actual LCD bands with the original widget at every knob
 * position. Compare transfer sizes to a fresh, unsliced render, including
 * light that crosses a band boundary. An unchanged band costs no writes. */
static void sound_light(void)
{
    static uint16_t previous[60 * 60];
    static uint8_t palette[65536];
    const uint32_t y0 = BR_PARAM_STANDARD_BODY_Y + BR_PARAM_ICON_Y;
    for (uint32_t p = 0; p <= BR_PARTS; ++p) {
        memset(palette, 0, sizeof palette);
        uint32_t tempo = p == BR_PARTS;
        br_ui.part = tempo ? 0u : p;
        br_ui.page = tempo ? BR_PAGE_MIX : BR_PAGE_HOME;
        br_ui.screen[br_ui.page] = tempo ? 2u : 0u;
        br_ui_accent = tempo ? BR_GLOBAL_ACC : br_track_color(p);
        for (uint32_t k = 0; k < 4u; ++k) {
            if (tempo && k != 1u) continue;
            br_control_t c = br_control(k);
            uint32_t kind = br_control_widget(k, &c), old[2] = {0};
            uint8_t next[2] = {0};
            memset(br_band_crc, 0, sizeof br_band_crc);
            for (c.value = c.low; c.value <= c.high; ++c.value) {
                uint32_t q = (uint32_t)((c.value - c.low) * 127 / (c.high - c.low));
                uint32_t variant = br_control_widget_variant(k, &c, kind);
                cv_begin(60, 134, BR_BACKGROUND);
                br_widget_draw(kind, 0, BR_PARAM_ICON_Y, 60, q, variant, 0, 0);
                memcpy(shot, cv_px + 60u * BR_PARAM_ICON_Y, sizeof previous);
                struct br_card_view card = {.c = &c, .k = k, .kind = kind, .q = q, .variant = variant};
                br_view = &card;
                cv_begin(60, 60, BR_BACKGROUND);
                cv_oy = -BR_PARAM_ICON_Y;
                br_card_art();
                cv_oy = 0;
                if (kind != BR_WIDGET_HARMONICS) br_light_icon(kind);
                uint32_t bytes = 0, changed = 0, light = 0;
                for (uint32_t b = 1; b <= BR_PICTURE_BANDS; ++b) {
                    uint32_t at = (br_card_band[b] - BR_PARAM_ICON_Y) * 60u;
                    uint32_t n = (br_card_band[b + 1] - br_card_band[b]) * 60u * sizeof *cv_px;
                    if (c.value == c.low || memcmp(previous + at, cv_px + at, n)) bytes += n;
                }
                memcpy(previous, cv_px, sizeof previous);
                ui_test_lcd_pixel_bytes = 0;
                br_draw_control(k, &c, kind, "", 0, 0, old, next, (uint32_t)c.value, 1u);
                for (uint32_t i = 0; i < 3600u; ++i) {
                    uint16_t pixel = fb[(y0 + i / 60u) * 240u + 60u * k + i % 60u];
                    changed += pixel != swap16(previous[i]);
                    if (pixel) palette[pixel] |= shot[i] ? 1u : 2u;
                    if (shot[i]) changed += pixel != swap16(shot[i]);
                    else light += pixel != C_BLACK;
                }
                CHECK(!changed && light && ui_test_lcd_pixel_bytes == bytes,
                      "%s %d: %u altered, %u lit, %llu bytes (expected %u)", c.label, c.value,
                      changed, light, (unsigned long long)ui_test_lcd_pixel_bytes, bytes);
            }
        }
        for (uint32_t i = 1; i < sizeof palette; ++i)
            CHECK(palette[i] != 3, "palette %u: light matches an icon colour at %04x", p, i);
    }
    lcd_sync();
}
#endif

int main(void)
{
    uint64_t avg, worst;
    host_init_resources();
    dma_reuse();
    input_during_dma();
    black_trim();
    motion_budget();
    queued_curve();
    strip_hash();
    repeated_marks();
    br_app_init(); fm1_ms = 5000; br_intro_until = 0; br_ui.redraw = 1;
    run_ms(500);
    pass_worst = 0;

    /* A HOME press changes the selected dot, but neither dot may disappear
     * during any LCD write, including when the layouts are different. */
    scene(BR_PAGE_HOME, 0u, 0u);
    for (uint32_t k=0; k<8u; ++k) {
        host_dot_missing=0u; host_dot_presence_watch=1u;
        btn(BTN_HOME); run_ms(350u);
        host_dot_presence_watch=0u;
        CHECK(br_ui.page == BR_PAGE_HOME && br_ui.screen[BR_PAGE_HOME] == (BR_PRODUCT_SMK37 ? (k + 1u) % 3u == 0u ? 0u : (k + 1u) % 3u == 1u ? 4u : 1u : ((k + 1u) & 1u)),
              "HOME press %u changes page", k);
        CHECK(!host_dot_missing, "HOME transition %u dots disappeared on %u LCD writes", k, host_dot_missing);
    }

    host_dot_missing=0u; host_dot_presence_watch=1u;
    for (uint32_t k=0; k<8u; ++k) btn(BTN_HOME);
    run_ms(350u); host_dot_presence_watch=0u;
    CHECK(!host_dot_missing, "rapid HOME reversals lose dots on %u LCD writes", host_dot_missing);

    /* Watch the actual sliced drawing path, not just the final settled frame.
     * Control changes and playback must never erase a HOME carousel dot between passes. */
    for (uint32_t home = 0; home < 3u; ++home) {
        scene(BR_PAGE_HOME, home, home);
        memcpy(host_dot_expected, fb + 200u * 240u, sizeof host_dot_expected);
        host_dot_changes = 0u; host_dot_watch = 1u;
        btn(12);
        /* Force the same full-content refresh used after changes such as monitor toggles. */
        br_pass.epoch += 0x9e3779b9u; br_ui.redraw = 1u;
        for (uint32_t ms = 0; ms < 600u; ++ms) {
            if (ms % 100u == 0u) host_encoder[2u + (ms / 100u) % 4u]++;
            tick();
        }
        host_dot_watch = 0u;
        CHECK(!host_dot_changes, "HOME page %u dot strip changed after %u LCD writes during redraw", home, host_dot_changes);
    }
    for (uint32_t lfo = 0; lfo < 3u; ++lfo) {
        scene(BR_PAGE_LFO, lfo, 0u);
        memcpy(host_dot_expected, fb + 200u * 240u, sizeof host_dot_expected);
        host_dot_changes = 0u; host_dot_watch = 1u;
        for (uint32_t ms = 0; ms < 600u; ++ms) {
            if (ms % 60u == 0u) host_encoder[ENC_KNOB2] += ms < 300u ? 1 : -1;
            tick();
        }
        br_pass.epoch += 0x9e3779b9u; br_ui.redraw = 1u;
        for (uint32_t ms = 0; ms < 250u; ++ms) tick();
        host_dot_watch = 0u;
        CHECK(!host_dot_changes, "LFO page %u dot strip changed after %u LCD writes while changing rate", lfo, host_dot_changes);
    }

    /* Budgets (bytes; BR_PASS_BYTES = 7,200 per pass = 4.8 ms at 12 MHz). */
    scene(BR_PAGE_HOME, 0, 0); btn(12); run_ms(300); measure(3000, &avg, &worst);
    printf("HOME sound, playing: %llu B/frame, worst frame %llu\n", (unsigned long long)avg, (unsigned long long)worst);
    CHECK(avg <= 14000u && worst <= 20000u, "HOME sound, playing: %llu B/frame (budget 14,000), worst %llu (20,000)",
          (unsigned long long)avg, (unsigned long long)worst);
    scene(BR_PAGE_HOME, 0, 0); host_note_pressed |= 1u << 12; fm1_in.notes |= 1u << 12; run_ms(300); measure(2000, &avg, &worst);
    printf("HOME sound, note held: %llu B/frame, worst frame %llu\n", (unsigned long long)avg, (unsigned long long)worst);
    CHECK(avg <= 8000u && worst <= 20000u, "HOME sound, note held: %llu B/frame (budget 8,000), worst %llu (20,000)",
          (unsigned long long)avg, (unsigned long long)worst);
    scene(BR_PAGE_ENV, 0, 0); btn(12); run_ms(300); measure(3000, &avg, &worst);
    printf("ENV amp, playing: %llu B/frame, worst frame %llu\n", (unsigned long long)avg, (unsigned long long)worst);
    CHECK(avg <= 2000u, "ENV amp, playing (header and step strip only): %llu B/frame (budget 2,000)", (unsigned long long)avg);
    scene(BR_PAGE_LFO, 0, 0); measure(2000, &avg, &worst);
    printf("LFO 1, idle: %llu B/frame, worst frame %llu\n", (unsigned long long)avg, (unsigned long long)worst);
    CHECK(avg <= 16080u && worst <= 16080u, "LFO 1, idle: %llu B/frame, worst %llu (budget 16,080, the 1.0a cost)",
          (unsigned long long)avg, (unsigned long long)worst);
    scene(BR_PAGE_LFO, 0, 0); btn(12); run_ms(300); measure(3000, &avg, &worst);
    printf("LFO 1, playing: %llu B/frame, worst frame %llu\n", (unsigned long long)avg, (unsigned long long)worst);
    CHECK(avg <= 16080u, "LFO 1, playing: %llu B/frame (budget 16,080)", (unsigned long long)avg);
    scene(BR_PAGE_HOME, 0, 0); btn(3); run_ms(800);              /* SEL: the SOUNDS list */
    measure(2000, &avg, &worst);
    CHECK(tot == 0u, "SOUNDS list, idle: %llu B sent (budget 0)", (unsigned long long)tot);
    tot = 0; for (uint32_t i = 0; i < 6u; ++i) { host_encoder[2] += i < 3u ? 1 : -1; run_ms(300); }
    printf("SOUNDS list: %llu B per detent\n", (unsigned long long)(tot / 6u));
    CHECK(tot / 6u <= 45000u, "SOUNDS list: %llu B per detent (budget 45,000)", (unsigned long long)(tot / 6u));
    btn(8); run_ms(300);
    scene(BR_PAGE_HOME, 0, 0);
    printf("worst pass so far: %llu B\n", (unsigned long long)pass_worst);
    CHECK(pass_worst <= BR_PASS_BYTES, "a pass sent %llu B (budget %u)", (unsigned long long)pass_worst, BR_PASS_BYTES);
#if BR_PIXEL_ICONS
    curve_windows();
    light_layouts();
    clean_labels();
    header_crops();
    strip_labels();
    adjacent_columns();
    metronome_return();
    protect_detail();
    bloom_edges();
    crest_light();
    control_light();
    sound_light();
    moving_target(1);
    moving_target(2);
#endif

#ifdef DINGHY_DEVICE_SAVE_TEST
    {   /* The SAVE screens (device build): nothing sent while idle, a detent costs its rows, sliced = full. */
        static const char *const what[4] = {"SAVE menu", "SAVE slot list", "SAVE name character", "SAVE name cursor"};
        static const uint8_t enc[4] = {2, 2, 2, 3};
        static const uint32_t budget[4] = {24000u, 26000u, 4000u, 12000u};
        btn(9); run_ms(1500);
#if BR_PIXEL_ICONS
        lcd_sync();
        unsigned lit = 0;
        for (unsigned y = 128; y < 202; ++y)
            for (unsigned x = 8; x < 31; ++x)
                lit += bloom_tint(BR_PARTS, fb[y * 240u + x]);
        CHECK(!lit, "light behind SAVE icons: %u pixels", lit);
#endif
        tot = 0; run_ms(2000);
        printf("SAVE menu, idle: %llu B in 2 s\n", (unsigned long long)tot);
        CHECK(tot == 0u, "SAVE menu, idle: %llu B sent (budget 0)", (unsigned long long)tot);
        btn(12); run_ms(300); tot = 0; run_ms(2000);   /* playing: only the metronome's arm and the playhead move */
        printf("SAVE menu, playing: %llu B in 2 s\n", (unsigned long long)tot);
        CHECK(tot <= 40000u, "SAVE menu, playing: %llu B in 2 s (budget 40,000)", (unsigned long long)tot);
        {   /* (the SAVE screens look for changes every 250 ms: one frame now, then compare) */
            uint32_t n = 0;
            br_ui.redraw = 1u;
            while ((br_draw_more || br_ui.redraw) && n++ < 400u) pass();
            memcpy(shot, fb, sizeof shot);
            br_pass.epoch += 0x9e3779b9u; es_draw();
            for (uint32_t i = 0; i < 240u * 240u; ++i)
                if (shot[i] != fb[i]) { CHECK(0, "SAVE menu, playing: the sliced screen differs from a full redraw at (%u, %u)", i % 240u, i / 240u); break; }
        }
        btn(12); run_ms(300);
        for (uint32_t m = 0; m < 4u; ++m) {
            if (m == 1u) { host_encoder[2] += 2; run_ms(300); btn(9); run_ms(600); }            /* LOAD: the slot list */
            if (m == 2u) { btn(0); run_ms(300); host_encoder[2] -= 1; run_ms(300); btn(9); run_ms(300); btn(9); run_ms(600); }
            tot = 0;
            for (uint32_t i = 0; i < 6u; ++i) { host_encoder[enc[m]] += m == 0u ? (i & 1u ? -1 : 1) : m == 1u ? (i < 3u ? 1 : -1) : 1; run_ms(300); }
            printf("%s: %llu B per detent (mode %d)\n", what[m], (unsigned long long)(tot / 6u), es.mode);
            CHECK(tot / 6u <= budget[m], "%s: %llu B per detent (budget %u)", what[m], (unsigned long long)(tot / 6u), budget[m]);
            {   /* the screen equals a full, unsliced redraw */
                uint32_t n = 0;
                while ((br_draw_more || br_ui.redraw) && n++ < 400u) pass();
                memcpy(shot, fb, sizeof shot);
                br_pass.epoch += 0x9e3779b9u; es_draw();
                CHECK(!memcmp(shot, fb, sizeof shot), "%s: the sliced screen differs from a full redraw", what[m]);
            }
        }
        btn(8);                                 /* HOME closes the SAVE screens */
        run_ms(500);
    }
#endif
    /* Repeated Comp / Time switches used to leave the other page's cached
     * body on screen. Exercise both graph types with tiny and large edits,
     * including changes while a held strip is in flight. */
    for (uint32_t k = 0u; k < 3u; ++k) {
        for (uint32_t page = 0; page < 4u; ++page) {
            br_ui.page = page < 2u ? BR_PAGE_MIX : BR_PAGE_ENV;
            br_ui.screen[br_ui.page] = page < 2u ? 4u + page : page - 2u;
            br_ui.redraw = 1u;
            if (!settle_and_compare("graph switch")) break;
            for (uint32_t i = 0; i < 16u; ++i) {
                host_encoder[2u + (i & 3u)] += i & 4u ? -1 : 19;
                tick();
            }
            if (!settle_and_compare("graph edits")) break;
        }
    }
    scene(BR_PAGE_HOME, 0, 0);
    /* Moving pictures (the HOME cards' marks, the metronome) drawn a phase step at a time equal full redraws,
     * through hundreds of phases, at every HOME screen and on several tracks and knob settings; the step
     * strip's playhead on HOME, MIXER, SEQ and LFO; knob steps between, and the mixer's and drum mixer's
     * fader caps. */
    for (uint32_t round = 0; round < 13u; ++round) {
        char what[64];
        if (round < 8u) scene(BR_PAGE_HOME, round & 1u, round < 6u ? round % 3u : BR_DRUM_PART);
        else if (round < 11u) scene(round == 8u ? BR_PAGE_MIX : round == 9u ? BR_PAGE_SEQ : BR_PAGE_LFO, 0, round - 8u);
        else if (round == 11u) scene(BR_PAGE_MIX, 0, 1u);                  /* the mixer, its faders turned */
        else scene(BR_PAGE_ROUTE, 3u, BR_DRUM_PART);                        /* the drum mixer */
        if (round >= 2u) for (uint32_t knob = 0; knob < 4u; ++knob) host_encoder[2u + knob] += (int32_t)rnd(41) - 20;
        if (round < 11u) btn(12);                 /* play (the mixers' rounds stay silent: their meters read the
                                                     * audio's live peak, which a later full redraw reads afresh) */
        for (uint32_t i = 0; i < 90u; ++i) {
            run_ms(1u + rnd(140));
            if (round < 11u && rnd(4) == 0u) { uint32_t k = rnd(27); host_note_pressed |= 1u << k; fm1_in.notes ^= 1u << k; }
            if (round >= 11u || rnd(5) == 0u) host_encoder[2u + rnd(4)] += (int32_t)rnd(9) - 4;   /* knob steps mid-motion */
            snprintf(what, sizeof what, "animation round %u step %u", round, i);
            if (!settle_and_compare(what)) break;
        }
        fm1_in.notes = 0u;
    }
    /* Sliced frames equal full redraws, after every kind of input. */
    fuzz(400);
    rng = 777u; br_ui.part = BR_DRUM_PART; br_ui.redraw = 1; run_ms(200); fuzz(300);
    CHECK(pass_worst <= BR_PASS_BYTES, "a pass sent %llu B (budget %u)", (unsigned long long)pass_worst, BR_PASS_BYTES);
    if (fails) { printf("draw load: %u checks failed\n", fails); return 1; }
    printf("draw load: all checks passed\n");
    return 0;
}
