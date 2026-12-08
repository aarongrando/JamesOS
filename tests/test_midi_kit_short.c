/* Kit hits over MIDI whose note-off follows the note-on at once, each lane on its own channel, all in one
 * moment (a sequencer's drum notes have no length). Every lane must sound as it does with a later note-off. */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <stdio.h>
static uint32_t tick;
static uint64_t energy;
static void render(uint32_t blocks)
{
    while (blocks--) {
        int32_t audio[BR_BLOCK * 2u] = {0};
        br_engine_note_clock(tick);
        assert(app_audio(audio, BR_BLOCK) == FM1_AUDIO_RENDER_OK);
        for (uint32_t i = 0u; i < BR_BLOCK * 2u; ++i) { int64_t s = audio[i] / 256; energy += (uint64_t)(s * s); }
        tick += (uint32_t)(((uint64_t)BR_BLOCK * 24000000u) / 44100u);
    }
}
static void midi(uint8_t st, uint8_t d1, uint8_t d2)
{
    br_engine_note_arrival(tick); br_midi(st, d1, d2); br_engine_note_arrival_end();
}
/* lanes: bit per lane; late: the note-offs follow 20 blocks later instead of at once */
static uint64_t hits(uint32_t lanes, uint32_t late)
{
    static const uint8_t note[4] = {36u, 38u, 46u, 49u};
    br_app_init();
    br_load_preset(BR_DRUM_PART, BR_KIT_PLAITS);
    for (uint32_t i = 0u; i < 7u; ++i) br_midi_channels[i] = (uint8_t)(i + 1u);
    tick = 240000u; render(8u);
    energy = 0u;
    for (uint32_t l = 0u; l < 4u; ++l) if (lanes & (1u << l)) {
        midi((uint8_t)(0x93u + l), note[l], 110u);
        if (!late) midi((uint8_t)(0x83u + l), note[l], 0u);
    }
    render(20u);
    if (late) for (uint32_t l = 0u; l < 4u; ++l) if (lanes & (1u << l)) midi((uint8_t)(0x83u + l), note[l], 0u);
    render(60u);
    return energy;
}
int main(void)
{
    int failed = 0;
    for (uint32_t l = 0u; l < 4u; ++l) {
        uint64_t alone_late = hits(1u << l, 1u), alone = hits(1u << l, 0u);
        /* this lane first, then the other three, all with immediate note-offs: against the other three alone */
        uint64_t with = hits(15u, 0u), without = hits(15u & ~(1u << l), 0u);
        printf("lane %u: alone, late off %llu; alone, off at once %llu; all four %llu; the other three %llu\n", l + 1u,
               (unsigned long long)alone_late, (unsigned long long)alone, (unsigned long long)with, (unsigned long long)without);
        if (alone * 2u < alone_late) { printf("  FAIL: lane %u alone is cut by its immediate note-off\n", l + 1u); failed = 1; }
        if (with < without + alone_late / 4u) { printf("  FAIL: lane %u adds nothing among the four\n", l + 1u); failed = 1; }
    }
    if (failed) return 1;
    puts("Short MIDI kit hits sound on every lane");
    return 0;
}
