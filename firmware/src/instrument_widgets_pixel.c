/* SPDX-License-Identifier: GPL-3.0-only */
/* Experimental (BR_PIXEL_ICONS = 1): the control pictures as shaded pixel art ("HD 2.5D").
 *
 * Every picture br_widget_draw can show, drawn in solid 2x2 cells instead of
 * the anti-aliased HD shapes, and shaded: light falls from the upper left, so
 * solids carry a highlight, their colour and one or two shades (pa_lit), balls
 * and rings are lit round (pa_sphere, pa_ring), boxes are bevelled (pa_block),
 * bars stand out of the picture (pa_bar) and the area under a curve falls
 * away in bands (pa_fill). The branch before this one (exp/pixel-icons) has
 * the same pictures in flat colours. Only the pictures change:
 * which picture a control gets, its variants, when it moves and what a phase
 * step may touch (BW_MARK) are the HD build's rules, untouched in
 * instrument_ui.c and the mapping halves of instrument_widgets_params_*.c.
 * Text inside a picture stays HD text.
 *
 * The four Plaits HOME pictures (TIMBRE, HARMONICS, MORPH, OSC MIX) and the
 * kit's GATE are the 1.0a drawings, held still where the HD rules hold them
 * still. The others are the HD designs redrawn on the grid.
 *
 * Included by instrument_widgets.c in place of the HD bodies and of the
 * drawing halves of the four parameter batches. */

/* ---- cells ---------------------------------------------------------------
 * Cell (cx, cy) is the pixels 2cx..2cx+1, 2cy..2cy+1 of the graph (not of
 * the canvas: a strip or a mark's box redrawn alone lands on the same grid).
 * Everything ends in pa_cells, which records marks and clips like every HD
 * shape (hd__clip). */
/* Pixels x0..x1, y0..y1, solid (the badges and the step tiles' small pictures use single pixels). */
static __attribute__((noinline)) void px_rect(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t color)
{
    int32_t b[4] = {x0, y0, x1, y1};
    if (x1 < x0 || y1 < y0 || !hd__clip(b)) return;
    uint16_t sw = swap16(color);
    for (int32_t y = b[1]; y <= b[3]; ++y) {
        uint16_t *p = hd__at(b[0], y);
        for (int32_t x = b[0]; x <= b[2]; ++x) *p++ = sw;
    }
}
static __attribute__((noinline)) void pa_cells(int32_t cx0, int32_t cy0, int32_t cx1, int32_t cy1, uint16_t color)
{
    if (cx1 >= cx0 && cy1 >= cy0) px_rect(cx0 * 2, cy0 * 2, cx1 * 2 + 1, cy1 * 2 + 1, color);
}
static void pa_cell(int32_t cx, int32_t cy, uint16_t color) { pa_cells(cx, cy, cx, cy, color); }
/* The cells a pixel box touches (cv_rect's box). */
static __attribute__((noinline)) void pa_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color)
{
    if (w > 0 && h > 0) pa_cells(x >> 1, y >> 1, (x + w - 1) >> 1, (y + h - 1) >> 1, color);
}
/* The cell of one pixel. */
static void pa_dot(int32_t x, int32_t y, uint16_t color) { pa_cells(x >> 1, y >> 1, x >> 1, y >> 1, color); }
/* Light falls from the upper left. Five steps of a colour: 0 deep shade, 1 shade, 2 half shade, 3 the colour
 * itself, 4 its highlight. */
static __attribute__((noinline)) uint16_t pa_lit(uint16_t c, uint32_t step)
{
    static const uint8_t tone[4] = {58, 104, 168, 255};
    return step >= 4u ? hd_lighten(c, 118u) : bw_tone(c, tone[step]);
}
/* A bevelled box: the top row lit, the bottom row and the right column in shade (a box two rows tall: top lit). */
static __attribute__((noinline)) void pa_block(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color)
{
    int32_t a = x >> 1, b = y >> 1, c = (x + w - 1) >> 1, d = (y + h - 1) >> 1;
    if (w <= 0 || h <= 0) return;
    pa_cells(a, b, c, d, color);
    if (d > b) pa_cells(a, b, c, b, pa_lit(color, 4u));
    if (d > b + 1) {
        pa_cells(a, d, c, d, pa_lit(color, 2u));
        if (c > a + 1) pa_cells(c, b + 1, c, d, pa_lit(color, 2u));
    }
}
/* A stud two cells square: lit corner, shaded corner. */
static __attribute__((noinline)) void pa_stud(int32_t x, int32_t y, uint16_t color)
{
    pa_cells(x >> 1, y >> 1, (x >> 1) + 1, (y >> 1) + 1, color);
    pa_cell(x >> 1, y >> 1, pa_lit(color, 4u));
    pa_cell((x >> 1) + 1, (y >> 1) + 1, pa_lit(color, 2u));
}
/* A bar that stands out of the picture: its front w cells wide from row top down to the floor row, a lit top
 * and a shaded side one cell deep, up and to the right. Cell coordinates. */
static __attribute__((noinline)) void pa_bar(int32_t c, int32_t top, int32_t floor, int32_t w, uint16_t color)
{
    if (top > floor) return;
    pa_cells(c + w, top - 1, c + w, floor - 1, pa_lit(color, 1u));
    pa_cells(c + 1, top - 1, c + w, top - 1, pa_lit(color, 4u));
    pa_cells(c, top, c + w - 1, floor, color);
}
/* A groove one cell deep across pixels x0..x1 at row y: its floor dark, a lit lip under it. */
static __attribute__((noinline)) void pa_groove(int32_t x0, int32_t x1, int32_t y)
{
    pa_cells(x0 >> 1, y >> 1, x1 >> 1, y >> 1, RGB(26, 31, 33));
    pa_cells(x0 >> 1, (y >> 1) + 1, x1 >> 1, (y >> 1) + 1, RGB(74, 84, 88));
}
/* A box outline one cell thick. */
static __attribute__((noinline)) void pa_frame(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color)
{
    int32_t a = x >> 1, b = y >> 1, c = (x + w - 1) >> 1, d = (y + h - 1) >> 1;
    pa_cells(a, b, c, b, color); pa_cells(a, d, c, d, color);
    pa_cells(a, b, a, d, color); pa_cells(c, b, c, d, color);
}
/* A box with its four corner cells left out: noteheads, pucks, balls. From three rows up its top row is lit
 * and its bottom row and right column are in shade. */
static __attribute__((noinline)) void pa_blob(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color)
{
    int32_t a = x >> 1, b = y >> 1, c = (x + w - 1) >> 1, d = (y + h - 1) >> 1;
    pa_cells(a + 1, b, c - 1, d, color);
    pa_cells(a, b + 1, c, d - 1, color);
    if (d - b < 2 || c - a < 2) return;
    pa_cells(a + 1, b, c - 1, b, pa_lit(color, 4u));
    pa_cell(a, b + 1, pa_lit(color, 4u));
    pa_cells(a + 1, d, c - 1, d, pa_lit(color, 2u));
    pa_cells(c, b + 1, c, d - 1, pa_lit(color, 2u));
}
/* The pixel badge on FX tiles and small page and route badges. Its corners
 * are cut in `cut` steps. The top is lit and the bottom and right are in
 * shade. Use 2 px cells on the tiles and single pixels on smaller badges. */
static __attribute__((noinline)) void px_badge_tones(int32_t x, int32_t y, int32_t w, int32_t h, int32_t unit, int32_t cut,
                                                     const uint16_t tone[5])
{
    int32_t r = x + w - 1, b = y + h - 1, u = unit, a = cut * u, c = a - u;
    px_rect(x, y + 2 * u, r, b - 2 * u, tone[2]);                 /* the face */
    px_rect(r - u + 1, y + 2 * u, r, b - 2 * u, tone[4]);         /* its right edge */
    px_rect(x + a, y, r - a, y + u - 1, tone[0]);                 /* lit top */
    px_rect(x + c, y + u, r - c, y + 2 * u - 1, tone[1]);
    px_rect(x + c, b - 2 * u + 1, r - c, b - u, tone[3]);
    px_rect(x + a, b - u + 1, r - a, b, tone[4]);                 /* foot */
}
static __attribute__((noinline)) void px_badge(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color, int32_t unit, int32_t cut)
{
    uint16_t tone[5] = {pa_lit(color, 4u), hd_lighten(color, 40u), color, hd_darken(color, 50u), pa_lit(color, 2u)};
    px_badge_tones(x, y, w, h, unit, cut, tone);
}
/* The same as an outline. */
static __attribute__((noinline)) void pa_blob_frame(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color)
{
    int32_t a = x >> 1, b = y >> 1, c = (x + w - 1) >> 1, d = (y + h - 1) >> 1;
    pa_cells(a + 1, b, c - 1, b, color); pa_cells(a + 1, d, c - 1, d, color);
    pa_cells(a, b + 1, a, d - 1, color); pa_cells(c, b + 1, c, d - 1, color);
}

/* ---- lines -----------------------------------------------------------------
 * A pen walks cell to cell. It leaves out the corner cell of a one-cell
 * stair step (two cells that touch only by their corners read as a clean
 * diagonal; the L of three reads as a blot), and keeps the corner where two
 * straight runs meet, so squares stay square. Decided with one cell of
 * lookahead: w holds the cells still needed, the first `sent` already out.
 * Recording (lo set): instead of drawing, the rows each column takes. */
static struct {
    int16_t w[5][2];
    uint8_t n, sent, raw;                            /* raw: every cell, corners and all (staircases: the caller sets and clears it) */
    uint16_t color;
    int16_t *lo, *hi;
    int32_t col0, cols;
} pa_pen;
static void pa_pen_out(const int16_t c[2])
{
    if (pa_pen.lo) {
        int32_t i = c[0] - pa_pen.col0;
        if (i < 0 || i >= pa_pen.cols) return;
        if (c[1] < pa_pen.lo[i]) pa_pen.lo[i] = c[1];
        if (c[1] > pa_pen.hi[i]) pa_pen.hi[i] = c[1];
    } else pa_cell(c[0], c[1], pa_pen.color);
}
static void pa_pen_begin(uint16_t color) { pa_pen.n = pa_pen.sent = 0u; pa_pen.color = color; }
static int pa_pen_same_way(const int16_t a[2], const int16_t b[2], const int16_t c[2])
{
    return b[0] - a[0] == c[0] - b[0] && b[1] - a[1] == c[1] - b[1];
}
/* Decide the oldest held cell, w[sent]: before is w[sent - 1], after w[sent + 1]; far says whether the
 * cell after that is known. */
static void pa_pen_settle(uint32_t far)
{
    uint32_t i = pa_pen.sent, k;
    int16_t (*w)[2] = pa_pen.w;
    int32_t dx = w[i + 1u][0] - w[i - 1u][0], dy = w[i + 1u][1] - w[i - 1u][1];
    int elbow = !pa_pen.raw && (dx == 1 || dx == -1) && (dy == 1 || dy == -1);
    if (elbow && !((i < 2u || pa_pen_same_way(w[i - 2u], w[i - 1u], w[i])) &&
                   (!far || pa_pen_same_way(w[i], w[i + 1u], w[i + 2u])))) {
        for (k = i; k + 1u < pa_pen.n; ++k) { w[k][0] = w[k + 1u][0]; w[k][1] = w[k + 1u][1]; }   /* left out */
        --pa_pen.n;
        return;
    }
    pa_pen_out(w[i]);
    if (i == 2u) {                                   /* keep two sent cells: forget the oldest */
        for (k = 0; k + 1u < pa_pen.n; ++k) { w[k][0] = w[k + 1u][0]; w[k][1] = w[k + 1u][1]; }
        --pa_pen.n;
    } else ++pa_pen.sent;
}
static void pa_pen_to(int32_t cx, int32_t cy)
{
    int16_t (*w)[2] = pa_pen.w;
    if (pa_pen.n && w[pa_pen.n - 1u][0] == cx && w[pa_pen.n - 1u][1] == cy) return;
    w[pa_pen.n][0] = (int16_t)cx; w[pa_pen.n][1] = (int16_t)cy; ++pa_pen.n;
    if (pa_pen.n == 1u) { pa_pen_out(w[0]); pa_pen.sent = 1u; return; }
    if (pa_pen.n - pa_pen.sent == 3u) pa_pen_settle(1u);      /* two cells beyond the one in question */
}
static void pa_pen_end(void)
{
    while (pa_pen.n - pa_pen.sent >= 2u) pa_pen_settle(0u);
    if (pa_pen.n > pa_pen.sent) pa_pen_out(pa_pen.w[pa_pen.sent]);
    pa_pen.n = pa_pen.sent = 0u;
}
/* The cells from one to another (an 8-connected Bresenham walk). */
static __attribute__((noinline)) void pa_pen_line(int32_t cx0, int32_t cy0, int32_t cx1, int32_t cy1)
{
    int32_t dx = cx1 >= cx0 ? cx1 - cx0 : cx0 - cx1, sx = cx0 < cx1 ? 1 : -1;
    int32_t dy = cy1 >= cy0 ? cy0 - cy1 : cy1 - cy0, sy = cy0 < cy1 ? 1 : -1, err = dx + dy;
    for (;;) {
        int32_t e2 = 2 * err;
        pa_pen_to(cx0, cy0);
        if (cx0 == cx1 && cy0 == cy1) break;
        if (e2 >= dy) { err += dy; cx0 += sx; }
        if (e2 <= dx) { err += dx; cy0 += sy; }
    }
}
/* Line between two pixels, one cell wide. */
static __attribute__((noinline)) void pa_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t color)
{
    /* TIMBRE joins adjacent columns. Bresenham steps sideways just once,
     * rounding a tie towards the destination. No corner can be removed.
     * Send the two spans through the usual mark recorder and clipper. */
    int32_t x = x0 >> 1, a = y0 >> 1, b = y1 >> 1;
    if ((x1 >> 1) == x + 1 && !pa_pen.lo) {
        int32_t mid = (a + b + (a < b)) >> 1;
        int32_t end = mid - (a < b) + (a > b);
        pa_cells(x, a < end ? a : end, x, a > end ? a : end, color);
        pa_cells(x + 1, b < mid ? b : mid, x + 1, b > mid ? b : mid, color);
        return;
    }
    pa_pen_begin(color);
    pa_pen_line(x0 >> 1, y0 >> 1, x1 >> 1, y1 >> 1);
    pa_pen_end();
}
static void pa_qline(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t color)
{
    pa_line(x0 >> 8, y0 >> 8, x1 >> 8, y1 >> 8, color);
}
/* The cells a q8 segment passes through, in order: it crosses one cell edge at a time, and a corner
 * diagonally. (The pen then leaves out the stair corners.) A curve is walked as it lies, not from the cell of
 * one sample to the cell of the next: its steps come where the curve crosses a row, so a symmetric curve
 * stays symmetric and a smooth one keeps even steps. */
static __attribute__((noinline)) void pa_pen_seg(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    int32_t cx = x0 >> 9, cy = y0 >> 9, ex = x1 >> 9, ey = y1 >> 9;
    int32_t dx = x1 - x0, dy = y1 - y0, sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
    int32_t ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    int32_t bx = dx < 0 ? x0 - (cx << 9) : ((cx + 1) << 9) - x0;      /* to the next cell edge, each way */
    int32_t by = dy < 0 ? y0 - (cy << 9) : ((cy + 1) << 9) - y0;
    pa_pen_to(cx, cy);
    while (cx != ex || cy != ey) {
        int32_t a = bx * ay, b = by * ax;                              /* which edge comes first */
        if (cy == ey || (cx != ex && a < b)) { cx += sx; bx += 512; }
        else if (cx == ex || b < a) { cy += sy; by += 512; }
        else { cx += sx; cy += sy; bx += 512; by += 512; }
        pa_pen_to(cx, cy);
    }
}
static void pa_pen_path(const int32_t *px, const int32_t *py, uint32_t n)
{
    for (uint32_t i = 0; i + 1u < n; ++i) pa_pen_seg(px[i], py[i], px[i + 1u], py[i + 1u]);
    if (n == 1u) pa_pen_to(px[0] >> 9, py[0] >> 9);
}
/* Polyline through n q8 points, one cell wide. */
static __attribute__((noinline)) void pa_path(const int32_t *px, const int32_t *py, uint32_t n, uint16_t color)
{
    pa_pen_begin(color);
    pa_pen_path(px, py, n);
    pa_pen_end();
}
enum { BR_BLOOM_RADIUS = 4 };
/* Add about 6/16, 4/16, 2/16 and 1/16 of the accent to the plain well.
 * Mask each shift to keep the RGB565 channels separate. */
static __attribute__((noinline)) void br_curve_light(const int16_t *lo, int32_t x0, int32_t n)
{
    uint32_t accent = BR_ACC;
    uint32_t quarter = (accent >> 2) & 0x39e7u, eighth = (accent >> 3) & 0x18e3u;
    const uint16_t ink[BR_BLOOM_RADIUS] = {
        swap16(BR_WELL_BG + quarter + eighth), swap16(BR_WELL_BG + quarter),
        swap16(BR_WELL_BG + eighth), swap16(BR_WELL_BG + ((accent >> 4) & 0x0861u))
    };
    int32_t left = (cv_ox >> 1) - x0, end = ((cv_ox + (int32_t)cv_w + 1) >> 1) - x0;
    if (end > n) end = n;
    for (int32_t i = left > 0 ? left : 0; i < end; ++i) {
        int32_t x = (x0 + i) * 2, y = lo[i] * 2;
        int32_t b[4] = {x, y - BR_BLOOM_RADIUS, x + 1, y - 1};
        if (!hd__clip(b)) continue;
        for (int32_t r = b[1]; r <= b[3]; ++r) {
            uint16_t *p = hd__at(b[0], r);
            uint16_t c = ink[y - 1 - r];
            for (int32_t a = b[0]; a <= b[2]; ++a, ++p)
                if (*p == swap16(BR_WELL_BG)) *p = c;
        }
    }
}
/* What lies on the shaded side of a curve whose x rises: the side toward the row of base (q8), where the HD
 * pictures show a wash. The flags may be combined.
 * PA_BANDS: the fill. Column by column it takes the cells between the curve's own cells and the base row, so
 *   the two always meet, and falls away from the curve in four bands of the curve's colour (each a quarter
 *   of the way to the base; where there is room, the two tones of a band's edge are dithered together by a
 *   2x2 pattern fixed to the graph, so a strip or a mark's box redrawn alone lands the same).
 * PA_SOFT: the curve's soft edge. Every cell on that side that touches a cell of the curve by a side takes a
 *   half tone of the colour: the cell under each run, the cells beside a steep stretch, the inner corner of
 *   each stair. It thickens the bright line toward its shade and rounds its steps.
 * PA_GLOW lights the clear side of large FM-1 curves.
 * PA_BELOW for base: a curve with nothing under it (its shaded side is simply below). */
#define PA_GRAPH_COLS 116
#define PA_BANDS 1u
#define PA_SOFT 2u
#define PA_GLOW 4u
#define PA_BELOW 0x3fff0000
static void pa_profile(const int32_t *px, const int32_t *py, uint32_t n, uint16_t color,
                       int16_t *lo, int16_t *hi, int32_t col0, int32_t cols)
{
    for (int32_t i = 0; i < cols; ++i) { lo[i] = 32767; hi[i] = -32768; }
    pa_pen_begin(color);
    pa_pen.lo = lo; pa_pen.hi = hi; pa_pen.col0 = col0; pa_pen.cols = cols;
    pa_pen_path(px, py, n);
    pa_pen_end();
    pa_pen.lo = 0;
}

