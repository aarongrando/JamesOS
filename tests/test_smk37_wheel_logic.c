/* SPDX-License-Identifier: GPL-3.0-only */
/* SMK-37 wheels (src/smk37/smk37_wheel_logic.h): the learned end stops, the mod wheel's amount and the pitch bend.
 * The fault this guards against: a stop that moved to any single reading and never came back, so one reading above the
 * mod wheel's true rest left the wheel raised, and the master filter partly closed, until the power went off. The old
 * rule is kept here as old_mod_step / old_pitch_step and must fail where the new one holds (the negative controls). */
#include "smk37_wheel_logic.h"
#include <assert.h>
#include <stdio.h>

#define POLLS_PER_S (1000u / SMK_WHEEL_POLL_MS)

/* The rule before the fix, word for word (smk37_panel.c br_smk_expression). */
typedef struct { int32_t low, high; } old_mod_t;
static uint32_t old_mod_step(old_mod_t *w, int32_t mod)
{
    int32_t amount;
    if (mod < w->low) w->low = mod;
    if (mod > w->high) w->high = mod;
    amount = (w->high - mod - 12) * 127 / (w->high - w->low - 12);
    return (uint32_t)(amount < 0 ? 0 : amount > 127 ? 127 : amount);
}
typedef struct { int32_t center, low, high; } old_pitch_t;
static int32_t old_pitch_step(old_pitch_t *w, int32_t pitch)
{
    int32_t delta;
    if (!w->center) { w->center = pitch; w->low = pitch - 80; w->high = pitch + 80; }
    if (pitch < w->low) w->low = pitch;
    if (pitch > w->high) w->high = pitch;
    delta = pitch - w->center;
    return delta > 12 ? (delta - 12) * 8191 / (w->high - w->center - 12) :
           delta < -12 ? (delta + 12) * 8192 / (w->center - w->low - 12) : 0;
}

static uint32_t hold(smk_mod_wheel_t *w, int32_t reading, uint32_t polls)
{
    uint32_t amount = 0u;
    while (polls--) amount = smk_mod_wheel_step(w, reading);
    return amount;
}
/* One raw sample far off the wheel, as the unit's one-pole filter (1/4, every 2.4 ms) hands it to a poll every 8 ms. */
static const int32_t spike_up[4] = {727, 671, 643, 636}, spike_down[4] = {472, 570, 608, 619};

static uint32_t rng = 12345u;
static int32_t noise(int32_t span) { rng = rng * 1664525u + 1013904223u; return (int32_t)((rng >> 16) % (uint32_t)(2 * span + 1)) - span; }

