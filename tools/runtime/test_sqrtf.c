/* Host check: runtime/sqrtf.c against the host libm for all 2^32 inputs (NaN outputs compared as NaN). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define sqrtf rt_sqrtf
#include "sqrtf.c"
#undef sqrtf
int main(void) {
  uint64_t bad = 0;
  for (uint64_t i = 0; i <= 0xffffffffu; ++i) {
    uint32_t u = (uint32_t)i; float x; memcpy(&x, &u, 4);
    float a = rt_sqrtf(x), b = sqrtf(x);
    uint32_t ua, ub; memcpy(&ua, &a, 4); memcpy(&ub, &b, 4);
    if (ua != ub && !(isnan(a) && isnan(b))) { if (bad++ < 10) printf("x=%08x got %08x want %08x\n", u, ua, ub); }
  }
  printf("mismatches: %llu\n", (unsigned long long)bad);
  return bad != 0;
}