static __attribute__((noinline)) void pa_shade(const int16_t *lo, const int16_t *hi, int32_t col0, int32_t cols,
                                                int32_t rb, uint16_t color, uint32_t what)
{
    static const uint8_t tone[5] = {124, 92, 66, 46, 46}, order[4] = {0, 2, 3, 1};
    uint16_t shade[5], soft = swap16(bw_tone(color, 166u));
    int32_t i;
    if (what & PA_GLOW) br_curve_light(lo, col0, cols);
    for (i = 0; i < 5; ++i) shade[i] = swap16(bw_tone(color, tone[i]));
    int32_t start = 0, end = cols;
    /* A narrow strip still uses the full profile for adjacent cells.
     * A mark measurement needs the unclipped bounds of the whole path. */
    if (!hd_mark.on) {
        int32_t left = (cv_ox >> 1) - col0;
        int32_t right = ((cv_ox + (int32_t)cv_w + 1) >> 1) - col0;
        if (left > 0) start = left;
        if (right < cols) end = right;
    }
    for (i = start; i < end; ++i) {
        int32_t c = col0 + i, from, count, dir, reach = 1, rows, b[4];
        if (hi[i] < lo[i]) continue;
        if (hi[i] < rb - 1) { from = hi[i] + 1; count = rb - 1 - hi[i]; dir = 1; }           /* the curve above the base */
        else if (lo[i] > rb + 1) { from = lo[i] - 1; count = lo[i] - 1 - rb; dir = -1; }    /* below it */
        else continue;
        for (int32_t j = i - 1; j <= i + 1; j += 2)          /* how far the neighbours' cells run down this column's side */
            if (j >= 0 && j < cols && hi[j] >= lo[j]) {
                int32_t far = dir > 0 ? hi[j] - from + 1 : from - lo[j] + 1;
                if (far > reach) reach = far;
            }
        if (reach > count) reach = count;
        rows = (what & PA_BANDS) ? count : reach;
        b[0] = c * 2; b[2] = c * 2 + 1;                           /* the column's cells: clipped (and marked) once */
        b[1] = (dir > 0 ? from : from - rows + 1) * 2; b[3] = (dir > 0 ? from + rows - 1 : from) * 2 + 1;
        if (!hd__clip(b)) continue;
        for (int32_t r = b[1] >> 1; r <= b[3] >> 1; ++r) {       /* cell by cell: what a cell shows is worked out once */
            int32_t k = dir > 0 ? r - from : from - r;
            uint16_t v;
            if ((what & PA_SOFT) && k < reach &&
                (!k || (i > 0 && r >= lo[i - 1] && r <= hi[i - 1]) || (i + 1 < cols && r >= lo[i + 1] && r <= hi[i + 1]))) v = soft;
            else if (what & PA_BANDS) {
                int32_t f = k * 16 / count, band = f >> 2;
                if (count >= 8 && (f & 3) > order[(c & 1) | ((r & 1) << 1)]) ++band;
                v = shade[band];
            } else continue;
            for (int32_t py2 = r * 2; py2 <= r * 2 + 1; ++py2) {  /* its two pixel rows, as far as the strip holds them */
                uint16_t *at;
                if (py2 < b[1] || py2 > b[3]) continue;
                at = hd__at(b[0], py2);
                for (int32_t x = b[0]; x <= b[2]; ++x) *at++ = v;
            }
        }
    }
}
static __attribute__((noinline)) void pa_under(const int32_t *px, const int32_t *py, uint32_t n, int32_t base,
                                               uint16_t color, uint32_t what)
{
    int16_t lo[PA_GRAPH_COLS], hi[PA_GRAPH_COLS];
    int32_t col0 = px[0] >> 9, cols = (px[n - 1u] >> 9) - col0 + 1;
    if (cols <= 0 || cols > PA_GRAPH_COLS) return;
    pa_profile(px, py, n, color, lo, hi, col0, cols);
    pa_shade(lo, hi, col0, cols, base >> 9, color, what);
}
/* The fill under a curve of one colour, with its soft edge. */
static void pa_fill(const int32_t *px, const int32_t *py, uint32_t n, int32_t base, uint16_t color)
{
    pa_under(px, py, n, base, color, PA_BANDS | PA_SOFT);
}
static __attribute__((noinline)) void pa_graph(const int32_t *px, const int32_t *py, uint32_t n, int32_t base,
                                               uint16_t color, uint16_t wash)
{
    if (wash) pa_fill(px, py, n, base, wash);
    pa_path(px, py, n, color);
}
/* A curve with nothing under it: its soft edge below, then the curve. */
static __attribute__((noinline)) void pa_path_soft(const int32_t *px, const int32_t *py, uint32_t n, uint16_t color)
{
    pa_under(px, py, n, PA_BELOW, color, PA_SOFT);
    pa_path(px, py, n, color);
}
/* The fill under a curve of colour c is graded from that colour (pa_fill). */
static uint16_t pa_wash(uint16_t c) { return c; }
/* A quadratic curve in 17 points. soft: with its soft edge below (pa_path_soft). One routine for both. */
static __attribute__((noinline)) void pa_quadratic_mode(int32_t x0, int32_t y0, int32_t cx, int32_t cy,
                                                        int32_t x1, int32_t y1, uint16_t color, uint32_t soft)
{
    int32_t px[17], py[17];
    for (int32_t i = 0; i <= 16; ++i) {
        int32_t a = 16 - i;
        px[i] = (a * a * x0 + 2 * a * i * cx + i * i * x1) / 256;
        py[i] = (a * a * y0 + 2 * a * i * cy + i * i * y1) / 256;
    }
    if (soft) pa_under(px, py, 17u, PA_BELOW, color, PA_SOFT);
    pa_path(px, py, 17u, color);
}
#define pa_quadratic(x0, y0, cx, cy, x1, y1, color) pa_quadratic_mode((x0), (y0), (cx), (cy), (x1), (y1), (color), 0u)
#define pa_quadratic_soft(x0, y0, cx, cy, x1, y1, color) pa_quadratic_mode((x0), (y0), (cx), (cy), (x1), (y1), (color), 1u)

/* ---- round shapes ----------------------------------------------------------
 * Discs, rings and arcs by cell centres (q4; a cell is 32). The centre goes
 * to the nearest cell corner, so every round shape is symmetric. mode 0
 * disc, 1 ring, 2 the arc from the start vector clockwise to the end vector
 * when that is at most half a turn, 3 when it is more. PA_LIT added: each
 * cell takes the step of the colour its place earns under the light from
 * the upper left (a domed cap, a raised ring). PA_BALL: a disc lit as a
 * ball, in rings round the point the light strikes. */
#define PA_LIT 8u
#define PA_BALL 16u
static int32_t pa_q4(int32_t q8) { return q8 >= 0 ? (q8 + 8) / 16 : -((-q8 + 8) / 16); }
static __attribute__((noinline)) void pa_round(int32_t cxq8, int32_t cyq8, uint32_t rq8, uint32_t wq8,
                                               int32_t sx, int32_t sy, int32_t ex, int32_t ey,
                                               uint32_t mode, uint16_t color)
{
    int32_t cx = ((pa_q4(cxq8) + 16) >> 5) << 5, cy = ((pa_q4(cyq8) + 16) >> 5) << 5;
    int32_t radius = pa_q4((int32_t)rq8), outer = radius, inner = 0;
    uint32_t shape = mode & 7u, lit = mode & (PA_LIT | PA_BALL);
    uint16_t steps[5];
    if (!shape) { if (outer < 24) outer = 24; }
    else {
        int32_t hw = (int32_t)(((wq8 + 8u) / 16u + 31u) / 32u) * 16;
        if (hw < 16) hw = 16;
        outer = radius + hw; inner = radius - hw;
        if (inner < 0) inner = 0;
    }
    for (uint32_t i = 0; i < 5u; ++i) steps[i] = lit ? pa_lit(color, i) : color;
    for (int32_t r = (cy - outer) >> 5; r <= (cy + outer) >> 5; ++r) {
        int32_t py = r * 32 + 16 - cy, c0 = (cx - outer) >> 5, c1 = (cx + outer) >> 5, from = 0, run = 0;
        uint32_t was = 3u;
        for (int32_t c = c0; c <= c1 + 1; ++c) {
            int32_t px = c * 32 + 16 - cx, d2 = px * px + py * py;
            int in = c <= c1 && d2 <= outer * outer && (!inner || d2 >= inner * inner);
            uint32_t step = 3u;
            if (in && shape >= 2u) {
                int32_t a = sx * py - sy * px, b = px * ey - py * ex;
                in = shape == 3u ? (a >= 0 || b >= 0) : (a >= 0 && b >= 0);
            }
            if (in && (mode & PA_BALL)) {             /* rings round the lit point, 0.38 r up and to the left */
                int32_t lx = px + outer * 3 / 8, ly = py + outer * 3 / 8, e2 = (lx * lx + ly * ly) * 64 / (outer * outer + 1);
                step = e2 <= 6 ? 4u : e2 <= 60 ? 3u : e2 <= 122 ? 2u : 1u;        /* (64 d^2 / r^2: 0.3 r, 0.97 r, 1.38 r) */
            } else if (in && lit) {                   /* by how far the cell lies toward the light */
                int32_t l = -(px + py) * 16 / (outer + 1);                     /* -22 .. 22 */
                step = l > 9 ? 4u : l > -6 ? 3u : l > -15 ? 2u : 1u;
            }
            if (run && (!in || step != was)) { pa_cells(from, r, c - 1, r, steps[was]); run = 0; }
            if (in && !run) { from = c; run = 1; was = step; }
        }
    }
}
/* A ball (q8 centre and radius): lit round, with a white glint from 6 px across. */
static __attribute__((noinline)) void pa_sphere(int32_t cx, int32_t cy, uint32_t radius, uint16_t color)
{
    pa_round(cx, cy, radius, 512u, 0, 0, 0, 0, PA_BALL, color);
    if (radius >= 768u) pa_cell(((cx - (int32_t)radius * 3 / 8) >> 9), ((cy - (int32_t)radius * 3 / 8) >> 9), C_WHITE);
}
/* A raised ring one cell thick, lit from the upper left. */
static void pa_ring(int32_t cx, int32_t cy, uint32_t radius, uint16_t color)
{
    pa_round(cx, cy, radius, 512u, 0, 0, 0, 0, 1u | PA_LIT, color);
}
/* A domed cap: a disc lit across. */
static void pa_cap(int32_t cx, int32_t cy, uint32_t radius, uint16_t color)
{
    pa_round(cx, cy, radius, 512u, 0, 0, 0, 0, PA_LIT, color);
}
/* q8 centre and radius. fill: a disc (at least 4 px across); else a ring one cell thick. */
static void pa_circle(int32_t cx, int32_t cy, uint32_t radius, uint16_t color, uint32_t fill)
{
    pa_round(cx, cy, radius, 512u, 0, 0, 0, 0, fill ? 0u : 1u, color);
}
/* bw_arc's arguments (q8 centre and radius, bw_sine phases), one cell thick. */
static __attribute__((noinline)) void pa_arc_mode(int32_t cx, int32_t cy, uint32_t radius, uint32_t start, uint32_t sweep,
                                                  uint16_t color, uint32_t lit)
{
    if (!sweep) return;
    if (sweep >= 65536u) { pa_round(cx, cy, radius, 512u, 0, 0, 0, 0, 1u | lit, color); return; }
    pa_round(cx, cy, radius, 512u, pa_q4(bw_sine(start)), pa_q4(-bw_sine(start + 16384u)),
             pa_q4(bw_sine(start + sweep)), pa_q4(-bw_sine(start + sweep + 16384u)), (sweep > 32768u ? 3u : 2u) | lit, color);
}
static void pa_arc(int32_t cx, int32_t cy, uint32_t radius, uint32_t start, uint32_t sweep, uint16_t color)
{
    pa_arc_mode(cx, cy, radius, start, sweep, color, 0u);
}
/* The same raised and lit from the upper left. */
static void pa_arc_lit(int32_t cx, int32_t cy, uint32_t radius, uint32_t start, uint32_t sweep, uint16_t color)
{
    pa_arc_mode(cx, cy, radius, start, sweep, color, PA_LIT);
}
/* Convex quadrilateral by whole cells (vertices are pixels; each cell row is
 * sampled through its middle). The 1.0a bw_face. */
static __attribute__((noinline)) void pa_face(const int32_t px[4], const int32_t py[4], uint16_t color)
{
    int32_t top = py[0], bottom = py[0];
    for (uint32_t i = 1; i < 4u; ++i) {
        if (py[i] < top) top = py[i];
        if (py[i] > bottom) bottom = py[i];
    }
    for (int32_t y = (top >> 1) << 1; y + 1 < bottom; y += 2) {
        int32_t left = 100000, right = -100000, scan = y * 256 + 256;
        for (uint32_t i = 0; i < 4u; ++i) {
            uint32_t j = (i + 1u) & 3u;
            int32_t a = py[i] * 256, b = py[j] * 256, at;
            if (a == b || !((scan >= a && scan < b) || (scan >= b && scan < a))) continue;
            at = px[i] * 256 + (scan - a) * (px[j] - px[i]) / (py[j] - py[i]);
            if (at < left) left = at;
            if (at > right) right = at;
        }
        if (left <= right) {
            int32_t first = (left + 255) / 512, end = (right + 255) / 512;
            if (end > first) pa_cells(first, y >> 1, end - 1, y >> 1, color);
        }
    }
}

/* ---- shared parts ------------------------------------------------------- */
#define PA_FACE RGB(19, 24, 26)                    /* a knob's face, a socket (1.0a) */
#define PA_WELL RGB(24, 30, 32)                    /* an empty slot */
#define PA_KEY RGB(176, 184, 188)                  /* white keys, plugs, caps */
/* A rule, one cell thick, across pixels x0..x1 at row y. */
static void pa_hline(int32_t x0, int32_t x1, int32_t y, uint16_t color) { pa_cells(x0 >> 1, y >> 1, x1 >> 1, y >> 1, color); }
static void pa_vline(int32_t x, int32_t y0, int32_t y1, uint16_t color) { pa_cells(x >> 1, y0 >> 1, x >> 1, y1 >> 1, color); }
/* Function graphs: the rule, the fill between it and the curve, the curve. */
static __attribute__((noinline)) void bw_graph(const int32_t *px, const int32_t *py, uint32_t n,
                                               int32_t rule_y, uint16_t color)
{
    pa_hline(px[0] >> 8, px[n - 1u] >> 8, rule_y, BR_LINE);
    pa_graph(px, py, n, bw_q8(rule_y), color, pa_wash(color));
}
/* Shared by the parameter graphics: the rule x+8..x+51 at row y. */
static __attribute__((noinline)) void pg_rule(int32_t x, int32_t y)
{
    pa_hline(x + 8, x + 51, y, BR_LINE);
}
/* A lollipop: a stem one cell wide in column x from the floor up to a bevelled head three cells square at
 * top; lit: its upper left cell white. */
static __attribute__((noinline)) void pg_lollipop(int32_t x, int32_t top, int32_t floor, uint16_t c, uint32_t lit)
{
    pa_rect(x, top, 2, floor - top, pa_lit(c, 2u));
    pa_block(x - 2, top - 2, 6, 6, c);
    if (lit) pa_dot(x - 2, top - 2, C_WHITE);
}
/* A domed cap (q8 centre and radius): three discs stepped toward the light. */
static __attribute__((noinline)) void pa_dome(int32_t cx, int32_t cy, uint32_t r, uint16_t shade, uint16_t face, uint16_t light)
{
    pa_circle(cx, cy, r, shade, 1u);
    if (r > 1280u) pa_circle(cx - 512, cy - 512, r - 768u, face, 1u);
    if (r > 2304u) pa_circle(cx - 1024, cy - 1024, r - 1792u, light, 1u);
}
/* A knob: a domed cap whose rim catches the light, a pointer with its shadow, and the value as a raised arc
 * in a groove. */
static void bw_pot(int32_t x, int32_t y, uint32_t s, uint32_t q)
{
    int32_t cx = bw_q8(x) + (int32_t)s * 128, cy = bw_q8(y) + (int32_t)s * 128, ax, ay, bx, by;
    uint32_t radius = s * 95u, start = 40960u, sweep = q * 49152u / 127u;
    pa_dome(cx, cy, s * 66u, RGB(13, 16, 17), RGB(34, 40, 43), RGB(56, 65, 69));
    pa_arc(cx, cy, s * 62u, 47104u, 18432u, RGB(110, 121, 126));
    pa_arc(cx, cy, radius, start, 49152u, RGB(36, 42, 44));
    pa_arc_lit(cx, cy, radius, start, sweep, BR_ACC);
    bw_point(cx + 512, cy + 512, s * 24u, start + sweep, &ax, &ay);
    bw_point(cx + 512, cy + 512, s * 57u, start + sweep, &bx, &by);
    pa_qline(ax, ay, bx, by, RGB(4, 5, 5));
    bw_point(cx, cy, s * 24u, start + sweep, &ax, &ay);
    bw_point(cx, cy, s * 57u, start + sweep, &bx, &by);
    pa_qline(ax, ay, bx, by, C_WHITE);
}

/* Compressor source: an off symbol, the four track colours for ALL, or one track's own badge. */
static void bw_comp_source(int32_t x, int32_t y, uint32_t s, uint32_t source)
{
    int32_t cx = x + (int32_t)s / 2, cy = y + (int32_t)s / 2;
    if (source == BR_COMP_OFF) {
        pa_circle(bw_q8(cx), bw_q8(cy), 10u * 256u, RGB(16, 19, 20), 1u);      /* an empty socket */
        pa_ring(bw_q8(cx), bw_q8(cy), 11u * 256u, BR_DIM);
        pa_line(cx - 8, cy + 6, cx + 6, cy - 8, BR_DIM);
    } else if (source == BR_COMP_ALL) {
        int32_t x0 = (cx - 14) & ~1, y0 = (cy - 10) & ~1;
        pa_block(x0, y0, 12, 8, br_track_color(0u));
        pa_block(x0 + 16, y0, 12, 8, br_track_color(1u));
        pa_block(x0, y0 + 12, 12, 8, br_track_color(2u));
        pa_block(x0 + 16, y0 + 12, 12, 8, br_track_color(BR_DRUM_PART));
    } else {
        br_track_badge((cx - 15) & ~1, (cy - 10) & ~1,
                       source >= BR_COMP_DRUM_1 ? BR_DRUM_PART : source - BR_COMP_TRACK_1, 0u);
    }
}

/* phase 0 is stopped; 1-16 are quantized positions within the beat. The ticker swings: a mark. */
static void bw_bpm(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t phase)
{
    int32_t cx = x + (int32_t)s / 2, cy = y + (int32_t)s / 2;
    int32_t top = cy - (int32_t)s / 5, base = cy + (int32_t)s / 5, half = (int32_t)s * 2 / 15, ticker = 0;
    const uint32_t start = 38229u, sweep = 54613u;            /* 7 o'clock to 5 o'clock */
    if (cv_h) {                         /* (an empty strip only asks where the ticker is: br_anim_marks) */
        int32_t lx[4] = {cx - half, cx - 4, cx, cx}, ly[4] = {base + 2, top, top, base + 2};
        int32_t rx[4] = {cx, cx + 4, cx + half, cx}, ry[4] = {top, top, base + 2, base + 2};
        pa_arc(bw_q8(cx), bw_q8(cy), s * 95u, start, sweep, RGB(36, 42, 44));
        pa_arc_lit(bw_q8(cx), bw_q8(cy), s * 95u, start, q * sweep / 127u, BR_ACC);
        pa_face(lx, ly, bw_tone(BR_ACC, 120u));               /* the case: its left face lit, its right in shade */
        pa_face(rx, ry, bw_tone(BR_ACC, 58u));
        pa_line(cx - half, base, cx + half - 2, base, bw_tone(BR_ACC, 150u));
        pa_line(cx + 2, top, cx + half - 2, base, bw_tone(BR_ACC, 190u));
        pa_line(cx - half, base, cx - 4, top, hd_lighten(BR_ACC, 70u));
        pa_line(cx - 4, top, cx + 2, top, hd_lighten(BR_ACC, 120u));
    }
    if (phase) {
        uint32_t encoded = phase - 1u;
        ticker = br_metronome_swing((encoded & 15u) * 8u, encoded >> 4) * 4 / 32;
    }
    BW_MARK(pa_line(cx - 1, base - 4, cx - 1 + ticker, top + 4, C_WHITE);
            pa_rect(((cx - 1 + ticker / 2) & ~1) - 2, cy - 6, 6, 4, C_WHITE));
}

