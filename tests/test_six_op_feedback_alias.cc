/* Exercise real generic fm::Voice::Render with internal_disjoint=false and
 * intentionally aliased audio scratch. Compared baseline vs candidate. */
#define main prior_six_op_engine_main
#include "test_six_op_tu_o3_engine.cc"
#undef main
int main() {
  if (!boot()) return 2;
  alignas(8) float scratch[72] = {};
  for (int bank = 0; bank < 3; ++bank) for (int patch = 0; patch < 32; ++patch) {
    init(bank);
    auto& f = engine.voice_[0];
    f.LoadPatch(engine.patches_ + patch);
    auto p = f.parameters_; p.note = 57.0f; p.velocity = 0.8f;
    p.brightness = .4f; p.envelope_control = .3f;
    for (int block = 0; block < 80; ++block) {
      for (int i = 0; i < 72; ++i) scratch[i] = float(((i * 31 + block * 13) % 101) - 50) / 64.0f;
      p.gate = block < 55;
      /* Buffers 0/1 alias; 2/3 alias. Both are legal generic API inputs. */
      float* buffers[4] = {scratch, scratch, scratch + 24, scratch + 24};
#if FM1_SIX_OP_FEEDBACK_ZERO_DISPATCH
      f.voice_.Render(p, buffers, 24u, false);
#else
      f.voice_.Render(p, buffers, 24u);
#endif
      auto& v = f.voice_;
      if (std::fwrite(scratch, sizeof scratch, 1, stdout) != 1 ||
          std::fwrite(v.operator_, sizeof v.operator_, 1, stdout) != 1 ||
          std::fwrite(v.feedback_state_, sizeof v.feedback_state_, 1, stdout) != 1 ||
          std::fwrite(&v.pitch_envelope_, sizeof v.pitch_envelope_, 1, stdout) != 1 ||
          std::fwrite(&v.gate_, sizeof v.gate_, 1, stdout) != 1) return 3;
      for (const auto& c : v.control_) {
        if (std::fwrite(&c.envelope, sizeof c.envelope, 1, stdout) != 1 ||
            std::fwrite(&c.level, sizeof c.level, 1, stdout) != 1) return 3;
      }
    }
  }
  return std::ferror(stdout) ? 4 : 0;
}
