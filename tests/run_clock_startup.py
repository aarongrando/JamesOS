#!/usr/bin/env python3
"""Exercise the real TIMER4 initializer and LCD sequence with mocked I/O."""
from pathlib import Path
import re
import subprocess
import tempfile
import host_target                      # product selection: BR_HOST_TARGET (default fm1)

root = Path(__file__).resolve().parent
firmware = root.parent / "firmware"
TARGET = host_target.target()


def source(path):
    """the source as the selected product compiles it, without comments"""
    text = host_target.select_product(path.read_text(), TARGET)
    return re.sub(r"/\*.*?\*/|//[^\n]*", "", text, flags=re.DOTALL)


def body(text, name):
    match = re.search(r"\b" + re.escape(name) + r"\s*\([^;{}]*\)\s*\{", text)
    if not match:
        raise AssertionError("missing function definition: " + name)
    start = match.end() - 1
    depth = 0
    for pos in range(start, len(text)):
        if text[pos] == "{":
            depth += 1
        elif text[pos] == "}":
            depth -= 1
            if depth == 0:
                return text[start + 1:pos]
    raise AssertionError("unclosed function: " + name)


platform = source(firmware / "src/platform.c")
startup = body(platform, "fm1_cstart")
guard = re.search(
    r"if\s*\(\s*!\s*fm1_cpu1_early_hold_before_bss\s*\(\s*\)\s*\|\|\s*"
    r"!\s*fm1_cpu1_worker_hw_reset_held\s*\(\s*\)\s*\)\s*"
    r"for\s*\(\s*;\s*;\s*\)\s*\{\s*\}", startup)
assert guard, "TIMER4 must not be repaired without a confirmed held worker"
time_init = startup.index("fm1_time_init();")
assert startup.count("fm1_time_init();") == 1
assert guard.end() < time_init < startup.index("fm1_p33_checked_read(")
assert time_init < startup.index("fm1_wdt_arm_checked(")
assert time_init < startup.index("recovery_main();") < startup.index("lcd_init();")
# Power-on click (#7). The DAC can clock the zeroed ring while the display
# wakes up. Audio rendering must still wait for the normal interrupt enable.
assert startup.count("fm1_audio_init(") == 1
audio = startup.index("fm1_audio_init(abuf, HALF_WORDS, isr_alnk0, 3);")
assert startup.index("d = _bss_start") < startup.rindex("recovery_main();") < audio
assert audio < startup.index("usb_start();") < startup.index("fm1_irq_enable_all();")
if TARGET == "smk37":
    # SMK-37 Pro (as built in JamesOS-K): no backlight pin to configure for the input matrix;
    # the flash chip is identified before rescue entry (rescue uses ota_flash_ok), the store is
    # claimed after it, and the boot does not call ota_boot_cleanup() (plan decision D4).
    assert time_init < startup.index("ota_flash_ok = (uint8_t)fl_jedec_known(") < startup.index("recovery_key()")
    assert startup.index("recovery_key()") < startup.index("smk37_store_enable()") < startup.index("lcd_init();")
    assert "fm1_lcd_enable_backlight();" not in startup and "ota_boot_cleanup();" not in startup
    assert startup.index("lcd_init();") < startup.index("smk_trim_load(") < audio
else:
    assert time_init < startup.index("fm1_lcd_enable_backlight();") < startup.index("recovery_key()")
    assert startup.index("recovery_key()") < startup.index("ota_boot_cleanup();")
    assert startup.index("ota_boot_cleanup();") < audio < startup.index("lcd_init();"), \
        "FM-1 must start silent I2S before the display's 450 ms of waits"

# The early hold and its explicitly called helpers must remain independent of
# TIMER4; this is a scoped source check, not target control-flow emulation.
early_hw = source(firmware / "hal/fm1_cpu1_early_hw.h")
early_pc = source(firmware / "hal/fm1_cpu1_early_pc_window.h")
worker_hw = source(firmware / "hal/fm1_cpu1_worker_target_hw.h")
for text, name in (
    (platform, "fm1_cpu1_early_hold_before_bss"),
    (platform, "fm1_cpu1_early_integrity"),
    (early_hw, "fm1_cpu1_early_hw_read_control"),
    (early_hw, "fm1_cpu1_early_hw_write_control"),
    (early_hw, "fm1_cpu1_early_hw_barrier"),
    (early_pc, "fm1_cpu1_early_pc_windows_match"),
    (worker_hw, "fm1_cpu1_worker_hw_reset_held"),
):
    helper = body(text, name)
    assert not re.search(r"\bfm1_(?:ticks|delay_\w+|time_init)\s*\(|\bFM1_T4_", helper), name

recovery = body(source(firmware / "src/recovery.c"), "recovery_main")
assert "lcd_init();" in recovery
assert "fm1_audio_init(" not in recovery
loader = body(source(firmware / "loader/loader.c"), "ldr_main")
assert loader.count("fm1_time_init();") == 1
assert loader.index("fm1_time_init();") < loader.index("usb_start();")
print("Startup hold, TIMER4, P33, recovery and loader source order: passed" +
      (" (SMK-37 Pro)" if TARGET == "smk37" else ""))

with tempfile.TemporaryDirectory(prefix="fm1-clock-startup-") as tmp:
    for name, defines in (("test_fm1_time_init", []),
                          ("test_fm1_time_init", ["-DFELUCCA_LOADER=1"]),
                          ("gpcnt_clock_measure_test", []),
                          ("test_lcd_crystal_wait", [])):
        target = Path(tmp) / name
        subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                        "-Wno-unused-function", *defines, str(root / (name + ".c")),
                        "-o", str(target)], check=True)
        subprocess.run([str(target)], check=True)