static void bw_fader(int32_t x, int32_t y, uint32_t s, uint32_t q)
{
    int32_t cx = (x + (int32_t)s / 2) & ~1, top = y + (int32_t)s / 6, bottom = y + (int32_t)s * 5 / 6;
    int32_t handle = bottom - ((int32_t)q * (bottom - top) + 63) / 127;
    pa_vline(cx - 2, top, bottom, RGB(26, 31, 33));
    pa_vline(cx, top, bottom, RGB(74, 84, 88));
    if (q) pa_vline(cx - 2, handle, bottom, BR_ACC);
    for (int32_t i = 0; i <= 2; ++i) pa_rect(cx - (int32_t)s / 5 - 2, top + i * (bottom - top) / 2, 4, 2, BR_LINE);
    pa_block(cx - (int32_t)s / 7 - 1, handle - 2, 2 * ((int32_t)s / 7) + 2, 6, PA_KEY);
}

/* A switch and a reservoir: no control shows them today (1.0a drawings). */
static void bw_toggle(int32_t x, int32_t y, uint32_t s, uint32_t q)
{
    int32_t radius = (int32_t)s / 6, cy = y + (int32_t)s / 2;
    int32_t left = x + (int32_t)s / 4, right = x + (int32_t)s * 3 / 4, cx = left + (int32_t)q * (right - left) / 127;
    pa_blob(left - radius, cy - radius, right - left + 2 * radius, 2 * radius, q ? bw_tone(BR_ACC, 170u) : BR_LINE);
    pa_circle(bw_q8(cx), bw_q8(cy), (uint32_t)(radius > 2 ? radius - 2 : 1) * 256u, C_WHITE, 1u);
}
static void bw_amount(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t phase)
{
    int32_t cx = x + (int32_t)s / 2, hw = ((int32_t)s / 6 + 2) & ~1;
    int32_t top = (y + (int32_t)s / 6) & ~1, bottom = (y + (int32_t)s * 5 / 6) & ~1;
    int32_t in_left = cx - hw + 4, in_w = 2 * hw - 8, in_bottom = bottom - 4;
    int32_t fill = ((int32_t)q * (in_bottom - top - 4) / 127) & ~1;
    pa_frame(cx - hw, top, 2 * hw, bottom - top, BR_LINE);
    if (fill && in_w > 0) pa_rect(in_left, in_bottom - fill, in_w, fill, BR_ACC);
    for (int32_t i = 1; i < 4; ++i) {
        int32_t mark = (bottom - (bottom - top) * i / 4) & ~1;
        pa_rect(cx - hw - 4, mark, 4, 2, BR_DIM);
        pa_rect(cx + hw, mark, 4, 2, BR_DIM);
    }
    if (phase && q && fill > 2 && in_w > 0)
        BW_MARK(pa_rect(in_left, (in_bottom - 2 - (int32_t)(phase & 31u) * (fill - 2) / 31) & ~1, in_w, 2, C_WHITE));
}

/* The CPU monitor switch (cyan when on, grey when off); 2: red; 3: the page's accent (KEY TRACK). */
static void bw_monitor(int32_t x, int32_t y, uint32_t s, uint32_t on)
{
    int32_t left = (x + (int32_t)s / 2 - 17) & ~1, top = (y + (int32_t)s / 2 - 8) & ~1;
    pa_rect(left, top, 34, 16, RGB(15, 18, 19));                         /* the slot, with its lit lip */
    pa_hline(left, left + 33, top + 14, RGB(66, 75, 79));
    pa_block(left, top, on ? 26 : 6, 14, on == 2u ? RGB(240, 60, 48) : on == 3u ? BR_ACC : on ? RGB(0, 200, 230) : RGB(70, 80, 84));
}

/* SIZE: one isometric cube whose footprint grows with the control: its lid lit, its two sides falling into
 * shade toward the floor, its near edges catching the light, and its shadow on the floor beside it. */
static void bw_reverb(int32_t x, int32_t y, uint32_t s, uint32_t q)
{
    int32_t cx = x + (int32_t)s / 2, cy = y + (int32_t)s / 2;
    int32_t min_radius = (int32_t)s * 15 / 100, max_radius = (int32_t)s * 35 / 100;
    int32_t radius, h, d, fx[4], fy[4];
    if (min_radius < 2) min_radius = 2;
    if (max_radius < min_radius) max_radius = min_radius;
    radius = min_radius + (int32_t)q * (max_radius - min_radius) / 127;
    h = radius / 2; d = radius * 3 / 8;
    fx[0] = cx + d; fy[0] = cy + 2; fx[1] = cx - radius + d; fy[1] = cy + h + 2;       /* the shadow */
    fx[2] = cx + d; fy[2] = cy + radius + 2; fx[3] = cx + radius + d; fy[3] = cy + h + 2;
    pa_face(fx, fy, bw_tone(BR_ACC, 36u));
    fx[0] = cx; fy[0] = cy - radius; fx[1] = cx - radius; fy[1] = cy - h;               /* the lid */
    fx[2] = cx; fy[2] = cy; fx[3] = cx + radius; fy[3] = cy - h;
    pa_face(fx, fy, hd_lighten(BR_ACC, 34u));
    for (int32_t side = 0; side < 2; ++side) {                                          /* the left side, the right */
        int32_t ox = side ? cx + radius : cx - radius;
        for (int32_t band = 0; band < 2; ++band) {
            int32_t drop = band * h;
            fx[0] = ox; fy[0] = cy - h + drop; fx[1] = cx; fy[1] = cy + drop;
            fx[2] = cx; fy[2] = cy + radius; fx[3] = ox; fy[3] = cy + h;
            pa_face(fx, fy, bw_tone(BR_ACC, side ? (band ? 60u : 88u) : (band ? 118u : 156u)));
        }
    }
    pa_line(cx - radius, cy - h, cx - radius, cy + h, BR_ACC);
    pa_line(cx - radius, cy + h, cx, cy + radius, bw_tone(BR_ACC, 110u));
    pa_line(cx + radius, cy - h, cx + radius, cy + h, bw_tone(BR_ACC, 120u));
    pa_line(cx + radius, cy + h, cx, cy + radius, bw_tone(BR_ACC, 70u));
    pa_line(cx, cy - radius, cx - radius, cy - h, hd_lighten(BR_ACC, 90u));
    pa_line(cx, cy - radius, cx + radius, cy - h, hd_lighten(BR_ACC, 90u));
    pa_line(cx - radius, cy - h, cx, cy, C_WHITE);
    pa_line(cx + radius, cy - h, cx, cy, hd_lighten(BR_ACC, 150u));
    pa_line(cx, cy, cx, cy + radius, hd_lighten(BR_ACC, 110u));
}

/* Animation phase (0..127) as drawn; the card hash uses the same value. */
static uint32_t bw_phase_step(uint32_t kind, uint32_t phase)
{
    (void)kind;
    return phase;
}
/* A note value as a glyph: head (open for halves and longer), stem, flags, a dot, a 3 for triplets. */
static void bw_delay(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t phase, uint32_t note_index)
{
    int32_t cx = bw_q8(x) + (int32_t)s * 128, cy = bw_q8(y) + (int32_t)s * 128;
    uint32_t maxr = s * 103u, base = s * 28u;
    int32_t head_x = (x + (int32_t)s / 2 - (int32_t)s / 20) & ~1, head_y = (y + (int32_t)s * 3 / 5) & ~1;
    int32_t stem_top = (y + (int32_t)s / 6) & ~1, stem_x = head_x + 4;
    static const char *const label[16] = {
        "1/32T", "1/32", "1/16T", "1/32D", "1/16", "1/8T", "1/16D", "1/8",
        "1/4T", "1/8D", "1/4", "1/2T", "1/4D", "1/2", "1/2D", "1 BAR"
    };
    static const uint8_t glyph[16] = {
        3u, 3u, 2u, 3u | 4u, 2u, 1u, 2u | 4u, 1u,
        0u, 1u | 4u, 0u, 8u, 4u, 8u, 8u | 4u, 8u
    };
    uint32_t flags, open, triplet;
    note_index = note_index < 16u ? note_index : 15u;
    flags = glyph[note_index] & 3u;
    open = glyph[note_index] >> 3;
    triplet = note_index == 0u || note_index == 2u || note_index == 5u || note_index == 8u || note_index == 11u;
    phase = bw_phase_step(BR_WIDGET_DELAY, phase);
    for (int32_t i = 2; i >= 0; --i) {                /* three echoes spread from the note and fade */
        uint32_t at = (phase + (uint32_t)i * 43u) & 127u;
        uint32_t shade = (255u - at * 160u / 127u) * (100u + q) / 227u;
        pa_circle(cx, cy, base + at * (maxr - base) / 127u, bw_tone(BR_ACC, shade), 0u);
    }
    if (s >= 48u) {
        if (open) pa_blob_frame(head_x - 4, head_y - 4, 10, 8, C_WHITE);
        else pa_blob(head_x - 4, head_y - 4, 10, 8, C_WHITE);
    } else pa_rect(head_x - 2, head_y - 2, 4, 4, C_WHITE);
    if (note_index != 15u) pa_vline(stem_x, stem_top, head_y - 1, C_WHITE);
    for (uint32_t f = 0; f < flags; ++f)
        pa_line(stem_x + 2, stem_top + (int32_t)f * 4, stem_x + 6, stem_top + (int32_t)f * 4 + 4, C_WHITE);
    if (triplet && s >= 48u) br_widget_text(stem_x + 6, stem_top - 8, "3", C_WHITE);
    if (glyph[note_index] & 4u) pa_dot(head_x + 8, head_y, C_WHITE);
    if (s >= 48u) {
        int32_t width = br_widget_text_width(label[note_index]);
        br_widget_text(x + ((int32_t)s - width) / 2, y + (int32_t)s * 3 / 4, label[note_index], C_WHITE);
    }
}

/* OSC MIX: two interwoven strands converge at the output, each a cord with a lit top and a shaded underside.
 * Their relative brightness follows the mix; the brighter one is drawn over the other at each crossing. The
 * two fill mirrored cells about the picture's axis (the upper cord one cell further out, so that its
 * underside mirrors the lower one's top). The knob places the glints. Still: no phase, nothing marked. */
static int32_t bw_mix_wave(uint32_t column, uint32_t columns, uint32_t mix)
{
    return bw_sine(16384u + column * 81920u / columns + mix * 64u);
}
static void bw_mix(int32_t x, int32_t y, uint32_t s, uint32_t q)
{
    int32_t left = (x + (int32_t)s / 6) & ~1, right = (x + (int32_t)s * 5 / 6) & ~1;
    int32_t mid = ((y + (int32_t)s / 2) & ~1) / 2, columns = (right - left) / 2, amplitude = (int32_t)s / 12;
    uint32_t tone[2];
    tone[0] = 90u + q * 165u / 127u; tone[1] = 90u + (127u - q) * 165u / 127u;      /* the upper strand, the lower */
    if (columns < 1) columns = 1;
    if (amplitude < 1) amplitude = 1;
    for (uint32_t pass = 0; pass < 2u; ++pass) {              /* the dimmer strand first */
        uint32_t strand = (q >= 64u) ? 1u - pass : pass;
        uint16_t top = bw_tone(hd_lighten(BR_ACC, 84u), tone[strand]), under = bw_tone(BR_ACC, tone[strand] * 9u / 16u);
        for (uint32_t layer = 0; layer < 2u; ++layer) {       /* its underside, its top */
            int32_t previous = 0;
            for (int32_t i = 0; i <= columns; ++i) {
                int32_t offset = bw_mix_wave((uint32_t)i, (uint32_t)columns, q) * amplitude * (columns - i) / (16384 * columns);
                int32_t row = strand ? mid + offset : mid - 1 - offset, from = i ? previous : row, c = left / 2 + i;
                int32_t lo = from < row ? from : row, hi = from > row ? from : row;
                if (!layer) pa_cells(c, lo + 1, c, hi + 1, under);
                else pa_cells(c, lo, c, hi, top);
                previous = row;
            }
        }
    }
    if (columns > 3) {
        for (uint32_t spark = 0; spark < (s >= 48u ? 3u : 2u); ++spark) {
            int32_t i = 2 + (int32_t)((q + spark * 7u) % (uint32_t)(columns - 2));
            int32_t offset = bw_mix_wave((uint32_t)i, (uint32_t)columns, q) * amplitude * (columns - i) / (16384 * columns);
            uint32_t twinkle = (q + spark * 3u) & 7u;
            uint16_t color = bw_tone(C_WHITE, twinkle == 0u ? 255u : (twinkle == 1u || twinkle == 7u) ? 215u : 170u);
            pa_cell(left / 2 + i, mid - 1 - offset, color);
            pa_cell(left / 2 + i, mid + offset, color);
        }
    }
}

/* A labeled stereo rail: a groove, the amount lit along it from the centre, and a bevelled puck. */
static void bw_pan_rail(int32_t x, int32_t y, uint32_t s, uint32_t q, uint16_t color)
{
    int32_t left = (x + (int32_t)s / 5) & ~1, right = (x + (int32_t)s * 4 / 5) & ~1;
    int32_t center = (x + (int32_t)s / 2) & ~1, cy = (y + (int32_t)s / 2) & ~1;
    int32_t puck = (left + ((int32_t)q * (right - left) + 63) / 127) & ~1;
    br_widget_text(br_widget_text_recentre(left - 2, "L", 1), y + (int32_t)s / 5, "L", BR_DIM);
    br_widget_text(br_widget_text_recentre(right - 2, "R", 1), y + (int32_t)s / 5, "R", BR_DIM);
    pa_groove(left - 2, right + 1, cy);
    pa_rect(center - 2, cy - 8, 2, 20, RGB(96, 106, 110));       /* the centre mark, two cells wide: neither side looks favoured */
    pa_rect(center, cy - 8, 2, 20, BR_DIM);
    if (puck < center) { pa_hline(puck, center - 1, cy, pa_lit(color, 4u)); pa_hline(puck, center - 1, cy + 2, pa_lit(color, 2u)); }
    else if (puck > center) { pa_hline(center, puck - 1, cy, pa_lit(color, 4u)); pa_hline(center, puck - 1, cy + 2, pa_lit(color, 2u)); }
    pa_block(puck - 4, cy - 6, 8, 16, color);
    pa_block(puck - 2, cy - 4, 4, 12, C_WHITE);
}
static void bw_track_pan(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t track)
{
    bw_pan_rail(x, y, s, q, br_track_color(track));
}

static void bw_heat(int32_t x, int32_t y, uint32_t s, uint32_t type, uint32_t phase)
{
    int32_t left = (x + (int32_t)s / 5) & ~1, right = (x + (int32_t)s * 4 / 5) & ~1;
    int32_t cx = x + (int32_t)s / 2, cy = (y + (int32_t)s / 2) & ~1, px[11], py[11];
    if (type == BR_HEAT_BIT) {
        /* BIT: the staircase over its fill, the step now sounding lit white (a mark). */
        for (int32_t i = 0; i < 4; ++i) {
            px[2 * i] = bw_q8(left + (right - left) * i / 4);
            px[2 * i + 1] = bw_q8(left + (right - left) * (i + 1) / 4);
            py[2 * i] = py[2 * i + 1] = bw_q8(cy - 12 + i * 8);
        }
        pa_graph(px, py, 8u, bw_q8(cy + 18), BR_ACC, pa_wash(BR_ACC));
        phase /= 32u;
        BW_MARK(pa_hline(px[2 * phase] >> 8, (px[2 * phase + 1] >> 8) + 1, cy - 12 + (int32_t)phase * 8, C_WHITE));
    } else if (type == BR_HEAT_SAT) {
        /* SAT: the soft-clipped curve between two limit rails. */
        pa_groove(left, right + 1, cy - 18);
        pa_groove(left, right + 1, cy + 14);
        pa_quadratic_soft(bw_q8(left), bw_q8(cy + 12), bw_q8(left + 12), bw_q8(cy + 12), bw_q8(cx), bw_q8(cy), BR_ACC);
        pa_quadratic_soft(bw_q8(cx), bw_q8(cy), bw_q8(right - 12), bw_q8(cy - 12), bw_q8(right), bw_q8(cy - 12), C_WHITE);
    } else {
        /* WOW: a tape reel above a slowly wandering pitch ribbon (a mark). */
        int32_t sy = y + (int32_t)s / 3;
        pa_dome(bw_q8(cx), bw_q8(sy), 7u * 256u, RGB(13, 16, 17), RGB(34, 40, 43), RGB(34, 40, 43));
        pa_ring(bw_q8(cx), bw_q8(sy), 7u * 256u, BR_ACC);
        pa_sphere(bw_q8(cx), bw_q8(sy), 2u * 256u, C_WHITE);
        for (int32_t i = 0; i <= 10; ++i) {
            px[i] = bw_q8(left) + i * (right - left) * 256 / 10;
            py[i] = bw_q8(cy + 10) + bw_sine((uint32_t)(i * 5500 + (int32_t)phase * 512)) / 16;
        }
        BW_MARK(pa_path_soft(px, py, 11u, BR_ACC));
    }
}

static void bw_timbre(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t phase);
/* The MORPH gem in miniature, over the MOD DEPTH rail: seven cells by nine, drawn cell by cell: four facets
 * about its front edge and its girdle, lit along its upper edges. A short beam comes in; three rays leave and
 * open with the depth (one beam at none), over a dim cone. A glint runs out along one ray at a time (a mark). */
static void bw_color_small(int32_t x, int32_t y, uint32_t m, uint32_t phase)
{
    static const uint8_t half[5] = {3, 2, 2, 1, 0};                      /* half the width, by rows from the girdle */
    int32_t gc = (x >> 1) + 13, gr = (y >> 1) + 5, open = (int32_t)m * 4 / 128, from = gc + 4, to = gc + 10;
    uint16_t highlight = bw_highlight(0u), glint = bw_highlight(1u);
    uint16_t ray[3] = {glint, hd_mix(BR_ACC, highlight, 110u), bw_tone(BR_ACC, 170u)};
    pa_cells(gc - 7, gr, gc - 6, gr, bw_tone(highlight, 96u));           /* the beam in */
    pa_cells(gc - 5, gr, gc - 4, gr, bw_tone(highlight, 190u));
    if (open > 1) {
        int32_t fx[4] = {from * 2, to * 2 + 2, to * 2 + 2, from * 2}, fy[4] = {gr * 2 + 1, (gr - open) * 2, (gr + open) * 2 + 2, gr * 2 + 1};
        pa_face(fx, fy, bw_tone(BR_ACC, 34u));
    }
    for (int32_t i = 3; i-- > 0;) {                                      /* the rays out: the middle one over the others */
        int32_t k = i == 0 ? 1 : i == 1 ? 2 : 0;
        pa_line(from * 2, gr * 2, to * 2, (gr + (k - 1) * open) * 2, ray[k]);
    }
    if (phase) {
        int32_t t = (int32_t)((phase * 4u) & 127u), k = (int32_t)((phase >> 5) % 3u) - 1;
        BW_MARK(pa_cell(from + (to - from) * t / 127, gr + k * open * t / 127, C_WHITE));
    }
    for (int32_t d = -4; d <= 4; ++d) {
        int32_t h = half[d < 0 ? -d : d], r = gr + d;
        if (h) {
            pa_cells(gc - h, r, gc - 1, r, bw_tone(BR_ACC, d < 0 ? 146u : d ? 80u : 104u));
            pa_cells(gc + 1, r, gc + h, r, d < 0 ? hd_lighten(BR_ACC, 44u) : d ? bw_tone(BR_ACC, 176u) : hd_mix(BR_ACC, highlight, 96u));
            if (d < 0) { pa_cell(gc - h, r, highlight); pa_cell(gc + h, r, glint); }   /* its lit upper edges */
        }
        pa_cell(gc, r, d < 0 ? glint : d ? bw_tone(BR_ACC, 226u) : C_WHITE);            /* the front edge */
    }
}
/* MOD DEPTH: a rail with the amount lit from its centre and a puck; above it the target's own HOME picture
 * in miniature (TIMBRE ribbon, MORPH prism, HARMONICS bars; PITCH a note with a vibrato tail), worked
 * harder as the depth grows either way. */