int main(void)
{
    /* 1. With the stops where they start, the amount is the old rule's at every reading of the travel and beyond. */
    for (int32_t r = 474; r <= 629; ++r) {
        smk_mod_wheel_t w = SMK_MOD_WHEEL_INIT; old_mod_t o = {474, 629};
        assert(smk_mod_wheel_step(&w, r) == old_mod_step(&o, r));
    }
    { smk_mod_wheel_t w = SMK_MOD_WHEEL_INIT;
      assert(smk_mod_wheel_step(&w, 629) == 0u && smk_mod_wheel_step(&w, 474) == 127u && smk_mod_wheel_step(&w, 618) == 0u);
      assert(smk_mod_wheel_step(&w, 551) == (629u - 551u - 12u) * 127u / 143u); }

    /* 2. One reading above the rest leaves no trace. The old rule keeps it: the wheel reads 45 at rest from then on. */
    { smk_mod_wheel_t w = SMK_MOD_WHEEL_INIT; old_mod_t o = {474, 629}; uint32_t old_amount = 0u;
      assert(hold(&w, 629, 100u) == 0u);
      for (unsigned i = 0; i < 4u; ++i) { assert(smk_mod_wheel_step(&w, spike_up[i]) == 0u); (void)old_mod_step(&o, spike_up[i]); }
      for (unsigned i = 0; i < 10u * POLLS_PER_S; ++i) { assert(smk_mod_wheel_step(&w, 629) == 0u); old_amount = old_mod_step(&o, 629); }
      assert(w.high.at == 629 && w.low.at == 474);
      assert(old_amount == (727u - 629u - 12u) * 127u / (727u - 474u - 12u) && old_amount == 45u);   /* negative control */
      /* a hundred of them, a second apart: still nothing */
      for (unsigned n = 0; n < 100u; ++n) {
          for (unsigned i = 0; i < 4u; ++i) assert(smk_mod_wheel_step(&w, spike_up[i]) == 0u);
          assert(hold(&w, 629, POLLS_PER_S) == 0u);
      }
      assert(w.high.at == 629); }

    /* 3. A reading below the far stop for a moment does not move that stop either (the amount shows it while it lasts). */
    { smk_mod_wheel_t w = SMK_MOD_WHEEL_INIT;
      hold(&w, 474, 100u);
      for (unsigned i = 0; i < 4u; ++i) (void)smk_mod_wheel_step(&w, 474 - (629 - spike_down[i]));
      assert(hold(&w, 474, 100u) == 127u && w.low.at == 474); }

    /* 4. A keyboard whose wheel really rests higher, or travels further: the stops follow after the hold, to the least
     * extreme reading of the run, and the whole travel still reads 0..127. */
    { smk_mod_wheel_t w = SMK_MOD_WHEEL_INIT;
      for (unsigned i = 0; i < SMK_WHEEL_HOLD - 1u; ++i) assert(smk_mod_wheel_step(&w, 660 + (int32_t)(i & 3u)) == 0u);
      assert(w.high.at == 629);
      assert(smk_mod_wheel_step(&w, 663) == 0u && w.high.at == 660);
      for (unsigned i = 0; i < SMK_WHEEL_HOLD - 1u; ++i) assert(smk_mod_wheel_step(&w, 440 - (int32_t)(i & 3u)) == 127u);
      assert(w.low.at == 474);
      assert(smk_mod_wheel_step(&w, 437) == 127u && w.low.at == 440);
      assert(hold(&w, 660, 3u) == 0u && smk_mod_wheel_step(&w, 440) == 127u);
      assert(smk_mod_wheel_step(&w, 550) == (660u - 550u - 12u) * 127u / (660u - 440u - 12u)); }

    /* 5. A stop learned too high (a wrong reading that lasted 0.4 s) comes back: zero again within a minute. */
    { smk_mod_wheel_t w = SMK_MOD_WHEEL_INIT; old_mod_t o = {474, 629}; uint32_t amount, old_amount = 0u, polls = 0u;
      hold(&w, 660, 50u); for (unsigned i = 0; i < 50u; ++i) (void)old_mod_step(&o, 660);
      assert(w.high.at == 660);
      amount = smk_mod_wheel_step(&w, 629);
      assert(amount == (660u - 629u - 12u) * 127u / (660u - 474u - 12u) && amount == 13u);
      while (amount && polls < 60u * POLLS_PER_S) { amount = smk_mod_wheel_step(&w, 629); ++polls; }
      assert(!amount && polls <= 40u * POLLS_PER_S);
      hold(&w, 629, 120u * POLLS_PER_S);
      assert(w.high.at == 629 + SMK_WHEEL_REST_MARGIN);                    /* and it stops just above the wheel */
      for (unsigned i = 0; i < 600u * POLLS_PER_S; ++i) old_amount = old_mod_step(&o, 629);
      assert(old_amount == 13u);                                           /* negative control: for good */ }

    /* 6. A rest that sinks after power-on (supply, warmth): zero again, and the full travel is still 127. */
    { smk_mod_wheel_t w = SMK_MOD_WHEEL_INIT; old_mod_t o = {474, 629};
      hold(&w, 629, 1000u);
      assert(smk_mod_wheel_step(&w, 609) == (629u - 609u - 12u) * 127u / 143u);
      assert(hold(&w, 609, 30u * POLLS_PER_S) == 0u);
      assert(hold(&w, 474, 10u) == 127u && hold(&w, 609, 10u) == 0u);
      for (unsigned i = 0; i < 600u * POLLS_PER_S; ++i) assert(old_mod_step(&o, 609) == 7u);   /* negative control */ }

    /* 7. A wheel left raised beyond the zone stays where it is, for as long as it is left. */
    { smk_mod_wheel_t w = SMK_MOD_WHEEL_INIT; uint32_t at = smk_mod_wheel_step(&w, 629 - 60);
      assert(at == (60u - 12u) * 127u / 143u);
      for (unsigned i = 0; i < 1800u * POLLS_PER_S; ++i) assert(smk_mod_wheel_step(&w, 629 - 60) == at);
      assert(w.high.at == 629);
      /* at the edge of the zone it does follow; one count further it does not */
      assert(hold(&w, 629 - SMK_WHEEL_REST_ZONE - 1, 600u * POLLS_PER_S) > 0u && w.high.at == 629);
      assert(hold(&w, 629 - SMK_WHEEL_REST_ZONE, 600u * POLLS_PER_S) == 0u); }

    /* 8. Moving through the zone, or resting with noise, moves nothing: the follow-down needs a steady wheel. */
    { smk_mod_wheel_t w = SMK_MOD_WHEEL_INIT;
      for (unsigned n = 0; n < 200u; ++n) {                                /* sweeps: rest, up through the zone, back */
          for (int32_t r = 629; r >= 520; r -= 3) (void)smk_mod_wheel_step(&w, r);
          for (int32_t r = 520; r <= 629; r += 3) (void)smk_mod_wheel_step(&w, r);
      }
      assert(w.high.at == 629 && w.low.at == 474);
      for (unsigned i = 0; i < 1800u * POLLS_PER_S; ++i) assert(smk_mod_wheel_step(&w, 629 + noise(3)) == 0u);
      assert(w.high.at >= 629 && w.high.at <= 632 && w.low.at == 474);
      /* noisy rest with a wrong reading now and then, for half an hour */
      for (unsigned i = 0; i < 1800u * POLLS_PER_S; ++i) {
          int32_t r = 629 + noise(3);
          if (i % 997u < 4u) r = spike_up[i % 997u];
          assert(smk_mod_wheel_step(&w, r) == 0u);
      }
      assert(w.high.at <= 632); }

    /* 9. The rest stop never comes within SMK_WHEEL_MIN_SPAN of the far stop, however the wheel is walked up. */
    { smk_mod_wheel_t w = SMK_MOD_WHEEL_INIT;
      for (unsigned n = 0; n < 40u; ++n) hold(&w, w.high.at - SMK_WHEEL_REST_ZONE, 120u * POLLS_PER_S);
      assert(w.high.at - w.low.at == SMK_WHEEL_MIN_SPAN);
      assert(hold(&w, 629, SMK_WHEEL_HOLD) == 0u && w.high.at == 629);    /* back at the real rest: learned again at once */ }

    /* 10. The pitch wheel. The bend is the old rule's while the stops stand; one wrong reading no longer narrows it. */
    { smk_pitch_wheel_t w = {0}; old_pitch_t o = {0};
      for (int32_t r = 520 - 80; r <= 520 + 80; ++r) {
          smk_pitch_wheel_t a = {0}; old_pitch_t b = {0};
          (void)smk_pitch_wheel_step(&a, 520); (void)old_pitch_step(&b, 520);
          assert(smk_pitch_wheel_step(&a, r) == old_pitch_step(&b, r));
      }
      assert(smk_pitch_wheel_step(&w, 520) == 0 && old_pitch_step(&o, 520) == 0);
      assert(smk_pitch_wheel_step(&w, 532) == 0 && smk_pitch_wheel_step(&w, 508) == 0);
      assert(smk_pitch_wheel_step(&w, 600) == 8191 && smk_pitch_wheel_step(&w, 440) == -8192);
      /* a wrong reading far above and one far below: clipped while they last, the range as before afterwards */
      assert(smk_pitch_wheel_step(&w, 700) == 8191 && smk_pitch_wheel_step(&w, 340) == -8192);
      (void)old_pitch_step(&o, 700); (void)old_pitch_step(&o, 340);
      assert(smk_pitch_wheel_step(&w, 600) == 8191 && smk_pitch_wheel_step(&w, 440) == -8192);
      assert(old_pitch_step(&o, 600) == (80 - 12) * 8191 / (180 - 12) && old_pitch_step(&o, 600) < 3400);   /* negative control */
      assert(old_pitch_step(&o, 440) == -(80 - 12) * 8192 / (180 - 12));
      /* a wheel that really travels further: learned after the hold, the end is still the full bend */
      for (unsigned i = 0; i < SMK_WHEEL_HOLD; ++i) assert(smk_pitch_wheel_step(&w, 615) == 8191);
      assert(w.high.at == 615 && smk_pitch_wheel_step(&w, 615) == 8191 && smk_pitch_wheel_step(&w, 600) < 8191);
      assert(smk_pitch_wheel_step(&w, 520) == 0); }

    printf("SMK-37 wheel stops: a passing reading moves nothing, the rest stop comes back, the old rule fails both\n");
    return 0;
}
