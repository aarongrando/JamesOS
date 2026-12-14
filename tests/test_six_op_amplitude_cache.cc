/* Canonical SixOp render/voice state excluding the experimental cache itself.
 * This includes moving envelopes, held levels, release and two control regimes. */
#define main six_op_existing_fixture_main
#include "test_six_op_tu_o3_engine.cc"
#undef main

static void write_bytes(const void* p, size_t n) {
  if (std::fwrite(p, 1, n, stdout) != n) std::abort();
}
template<class T> static void write_value(const T& x) { write_bytes(&x, sizeof x); }
static void write_canonical(int n) {
  write_bytes(output, n * sizeof(float)); write_bytes(auxiliary, n * sizeof(float));
  write_value(env); write_value(engine.active_voice_); write_value(engine.rendered_voice_);
  for (int j = 0; j < 2; ++j) {
    const auto& f = engine.voice_[j]; const auto& v = f.voice_;
    const int patch = f.patch_ ? int(f.patch_ - engine.patches_) : -1;
    write_value(patch); write_value(f.parameters_); write_value(f.lfo_);
    write_value(v.gate_); write_value(v.operator_);
    write_value(v.pitch_envelope_); write_value(v.normalized_velocity_); write_value(v.note_);
    for (const auto& c : v.control_) {
      write_value(c.envelope); write_value(c.ratio); write_value(c.headroom);
      write_value(c.level); write_value(c.rate); write_value(c.key_offset);
      write_value(c.amp_mod_sensitivity); write_value(c.brightness_mask);
    }
    write_value(v.scaling_dirty_); write_value(v.feedback_state_);
    write_value(v.dirty_);
  }
  write_bytes(engine.temp_buffer_, sizeof(float) * plaits::kMaxBlockSize * 4u);
  write_bytes(engine.acc_buffer_, sizeof(float) * plaits::kMaxBlockSize * plaits::kNumSixOpVoices);
  write_bytes(stmlib::Random::rng_state_, 2u * sizeof(uint32_t));
}
int main() {
  if (!boot()) return 2;
#if FM1_SIX_OP_AMPLITUDE_CACHE_STATS
  uint64_t hit[3] = {}, miss[3] = {};
  uint64_t fixture_hit[2][3] = {}, fixture_miss[2][3] = {};
#endif
  for (int bank = 0; bank < 3; ++bank) for (int patch = 0; patch < 32; ++patch)
  for (int movement = 0; movement < 2; ++movement) {
    init(bank);
    const float harmonics = (patch + 0.5f) / (32.0f * 1.02f);
    for (int block = 0; block < 80; ++block) {
      const int trig = block == 0 || block == 40 ? 5 : block < 60 ? 4 : 0;
      const float timbre = movement ? float((51 + block / 2) % 128) / 127.0f : 51.0f / 127.0f;
      const float morph = 37.0f / 127.0f;
#if FM1_SIX_OP_AMPLITUDE_CACHE_STATS
      uint32_t h0 = 0, m0 = 0;
      for (int j = 0; j < 2; ++j) { auto* c = engine.voice_[j].voice_.amplitude_cache_; if (c) { h0 += c->hits; m0 += c->misses; } }
#endif
      const float note = bank == 1 && patch == 4 ? 57.0f : 57.0f + float(patch % 9);
      render(trig, note, timbre, morph, harmonics, 0.8f, 12);
      write_canonical(12);
#if FM1_SIX_OP_AMPLITUDE_CACHE_STATS
      uint32_t h1 = 0, m1 = 0;
      for (int j = 0; j < 2; ++j) { auto* c = engine.voice_[j].voice_.amplitude_cache_; if (c) { h1 += c->hits; m1 += c->misses; } }
      const int phase = block < 20 ? 0 : block < 60 ? 1 : 2;
      hit[phase] += h1 - h0; miss[phase] += m1 - m0;
      if (bank == 1 && patch == 4) {
        fixture_hit[movement][phase] += h1 - h0;
        fixture_miss[movement][phase] += m1 - m0;
      }
#endif
    }
  }
#if FM1_SIX_OP_AMPLITUDE_CACHE_STATS
  std::fprintf(stderr, "cache hits/misses attack %llu/%llu held+retrigger %llu/%llu release %llu/%llu\n",
    (unsigned long long)hit[0], (unsigned long long)miss[0],
    (unsigned long long)hit[1], (unsigned long long)miss[1],
    (unsigned long long)hit[2], (unsigned long long)miss[2]);
  for (int movement = 0; movement < 2; ++movement)
    std::fprintf(stderr, "bank2 patch4 note57 %s: attack %llu/%llu held+retrigger %llu/%llu release %llu/%llu\n",
      movement ? "moving-timbre" : "fixed-timbre",
      (unsigned long long)fixture_hit[movement][0], (unsigned long long)fixture_miss[movement][0],
      (unsigned long long)fixture_hit[movement][1], (unsigned long long)fixture_miss[movement][1],
      (unsigned long long)fixture_hit[movement][2], (unsigned long long)fixture_miss[movement][2]);
#endif
  return std::ferror(stdout) ? 1 : 0;
}