static void bw_mod_atten(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t kind, uint32_t phase)
{
    int32_t cx = (x + (int32_t)s / 2) & ~1, cy = (y + (int32_t)s / 2) & ~1;
    int32_t marker = (cx + ((int32_t)q - 64) * (int32_t)s / 190) & ~1;
    uint32_t m = (q > 64u ? q - 64u : 64u - q) * 2u;                 /* 0..128 */
    pa_groove(x + 8, x + (int32_t)s - 9, cy);
    pa_vline(cx, cy - 8, cy + 11, BR_DIM);
    if (marker < cx) { pa_hline(marker, cx - 1, cy, pa_lit(BR_ACC, 4u)); pa_hline(marker, cx - 1, cy + 2, pa_lit(BR_ACC, 2u)); }
    else if (marker > cx) { pa_hline(cx + 2, marker + 1, cy, pa_lit(BR_ACC, 4u)); pa_hline(cx + 2, marker + 1, cy + 2, pa_lit(BR_ACC, 2u)); }
    pa_sphere(bw_q8(marker + 2), bw_q8(cy + 2), 6u * 256u, C_WHITE);
    if (!kind) bw_timbre(x + 19, y, 22u, m, phase);
    else if (kind == 2u) bw_color_small(x, y, m, phase);
    else if (kind == 1u) {
        for (int32_t i = 0; i < 5; ++i) {
            int32_t height = (4 + (int32_t)((m + 24u) * (uint32_t)(5 - i) / 60u)) & ~1;
            pa_rect(x + 20 + i * 4, y + 18 - height, 2, height, i ? bw_tone(BR_ACC, 180u) : BR_ACC);
        }
    } else {
        int32_t px[13], py[13], a = 128 + (int32_t)m * 7;              /* 0.5 .. 4 px, q8 */
        for (int32_t i = 0; i < 13; ++i) {
            px[i] = bw_q8(x + 30 + i);
            py[i] = bw_q8(y + 11) + a * bw_sine((uint32_t)i * 16384u + phase * 4096u) / 16384;
        }
        BW_MARK(pa_path(px, py, 13u, bw_tone(BR_ACC, 180u)));
        pa_blob(x + 20, y + 8, 10, 6, BR_ACC);
    }
    if (phase && q != 64u)
        BW_MARK(pa_dot(marker + ((int32_t)(phase & 7u) - 4) * (q < 64u ? -2 : 2), cy + 14, BR_ACC));
}

/* An envelope: the four stages as one curve over its fill. As a control's picture (w 60) the stage in
 * question is lit and the others dim (stage 4: all lit); as the ENV page's chart (wider) the focused stage is
 * white. */
static void bw_adsr_graph(int32_t x, int32_t y, uint32_t w, uint32_t h, const uint32_t env[4], uint32_t stage)
{
    int32_t left = x + 5, right = x + (int32_t)w - 5, top = y + 7, base = y + (int32_t)h - 7;
    int32_t p[5], py[5], a, d, release, vx[BW_PATH_MAX], vy[BW_PATH_MAX];
    uint32_t expanded = w > 64u, n = 0, from[5];
    if (!env) return;
    a = 3 + (int32_t)bw_clamp(env[0], 127u) * ((int32_t)w / 4 - 3) / 127;
    d = 3 + (int32_t)bw_clamp(env[1], 127u) * ((int32_t)w / 5 - 3) / 127;
    release = 3 + (int32_t)bw_clamp(env[3], 127u) * ((int32_t)w / 4 - 3) / 127;
    p[0] = left; p[1] = left + a; p[2] = p[1] + d; p[3] = right - release; p[4] = right;
    if (p[2] > p[3]) { p[2] = (p[1] + right) / 2; p[3] = (p[2] + right) / 2; }
    py[0] = base; py[1] = top; py[2] = base - (int32_t)bw_clamp(env[2], 127u) * (base - top) / 127;
    py[3] = py[2]; py[4] = base;
    for (uint32_t i = 0; i < 4u; ++i) {             /* decay and release bend (12 steps each) */
        int32_t x0 = bw_q8(p[i]), y0 = bw_q8(py[i]), x1 = bw_q8(p[i + 1u]), y1 = bw_q8(py[i + 1u]);
        from[i] = n;
        if (i == 1u || i == 3u) {
            int32_t cx = bw_q8((p[i] + p[i + 1u]) / 2);
            for (int32_t k = 0; k < 12; ++k) {
                int32_t u = 12 - k;
                vx[n] = (u * u * x0 + 2 * u * k * cx + k * k * x1) / 144;
                vy[n++] = (u * u * y0 + 2 * u * k * y1 + k * k * y1) / 144;
            }
        } else { vx[n] = x0; vy[n++] = y0; }
    }
    from[4] = n; vx[n] = bw_q8(right); vy[n++] = bw_q8(base);
    if (!expanded) pa_hline(left, right, base, BR_LINE);
    pa_under(vx, vy, n, bw_q8(base), BR_ACC, PA_BANDS | (expanded ? PA_GLOW : 0u));
    for (uint32_t pass = 0; pass < 4u; ++pass)      /* every stage's soft edge, then the stages: the lit one last, over its neighbours' ends */
        for (uint32_t i = 0; i < 4u; ++i) {
            uint32_t lit = expanded ? i == stage : (stage >= 4u || i == stage);
            uint16_t color = expanded ? (lit ? C_WHITE : BR_ACC) : lit ? BR_ACC : BR_DIM;
            if (lit != (pass & 1u)) continue;
            if (pass < 2u) pa_under(vx + from[i], vy + from[i], from[i + 1u] - from[i] + 1u, bw_q8(base), color, PA_SOFT);
            else pa_path(vx + from[i], vy + from[i], from[i + 1u] - from[i] + 1u, color);
        }
}
static void bw_adsr(int32_t x, int32_t y, uint32_t s, const uint32_t env[4], uint32_t stage)
{
    bw_adsr_graph(x, y, s, s, env, stage);
}

/* Three beamed notes: the middle onset moves later as swing increases. */
static void bw_swing(int32_t x, int32_t y, uint32_t s, uint32_t q)
{
    int32_t left = (x + (int32_t)s / 5) & ~1, right = (x + (int32_t)s * 4 / 5) & ~1;
    int32_t middle = ((left + right) / 2 + (int32_t)(q * s / (127u * 8u))) & ~1;
    int32_t beam = (y + (int32_t)s / 4) & ~1, bottom = (y + (int32_t)s * 3 / 4) & ~1;
    int32_t stems[3] = {left, middle, right};
    for (uint32_t i = 0; i < 3u; ++i) pa_rect(stems[i], beam, 2, bottom - beam, BR_ACC);
    pa_rect(left, beam, right - left + 2, 2, pa_lit(BR_ACC, 4u));
    pa_rect(left, beam + 2, right - left + 2, 2, pa_lit(BR_ACC, 2u));
    pa_rect(left, beam + 6, right - left + 2, 2, BR_ACC);
    for (uint32_t i = 0; i < 3u; ++i) {
        pa_blob(stems[i] - 8, bottom - 4, 10, 8, BR_ACC);
    }
}

/* A centred, widening gate pulse: width is the hit's duration. The bars stand on a floor that the pulse
 * lights, each with a lit cap, and show dimmer in it below. */
static void bw_gate(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t open)
{
    static const uint8_t heights[12] = {14, 8, 18, 10, 16, 6, 14, 8, 12, 6, 8, 6};
    int32_t center = ((x + (int32_t)s / 2) & ~1) / 2, floor = ((y + (int32_t)s / 2) & ~1) / 2;      /* cells */
    uint32_t amount = open ? 127u : bw_clamp(q, 127u);
    uint32_t maximum = (s > 12u ? (s - 12u) / 4u : 1u), half = 1u + (maximum - 1u) * amount / 127u;
    pa_cells((x + 6) / 2, floor, (x + (int32_t)s - 7) / 2, floor, BR_LINE);
    pa_cells(center - (int32_t)half, floor, center + (int32_t)half - 1, floor, bw_tone(BR_ACC, 60u + amount / 3u));
    for (uint32_t i = 0u; i < half; ++i) {
        uint32_t edge = half - 1u - i, motion = (amount >> 4) % 12u;
        int32_t up = (heights[(i + motion) % 12u] + 2) / 4;
        uint32_t tone = edge == 0u ? 110u : edge == 1u ? 165u : (i & 1u) ? 155u : 215u;
        uint16_t color = bw_tone(BR_ACC, tone + amount * 20u / 127u);
        uint16_t cap = (!i || ((i + motion) % 3u == 0u && edge > 0u)) ? bw_highlight(i == 0u) : pa_lit(color, 4u);
        for (int32_t side = 0; side < 2; ++side) {
            int32_t c = side ? center + (int32_t)i : center - 1 - (int32_t)i;
            pa_cells(c, floor - up, c, floor - 1, color);
            pa_cell(c, floor - up, cap);
            if (up > 1) pa_cells(c, floor + 1, c, floor + up - 1, bw_tone(color, 92u));
            pa_cell(c, floor + up - (up > 1), bw_tone(color, 44u));
        }
    }
}

/* The filter's response about its knee: d is the distance from the cutoff in sixteenths of a step (the HD
 * pictures' d / (|d| + 5), kept finer so the curve's steps come out even). 0 .. 49152. */
static int32_t pa_knee(int32_t d)
{
    return d * 24576 / ((d < 0 ? -d : d) + 80) + 24576;
}
static void bw_filter(int32_t x, int32_t y, uint32_t s, uint32_t q)
{
    int32_t left = bw_q8(x + 5), right = bw_q8(x + (int32_t)s - 5);
    int32_t top = bw_q8(y + 9), base = bw_q8(y + (int32_t)s - 7), px[33], py[33];
    int32_t cutoff = q < 63u ? (int32_t)q * 127 / 62 : ((int32_t)q - 65) * 127 / 62;
    for (int32_t i = 0; i <= 32; ++i) {
        int32_t ny;
        if (q == 63u || q == 64u) ny = top;
        else {
            int32_t level = pa_knee(i * 127 / 2 - cutoff * 16);          /* 0 .. 49152 */
            if (q < 63u) level = 49152 - level;
            ny = base - level / 64 * ((base - top) / 64) / 12;
        }
        px[i] = left + i * (right - left) / 32; py[i] = ny;
    }
    bw_graph(px, py, 33u, y + (int32_t)s - 7, BR_ACC);
}

/* Fixed selector illustrations use the same response equation as the HOME
 * filter graph. Resonance adds only a peak at the same cutoff. */
static void bw_filter_target(int32_t x, int32_t y, uint32_t s, uint32_t resonance)
{
    int32_t left = bw_q8(x + 5), right = bw_q8(x + (int32_t)s - 5);
    int32_t top = bw_q8(y + 9), base = bw_q8(y + (int32_t)s - 7), px[33], py[33];
    const int32_t cutoff = 35 * 127 / 62;
    for (int32_t i = 0; i <= 32; ++i) {
        int32_t distance = i * 127 / 2 - cutoff * 16, magnitude = (distance < 0 ? -distance : distance) / 16;
        int32_t level = (49152 - pa_knee(distance)) * 90 / 127;          /* of 49152 */
        if (resonance) level += 32 * 387 / (1 + magnitude * magnitude / 90);
        if (level > 49152) level = 49152;
        px[i] = left + i * (right - left) / 32; py[i] = base - level / 64 * ((base - top) / 64) / 12;
    }
    bw_graph(px, py, 33u, y + (int32_t)s - 7, BR_ACC);
}

/* An oscillator's shape as a scope trace; it scrolls with the phase (a mark). */
static void bw_wave(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant, uint32_t phase)
{
    /* The cycle is a multiple of four cells wide and starts on a cell's edge, and the zero line runs through
     * the middle of the rule's row: at rest the half cycles mirror each other across and up and down. */
    int32_t left = ((x + 6) & ~1) * 256, right = left + (((int32_t)s - 12) & ~7) * 256 - 1;
    int32_t mid = ((y + (int32_t)s / 2) & ~1) * 256 + 256;
    int32_t amp = (int32_t)(q * s * 80u / 127u), px[33], py[33];
    uint32_t n = 0;
    phase = bw_phase_step(BR_WIDGET_WAVE, phase);
    if (variant == 4u) {
        static const int8_t hold[8] = {6, -10, 12, -4, 3, -13, 9, -2};
        for (uint32_t i = 0; i < 8u; ++i) {
            int32_t ny = mid - (int32_t)hold[(i + phase / 16u) & 7u] * amp / 15;
            px[n] = left + (int32_t)i * (right - left) / 8; py[n++] = ny;
            px[n] = left + (int32_t)(i + 1u) * (right - left) / 8; py[n++] = ny;
        }
    } else {
        for (int32_t i = 0; i <= 32; ++i) {
            uint32_t t = ((uint32_t)i * 2048u + phase * 512u) & 65535u;
            int32_t v;
            if (variant == 1u) v = t < 32768u ? 16384 - (int32_t)t : (int32_t)t - 49152;
            else if (variant == 2u) v = 16384 - (int32_t)t / 2;
            else if (variant == 3u) v = t < 32768u ? 16384 : -16384;
            else v = bw_sine(t);
            px[n] = left + i * (right - left) / 32; py[n++] = mid - v * amp / 16384;
        }
    }
    pa_pen.raw = variant == 4u;                   /* (sample and hold: every corner kept, in the fill's edge as in the curve) */
    BW_MARK(bw_graph(px, py, n, y + (int32_t)s / 2, BR_ACC));
    pa_pen.raw = 0u;
}

/* A ball on a pixel centre, radius in px. */
static void pa_ball(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    pa_sphere(bw_q8(cx), bw_q8(cy), (uint32_t)r * 256u, c);
}
/* The effect types: DRIVE's three modes, the DELAY, REVERB and MOD engines. variant = family << 8 | type. */
static void bw_fx_engine(int32_t x, int32_t y, uint32_t s, uint32_t variant)
{
    uint32_t family = (variant >> 8) & 3u, engine = variant & 255u, i;
    int32_t left = (x + (int32_t)s / 5) & ~1, right = (x + (int32_t)s * 4 / 5) & ~1;
    int32_t top = (y + (int32_t)s / 4) & ~1, bottom = (y + (int32_t)s * 3 / 4) & ~1;
    int32_t cx = (x + (int32_t)s / 2) & ~1, cy = (y + (int32_t)s / 2) & ~1, ss = (int32_t)s;
    int32_t px[25], py[25], qy[25];
    if (!family) {
        static const int8_t wave[2][13] = {{0, 12, 15, 16, 15, 12, 0, -12, -15, -16, -15, -12, 0},
                                           {0, 16, 16, 16, 16, 16, 0, -16, -16, -16, -16, -16, 0}};
        int32_t amplitude = ss / 5;
        if (engine < 2u) {                        /* overdrive rounds off against soft rails; distortion squares off */
            for (i = 0; i < 13u; ++i) {
                px[i] = bw_q8(left) + (int32_t)i * (right - left) * 256 / 12;
                py[i] = bw_q8(cy) - wave[engine][i] * amplitude * (engine ? 21 : 16);
            }
            if (!engine) {
                pa_hline(left, right + 1, cy - amplitude - 4, BR_LINE);
                pa_hline(left, right + 1, cy + amplitude + 4, BR_LINE);
            }
            pa_graph(px, py, 13u, bw_q8(cy), BR_ACC, pa_wash(BR_ACC));
            for (i = 0; i < 4u; ++i) {            /* the clipped points glint (sparks fly from distortion's corners) */
                int32_t sx = (left + (int32_t)(engine ? (i == 0u ? 1 : i == 1u ? 5 : i == 2u ? 7 : 11) : 3 + (i >> 1) * 6) * (right - left) / 12) & ~1;
                int32_t dir = i < 2u ? -1 : 1, sy = (py[engine ? 3 : 3] >> 8) & ~1;
                if (dir > 0) sy = 2 * cy - sy;
                if (engine) {
                    pa_dot(sx - 2, sy + dir * 2, C_WHITE);
                    pa_dot(sx + 2, sy + dir * 2, C_WHITE);
                    pa_dot(sx, sy + dir * 4, BR_DIM);
                } else if (i & 1u) continue;
                pa_dot(sx, sy, C_WHITE);
            }
        } else {                                  /* fuzz: a furry, spiky ball */
            static const int8_t unit[12][2] = {{16, 0}, {14, 8}, {8, 14}, {0, 16}, {-8, 14}, {-14, 8},
                                               {-16, 0}, {-14, -8}, {-8, -14}, {0, -16}, {8, -14}, {14, -8}};
            int32_t inner = ss / 8;
            for (i = 0; i < 12u; ++i) {
                int32_t reach = (i & 1u) ? ss * 5 / 16 : ss * 7 / 16;
                pa_line(cx - 1 + inner * unit[i][0] / 16, cy - 1 + inner * unit[i][1] / 16,
                        cx - 1 + reach * unit[i][0] / 16, cy - 1 + reach * unit[i][1] / 16, (i & 1u) ? BR_DIM : BR_ACC);
            }
            pa_ball(cx, cy, inner + 2, BR_ACC);
        }
        return;
    }
    if (family == 1u) {
        engine &= 3u;
        if (engine == 0u) {                       /* clean digital repeats: two lit blocks */
            int32_t m = (y + ss * 3 / 8) & ~1;
            px[0] = px[1] = bw_q8(left); px[2] = px[3] = bw_q8(cx); px[4] = px[5] = bw_q8(right);
            py[0] = py[5] = bw_q8(bottom); py[1] = py[2] = bw_q8(top); py[3] = py[4] = bw_q8(m);
            pa_fill(px + 1, py + 1, 4u, bw_q8(bottom + 2), pa_wash(BR_ACC));
            pa_path(px, py, 5u, BR_ACC);
            pa_vline(right, m, bottom, BR_DIM);
            pa_vline(cx, m + 2, bottom, BR_LINE);
        } else if (engine == 1u) {                /* tape reels and path */
            int32_t radius = ss / 7;
            pa_hline(left, right + 1, cy + radius, BR_LINE);
            for (i = 0; i < 2u; ++i) {
                int32_t rx = i ? right - radius + 2 : left + radius;
                pa_dome(bw_q8(rx), bw_q8(cy), (uint32_t)radius * 256u, RGB(13, 16, 17), RGB(34, 40, 43), RGB(34, 40, 43));
                pa_ring(bw_q8(rx), bw_q8(cy), (uint32_t)radius * 256u, BR_ACC);
                pa_sphere(bw_q8(rx), bw_q8(cy), 512u, BR_DIM);
            }
            pa_hline(left + radius, right - radius + 1, cy - radius - 2, BR_ACC);
        } else if (engine == 2u) {                /* four taps, fading down */
            for (i = 4u; i-- > 0u;) {
                int32_t tx = left + (int32_t)i * 12, ty = top + (int32_t)i * 10;
                pa_vline(tx + 2, top - 2, ty, BR_LINE);
                pa_sphere(bw_q8(tx + 4), bw_q8(ty + 4), 6u * 256u, i ? bw_tone(BR_DIM, 255u - 44u * i) : BR_ACC);
            }
        } else {                                  /* glitch steps */
            px[0] = bw_q8(left); py[0] = bw_q8(bottom);
            for (i = 1; i <= 8u; ++i) {
                px[2 * i - 1] = px[2 * i] = bw_q8(left + (int32_t)i * (right - left) / 8);
                py[2 * i - 1] = py[2 * i - 2];
                py[2 * i] = bw_q8((i & 1u) ? top + ss / 8 : bottom);
            }
            pa_graph(px, py, 17u, bw_q8(bottom + 2), BR_ACC, pa_wash(BR_ACC));
        }
    } else if (family == 2u) {
        if (engine == 0u) {                       /* small room: a corner of it cut open, seen from above */
            /* Two walls meet at the far corner and the floor lies in front of them: the walls pale (the right one
             * in the light), dark where they meet, a door in one and a window in the other; the floor darker, in
             * tiles. Each wall falls one cell in two (the corner column alone at the top). */
            int32_t oc = cx >> 1, y0 = (cy >> 1) - 9;
            for (int32_t c = -8; c <= 8; ++c) {
                int32_t a = c < 0 ? -c : c, r = (a + 1) / 2, wall = y0 + r, base = y0 + 9 + r, front = y0 + 17 - r;
                pa_cells(oc + c, wall, oc + c, base - 1, bw_tone(BR_ACC, !c ? 84u : c < 0 ? 146u : 212u));
                pa_cell(oc + c, wall, hd_lighten(BR_ACC, c < 0 ? 70u : 150u));                       /* the walls' tops */
                for (int32_t row = base; row <= front; ++row) {                                     /* the floor's tiles */
                    int32_t d = 2 * (row - y0 - 9);
                    pa_cell(oc + c, row, bw_tone(BR_ACC, (((c + d + 64) >> 2) + ((d - c + 64) >> 2)) & 1 ? 100u : 62u));
                }
                if (c >= -6 && c <= -4) pa_cells(oc + c, base - 6, oc + c, base - 1, bw_tone(BR_ACC, 34u));   /* the door */
                if (c >= 3 && c <= 6) pa_cells(oc + c, wall + 3, oc + c, wall + 5, c == 6 ? bw_tone(BR_ACC, 120u) : C_WHITE);   /* the window */
            }
        } else if (engine == 1u) {                /* hall: three arches one behind another, light at the far end */
            /* Each arch is a raised half ring on two piers, lit from the upper left; the nearer the larger and
             * brighter. Between them the hall is dark, its floor rises toward the far doorway, and the light of
             * that doorway lies down the middle of the floor. q8 px: {outer radius, thickness, base row, foot row}. */
            static const uint8_t arch[3][4] = {{20, 4, 30, 50}, {12, 2, 32, 46}, {6, 2, 34, 42}};
            static const uint8_t lit[3] = {255, 168, 112}, dark[3] = {24, 40, 0};
            int32_t top = y & ~1;
            for (i = 0; i < 3u; ++i) {
                int32_t ro = arch[i][0], th = arch[i][1], base = top + arch[i][2], foot = top + arch[i][3], ri = ro - th;
                uint16_t face = bw_tone(BR_ACC, lit[i]), in = i == 2u ? hd_lighten(BR_ACC, 170u) : bw_tone(BR_ACC, dark[i]);
                pa_round(bw_q8(cx), bw_q8(base), (uint32_t)ri * 128u, (uint32_t)ri * 256u, -1024, 0, 1024, 0, 2u, in);   /* what shows through it */
                pa_rect(cx - ri, base, 2 * ri, foot - base, in);
                pa_round(bw_q8(cx), bw_q8(base), (uint32_t)(ro + ri) * 128u, (uint32_t)th * 256u, -1024, 0, 1024, 0, 2u | PA_LIT, face);
                pa_rect(cx - ro, base, th, foot - base, face);                                   /* the piers: left lit, right in shade */
                pa_rect(cx - ro, base, 2, foot - base, pa_lit(face, 4u));
                pa_rect(cx + ri, base, th, foot - base, pa_lit(face, th > 2 ? 2u : 1u));
                if (th > 2) pa_rect(cx + ro - 2, base, 2, foot - base, pa_lit(face, 1u));
                if (i < 2u) {                                                                    /* the floor up to the next arch */
                    int32_t next = top + arch[i + 1u][3], half = i ? 2 : 4;
                    pa_rect(cx - ri, next, 2 * ri, foot - next, bw_tone(BR_ACC, i ? 64u : 46u));
                    pa_rect(cx - half, next, 2 * half, foot - next, bw_tone(BR_ACC, i ? 176u : 116u));
                }
            }
            pa_hline(cx - 24, cx + 23, top + 50, BR_LINE);
        } else {                                  /* orbiting space: a lit planet and a twinkling star */
            int32_t planet_x = cx + 12, planet_y = cy - 8, star_x = cx - 14, star_y = cy + 12;
            pa_ring(bw_q8(cx), bw_q8(cy), 20u * 256u, BR_ACC);
            pa_circle(bw_q8(cx), bw_q8(cy), 12u * 256u, RGB(70, 80, 84), 0u);
            pa_ball(planet_x, planet_y, 6, C_WHITE);
            pa_hline(star_x - 4, star_x + 5, star_y, BR_ACC);
            pa_vline(star_x, star_y - 4, star_y + 5, BR_ACC);
            pa_dot(star_x, star_y, C_WHITE);
        }
    } else {
        if (engine == 0u || engine == 3u) {      /* chorus / vibrato waves */
            for (i = 0; i <= 24u; ++i) {
                px[i] = bw_q8(left) + (int32_t)i * (right - left) * 256 / 24;
                py[i] = bw_q8(cy) - bw_sine(i * 2731u) * ss / 391;
                qy[i] = bw_q8(cy) - bw_sine(i * (engine ? 3072u : 2731u) + 8192u) * ss / 547;
            }
            if (!engine) pa_path(px, qy, 25u, BR_DIM);
            if (engine) pa_graph(px, py, 25u, bw_q8(cy), BR_ACC, pa_wash(BR_ACC));
            else pa_path_soft(px, py, 25u, BR_ACC);
        } else if (engine == 1u) {                /* flange comb */
            for (i = 0; i < 5u; ++i) {
                int32_t tx = left + (int32_t)i * (right - left) / 4;
                if (i == 2u) pa_bar(tx / 2 - 1, top / 2 + 1, bottom / 2, 2, hd_lighten(BR_ACC, 60u));
                else { pa_vline(tx, top, bottom + 1, BR_DIM); pa_vline(tx + 2, top + 2, bottom + 1, RGB(52, 60, 63)); }
            }
            pa_hline(left, right + 1, cy, BR_ACC);
            pa_hline(left, right + 1, cy + 2, bw_tone(BR_ACC, 110u));
            pa_dot(cx, cy, C_WHITE);
        } else {                                  /* phaser rings */
            pa_arc_lit(bw_q8(cx), bw_q8(cy), 20u * 256u, 8192u, 49152u, BR_ACC);
            pa_arc_lit(bw_q8(cx), bw_q8(cy), 12u * 256u, 0u, 49152u, RGB(120, 130, 134));
            pa_sphere(bw_q8(cx), bw_q8(cy), 3u * 256u, BR_ACC);
        }
    }
}

