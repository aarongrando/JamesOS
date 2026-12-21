/* SPDX-License-Identifier: GPL-3.0-only */
/* The sequencer's bottom cue (screen rows 216..239) alternates every 3 s between "OCT-/+ + REC SHIFT NOTES", the
 * step-bank paging cue "OCT-/+: STEP BANK" when the track has more than one bank of 16 steps and, on a tonal
 * track, the Chord Entry cue (the Chord Entry key + step); while Chord Entry is on, "SAVE AND EXIT CHORD ENTRY" stays.
 * The step-edit nudge cue and a timed message do not alternate. Writes the two cues as PPM crops when given a
 * directory (always, argv[1]). */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include "hd_look.h"
#include "host_intro.h"

#define ROWS (24u * 240u)
static void cue_rows(uint32_t ms, uint16_t *out)
{
    fm1_ms = ms; br_ui.redraw = 1u; br_draw();
    memcpy(out, &fb[216u * 240u], ROWS * sizeof(uint16_t));
}

int main(int argc, char **argv)
{
    static uint16_t a[ROWS], b[ROWS], c[ROWS];
    char path[512];
    if (argc > 1) hd_crop_dir = argv[1];
    br_app_init(); host_after_intro();
    br_ui.part = 0u; br_ui.page = BR_PAGE_SEQ; br_ui.screen[BR_PAGE_SEQ] = 0u; br_ui.message[0] = 0;
    br_ui.message_until = 0u; br_ui.step_edit_active = 0u;

#define NCUE 3u                  /* SHIFT NOTES, STEP BANK, CHORD ENTRY (tonal track) */
    const uint32_t base = 3000u * NCUE * 2u;
    br_part[0].length = 32u;
    HD_CHECK(br_seq_pages(), "32 steps: two banks page");
    cue_rows(base, a);           /* phase 0: SHIFT NOTES */
    cue_rows(base + 1000u, b);
    HD_CHECK(!br_seq_cue_phase() && !memcmp(a, b, sizeof a), "same phase: same rows");
    cue_rows(base + 2999u, b);
    HD_CHECK(!br_seq_cue_phase() && !memcmp(a, b, sizeof a), "phase 0 holds 3 s");
    cue_rows(base + 3000u, b);   /* phase 1: STEP BANK */
    HD_CHECK(br_seq_cue_kind() == 1u && memcmp(a, b, sizeof a), "3 s later the rows differ (STEP BANK)");
    cue_rows(base + 5999u, c);
    HD_CHECK(!memcmp(b, c, sizeof b), "phase 1 holds 3 s");
    static uint16_t ce[ROWS], d[ROWS];
    cue_rows(base + 6000u, ce);  /* phase 2: CHORD ENTRY */
    HD_CHECK(br_seq_cue_kind() == 2u && memcmp(ce, a, sizeof ce) && memcmp(ce, b, sizeof ce), "then the CHORD ENTRY cue");
    snprintf(path, sizeof path, "%s/cue-chord-entry-start.ppm", hd_crop_dir); hd_write_crop(path, ce, 240, 0, 0, 0, 240, 24, 3);
    cue_rows(base + 3000u * NCUE, c);
    HD_CHECK(!memcmp(a, c, sizeof a), "and back to SHIFT NOTES");
    HD_CHECK(!strcmp(br_oct_hint(), "OCT-/+ + REC SHIFT NOTES"), "br_oct_hint stays the SHIFT NOTES text in every phase");
    snprintf(path, sizeof path, "%s/cue-shift-notes.ppm", hd_crop_dir); hd_write_crop(path, a, 240, 0, 0, 0, 240, 24, 3);
    snprintf(path, sizeof path, "%s/cue-step-bank.ppm", hd_crop_dir); hd_write_crop(path, b, 240, 0, 0, 0, 240, 24, 3);

    /* the 16-step track: one bank (SHIFT NOTES and CHORD ENTRY alternate) */
    br_part[0].length = 16u;
    HD_CHECK(!br_seq_pages(), "16 steps: one bank, nothing to page");
    cue_rows(12000u, a); cue_rows(15000u, b);
    HD_CHECK(br_seq_cue_kind() == 2u && !memcmp(b, ce, sizeof b), "one bank: SHIFT NOTES then CHORD ENTRY");
    /* a drum track has no Chord Entry: no flip on one bank */
    br_ui.part = BR_DRUM_PART; br_part[BR_DRUM_PART].length = 16u;
    cue_rows(12000u, a); cue_rows(15000u, b);
    HD_CHECK(!br_seq_cue_phase() && !memcmp(a, b, sizeof a), "drum track, one bank: no flip");
    br_ui.part = 0u;
    /* Chord Entry on: the leave cue, steady across the phases */
    br_ui.chord_entry = 1u; br_ui.chord_entry_part = 0u; br_ui.chord_entry_step = 0u;
    cue_rows(12000u, d); cue_rows(15000u, b);
    HD_CHECK(!strcmp(br_oct_hint(), "SAVE AND EXIT CHORD ENTRY") && !memcmp(d, b, sizeof d) && memcmp(d, ce, sizeof d),
             "Chord Entry on: SAVE AND EXIT CHORD ENTRY, no flip");
    snprintf(path, sizeof path, "%s/cue-chord-entry-exit.ppm", hd_crop_dir); hd_write_crop(path, d, 240, 0, 0, 0, 240, 24, 3);
#if BR_PRODUCT_SMK37
    /* An octave change updates the latched step's caption. K5-K8 still show new step defaults. */
    {
        const unsigned offset = 122u * 240u;
        int32_t note = br_control(0).value;
        memcpy(a, fb + offset, sizeof a);
        br_ui.octave = 1; cue_rows(15020u, b);
        HD_CHECK(memcmp(a, fb + offset, sizeof a) && !memcmp(d, b, sizeof b) && br_control(0).value == note,
                 "Chord Entry shows the current octave without changing the new step or exit cue");
        br_ui.octave = 0; cue_rows(15040u, b);
        HD_CHECK(!memcmp(a, fb + offset, sizeof a), "Chord Entry octave returns cleanly to zero");
    }
#endif
    br_ui.chord_entry = 0u;

    /* step edit: the nudge cue stays */
    br_part[0].length = 32u;
    br_ui.step_edit_active = 1u;
    HD_CHECK(br_seq_grid_page() && br_seq_step_edit(), "step edit is on");
    cue_rows(6000u, a); cue_rows(9000u, b);
    HD_CHECK(!br_seq_cue_phase() && !memcmp(a, b, sizeof a), "step edit: no flip");
    br_ui.step_edit_active = 0u;

    /* a timed message: it stays whatever the phase */
    fm1_ms = 8800u; br_message("TEST MESSAGE");   /* on for about 1.1 s: across the flip at 9000 */
    cue_rows(8950u, a); cue_rows(9050u, b);
    HD_CHECK(!strcmp(br_ui.message, "TEST MESSAGE") && (int32_t)(br_ui.message_until - 9050u) > 0, "the message is still on");
    HD_CHECK(!memcmp(a, b, sizeof a), "message: no flip");
    br_ui.message[0] = 0; br_ui.message_until = 0u;

    /* the settings screen has no cue; other pages are untouched */
    br_ui.screen[BR_PAGE_SEQ] = 1u;
    HD_CHECK(!br_seq_pages() && !br_seq_cue_phase(), "settings screen: no paging cue");
    return hd_finish("Sequencer cue alternation");
}
