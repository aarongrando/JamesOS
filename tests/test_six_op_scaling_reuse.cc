/* Repeated/retriggered notes and patch changes, canonical SixOp state. */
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
  for (int bank = 0; bank < 3; ++bank) for (int patch = 0; patch < 32; ++patch) {
    init(bank);
    for (int block = 0; block < 240; ++block) {
      const int phase = block % 12;
      const int trig = phase == 0 ? 5 : phase < 8 ? 4 : 0;
      const int selected = block >= 96 && block < 132 ? (patch + 1) % 32 : patch;
      const float harmonics = (selected + 0.5f) / (32.0f * 1.02f);
      float note = block < 156 ? 57.0f : block < 192 ? 60.0f : 57.0f;
      if (block >= 204 && block < 216) note = 0.0f;
      if (block >= 216 && block < 228) note = -0.0f;
      const float accent = block < 168 ? .8f : .6f;
      render(trig, note, 51.0f / 127.0f, 37.0f / 127.0f, harmonics, accent, 12);
      write_canonical(12);
    }
  }
#if FM1_SIX_OP_SCALING_REUSE_TEST
  if (!plaits::fm::fm1_six_op_scaling_reuse_hits) return 5;
  std::fprintf(stderr, "same-note/velocity scaling skips: %u\n",
      plaits::fm::fm1_six_op_scaling_reuse_hits);
#endif
  return std::ferror(stdout) ? 1 : 0;
}