/* MIDI CHANNEL: the DIN socket in the colour of the track it feeds, ringed by the 16 channels; the lit dot is
 * the channel. Kit lanes add four pips, their own lit. OFF: a grey socket struck through. variant = channel |
 * destination << 8 (T1-T3 0-2, D1-D4 3-6). */
static void bw_midi_channel(int32_t x, int32_t y, uint32_t s, uint32_t variant)
{
    /* The socket is 13 cells across about one centre cell, so the pins and the channels mirror left and right:
     * by rows from the middle, where the ring's outside lies and where its inside does. */
    static const int8_t outer[7] = {6, 6, 6, 5, 5, 4, 2}, inner[7] = {5, 5, 5, 4, 4, 2, -1};
    static const int8_t pin[5][2] = {{-3, 0}, {-2, -2}, {0, -3}, {2, -2}, {3, 0}};
    uint32_t ch = variant & 31u, dest = variant >> 8;
    int32_t cc = (x + 30) >> 1, cr = (y + 29) >> 1;
    uint16_t hue = ch ? br_track_color(dest < 3u ? dest : BR_DRUM_PART) : BR_DIM;
    (void)s;
    for (int32_t r = -6; r <= 6; ++r) {
        int32_t a = r < 0 ? -r : r;
        pa_cells(cc - inner[a], cr + r, cc + inner[a], cr + r, RGB(16, 19, 20));
        for (int32_t c = inner[a] + 1; c <= outer[a]; ++c)              /* the ring, lit from the upper left */
            for (int32_t side = -1; side <= 1; side += 2) {
                int32_t t = side * c + r;
                pa_cell(cc + side * c, cr + r, pa_lit(hue, t <= -7 ? 4u : t <= 2 ? 3u : t <= 6 ? 2u : 1u));
            }
    }
    for (uint32_t j = 0; j < 5u; ++j) pa_cell(cc + pin[j][0], cr + pin[j][1], ch ? C_WHITE : BR_DIM);
    for (uint32_t i = 1; i <= 16u; ++i) {                              /* the channels, nine cells out, rounded the same both ways */
        int32_t sx = bw_sine((i - 1u) * 4096u) * 9, sy = -bw_sine((i - 1u) * 4096u + 16384u) * 9;
        int32_t c = cc + (sx < 0 ? -((8192 - sx) >> 14) : (sx + 8192) >> 14);
        int32_t r = cr + (sy < 0 ? -((8192 - sy) >> 14) : (sy + 8192) >> 14);
        if (i == ch) pa_block((c - 1) * 2, (r - 1) * 2, 6, 6, C_WHITE);
        else pa_cell(c, r, bw_tone(hue, 150u));
    }
    if (!ch) pa_line((cc - 4) * 2, (cr + 4) * 2, (cc + 4) * 2, (cr - 4) * 2, BR_DIM);
    if (dest >= 3u) {                                            /* the four lanes, this one lit */
        for (uint32_t i = 3; i < 7u; ++i) pa_dot(x + 12 + 4 * (int32_t)i, y + 52, i == dest ? hue : BR_LINE);
    }
}

/* TIMBRE: a track-coloured ribbon folds more often as timbre rises. It is lit along its whole length: a pale
 * upper edge, a sheen under it where the ribbon is thick enough, its face, and a shaded lower edge. (It does
 * not twist: a twist showed its dark back in every other stretch.) It thickens a little as timbre rises. Each
 * sample is one cell column. The shape follows the knob only; while the track sounds a point of light runs
 * along its upper edge (a mark). The miniature over the MOD DEPTH rail is its lit edge alone. */
static void bw_timbre(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t phase)
{
    uint32_t columns = s >= 48u ? 24u : 10u;
    int32_t half = s >= 48u ? 3 + (int32_t)(q * 2u / 127u) : 1;                   /* px: three to five cells through */
    int32_t left = x + ((int32_t)s - (int32_t)columns * 2) / 2, middle = y + (int32_t)s / 2;
    int32_t amplitude = s >= 48u ? (int32_t)s / 5 : 6;
    uint16_t face = bw_tone(BR_ACC, 168u + q * 60u / 127u), sheen = hd_lighten(face, 56u);
    int32_t previous_top = 0, previous_bottom = 0, light = (int32_t)(phase * 3u % columns), light_y = 0;
    for (uint32_t i = 0; i < columns; ++i) {
        int32_t driven = bw_sine((i * 65536u / columns) & 65535u) * (127 + (int32_t)q * (s >= 48u ? 3 : 1)) / 127;
        int32_t folded = (int32_t)((uint32_t)(driven + 16384) & 65535u), top, bottom, at = left + (int32_t)i * 2;
        int32_t fill_top, fill_bottom;
        if (folded > 32768) folded = 65536 - folded;
        folded -= 16384;
        top = middle - folded * amplitude / 16384 - half;
        bottom = top + 2 * half - 2;
        fill_top = i && previous_top < top ? previous_top : top;
        fill_bottom = i && previous_bottom > bottom ? previous_bottom : bottom;
        if (s < 48u) {
            if (i) pa_line(at - 2, previous_bottom, at, bottom, bw_highlight(0u));
        } else {
            pa_rect(at, fill_top, 2, fill_bottom - fill_top + 2, face);
            if (bottom - top >= 6) pa_dot(at, top + 2, sheen);
            if (i) {
                pa_line(at - 2, previous_bottom, at, bottom, bw_tone(BR_ACC, 112u));
                pa_line(at - 2, previous_top, at, top, bw_highlight(0u));
            } else {
                pa_dot(at, bottom, bw_tone(BR_ACC, 112u));
                pa_dot(at, top, bw_highlight(0u));
            }
        }
        if ((int32_t)i == light) light_y = s < 48u ? bottom : top;
        previous_top = top; previous_bottom = bottom;
    }
    if (phase) BW_MARK(pa_dot(left + light * 2, light_y, C_WHITE));
}

/* MORPH / COLOR: a cut gem separates an incoming beam into five spreading rays. The gem is four facets about
 * its front edge and its girdle, the upper and the right-hand ones catching more light; the beam comes in
 * out of the dark, and the light leaves as a dim cone with five rays in it, pale at the top and deepening
 * down, bright at the glass and fading outward. While the picture moves, a square glint runs in along the
 * beam and out along one ray at a time (two marks); the gem and the rays hold still. */
static void bw_color(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t phase)
{
    int32_t cx = x + (int32_t)s * 7 / 15, left = cx - (int32_t)s / 6, right = cx + (int32_t)s / 6;
    int32_t top = y + (int32_t)s / 4, bottom = y + (int32_t)s * 3 / 4 + 2, middle = y + (int32_t)s / 2;
    int32_t ray_end = x + (int32_t)s - 6, spread = 2 + (int32_t)q * ((int32_t)s * 3 / 8 - 2) / 127, i, fx[4], fy[4];
    uint16_t highlight = bw_highlight(0u), glint = bw_highlight(1u), ray[5];
    uint32_t t = (phase * 4u) & 127u, lit = (phase >> 5) * 3u % 5u;
    ray[0] = glint; ray[1] = highlight; ray[2] = hd_mix(BR_ACC, highlight, 110u); ray[3] = BR_ACC; ray[4] = bw_tone(BR_ACC, 170u);
    i = (left - (x + 6)) / 3;
    pa_line(x + 6, middle, x + 6 + i, middle, bw_tone(highlight, 96u));
    pa_line(x + 6 + i, middle, left - 4, middle, bw_tone(highlight, 180u));
    pa_line(left - 4, middle, left, middle, glint);
    if (spread > 4) {
        fx[0] = fx[3] = right; fy[0] = fy[3] = middle; fx[1] = fx[2] = ray_end + 2; fy[1] = middle - spread; fy[2] = middle + spread + 2;
        pa_face(fx, fy, bw_tone(BR_ACC, 30u));
    }
    for (i = 0; i < 5; ++i) {
        int32_t ey = middle + (i - 2) * spread / 2, mx = (right + ray_end) / 2, my = (middle + ey) / 2;
        pa_line(mx, my, ray_end, ey, bw_tone(ray[i], 124u));
        pa_line(right, middle, mx, my, ray[i]);
    }
    if (phase) {
        BW_MARK(pa_dot(x + 6 + (left - (x + 6)) * (int32_t)t / 127, middle, C_WHITE));
        BW_MARK(pa_dot(right + (ray_end - right) * (int32_t)t / 127,
                       middle + ((int32_t)lit - 2) * spread / 2 * (int32_t)t / 127, C_WHITE));
    }
    fx[0] = cx; fy[0] = top; fx[1] = left; fy[1] = middle; fx[2] = fx[3] = cx; fy[2] = fy[3] = middle;
    pa_face(fx, fy, bw_tone(BR_ACC, 146u));                      /* upper left */
    fy[0] = bottom;
    pa_face(fx, fy, bw_tone(BR_ACC, 80u));                       /* lower left */
    fx[1] = right;
    pa_face(fx, fy, bw_tone(BR_ACC, 176u));                      /* lower right */
    fy[0] = top;
    pa_face(fx, fy, hd_lighten(BR_ACC, 44u));                    /* upper right */
    pa_line(left, middle, cx, bottom, bw_tone(BR_ACC, 120u));
    pa_line(cx, bottom, right, middle, bw_tone(BR_ACC, 206u));
    pa_line(cx, top, left, middle, highlight);
    pa_line(right, middle, cx, top, glint);
    pa_line(left, middle, cx, middle, bw_tone(BR_ACC, 104u));    /* the girdle */
    pa_line(cx, middle, right, middle, hd_mix(BR_ACC, highlight, 96u));
    pa_line(cx, middle, cx, bottom - 2, bw_tone(BR_ACC, 226u)); /* the front edge */
    pa_line(cx, top + 2, cx, middle, glint);
    pa_dot(cx, middle, C_WHITE);
    if (s >= 48u) {
        pa_dot(cx + 4, top + (middle - top) / 2 + 2, C_WHITE);                         /* a glint in the lit facet */
        pa_hline(cx - 4, cx + 5, bottom + 6, bw_tone(BR_ACC, 46u));                    /* and the gem in the floor */
        pa_hline(cx - 2, cx + 3, bottom + 8, bw_tone(BR_ACC, 26u));
    }
}

/* HARMONICS: a compact spectrum of bars standing on a floor that shows them dimly. The fundamental stays
 * while the control opens more partials and raises their bars; each bar breathes with the phase and a spark
 * rides the active ones (marks: a step redraws the spectrum's box only). */
static void bw_harmonics(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t phase)
{
    static const uint8_t partial[12] = {0u, 112u, 88u, 72u, 60u, 52u, 44u, 38u, 33u, 29u, 25u, 22u};
    uint32_t maximum = s >= 48u ? 12u : s >= 28u ? 5u : 3u, active = 1u + q * (maximum - 1u) / 127u;
    int32_t span = (int32_t)(maximum - 1u) * 4 + 2, left = (x + ((int32_t)s - span) / 2) & ~1;
    int32_t top = y + (int32_t)s / 5, base = (y + (int32_t)s * 4 / 5) & ~1, max_height = base - top - 4;
    uint32_t spark = phase % active;
    if (max_height < 2) max_height = 2;
    pa_hline(left - 2, left + span + 3, base, BR_LINE);
    for (uint32_t i = 0; i < active; ++i) {
        uint32_t level = i ? q * partial[i] / 127u : 42u + q * 66u / 127u, wobble = (phase + i * 9u) & 31u;
        int32_t height, c = left / 2 + (int32_t)i * 2, floor = base / 2;
        uint16_t color = i ? bw_tone(BR_ACC, 105u + q * 115u / 127u) : bw_tone(BR_ACC, 235u);
        if (wobble > 16u) wobble = 32u - wobble;
        height = (int32_t)((uint32_t)max_height * level * (88u + wobble * 2u) / (127u * 104u));
        if (height < 2) height = 2;
        if (height > max_height) height = max_height;
        height /= 2;                                                                   /* cells */
        BW_MARK(pa_bar(c, floor - height, floor - 1, 1, color);
                pa_cell(c, floor + 1, bw_tone(color, 80u));
                if (height > 3) pa_cell(c, floor + 2, bw_tone(color, 40u)));
        if (i == spark) BW_MARK(pa_cell(c, floor - height - 1, C_WHITE));
    }
}

/* Pitch-order silhouettes and note subdivisions identify the arp controls. */
static void bw_arp_mode(int32_t x, int32_t y, uint32_t s, uint32_t mode)
{
    static const uint8_t pitches[5][4] = {{0, 1, 2, 3}, {3, 2, 1, 0}, {0, 2, 3, 1}, {1, 3, 0, 2}, {2, 0, 3, 1}};
    uint32_t m = mode < 5u ? mode : 0u;
    int32_t left = (x + (int32_t)s / 2 - 18) & ~1, base = (y + (int32_t)s / 2 + 14) & ~1;
    for (uint32_t i = 0u; i < 4u; ++i) {
        int32_t nx = left + (int32_t)i * 10, ny = base - (int32_t)pitches[m][i] * 6;
        uint16_t color = i == 1u ? C_WHITE : BR_ACC;
        pa_rect(nx + 4, ny - 14, 2, 10, pa_lit(color, 2u));
        pa_block(nx, ny - 4, 6, 4, color);
    }
}

static void bw_arp_rate(int32_t x, int32_t y, uint32_t s, uint32_t rate)
{
    uint32_t r = rate < 5u ? rate : 0u, flags = r < 2u ? 1u : r < 4u ? 2u : 3u;
    int32_t hx = (x + (int32_t)s / 2 - 8) & ~1, hy = (y + (int32_t)s * 3 / 4) & ~1;
    int32_t stem = hx + 10, top = (y + (int32_t)s / 5) & ~1;
    pa_vline(stem, top, hy - 1, bw_tone(bw_highlight(0u), 200u));
    pa_blob(hx, hy - 4, 12, 8, bw_highlight(0u));
    for (uint32_t i = 0u; i < flags; ++i) {
        int32_t fy = top + (int32_t)i * 8;
        pa_quadratic(bw_q8(stem + 2), bw_q8(fy), bw_q8(stem + 12), bw_q8(fy + 2),
                     bw_q8(stem + 10), bw_q8(fy + 9), i ? BR_ACC : bw_highlight(0u));
    }
    if (r == 1u || r == 3u) br_widget_text(stem + 6, top - 9, "3", BR_DIM);
}

/* ---- batch A: track sound and modulation -----------------------------------
 * (The mapping half of instrument_widgets_params_a.c uses these two.) */
#define PGA_MODE_RETRIG 1u                               /* ENV_MODE: bit 0 RETRIGGER (else LOOP), q = ON */
#define PGA_AMOUNT(v) ((int32_t)((v) >> 8) - 127)       /* a signed amount, exact, in the variant's upper bits */

