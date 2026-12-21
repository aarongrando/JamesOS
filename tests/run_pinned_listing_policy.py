#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The pinned scanner listing hashes (fm1__sr_bit, fm1__sr_latch, fm1_input_tick) in tools/check_runtime_ram.py:
a listing that matches the pins passes; a changed listing only warns (a WARN line, build goes on) unless the build is
a release (tools/build.py --release sets check_runtime_ram.PINS_STRICT) or FM1_PINS_STRICT=1, when it fails. Every
other check of the audit (store counts, control transfers, register patterns) stays an error. Synthetic listings only:
no toolchain, no hardware."""
import contextlib
import io
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import check_runtime_ram as c  # noqa: E402

BIT = ["r0 <<= r1", "r0 = r0 >> 11", "r0 = r0 & 0x10", "r1 = fm1__pa_out_shadow", "r2 = [r1+0]", "r2 &= 4294967279",
       "r0 |= r2", "r2 = 0x50000", "[r2+0] = r0", "r3 = r0 | 0x8", "[r2+0] = r3", "r0 &= 4294967287", "[r2+0] = r0",
       "[r1+0] = r0", "rts"]
LATCH = ["r0 = fm1__pa_out_shadow", "r1 = [r0+0]", "r2 = r1 | 0x2", "r3 = 0x50000", "[r3+0] = r2", "r1 &= 4294967293",
         "[r3+0] = r1", "[r0+0] = r1", "rts"]
TICK = ["r0 = 0x50000", "r1 = [r0+0]", "r2 = fm1__pa_out_shadow", "[r2+0] = r1", "r0 = [r0+448]",
        "r1 = fm1__ph_out_shadow", "[r1+0] = r0", "r0 = 0", "call fm1__led_lines", "rts"]


def listing(tick_extra=()):
    def fn(name, lines):
        return f"{name}:\n" + "".join(f"\t{l}\t; comment\n" for l in lines) + f"\t.size {name}, .Lend-{name}\n"
    return fn("fm1__sr_bit", BIT) + fn("fm1__sr_latch", LATCH) + fn("fm1_input_tick", TICK + list(tick_extra))


def digest(text, name):
    import hashlib
    m = re.search(r"(?ms)^" + re.escape(name) + r":.*?^\s*\.size\s+" + re.escape(name) + r"\s*,", text)
    body = "\n".join(l.split(";", 1)[0].strip() for l in m.group(0).splitlines())
    return hashlib.sha256(body.encode()).hexdigest()


def audit(text, strict, env=None):
    """-> (errors, printed output) of the shadow GPIO codegen audit on a listing"""
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / 'build').mkdir()
        (Path(tmp) / 'build' / 'dinghy.s').write_text(text)
        c.PINS_STRICT = strict
        c.PIN_WARNINGS.clear()
        old = os.environ.get('FM1_PINS_STRICT')
        os.environ.pop('FM1_PINS_STRICT', None)
        if env is not None:
            os.environ['FM1_PINS_STRICT'] = env
        buf = io.StringIO()
        try:
            with contextlib.redirect_stdout(buf):
                errs = c._shadow_gpio_codegen(Path(tmp), expired_pwm=True, incremental_shift=True)
        finally:
            os.environ.pop('FM1_PINS_STRICT', None)
            if old is not None:
                os.environ['FM1_PINS_STRICT'] = old
        return errs, buf.getvalue()


def main():
    from test_offline_runtime import check_offline
    check_offline(c, ROOT)
    c.LLVM_TOOLCHAIN = True
    pinned = listing()
    # pin the synthetic listing as if it were the inspected one
    c.LLVM_SHIFT_BIT_BODY, c.LLVM_SHIFT_BIT_BODY_ALSO = digest(pinned, 'fm1__sr_bit'), ()
    c.LLVM_SHIFT_LATCH_BODY, c.LLVM_SHIFT_LATCH_BODY_ALSO = digest(pinned, 'fm1__sr_latch'), ()
    c.LLVM_INCREMENTAL_SHIFT_TICK_BODY, c.LLVM_INCREMENTAL_SHIFT_TICK_BODY_ALSO = digest(pinned, 'fm1_input_tick'), ()
    for strict in (True, False):
        errs, out = audit(pinned, strict)
        assert errs == [] and 'WARN' not in out, (strict, errs, out)
    changed = listing(['nop'])               # same patterns, one more instruction: only the hash moves
    new = digest(changed, 'fm1_input_tick')
    # not release, no env: warning, no error
    errs, out = audit(changed, False)
    assert errs == [], errs
    assert f"  WARN  pinned scanner listing changed: fm1_input_tick sha256 {new}; read the listing before installing; " \
           "a release build refuses it" in out, out
    assert out.count('WARN') == 1 and len(c.PIN_WARNINGS) == 1
    # release (PINS_STRICT) or the environment: failure, no warning
    for strict, env in ((True, None), (False, '1'), (True, '1')):
        errs, out = audit(changed, strict, env)
        assert errs == ['target function body differs from inspected listing: fm1_input_tick'] and 'WARN' not in out, \
            (strict, env, errs, out)
    errs, out = audit(changed, False, '0')    # only 1 means strict
    assert errs == [] and 'WARN' in out
    # a change to anything else stays an error without release: an extra store in the bit helper, no hash involved
    bad = listing().replace("\t[r1+0] = r0\t; comment\n\trts", "\t[r1+0] = r0\t; comment\n\t[r1+0] = r0\t; comment\n\trts", 1)
    errs, out = audit(bad, False)
    assert any('unexpected additional bit-helper store' in e for e in errs), errs
    # build.py hands the release state over: --release sets PINS_STRICT, a plain build clears it
    src = (ROOT / 'tools' / 'build.py').read_text()
    assert re.search(r"check_runtime_ram\.PINS_STRICT = bool\(a\.release\)", src)
    print('pinned scanner listing policy: pass on the pin, WARN on a changed listing, fail with --release or '
          'FM1_PINS_STRICT=1, other checks unchanged: passed')


if __name__ == '__main__':
    main()