/* Append n points (q8) of a fall from (x0, y0) to (x1, y1) that drops steeply and then levels out. */
static __attribute__((noinline)) uint32_t pga_fall(int32_t *px, int32_t *py, uint32_t at,
                                                   int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t n)
{
    int32_t cx = x0 + (x1 - x0) / 4, nn = n * n;
    for (int32_t i = 1; i <= n; ++i) {
        int32_t u = n - i;
        px[at] = (u * u * x0 + 2 * u * i * cx + i * i * x1) / nn;
        py[at++] = (u * u * y0 + (2 * u * i + i * i) * y1) / nn;
    }
    return at;
}
/* Load n points from a table of pixel offsets (x, y pairs) from the picture's origin. */
static __attribute__((noinline)) void pga_pts(int32_t *px, int32_t *py, int32_t x, int32_t y,
                                              const int8_t *t, uint32_t n)
{
    for (uint32_t i = 0; i < n; ++i) { px[i] = bw_q8(x + t[2u * i]); py[i] = bw_q8(y + t[2u * i + 1u]); }
}
/* A small ball (8 px across) at a q8 point. */
static void pa_bead(int32_t qx, int32_t qy, uint16_t c)
{
    pa_sphere(qx, qy, 1024u, c);
}

/* KEY TRACK: a keyboard with the filter cutoff drawn over it. OFF (q 0): a flat dim line, the same for every
 * key; ON (q 127): rising with the keys. NOTE (the patch source, q 96): a staircase, the played key lit. */
static void bw_keytrack(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                        const uint32_t env[4], uint32_t phase)
{
    static const int8_t stair[16] = {6, 34, 18, 34, 18, 28, 30, 28, 30, 22, 42, 22, 42, 16, 52, 16};
    int32_t px[8], py[8], i, note = q == 96u, on = q > 96u;
    (void)s; (void)variant; (void)env; (void)phase;
    for (i = 0; i < 8; ++i) {                     /* white keys; a black key in the gap before each but C and F */
        uint16_t key = note && i == 5 ? BR_ACC : PA_KEY;
        pa_rect(x + 6 + 6 * i, y + 40, 4, 10, key);                  /* lit on its left, shaded on its right and at its end */
        pa_rect(x + 8 + 6 * i, y + 40, 2, 10, pa_lit(key, 2u));
        pa_rect(x + 6 + 6 * i, y + 40, 2, 2, pa_lit(key, 4u));
        pa_rect(x + 6 + 6 * i, y + 48, 4, 2, pa_lit(key, 1u));
        if (i && i != 3 && i < 7) pa_rect(x + 4 + 6 * i, y + 40, 2, 6, RGB(40, 46, 48));
    }
    pga_pts(px, py, x, y, stair, 8u);
    if (!note) {                                  /* the cutoff line: from the stair's first and last points */
        py[0] = bw_q8(y + 26 + 8 * on); px[1] = px[7]; py[1] = bw_q8(y + 26 - 12 * on);
    }
    pa_path_soft(px, py, note ? 8u : 2u, note || on ? BR_ACC : BR_DIM);
    pa_bead(px[note ? 6 : 1], py[note ? 6 : 1], note || on ? C_WHITE : BR_DIM);
}

/* TUNE: a note on a three-line staff, one cell per semitone from its home line (outlined when the note has
 * left it). variant = semitones + 12. */
static void bw_tune(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                    const uint32_t env[4], uint32_t phase)
{
    int32_t st = (int32_t)bw_clamp(variant, 24u) - 12, ny = y + 30 - st * 2;
    (void)s; (void)q; (void)env; (void)phase;
    for (int32_t i = 20; i <= 40; i += 10) pa_hline(x + 10, x + 49, y + i, i == 30 && !st ? BR_DIM : BR_LINE);
    if (st) pa_blob_frame(x + 22, y + 28, 12, 6, BR_DIM);                /* home */
    pa_rect(x + 32, ny - 16, 2, 16, bw_tone(BR_ACC, 190u));              /* stem */
    pa_blob(x + 22, ny - 2, 12, 6, BR_ACC);
}

/* Envelope trains: one byte per hump, its end at x+8 + 2 (b & 31), its end level 2 (b >> 5) px above the
 * rule; 0 ends the train. Each hump attacks over 5 px to top, then falls. Trains: LOOP OFF (0), LOOP ON (2),
 * RETRIGGER OFF (6), RETRIGGER ON (8); ENV AMOUNT's single hump (11). */
static const uint8_t pga_humps[13] = {7, 0, 7, 15, 22, 0, 22 | 2 << 5, 0, 11 | 5 << 5, 22 | 4 << 5, 0, 22, 0};
static __attribute__((noinline)) uint32_t pga_train(int32_t *px, int32_t *py, int32_t x, int32_t base,
                                                    int32_t top, uint32_t at)
{
    const uint8_t *h = pga_humps + at;
    uint32_t n = 1u;
    px[0] = bw_q8(x + 8); py[0] = base;
    for (; *h; ++h) {
        if (py[n - 1u] != base) { px[n] = px[n - 1u]; py[n++] = base; }      /* restarted from zero */
        px[n] = px[n - 1u] + 1024; py[n] = top;
        n = pga_fall(px, py, n + 1u, px[n], top, bw_q8(x + 8 + 2 * (*h & 31u)), base - (int32_t)(*h >> 5) * 512, 6);
    }
    return n;
}
/* ENV AMOUNT: an envelope hump pushed up (positive) or hanging down (negative) from the centre rule by the
 * amount; a white chevron beyond the peak says which way. Zero: a flat line and a faint ghost of the hump. */
static void bw_env_amount(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                          const uint32_t env[4], uint32_t phase)
{
    int32_t a = PGA_AMOUNT(variant), sg = a < 0 ? -1 : 1, base = bw_q8(y + 30);
    int32_t top = base - (a ? sg * 512 + 4608 * a / 127 : 2048), px[12], py[12], tx, ty;
    uint32_t n = pga_train(px, py, x, base, top, 11u);
    (void)s; (void)q; (void)env; (void)phase;
    pg_rule(x, y + 30);
    pa_vline(x + 8, y + 26, y + 35, BR_DIM);                             /* the zero tick */
    if (!a) {
        pa_path(px, py, n, BR_LINE);
        pa_hline(x + 8, x + 51, y + 30, BR_DIM);
        return;
    }
    pa_graph(px, py, n, base, BR_ACC, pa_wash(BR_ACC));
    tx = (px[1] >> 9) * 2; ty = (top >> 9) * 2 - sg * 6;                 /* the chevron, three cells beyond the peak */
    pa_dot(tx, ty, C_WHITE); pa_dot(tx - 2, ty + sg * 2, C_WHITE); pa_dot(tx + 2, ty + sg * 2, C_WHITE);
}

/* ENV MODE: LOOP turns one envelope hump into a cycle (OFF: one hump, then rest; ON: repeated humps).
 * RETRIGGER: two key presses; ON restarts the envelope at the second (white drop), OFF lets one long decay
 * ignore it (its key mark dims). */
static void bw_env_mode(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                        const uint32_t env[4], uint32_t phase)
{
    int32_t px[24], py[24], on = q > 63u, rt = (int32_t)(variant & PGA_MODE_RETRIG);
    (void)s; (void)env; (void)phase;
    pg_rule(x, y + 42);
    if (rt) {
        pa_rect(x + 8, y + 46, 4, 4, BR_DIM);
        pa_rect(x + 28, y + 46, 4, 4, on ? BR_DIM : BR_LINE);           /* the second press */
    } else if (!on) pa_hline(x + 24, x + 51, y + 42, BR_DIM);           /* then rest */
    pa_graph(px, py, pga_train(px, py, x, bw_q8(y + 42), bw_q8(y + 16), (uint32_t)(rt * 6 + on * 2)),
             bw_q8(y + 42), BR_ACC, pa_wash(BR_ACC));
    if (rt && on) pa_vline(x + 30, y + 30, y + 41, C_WHITE);
}

/* SMOOTH: the knob jumps (the dim step); the filter glides after it, slower with more smoothing. */
static void bw_smooth(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                      const uint32_t env[4], uint32_t phase)
{
    static const int8_t step[8] = {8, 42, 18, 42, 18, 16, 52, 16};
    int32_t px[19], py[19], i, v = 26 * 256, tau = 5 + (int32_t)q * 480 / 127, f = 256 * tau / (tau + 32);
    (void)s; (void)variant; (void)env; (void)phase;
    px[0] = bw_q8(x + 8); py[0] = bw_q8(y + 42);
    for (i = 1; i < 19; ++i) { px[i] = bw_q8(x + 16 + 2 * i); py[i] = bw_q8(y + 16) + v; v = v * f >> 8; }
    pa_fill(px, py, 19u, bw_q8(y + 44), pa_wash(BR_ACC));
    pga_pts(px, py, x, y, step, 4u);
    pa_path(px, py, 4u, BR_LINE);
    px[0] = bw_q8(x + 8); py[0] = bw_q8(y + 42); v = 26 * 256;
    for (i = 1; i < 19; ++i) { px[i] = bw_q8(x + 16 + 2 * i); py[i] = bw_q8(y + 16) + v; v = v * f >> 8; }
    pa_path(px, py, 19u, BR_ACC);
}

/* LFO DEPTH: how far the LFO swings its target: a bar around the centre of a rail with end caps, a white
 * bead riding it at the LFO's phase (a mark). PATCH AMOUNT (variant bit 0, the signed amount above it): the
 * bar runs from the centre mark to the amount (up positive, down negative) and the bead is parked at its end. */
static void bw_lfo_depth(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                         const uint32_t env[4], uint32_t phase)
{
    int32_t patch = (int32_t)(variant & 1u), a = patch ? PGA_AMOUNT(variant) : 0;
    int32_t d = ((patch ? (a < 0 ? -a : a) : (int32_t)q) * 22 / 127 + 1) & ~1;
    int32_t cx = x + 28, cy = y + 30, top = cy - (a < 0 ? 0 : d), end = cy - (a < 0 ? -d : d);
    (void)s; (void)env;
    pa_vline(cx, y + 6, y + 55, RGB(26, 31, 33));                        /* the rail: a groove lit on its far wall */
    pa_vline(cx + 2, y + 6, y + 55, RGB(74, 84, 88));
    if (d) {
        int32_t from = patch ? top : cy - d, len = patch ? d + 2 : 2 * d + 2;
        pa_rect(cx - 2, from, 8, len, bw_tone(BR_ACC, 120u));            /* the swing: a bar lit on its left */
        pa_rect(cx - 2, from, 2, len, bw_tone(BR_ACC, 190u));
        pa_rect(cx + 4, from, 2, len, bw_tone(BR_ACC, 70u));
        pa_hline(cx - 4, cx + 7, end, pa_lit(BR_ACC, 4u));
        if (!patch) pa_hline(cx - 4, cx + 7, cy + d, BR_ACC);
    }
    pa_hline(cx - 4, cx + 7, cy, BR_DIM);
    if (patch) pa_sphere(bw_q8(cx + 2), bw_q8(end + 2), 1024u, C_WHITE);
    else BW_MARK(pa_sphere(bw_q8(cx + 2), bw_q8(((cy - d * bw_sine(phase * 512u) / 16384) & ~1) + 2), 1024u, C_WHITE));
}

/* ENABLE: plugged in (lit socket, accent cable) or lifted out (dim cable). */
static void bw_enable(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                      const uint32_t env[4], uint32_t phase)
{
    int32_t on = q > 63u, top = y + (on ? 22 : 12);
    (void)s; (void)variant; (void)env; (void)phase;
    pa_block(x + 20, y + 38, 22, 12, RGB(52, 60, 64));                   /* the socket */
    pa_rect(x + 26, y + 42, 10, 4, on ? BR_ACC : RGB(3, 4, 4));          /* lit when plugged in */
    if (on) pa_rect(x + 26, y + 42, 10, 2, hd_lighten(BR_ACC, 90u));
    pa_rect(x + 30, y + 6, 2, top - y - 6, on ? BR_ACC : BR_DIM);        /* the cable */
    pa_rect(x + 26, top, 10, 16, RGB(160, 168, 172));                    /* the plug: a barrel lit on its left */
    pa_rect(x + 26, top, 2, 16, RGB(196, 203, 206));
    pa_rect(x + 28, top, 2, 16, RGB(236, 240, 242));
    pa_rect(x + 34, top, 2, 16, RGB(96, 104, 108));
    pa_rect(x + 26, top + 12, 10, 2, RGB(70, 78, 82));                   /* its collar */
    if (!on) pa_rect(x + 30, top + 16, 2, 4, PA_KEY);                    /* the tip, unseated */
}

/* OSC AVG / MIX AVG: audio (one dim wave, or the tracks' denser sum) with its envelope follower traced over
 * the top. variant 1 = MIX. */
static void bw_follower(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                        const uint32_t env[4], uint32_t phase)
{
    static const uint8_t swing[8] = {16, 7, 13, 4, 15, 9, 12, 6};
    int32_t px[22], py[22], mid = (y + 32) >> 1;
    (void)s; (void)q; (void)env; (void)phase;
    for (int32_t i = 0; i < 22; ++i) {            /* MIX: a slower follower over an uneven sum */
        int32_t e = 2304 + 1280 * bw_sine((uint32_t)i * (6126u >> variant) + 49152u) / 16384;      /* q8 px */
        int32_t h = ((e * swing[(i * (variant ? 3 : 1)) & 7]) >> 13) + 1;                          /* cells */
        px[i] = bw_q8(x + 8 + 2 * i); py[i] = bw_q8(y + 30) - e - 384;
        if (variant || !(i & 1)) {
            uint16_t bar = variant ? bw_tone(BR_ACC, 150u + 50u * (uint32_t)(i & 1)) : RGB(96, 106, 110);
            pa_cells((x + 8) / 2 + i, mid - h, (x + 8) / 2 + i, mid + h - 1, bar);
            pa_cell((x + 8) / 2 + i, mid - h, pa_lit(bar, 4u));
            pa_cell((x + 8) / 2 + i, mid + h - 1, pa_lit(bar, 1u));
        }
    }
    pa_path(px, py, 22u, variant ? C_WHITE : BR_ACC);
}

/* GATE as a source: the one gate picture (the kit's HOME GATE), open most of the way. */
static void bw_gate_source(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                           const uint32_t env[4], uint32_t phase)
{
    (void)q; (void)variant; (void)env; (void)phase;
    bw_gate(x, y, s, 96u, 0u);
}
/* VELOCITY: the sequencer's velocity lollipops over a floor: each note its own height, the newest lit. */
static void bw_velocity(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                        const uint32_t env[4], uint32_t phase)
{
    static const uint8_t h[3] = {14, 26, 34};
    (void)s; (void)q; (void)variant; (void)env; (void)phase;
    pg_rule(x, y + 46);
    for (int32_t i = 0; i < 3; ++i)
        pg_lollipop(x + 16 + 14 * i, y + 46 - h[i], y + 46, i == 2 ? BR_ACC : bw_tone(BR_ACC, 140u), i == 2);
}

/* ---- batch B: effects and punch ------------------------------------------ */
#define PGB_PAGE2 (1u << 2)
#define PGB_PUNCH (1u << 3)

/* The 17 q8 points of a quadratic through pixel centres. */
static __attribute__((noinline)) void pgb_quad(int32_t *px, int32_t *py, int32_t x0, int32_t y0, int32_t cx, int32_t cy,
                                               int32_t x1, int32_t y1)
{
    for (int32_t i = 0; i <= 16; ++i) {
        int32_t a = 16 - i;
        px[i] = a * a * x0 + 2 * a * i * cx + i * i * x1 + 128;
        py[i] = a * a * y0 + 2 * a * i * cy + i * i * y1 + 128;
    }
}
/* Arrow ending in the cell of pixel (x1, y1), pointing along the unit (ux, uy): a shaft of len px and a
 * chevron two cells deep. */
static __attribute__((noinline)) void pa_arrow(int32_t x1, int32_t y1, int32_t ux, int32_t uy, int32_t len, uint16_t c)
{
    pa_line(x1 - ux * len, y1 - uy * len, x1, y1, c);
    for (int32_t k = 2; k <= 4; k += 2) {
        pa_dot(x1 - k * ux + k * uy, y1 - k * uy - k * ux, c);
        pa_dot(x1 - k * ux - k * uy, y1 - k * uy + k * ux, c);
    }
}
/* Beat ruler: a rule with posts at both ends and the middle. */
static __attribute__((noinline)) void pgb_ruler(int32_t x0, int32_t x1, int32_t y)
{
    pa_hline(x0, x1, y, BR_LINE);
    for (int32_t i = 0; i < 3; ++i) pa_rect(i == 2 ? x1 - 1 : x0 + (((x1 + 1 - x0) * i) >> 1), y - 2, 2, 6, BR_DIM);
}
/* Two edges mirrored about y+30 over n cell columns from left (stereo strands, tremolo band): each a + b
 * sin(i ph + ph0) from the middle (q8 px; negative: the strands have crossed), a flat fill between when wash
 * is set, the lower edge in c2 and the upper in c1. */
static __attribute__((noinline)) void pgb_strands(int32_t left, int32_t y, int32_t n, uint32_t ph, uint32_t ph0,
                                                  int32_t a, int32_t b, uint16_t wash, uint16_t c1, uint16_t c2)
{
    int32_t px[24], ty[24], by[24], mid = (y + 30) >> 1;
    if (n > 24) n = 24;
    for (int32_t i = 0; i < n; ++i) {
        int32_t h = (a + ((b * bw_sine((uint32_t)i * ph + ph0)) >> 14) + 256) >> 9, c = (left >> 1) + i;   /* cells */
        if (wash) {                               /* lit from above: three tones down the gap */
            int32_t from = h > 1 ? mid - h + 1 : mid + h + 2, to = h > 1 ? mid + h - 2 : mid - h - 3;
            for (int32_t r = from; r <= to && (h > 1 || h < -2); ++r) {
                int32_t f = (r - from) * 3 / (to - from + 1);
                pa_cell(c, r, bw_tone(wash, f == 0 ? 112u : f == 1 ? 74u : 46u));
            }
        }
        px[i] = c * 512 + 256; ty[i] = (mid - 1 - h) * 512 + 256; by[i] = (mid + h) * 512 + 256;
    }
    if (wash) {
        pa_under(px, by, (uint32_t)n, (mid * 512) + 256, c2, PA_SOFT);
        pa_under(px, ty, (uint32_t)n, (mid * 512) - 256, c1, PA_SOFT);
    }
    pa_path(px, by, (uint32_t)n, c2);
    pa_path(px, ty, (uint32_t)n, c1);
}

/* All MIX controls share the homepage's artwork. */
static void bw_blend(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                     const uint32_t env[4], uint32_t phase)
{
    (void)variant; (void)env; (void)phase;
    bw_mix(x, y, s, q);
}

/* The miniature FX tile is part of the SEND control picture. The mixer
 * draws its own label, independent of this two-pixel grid. */
static void px_send_icon(int32_t x, int32_t y, uint32_t k, uint16_t color)
{
    int32_t cx = x >> 1, cy = y >> 1, px[13], py[13];
    uint32_t i;
    px_badge(x, y, 30, 20, color, 2, 1);
    if (k == 0u) {                      /* drive: a band and a dart overlap into the bolt */
        static const uint8_t bolt[8][2] = {{8, 3}, {7, 3}, {6, 3}, {5, 5}, {7, 2}, {6, 2}, {5, 2}, {5, 1}};
        for (i = 0u; i < 8u; ++i) pa_cells(cx + bolt[i][0], cy + 1 + (int32_t)i, cx + bolt[i][0] + bolt[i][1] - 1, cy + 1 + (int32_t)i, C_BLACK);
    } else if (k == 1u) {               /* delay: bars mirrored about the centre */
        static const uint8_t height[5] = {3, 5, 7, 5, 3};
        for (i = 0u; i < 5u; ++i) pa_cells(cx + 3 + 2 * (int32_t)i, cy + 9 - height[i], cx + 3 + 2 * (int32_t)i, cy + 8, C_BLACK);
    } else if (k == 2u) {               /* modulation: one and a quarter sine cycles */
        for (i = 0u; i <= 12u; ++i) {
            px[i] = bw_q8(x + 4) + (int32_t)i * 22 * 256 / 12;
            py[i] = bw_q8(y + 10) - bw_sine(i * 6827u) * 6 / 64;
        }
        pa_path(px, py, 12u, C_BLACK);  /* (its last cell left off: two cells clear of the badge's edge each side) */
    } else {                            /* reverb: nested arches, a hall receding */
        for (i = 0u; i < 3u; ++i) {
            int32_t a = cx + 2 + 2 * (int32_t)i, b = cx + 12 - 2 * (int32_t)i, top = cy + 1 + 2 * (int32_t)i;
            pa_cells(a + 1, top, b - 1, top, C_BLACK);
            pa_cells(a, top + 1, a, cy + 8, C_BLACK);
            pa_cells(b, top + 1, b, cy + 8, C_BLACK);
        }
    }
}

/* SEND: the track runs past, a branch peels off into the effect's own FX/SENDS tile. More send: a brighter,
 * then a doubled branch and a fuller tile. Zero: the branch dashed, tile and tap dim. */
static void bw_send(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                    const uint32_t env[4], uint32_t phase)
{
    int32_t px[17], py[17];
    uint16_t col = variant == BR_SEND_REVERB || (BR_FX_GLOBAL_DELAY && variant == BR_SEND_DELAY) ? BR_GLOBAL_ACC : BR_ACC;
    uint16_t line = bw_tone(col, 70u + ((q * 187u) >> 7));
    (void)s; (void)env; (void)phase;
    px_send_icon(x + 24, y + 30, variant & 3u, hd_mix(BR_LINE, col, 64u + ((q * 193u) >> 7)));
    pa_hline(x + 6, x + 53, y + 14, BR_DIM);
    pgb_quad(px, py, x + 14, y + 16, x + 14, y + 40, x + 23, y + 40);
    if (q) {
        pa_path(px, py, 17u, line);
        if (q > 84u) { for (uint32_t i = 0; i < 17u; ++i) { px[i] -= 512; py[i] += 512; } pa_path(px, py, 16u, line); }
    } else for (uint32_t i = 0; i < 13u; i += 6u) pa_path(px + i, py + i, 4u, BR_DIM);   /* zero: dashed */
    pa_sphere(bw_q8(x + 16), bw_q8(y + 16), 1024u, q ? C_WHITE : BR_DIM);
}

/* DRIVE GAIN: the transfer curve (input across, output up) over a dim unity ghost. Low gain is the clean
 * diagonal; more gain bends OVERDRIVE into an S, clips DISTORT flat, and squares FUZZ lopsidedly. */
static void bw_drive_gain(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                          const uint32_t env[4], uint32_t phase)
{
    int32_t px[33], py[33], g = 16 + (int32_t)((q * q * 177u) >> 14);   /* gain, q4: 1..12, eased */
    (void)s; (void)env; (void)phase;
    for (int32_t i = 0; i <= 32; ++i) {
        int32_t v = (i - 16) * g, o;                            /* 256 = full scale */
        if (variant == 1u) o = v;
        else if (variant == 2u) o = v > 141 ? 141 : v > 0 ? v : (v * 205) >> 8;
        else o = v * 256 * g / (256 * g + (v < 0 ? -v : v) * (g - 16));
        o = o > 256 ? 256 : o < -256 ? -256 : o;
        px[i] = bw_q8(x + 8) + i * 352;
        py[i] = bw_q8(y + 30) - o * 20;
    }
    pa_hline(x + 8, x + 51, y + 30, BR_LINE);
    pa_fill(px, py, 33u, bw_q8(y + 30), pa_wash(BR_ACC));
    pa_line(x + 8, y + 50, x + 50, y + 10, RGB(40, 47, 50));           /* unity ghost */
    pa_path(px, py, 33u, BR_ACC);
}

/* TONE: the driven square after the tone filter. Open: a hard square; closed: corners rounded down toward a
 * dull triangle. */
static void bw_drive_tone(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                          const uint32_t env[4], uint32_t phase)
{
    int32_t px[44], py[44], v = 0, k = 20 + (int32_t)((q * q * 239u) >> 14);   /* eased */
    (void)s; (void)variant; (void)env; (void)phase;
    for (int32_t i = -24; i < 44; ++i) {
        v += (((((i + 48) / 12) & 1 ? -3584 : 3584) - v) * k) >> 8;
        if (i >= 0) { px[i] = bw_q8(x + 8 + i); py[i] = bw_q8(y + 28) - v; }
    }
    pa_path_soft(px, py, 44u, BR_ACC);
}

/* ECHO TRAIN: the dry hit (white) and its repeats, each quieter: bars with a lit tip. FX FEEDBACK (variant
 * 0): three cells apart on a plain rule; more feedback = more, slower-fading repeats. Punch (variant = the
 * packed punch settings): on a two-beat ruler, spaced by the echo time; ECHO TIME (page 0) fixed decay 0.7,
 * FEEDBACK (page 1) the decay from the knob. */
static void bw_echo(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                    const uint32_t env[4], uint32_t phase)
{
    static const uint8_t pitch[4] = {4, 6, 12, 16};             /* 1/32, 1/16, 1/8, dotted 1/8 (a beat is 22 px) */
    uint32_t punch = variant & PGB_PUNCH;
    int32_t r = punch && !(variant & PGB_PAGE2) ? 179 : (int32_t)((q * 237u) >> 7), h = 34 * 256, bx = x + 10;
    int32_t step = punch ? pitch[(variant >> 8) & 3u] : 6;
    (void)s; (void)env; (void)phase;
    if (punch) pgb_ruler(x + 8, x + 51, y + 48);
    else pg_rule(x, y + 48);
    for (uint32_t i = 0; h >= 512 && bx < x + 52; ++i, h = (h * r) >> 8, bx += step) {
        int32_t top = (y + 48 - (h >> 8)) & ~1;
        if (step >= 6) pa_bar(bx / 2, top / 2 + 1, (y + 46) / 2, 1, i ? bw_tone(BR_ACC, i > 8u ? 120u : 255u - 16u * i) : C_WHITE);
        else {                                    /* (the closest spacing has no room for a side) */
            pa_vline(bx, top + 2, y + 47, i ? bw_tone(BR_ACC, 110u) : BR_DIM);
            pa_dot(bx, top, i ? bw_tone(BR_ACC, i > 8u ? 150u : 255u - 12u * i) : C_WHITE);
        }
    }
}

/* ORBIT: a head circles a ring with a comet trail; rate is trail length (and speed when it moves). An LFO's own
 * RATE: the head at the LFO's phase, red for LFO 1, blue for LFO 2, goldenrod for the GLOBAL LFO (owner, 3 and
 * 4 Dec 2026). FX MOD RATE: a white head. Targets: a fixed mid trail, head in the LFO's badge colour. */
static void bw_orbit(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                     const uint32_t env[4], uint32_t phase)
{
    int32_t cx = bw_q8(x + 30), cy = bw_q8(y + 30), hx, hy;
    uint32_t sweep, at = phase * 512u;
    uint16_t head = variant == BR_ORBIT_TARGET_LFO1 || variant == BR_ORBIT_LFO1 ? RGB(240, 72, 64) :
                    variant == BR_ORBIT_TARGET_LFO2 || variant == BR_ORBIT_LFO2 ? RGB(72, 160, 248) :
                    variant == BR_ORBIT_GLOBAL_LFO ? BR_GLOBAL_ACC : C_WHITE;   /* each LFO's own colour (white: FX MOD RATE) */
    (void)s; (void)env;
    if (variant == BR_ORBIT_TARGET_LFO1 || variant == BR_ORBIT_TARGET_LFO2) q = 64u;
    sweep = 3641u + ((q * 54613u) >> 7);                        /* 20 .. 320 degrees */
    pa_circle(cx, cy, 4096u, RGB(36, 42, 44), 0u);
    BW_MARK(pa_arc(cx, cy, 4096u, at - sweep, sweep, bw_tone(BR_ACC, 84u));    /* the trail, brighter toward the head, and the head: one mark */
            pa_arc(cx, cy, 4096u, at - sweep * 2u / 3u, sweep * 2u / 3u, bw_tone(BR_ACC, 150u));
            pa_arc(cx, cy, 4096u, at - sweep / 3u, sweep / 3u, hd_lighten(BR_ACC, 50u));
            bw_point(cx, cy, 4096u, at, &hx, &hy);
            pa_sphere(hx, hy, 1024u, head));
}

/* STEREO DEPTH: left and right copies drift apart around the centre: two mirrored strands, a wide lattice
 * at full depth. */
static void bw_stereo_depth(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                            const uint32_t env[4], uint32_t phase)
{
    (void)s; (void)variant; (void)env; (void)phase;
    pgb_strands(x + 10, y, 20, 6554u, 0u, 0, 512 + (int32_t)q * 28, pa_wash(BR_ACC), BR_ACC, bw_highlight(0u));   /* 2 cycles, 2..16 px */
}

/* REVERB TAIL: the direct sound (white) and a decaying tail whose length follows the decay. */
static void bw_tail(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                    const uint32_t env[4], uint32_t phase)
{
    int32_t px[17], py[17], e = 30 * 256, len = 160 + (int32_t)q * 4, base = bw_q8(y + 48);   /* 1/16 of 10..42 px, q8 */
    (void)s; (void)variant; (void)env; (void)phase;
    for (int32_t i = 0; i <= 16; ++i, e = (e * 211) >> 8) {
        px[i] = bw_q8(x + 10) + len * i; py[i] = base - e;
    }
    pg_rule(x, y + 48);
    pa_graph(px, py, 17u, base, bw_tone(BR_ACC, 220u), pa_wash(BR_ACC));
    pa_rect(x + 8, y + 12, 2, 36, C_WHITE);
}

/* LOOP LENGTH: a one-bar ruler with the looped slice lit, dim outlines of its repeats filling the bar and a
 * white return arc over the slice. */
static void bw_loop_len(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                        const uint32_t env[4], uint32_t phase)
{
    static const uint8_t peak[4] = {14, 11, 9, 7};
    uint32_t c = variant & 3u;
    int32_t w = 48 >> c, px[17], py[17], end = x + 4 + w;
    (void)s; (void)q; (void)env; (void)phase;
    pgb_ruler(x + 6, x + 53, y + 42);
    for (int32_t j = (1 << c) - 1; j >= 0; --j) {
        if (!j) pa_block(x + 6, y + 30, w - 2, 8, BR_ACC);
        else pa_frame(x + 6 + j * w, y + 30, w - 2, 8, BR_LINE);
    }
    {   /* from the slice's left edge to its right edge, its top over the slice's middle */
        int32_t a = ((x + 6) >> 1) * 512, b = (((x + 3 + w) >> 1) + 1) * 512 - 1, base = ((y + 26) >> 1) * 512 + 256;
        (void)end;
        for (int32_t i = 0; i <= 16; ++i) { px[i] = a + (b - a) * i / 16; py[i] = base - 4 * (16 - i) * i * peak[c]; }
    }
    pa_path_soft(px, py, 17u, C_WHITE);
}

/* PUNCH FILTER: the filter graph, LP or HP. FILTER (page 0): knee at 52 (LP) or 75 (HP); the sweeps add a
 * white arrow at the knee (LP left, HP right). AMOUNT (page 1): the knee moves with the amount. */
static void bw_punch_filter(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                            const uint32_t env[4], uint32_t phase)
{
    uint32_t shape = (variant >> 16) & 3u, hp = shape & 1u;
    int32_t cut = hp ? 75 : 52;
    (void)env; (void)phase;
    if (variant & PGB_PAGE2) { cut = (int32_t)((q * 111u) >> 7); if (!hp) cut = 127 - cut; }
    bw_filter(x, y, s, (uint32_t)((cut * 125) >> 8) + (hp ? 65u : 0u));
    if (shape & 2u) {
        int32_t d = hp ? 1 : -1;
        pa_arrow(x + 5 + ((cut * 101) >> 8) + 8 * d, y + 32, d, 0, 14, C_WHITE);
    }
}

/* TREMOLO: a held tone's level band chopped into pulses over one beat (1, 2, 4, 8 pulses for 1/4 .. 1/32).
 * TREMOLO (page 0) at the current depth on a beat ruler; DEPTH (page 1) troughs close as the knob turns, with
 * a white arrow from the band's edge down to the trough. */
static void bw_tremolo(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                       const uint32_t env[4], uint32_t phase)
{
    uint32_t depth = variant & PGB_PAGE2, ph = 2731u << ((variant >> 24) & 3u);     /* a pulse: 24, 12, 6, 3 cells */
    int32_t d = depth ? (int32_t)q : (int32_t)((((variant >> 10) & 31u) * 33u) >> 3);
    int32_t left = x + (depth ? 2 : 6), a = (d * 12) >> 7, b = d * 12;
    (void)s; (void)env; (void)phase;
    if (!d)                                       /* depth 0: a dim ghost of the pulses full depth would cut */
        pgb_strands(left, y, 24, ph, 16384u, 0, 3072, 0u, BR_LINE, BR_LINE);
    pgb_strands(left, y, 24, ph, 16384u, 3072 - b, b, d ? pa_wash(BR_ACC) : 0u, BR_ACC, BR_ACC);
    if (!depth) pgb_ruler(left, left + 47, y + 48);
    else if (a) pa_arrow(x + 54, y + 18 + a, 0, 1, a, C_WHITE);
}

/* The bias picture's soft limit (q8 px, A = 12 px): the identity below the knee, flat at the limit above it,
 * a parabola between (no corner). */
static __attribute__((noinline)) int32_t pgb_soft_clip(int32_t v)
{
    int32_t a = v < 0 ? -v : v, d = a - 2496;                   /* L 1.05 A, w 0.24 A */
    if (d > 0) a = d >= 1472 ? 3232 : a - d * d / 2944;
    return v < 0 ? -a : a;
}
/* DRIVE BIAS: the input rides up off the centre line by the offset added before the shaper; its tops
 * flatten against the limit while its troughs stay round. A white bracket at the right measures the offset. */
static void bw_drive_bias(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                          const uint32_t env[4], uint32_t phase)
{
    int32_t px[33], py[33], b = (int32_t)q * 155 >> 3, cy = y + 32;     /* bias: 0.8 A at 127, q8 px */
    (void)s; (void)variant; (void)env; (void)phase;
    for (int32_t i = 0; i <= 32; ++i) {                          /* one and a half cycles */
        px[i] = bw_q8(x + 6) + i * 336;
        py[i] = bw_q8(cy) - pgb_soft_clip((bw_sine((uint32_t)i * 3072u) * 3 >> 4) + b);
    }
    for (int32_t i = 6; i < 48; i += 8) pa_hline(x + i, x + i + 3, cy - 16, BR_LINE);   /* the limit, dashed */
    bw_graph(px, py, 33u, cy, BR_ACC);
    if (b >= 512) {
        int32_t top = (cy - ((b + 128) >> 8)) & ~1;
        pa_vline(x + 54, top, cy + 1, C_WHITE);
        pa_hline(x + 52, x + 55, top, C_WHITE);
        pa_hline(x + 52, x + 55, cy, C_WHITE);
    }
}

/* MOD FEEDBACK: the modulated line's response, a comb whose teeth sharpen into resonant peaks as more of
 * the output goes back in, with white glints on the peaks; at 0 the response is flat and has none. */
static void bw_mod_feedback(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                            const uint32_t env[4], uint32_t phase)
{
    int32_t px[31], py[31], g = (int32_t)(q * 192u / 127u);
    (void)s; (void)variant; (void)env; (void)phase;
    for (int32_t i = 0; i <= 30; ++i) {                          /* three teeth, troughs at the ends */
        int32_t c = bw_sine((uint32_t)i * 6554u + 49152u) >> 6;   /* cos, q8; peaks at i = 5, 15, 25 */
        int32_t m = 65536 / (int32_t)hd__isqrt((uint32_t)(65536 + g * g - 2 * g * c));
        px[i] = bw_q8(x + 8) + i * 375; py[i] = bw_q8(y + 48) - m * 7;
    }
    bw_graph(px, py, 31u, y + 48, BR_ACC);
    if (q) for (int32_t i = 5; i <= 25; i += 10) pa_dot(px[i] >> 8, (py[i] >> 8) - 1, C_WHITE);
}

/* REVERB PRE DELAY: an impulse response: the direct spike (white), the gap bracketed above, then a decaying
 * cluster of reflections. The gap is the note value at 7 px per 1/32; AUTO (variant bits 8..15, in 1/192
 * beats) has a dashed bracket. */
static void bw_pre_delay(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                         const uint32_t env[4], uint32_t phase)
{
    static const uint8_t ticks[12] = {0, 8, 12, 16, 18, 24, 32, 36, 48, 64, 72, 96};   /* 1/192 beats */
    static const uint8_t jit[8] = {9, 4, 7, 2, 8, 5, 3, 6};
    uint32_t note = variant & 15u;
    int32_t gap = (((int32_t)((variant >> 8) & 255u) * 5 + 16) >> 5), sx;      /* AUTO: cells, 5/32 of a cell per tick */
    (void)s; (void)q; (void)env; (void)phase;
    if (note) {                                   /* a note value: the same scale, and at least a cell beyond the one before */
        gap = 0;
        for (uint32_t i = 1; i <= (note < 12u ? note : 11u); ++i) {
            int32_t at = (ticks[i] * 5 + 16) >> 5;
            gap = at > gap ? at : gap + 1;
        }
    }
    sx = x + 10 + 2 * gap;
    pg_rule(x, y + 48);
    pa_vline(x + 8, y + 14, y + 47, C_WHITE);
    for (int32_t i = 0, h = 30 * 256; sx + 4 * i <= x + 50; ++i, h = h * 203 >> 8)
        pa_bar((sx + 4 * i) / 2, (y + 48 - (i ? (h * (8 + jit[i & 7]) >> 12) : 30)) / 2, (y + 46) / 2, 1, bw_tone(BR_ACC, 240u - 10u * (uint32_t)i));
    if (sx - (x + 8) >= 6) {
        if (note) pa_hline(x + 12, sx - 1, y + 10, BR_DIM);
        else for (int32_t i = x + 12; i < sx; i += 4) pa_dot(i, y + 10, BR_DIM);
        pa_vline(sx, y + 8, y + 13, BR_DIM);
    }
}

/* ---- batch C: global and dynamics ---------------------------------------- */
/* Four 11 px humps on the rule base from x+8 (45 q8 points): hump j is height[j] px tall, or h px with flat
 * tops (half sine doubled, clipped). */
static __attribute__((noinline)) void pgc_humps(int32_t *px, int32_t *py, int32_t x, int32_t base, int32_t h)
{
    static const uint8_t height[4] = {28, 18, 24, 14};
    for (int32_t i = 0; i <= 44; ++i) {
        int32_t j = i / 11, v = bw_sine((uint32_t)(i - 11 * j) * 2979u);
        if (h) { v *= 2; if (v > 16384) v = 16384; }
        px[i] = bw_q8(x + 8 + i);
        py[i] = bw_q8(base) - ((v * (h ? h : height[j > 3 ? 3 : j])) >> 6);
    }
}
/* DRUM SNAP: a snare hit. The crack at the front grows taller and whiter (dim grey at zero) with the snap;
 * the ringing body after it stays the same. */
static void bw_snap(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                    const uint32_t env[4], uint32_t phase)
{
    static const int8_t zig[5] = {0, -8, 7, -5, 3};             /* crack shape, eighths of its height */
    int32_t px[30], py[30], e = 12 * 256, h = 1024 + (int32_t)q * 28, rule = bw_q8(y + 30);
    (void)s; (void)variant; (void)env; (void)phase;
    pg_rule(x, y + 30);
    for (int32_t i = 0; i < 30; ++i, e = (e * 240) >> 8) {      /* 2.5 decaying cycles */
        px[i] = bw_q8(x + 22) + i * 256;
        py[i] = rule - ((bw_sine((uint32_t)i * 5650u) * e) >> 14);
    }
    pa_graph(px, py, 30u, rule, bw_tone(BR_ACC, 220u), BR_ACC);
    for (int32_t i = 0; i < 5; ++i) {
        px[i] = bw_q8(x + 6 + 4 * i);
        py[i] = rule + ((zig[i] * h) >> 3);
    }
    px[5] = bw_q8(x + 22); py[5] = rule;
    pa_path(px, py, 6u, bw_tone(C_WHITE, 110u + q));
}

/* COMP CURVE, one function for the COMPRESSOR page (variant = the knob; RATIO takes its step from q):
 * THRESHOLD (1): loud humps (dim) cut by a white line; what pokes above it (what gets squashed) is filled
 *   with the accent.
 * RATIO (2): the input/output curve: unity to the knee, flatter above it the higher the ratio, over the
 *   unity ghost.
 * MAKEUP (3): flat-topped (squashed) humps lifted off their dim ghost by the gain. */
static void bw_comp_curve(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                          const uint32_t env[4], uint32_t phase)
{
    static const uint8_t end[8] = {22, 11, 7, 5, 4, 3, 2, 1};    /* rise above the knee: 22 / ratio */
    int32_t px[45], py[45], base = y + 48;
    uint32_t k = variant;
    (void)s; (void)env; (void)phase;
    if (k == 2u) {                                               /* RATIO */
        pa_line(x + 30, y + 30, x + 50, y + 10, BR_LINE);        /* unity ghost */
        px[0] = bw_q8(x + 8); py[0] = bw_q8(y + 52);
        px[1] = bw_q8(x + 30); py[1] = bw_q8(y + 30);
        px[2] = bw_q8(x + 52); py[2] = bw_q8(y + 30 - end[(q * 7u + 63u) / 127u]);
        pa_path_soft(px, py, 3u, BR_ACC);
        pa_sphere(bw_q8(x + 32), bw_q8(y + 32), 1024u, C_WHITE);
        return;
    }
    {                                                            /* THRESHOLD, MAKEUP: the humps as solid columns */
        int32_t lift = q ? 2 + (int32_t)((q * 10u) >> 7) : 0, line = (base - 8 - (int32_t)((q * 28u) >> 7)) >> 1, i;
        uint32_t t = k == 1u;
        pgc_humps(px, py, x, base, t ? 0 : 10);
        for (i = 0; i < 22; ++i) {
            int32_t c = (x + 8) / 2 + i, floor = base / 2 - 1, h = (bw_q8(base) - py[2 * i + 1]) >> 9;       /* cells */
            if (h < 1) continue;
            if (t) {                                             /* dim below the line, the caught part lit */
                int32_t cut = floor - h + 1 < line + 1 ? line + 1 : floor - h + 1;
                pa_cells(c, cut, c, floor, RGB(62, 70, 74));
                if (cut == floor - h + 1) pa_cell(c, cut, RGB(120, 130, 134));
                if (floor - h + 1 <= line - 1) {
                    pa_cells(c, floor - h + 1, c, line - 1, BR_ACC);
                    pa_cell(c, floor - h + 1, pa_lit(BR_ACC, 4u));
                }
            } else {                                             /* the squashed hump dim, its lift lit above it */
                pa_cells(c, floor - h + 1, c, floor, lift ? RGB(62, 70, 74) : bw_tone(BR_ACC, 150u));
                pa_cell(c, floor - h + 1, lift ? RGB(120, 130, 134) : pa_lit(BR_ACC, 4u));
                if (lift) {
                    pa_cells(c, floor - h + 1 - lift, c, floor - h, bw_tone(BR_ACC, 110u));
                    pa_cell(c, floor - h - lift + 1, pa_lit(BR_ACC, 4u));
                }
            }
        }
        pg_rule(x, base);
        if (t) pa_hline(x + 8, x + 51, line * 2, C_WHITE);
    }
}

/* COMP TIME, one function for ATTACK, HOLD, RELEASE (variant: the knob 0..2 in bits 0-1, then attack, hold,
 * release, 7 bits each from bit 2): the gain-reduction dip after a hit (white marker): gain clamps down
 * (attack), stays down (hold), recovers (release). Every segment sits at its real length; the knob's own
 * segment is lit, the other two dim. */
static void bw_comp_time(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                         const uint32_t env[4], uint32_t phase)
{
    int32_t e[4], top = bw_q8(y + 14), bot = bw_q8(y + 38);
    uint32_t k = variant & 3u;
    (void)s; (void)q; (void)env; (void)phase;
    e[0] = bw_q8(x + 8);
    e[1] = e[0] + 512 + (int32_t)((variant >> 2) & 127u) * 20;   /* attack 2..12 px */
    e[2] = e[1] + 512 + (int32_t)((variant >> 9) & 127u) * 24;   /* hold 2..14 px (a lit nub at 0) */
    e[3] = e[2] + 1024 + (int32_t)((variant >> 16) & 127u) * 36; /* release 4..22 px */
    pg_rule(x, y + 14);
    {
        int32_t px[51], py[51];
        for (uint32_t i = 0; i < 3u; ++i) {
            int32_t x0 = e[i], y0 = i ? bot : top, x1 = e[i + 1], y1 = i == 2u ? top : bot, cx = x0 + ((x1 - x0) >> 2);
            for (int32_t k = 0; k <= 16; ++k) {
                int32_t u = 16 - k;
                px[i * 17u + (uint32_t)k] = (u * u * x0 + 2 * u * k * cx + k * k * x1) / 256;
                py[i * 17u + (uint32_t)k] = (u * u * y0 + 2 * u * k * y1 + k * k * y1) / 256;
            }
        }
        pa_under(px, py, 51u, top, BR_ACC, PA_BANDS);            /* the gain taken away, from the rule down to the curve */
        for (uint32_t j = 1; j <= 6u; ++j) {                     /* the soft edges, then the segments: the lit one last */
            uint32_t i = (k + j) % 3u;
            if (j <= 3u) pa_under(px + i * 17u, py + i * 17u, 17u, top, i == k ? BR_ACC : BR_DIM, PA_SOFT);
            else pa_path(px + i * 17u, py + i * 17u, 17u, i == k ? BR_ACC : BR_DIM);
        }
    }
    pa_rect(x + 6, y + 6, 6, 2, C_WHITE);                        /* the hit */
    pa_dot(x + 8, y + 8, C_WHITE);
}

/* HEAT AMOUNT: the chosen heat applied to one cycle of a sine, harder as the amount rises. BIT: sample and
 * hold steps and quantised levels. SAT: flattening into a square. WOW: the phase warps. */
static void bw_heat_amount(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                           const uint32_t env[4], uint32_t phase)
{
    int32_t px[45], py[45], d = (int32_t)((q * q * 7u) >> 7), g = 128 + d, mid = bw_q8(y + 30);
    uint32_t hold = 2u + ((q * 10u) >> 7);                       /* (coarser than the HD picture: steps of whole cells) */
    int32_t step = 384 + (int32_t)q * 24;
    (void)s; (void)env; (void)phase;
    pg_rule(x, y + 30);
    for (uint32_t i = 0, held = 0; i <= 44u; ++i) {
        uint32_t ph = i * 1489u;
        int32_t v, o;
        if (i >= held + hold) held = i;                          /* sample and hold */
        if (variant == BR_HEAT_BIT) ph = held * 1489u;
        if (variant == BR_HEAT_WOW) ph += (uint32_t)(((int32_t)q * 96 * bw_sine(i * 2234u)) >> 14);
        v = bw_sine(ph);
        o = (v * 9) >> 5;                                        /* 18 px, q8 */
        if (variant == BR_HEAT_BIT) o = o / step * step;
        else if (variant == BR_HEAT_SAT) o = o * g / (128 + ((d * (v < 0 ? -v : v)) >> 14));
        px[i] = bw_q8(x + 8 + (int32_t)i);
        py[i] = mid - o;
    }
    pa_pen.raw = variant == BR_HEAT_BIT;                         /* (bit steps: every corner kept) */
    pa_graph(px, py, 45u, mid, BR_ACC, BR_ACC);
    pa_pen.raw = 0u;
}

/* CLOCK SOURCE: where the tempo comes from. OFF: the internal crystal (a can on two legs, accent core)
 * beside a dimmer pulse train; USB/MIDI: a plug feeding the pulses, at full brightness. */
static void bw_clock_source(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                            const uint32_t env[4], uint32_t phase)
{
    uint32_t on = q > 63u;
    (void)s; (void)variant; (void)env; (void)phase;
    pg_rule(x, y + 38);
    for (int32_t i = 0; i < 5; ++i) pa_bar((x + 24 + 6 * i) / 2, (y + 28) / 2, (y + 36) / 2, 1, on ? BR_ACC : bw_tone(BR_ACC, 150u));
    if (on) {
        pa_rect(x + 16, y + 28, 4, 2, BR_DIM);                   /* prongs */
        pa_rect(x + 16, y + 32, 4, 2, BR_DIM);
        pa_block(x + 6, y + 26, 10, 10, PA_KEY);                 /* plug body */
        return;
    }
    pa_rect(x + 10, y + 40, 2, 6, BR_DIM);                       /* legs */
    pa_rect(x + 14, y + 40, 2, 6, BR_DIM);
    pa_rect(x + 8, y + 20, 10, 18, RGB(40, 46, 49));             /* crystal can: lit on its left and its lid */
    pa_frame(x + 8, y + 20, 10, 18, RGB(104, 114, 118));
    pa_hline(x + 8, x + 17, y + 20, RGB(190, 198, 201));
    pa_vline(x + 8, y + 22, y + 37, BR_DIM);
    pa_rect(x + 12, y + 24, 2, 10, BR_ACC);                      /* and its core */
    pa_dot(x + 12, y + 24, pa_lit(BR_ACC, 4u));
}

/* ---- batch D: sequencer and arp ------------------------------------------ */
/* A row of n boxes at a pitch of `pitch` px from x0 (each two px short of the next), h tall at row y; box i
 * is on (mask bit i) or off. */
static __attribute__((noinline)) void pgd_row(int32_t x0, int32_t y, int32_t pitch, uint32_t n, int32_t h,
                                              uint32_t mask, uint16_t on, uint16_t off)
{
    for (uint32_t i = 0; i < n; ++i) {
        if (pitch > 4) pa_block(x0 + (int32_t)i * pitch, y, pitch - 2, h, mask >> i & 1u ? on : off);
        else {                                    /* (too narrow for a shaded side: a lit top and a shaded foot) */
            uint16_t c = mask >> i & 1u ? on : off;
            pa_rect(x0 + (int32_t)i * pitch, y, 2, h, c);
            pa_dot(x0 + (int32_t)i * pitch, y, pa_lit(c, 4u));
            pa_dot(x0 + (int32_t)i * pitch, y + h - 2, pa_lit(c, 2u));
        }
    }
}
/* STEPS: the pattern's steps as the step screen lays them out: rows of eight split into two beats; the
 * first N lit, the last one white. A count, so every step is one dot. */
static void bw_steps(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                     const uint32_t env[4], uint32_t phase)
{
    (void)s; (void)q; (void)env; (void)phase;
    for (int32_t i = 0; i < 64; ++i) {
        int32_t c = i & 7, r = i >> 3;
        pa_stud(x + 6 + 6 * c + (c >> 2) * 2, y + 6 + 6 * r + (r >> 2) * 2,
                i + 1 < (int32_t)variant ? BR_ACC : i + 1 == (int32_t)variant ? C_WHITE : RGB(40, 47, 50));
    }
}
/* SPEED: step cells in one beat: 1/8 two, 1/16 four, 1/32 eight; the beat's first pale. */
static void bw_speed(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                     const uint32_t env[4], uint32_t phase)
{
    uint32_t n = 2u << (variant < 2u ? variant : 2u);
    (void)s; (void)q; (void)env; (void)phase;
    pgd_row(x + 6, y + 20, 48 / (int32_t)n, n, 12, 1u, bw_highlight(1u), BR_ACC);
    pa_hline(x + 6, x + 51, y + 38, BR_LINE);
    pa_rect(x + 6, y + 36, 2, 6, BR_DIM);
    pa_rect(x + 50, y + 36, 2, 6, BR_DIM);
}
/* QUANTIZE: three notes played off the grid, drawn where they land. STEP: snapped to the step (step cells
 * under the grid); OFF: where played, no grid; 1/8..1/64: snapped to a grid that halves each time, a dim
 * ghost at the played spot; 1/128: the grid all but solid, the notes barely move. The span is one beat. */
static void bw_quantize(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                        const uint32_t env[4], uint32_t phase)
{
    static const uint8_t played[3] = {8, 20, 38}, pitch[5] = {48, 24, 12, 6, 4};
    int32_t g = variant >= 2u ? pitch[variant < 7u ? variant - 2u : 4u] : variant ? 0 : 12, i;
    (void)s; (void)q; (void)env; (void)phase;
    x += 6;
    for (i = 0; g && i * g <= 48; ++i) pa_rect(x + i * g - (i * g == 48 ? 2 : 0), y + 16, 2, variant ? 28 : 22, BR_LINE);
    if (!variant) pgd_row(x, y + 40, 12, 4u, 6, 0u, 0u, BR_LINE);
    for (i = 0; i < 3; ++i) {
        int32_t p = x + played[i], d = g ? x + (played[i] + g / 2) / g * g : p;
        if (d > x + 46) d = x + 46;
        if (d != p) pa_rect(p, y + 28, 2, 2, RGB(96, 106, 110));
        pa_block(d - 2, y + 26, 6, 6, BR_ACC);
    }
}
/* OCTAVES: one notehead per octave the arp climbs, stacked on shelves from the bottom; the top one white.
 * Octaves it does not reach are outlines. */
static void bw_octaves(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                       const uint32_t env[4], uint32_t phase)
{
    int32_t n = (int32_t)variant, i;
    (void)s; (void)q; (void)env; (void)phase;
    for (i = 0; i < 4; ++i) {
        int32_t ty = y + 42 - 10 * i;
        pa_hline(x + 18, x + 41, ty + 2, BR_LINE);
        if (i < n) pa_blob(x + 24, ty, 12, 6, i == n - 1 ? C_WHITE : BR_ACC);
        else pa_blob_frame(x + 24, ty, 12, 6, BR_LINE);
    }
}
/* ARP GATE: the one gate picture, as wide as the gate is long. */
static void bw_arp_gate(int32_t x, int32_t y, uint32_t s, uint32_t q, uint32_t variant,
                        const uint32_t env[4], uint32_t phase)
{
    (void)q; (void)env; (void)phase;
    bw_gate(x, y, s, variant, 0u);
}

/* The picture on a sequencer step tile (NOTE, LENGTH, VELOCITY, CONDITION; tonal and drum, new steps and
 * held step), drawn on the tile's 54 x 52 canvas inside the face at (10, 0, 34, 32). v is the exact value, q
 * its 0..127 position in the range, low the range's bottom (0 only for a drum LENGTH: TAIL). */
static void pgd_seq_tile(uint32_t k, int32_t v, uint32_t q, int32_t low)
{
    uint16_t acc = BR_ACC;
    int32_t i;
    if (k == 0u) {                      /* NOTE: one octave of keys, the note's lit; a locator over the range */
        uint32_t n = (uint32_t)v % 12u, white = (n + (n > 4u)) >> 1, black = 0x54Au >> n & 1u;
        /* (Single pixels, as the small pictures on these tiles may be: the white keys three wide with a pixel
         * between them, the black keys darker than that gap, with a lit front edge.) */
        px_rect(13, 5, 39, 5, BR_LINE);
        px_rect(13 + (int32_t)(q * 24u / 127u), 4, 15 + (int32_t)(q * 24u / 127u), 6, C_WHITE);
        for (i = 0; i < 7; ++i) {
            uint16_t key = !black && i == (int32_t)white ? acc : PA_KEY;
            px_rect(13 + 4 * i, 9, 15 + 4 * i, 26, key);
            px_rect(13 + 4 * i, 25, 15 + 4 * i, 26, pa_lit(key, 2u));
        }
        for (i = 0; i < 6; ++i) if (0x3Bu >> i & 1u) {
            uint16_t key = black && i == (int32_t)white ? acc : RGB(10, 12, 13);
            px_rect(15 + 4 * i, 9, 17 + 4 * i, 18, key);
            px_rect(15 + 4 * i, 18, 17 + 4 * i, 18, black && i == (int32_t)white ? pa_lit(acc, 2u) : RGB(64, 72, 76));
        }
    } else if (k == 1u) {               /* LENGTH: bars on two rulers: sixteenths of the first step (ticks:
                                         * quarters), then whole steps beyond (ticks: 16 steps) */
        uint32_t first = v > 16 ? 16u : (uint32_t)v, rest = v > 16 ? (uint32_t)v - 16u : 0u;
        int32_t tw = (int32_t)((rest * 24u + BR_STEP_LENGTH_MAX - 17u) / (BR_STEP_LENGTH_MAX - 16u));
        for (i = 0; i < 10; ++i) {
            int32_t t = i % 5;
            if (!t) pa_rect(14, 8 + 12 * (i / 5), 26, 6, RGB(22, 26, 28));
            pa_dot(14 + t * 6, 4 + 12 * (i / 5), t % 4 ? BR_LINE : BR_DIM);
        }
        if (!v && !low) for (i = 0; i < 4; ++i) pa_rect(14 + 6 * i, 8 + 2 * ((i + 1) / 2), 4, 6 - 2 * ((i + 1) / 2), acc);  /* drum TAIL */
        if (first) pa_block(14, 8, (int32_t)(first * 24u + 15u) / 16 + 1, 6, acc);
        if (tw) pa_block(14, 20, tw < 2 ? 2 : tw + 1, 6, acc);
    } else if (k == 2u) {               /* VELOCITY: a lollipop over the step's floor */
        pa_hline(12, 41, 28, BR_LINE);
        pg_lollipop(26, (24 - (int32_t)(q * 18u / 127u)) & ~1, 28, q ? acc : BR_DIM, 1u);
    } else if ((uint32_t)v - 1u < 100u || !v) {   /* ALWAYS, 1-100 %: that share of 16 dots, dithered */
        static const uint8_t order[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
        uint32_t lit = v ? ((uint32_t)v * 16u + 50u) / 100u : 16u;
        for (i = 0; i < 16; ++i)
            pa_stud(16 + 6 * (i & 3), 4 + 6 * (i >> 2), order[i] < (lit ? lit : 1u) ? acc : RGB(40, 46, 48));
    } else if (v <= BR_STEP_COND_NOT_FIRST) {     /* FIRST PASS / REPEATS: from the start, which passes */
        pa_rect(12, 6, 2, 18, C_WHITE);
        pgd_row(16, 8, 6, 4u, 14, v == BR_STEP_COND_FIRST ? 1u : 14u, acc, BR_LINE);
    } else if (v <= BR_STEP_COND_NOT_NEI) {       /* AFTER HIT / MISS: the step before -> this one;
                                                   * NEIGHBOR / ALONE: the lane above -> this one */
        int32_t nei = v >= BR_STEP_COND_NEI, ax = nei ? 22 : 12, ay = nei ? 2 : 10;
        if (v & 1) pa_block(ax, ay, 10, 10, C_WHITE);
        else pa_frame(ax, ay, 10, 10, BR_DIM);
        pa_block(nei ? 22 : 32, nei ? 18 : 10, 10, 10, acc);
        pa_rect(nei ? 26 : 24, nei ? 14 : 14, nei ? 2 : 6, 2, BR_DIM);
    } else if (v <= BR_STEP_COND_NOT_FILL) {      /* FILL: a hatched frame; NO FILL: the hatching unlit */
        uint16_t c = v == BR_STEP_COND_FILL ? acc : BR_LINE;
        pa_frame(12, 6, 30, 20, BR_DIM);
        for (i = 0; i < 4; ++i) pa_line(16 + 6 * i, 22, 20 + 6 * i, 8, c);
    } else {                                      /* A:B: B passes in a loop, pass A lit */
        uint32_t b = 1u, a = (uint32_t)v - BR_STEP_COND_AB_BASE;
        int32_t pitch;
        while (a >= b) a -= b++;
        pitch = b > 6u ? 4 : (int32_t)(28u / b) & ~1;
        pa_frame(12, 16, 30, 10, BR_DIM);          /* the loop back: its top hides under the cells */
        pgd_row(b > 6u ? 12 : 14, 6, pitch, b > 8u ? 8u : b, 14, 1u << a, acc, BR_LINE);
    }
}
