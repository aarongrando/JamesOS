#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Linked scanner/VCF RAM closure checks used by builds and offline audits.

Importing this module has no CLI side effects. The build workflow calls
``audit_candidate`` only when a RAM-placement selector is enabled; the command
line entry point can also audit an already-linked candidate without rebuilding.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import sys
import tempfile
from pathlib import Path
from typing import Any


SCANNER_RAM_SYMBOL_ALLOWLIST = (
    "fm1_timer5_irq", "fm1_input_tick", "fm1__led_lines", "fm1__sr_bit",
    "fm1__sr_latch", "fm1__sr_word", "fm1__rows", "fm1__key",
    "fm1__keys", "fm1__frame",
)
SCANNER_REQUIRED_ROOTS = ("fm1_timer5_irq", "fm1_input_tick", "fm1__sr_word")
SMK_SCANNER_ROOTS = ("fm1_timer5_irq", "fm1_input_tick")
SMK_SCANNER_HELPERS = SMK_SCANNER_ROOTS + (
    "fm1__frame", "smk_curve", "smk__key_event", "smk__keys", "smk__buttons",
    "smk__encoders", "smk__leds", "smk__padq", "smk__pad", "smk__analog",
)
SCANNER_INLINE_LEAVES = (
    "fm1__pa_out_update", "fm1__ph_out_update",
    "fm1__led_pwm_priority_mask_at", "fm1_timer5_usb_phase_due",
    "fm1_timer5_usb_phase_next",
)
VCF_RAM_SYMBOL_ALLOWLIST = (
    "_ZN6plaits22VirtualAnalogVCFEngine6RenderERKNS_16EngineParametersEPfS4_mPb",
)
# The held filter runs in RAM. Prepare dispatches both oscillator paths
# directly in flash, without the old Render<false, false, false> RAM stub.
VCF_PREPARE = "_ZN6plaits22VirtualAnalogVCFEngine7PrepareEPS0_RKNS_16EngineParametersEPfS5_mPNS0_12CoefficientsE"
VCF_OSCILLATOR = "_ZN6plaitsL16RenderOscillatorEPNS_23VariableShapeOscillatorEfffNS_7RunModeEfPfS3_m"
VCF_HELD = "_ZN6plaits23VariableShapeOscillator10RenderHeldILb0EEEvPS0_NS_7RunModeEfPfm"
VCF_MOVING = "_ZN6plaits23VariableShapeOscillator15RenderMovingXipEPS0_fffffPfm"
VCF_XIP_EDGES = ((VCF_PREPARE, VCF_OSCILLATOR), (VCF_OSCILLATOR, VCF_HELD),
                 (VCF_OSCILLATOR, VCF_MOVING))

POLICY_PATH = "firmware/src/instrument_pipeline_policy.h"
INPUT_PATH = "firmware/hal/fm1_input.h"
GPIO_INPUT_SELECTORS = (
    "FM1_INPUT_FAST_SHIFT", "FM1_INPUT_FAST_SR_SHADOW",
    "FM1_INPUT_COMPACT_SHIFT",
)
GPIO_TRACE_SCHEMA = "fm1.gpio-shift-trace-contract/v1"
VCF_SELECTOR_PATHS = (
    "firmware/plaits/upstream/plaits/dsp/oscillator/variable_shape_oscillator.h",
    "firmware/plaits/upstream/plaits/dsp/engine2/virtual_analog_vcf_engine.cc",
)
ARTIFACT_PATHS = ("build/dinghy.bin", "build/dinghy.dis", "build/dinghy.symbols", "build/dinghy.s")


AUDITED_SELECTOR_NAMES = frozenset((
    "FM1_INPUT_SCANNER_RAM", "FM1_PLAITS_VCF_RENDER_RAM",
    "FM1_RUNTIME_IRQ_PROFILE", "FM1_RUNTIME_CHUNK_PROFILE", "FM1_DRUM_PROFILE",
    "FM1_INPUT_FAST_SHIFT", "FM1_INPUT_FAST_SR_SHADOW", "FM1_INPUT_COMPACT_SHIFT",
    "FM1_INPUT_SHADOW_RESYNC", "FM1_INPUT_SKIP_EXPIRED_PWM",
    "FM1_INPUT_INCREMENTAL_SHIFT",
))

# Files firmware/product.h may include (paths relative to firmware/); each is audited like product.h itself.
FORCED_HEADER_INCLUDES = frozenset(("plaits/profiles/fm1_smk37.h",))

def selector_overrides_from_flags(flags: list[str], candidate: Path | None = None) -> dict[str, int]:
    """Resolve audited command-line -D selectors; reject ambiguous forms."""
    if not isinstance(flags, list) or any(not isinstance(f, str) for f in flags):
        raise ValueError("compiler_flags must be a list of strings")
    result: dict[str, int] = {}
    for index, flag in enumerate(flags):
        if (flag.startswith("@") or flag.startswith("-Wp,") or flag == "-Xpreprocessor" or
            flag.startswith("-imacros") or (flag.startswith("-include") and flag != "-include")):
            raise ValueError(f"opaque preprocessor flags are not supported: {flag}")
        if flag == "-include":
            if candidate is None or index + 1 >= len(flags) or flags[index + 1] != "firmware/product.h":
                raise ValueError("unverified forced header")
            product = (Path(candidate) / "firmware/product.h").read_text()
            # The product header may include the Plaits package's device profile and nothing else; that file
            # is held to the same rule (no further include, no audited selector).
            texts = [product]
            for line in re.findall(r"^\s*#\s*include\b.*$", product, re.M):
                included = re.fullmatch(r'\s*#\s*include\s+"([^"]+)"\s*', line)
                if not included or included.group(1) not in FORCED_HEADER_INCLUDES:
                    raise ValueError("forced product header can modify audited selectors")
                texts.append((Path(candidate) / "firmware" / included.group(1)).read_text())
            if any(re.search(r"^\s*#\s*include\b", text, re.M) for text in texts[1:]) or any(
                    re.search(r"^\s*#\s*(?:define|undef)\s+" + re.escape(n) + r"\b", text, re.M)
                    for text in texts for n in AUDITED_SELECTOR_NAMES):
                raise ValueError("forced product header can modify audited selectors")
        if flag in ("-D", "-U"):
            raise ValueError("split -D/-U arguments are not supported")
        if not (flag.startswith("-D") or flag.startswith("-U")):
            continue
        action, body = flag[:2], flag[2:]
        name = body.split("=", 1)[0]
        if name not in AUDITED_SELECTOR_NAMES:
            if any(body.startswith(n + "(") for n in AUDITED_SELECTOR_NAMES):
                raise ValueError(f"unsupported function-like audited selector: {flag}")
            continue
        if action != "-D" or name in result:
            raise ValueError(f"unsupported or duplicate audited selector: {flag}")
        token = body[len(name):]
        if token not in ("", "=0", "=1"):
            raise ValueError(f"audited selector requires literal 0 or 1: {flag}")
        result[name] = 0 if token == "=0" else 1
    return result


SELECTOR_SOURCE_PATHS = (POLICY_PATH, INPUT_PATH, *VCF_SELECTOR_PATHS,
                         "firmware/hal/fm1_drum_profile.h", "firmware/product.h")

def _selector_source_hashes(candidate: Path) -> dict[str, str]:
    return {path: hashlib.sha256((Path(candidate) / path).read_bytes()).hexdigest()
            for path in SELECTOR_SOURCE_PATHS}

def verified_offline_build(candidate: Path, artifact_dir: Path, target: str | None = None) -> dict[str, Any]:
    """Recover the audited mode only after cross-checking compiler flags, sources and linked evidence."""
    candidate, artifact_dir = Path(candidate), Path(artifact_dir)
    try:
        settings = json.loads((artifact_dir / "build-settings.json").read_text())
        report_path = artifact_dir / "runtime-ram-audit.json"
        report_bytes = report_path.read_bytes()
        report = json.loads(report_bytes)
        summary = settings["runtime_ram_audit"]
        expected_hash = summary["report_sha256"]
        if hashlib.sha256(report_bytes).hexdigest() != expected_hash:
            raise ValueError("stale runtime audit report")
        if (report["schema"] != "fm1.runtime-ram-build-audit/v1" or report["passed"] is not True or
                report["errors"] or any(summary[k] != report[k]
                                        for k in ("passed", "qualification_eligible", "classification"))):
            raise ValueError("runtime audit report failed or disagrees with build settings")
        flags = settings["compiler_flags"]
        overrides = selector_overrides_from_flags(flags, candidate)
        products = [f for f in flags if re.match(r"-[DU]BR_PRODUCT\b", f)]
        if products == ["-DBR_PRODUCT=BR_PRODUCT_ID_FM1"]:
            product, model = "fm1", "FM-1"
        elif products == ["-DBR_PRODUCT=BR_PRODUCT_ID_SMK37"]:
            product, model = "smk37", "SMK-37 Pro"
        else:
            raise ValueError("missing or conflicting product selector")
        if target is not None and target != product:
            raise ValueError("artifact product does not match requested target")
        if (not settings["product_identity"].startswith(model + "_") or
                settings.get("target", model) != model or
                (report["scanner"] and report["scanner"].get("target", "FM-1") != model)):
            raise ValueError("product identity or scanner report disagrees with product selector")
        compiler = [f for f in flags if re.match(r"-[DU]FM1_TOOLCHAIN_PI32V2_LLVM\b", f)]
        llvm = compiler == ["-DFM1_TOOLCHAIN_PI32V2_LLVM=1"]
        if ((compiler and not llvm) or llvm != (settings.get("llvm_units") == "all") or
                llvm != settings.get("toolchain", "").startswith("pi32v2-llvm") or
                (not llvm and "llvm_units" in settings)):
            raise ValueError("inconsistent or mixed compiler evidence for scanner pins")
        if report.get("effective_overrides") != overrides:
            raise ValueError("effective overrides differ")
        if report.get("selector_source_sha256") != _selector_source_hashes(candidate):
            raise ValueError("missing or stale selector source hashes")
        expected = configured_selectors(candidate, overrides)
        if report.get("selectors") != expected:
            raise ValueError("recorded selectors disagree with effective compiler flags")
        if any(report["selected"][k] is not bool(report[k]) or (expected[k] and not report[k])
               for k in ("scanner", "vcf")):
            raise ValueError("selection disagrees with linked audit")
        if type(settings["runtime_profile_explicit"]) is not bool:
            raise ValueError("malformed runtime profile flag")
        linked = [report[k] for k in ("scanner", "vcf") if report["selected"][k]]
        if not linked or not all(r and r["passed"] is True and not r["errors"] for r in linked):
            raise ValueError("missing or failed linked audit")
        for name in ("dinghy.bin", "dinghy.dis", "dinghy.symbols", "dinghy.s"):
            actual = hashlib.sha256((artifact_dir / name).read_bytes()).hexdigest()
            if any(r["artifact_sha256"].get("build/" + name) != actual for r in linked):
                raise ValueError("stale linked artifact: " + name)
        # The keyboard uses a separate scanner. The FM-1 header still exists in its source tree.
        gpio = tuple(expected["gpio_shift"][k] for k in GPIO_INPUT_SELECTORS)
        return dict(overrides=overrides, smk37=product == "smk37", llvm=llvm,
                    shadow_gpio=product == "fm1" and gpio == (1, 1, 0),
                    expired_pwm=product == "fm1" and expected["skip_expired_pwm"] == 1,
                    experimental_gpio_shift=product == "fm1" and gpio == (1, 1, 1),
                    runtime_profile=settings["runtime_profile_explicit"], classification=report["classification"],
                    qualification_eligible=report["qualification_eligible"])
    except (OSError, KeyError, TypeError, AttributeError, json.JSONDecodeError) as exc:
        raise ValueError(f"missing or malformed build evidence: {exc}") from exc


def verified_offline_overrides(candidate: Path, artifact_dir: Path, target: str) -> dict[str, int]:
    return verified_offline_build(candidate, artifact_dir, target)["overrides"]


def _read_text(candidate: Path, relative: str, errors: list[str]) -> str:
    try:
        return (candidate / relative).read_text()
    except OSError as exc:
        errors.append(f"missing or unreadable {relative}: {exc}")
        return ""


def _macro(candidate: Path, relative: str, name: str, default: Any = None) -> Any:
    try:
        text = (candidate / relative).read_text()
    except OSError:
        return default
    if name in AUDITED_SELECTOR_NAMES:
        definitions = list(re.finditer(r"^\s*#\s*(?:define|undef)\s+" + re.escape(name) + r"\b[^\n]*", text, re.M))
        guarded = re.search(r"(?m)^#ifndef\s+" + re.escape(name) + r"\s*\n#define\s+" + re.escape(name) + r"\s+([01])(?:\s*/\*[^\n]*\*/)?\s*\n#endif\s*$", text)
        if not definitions and name in ("FM1_INPUT_SHADOW_RESYNC", "FM1_INPUT_SKIP_EXPIRED_PWM",
                                            "FM1_INPUT_INCREMENTAL_SHIFT"):
            return default
        if len(definitions) != 1 or not guarded:
            raise ValueError(f"unverified guarded selector default: {relative}: {name}")
    match = re.search(r"^\s*#define\s+" + re.escape(name) + r"\s+([^\s/]+)",
                      text, re.M)
    if not match:
        return default
    token = match[1]
    if token in ("0", "1"):
        return int(token)
    return token



def _effective_macro(candidate: Path, relative: str, name: str, default: Any = None,
                     overrides: dict[str, int] | None = None) -> Any:
    value = _macro(candidate, relative, name, default)
    if overrides is not None and name in overrides:
        return overrides[name]
    return value

def _selector_is_configured(value: Any) -> bool:
    # Treat malformed nonzero tokens as selected so the audit fails closed.
    return value not in (None, 0, "0")


def configured_selectors(candidate: Path, overrides: dict[str, int] | None = None) -> dict[str, Any]:
    """Read selector values without compiling or requiring linked artifacts."""
    candidate = Path(candidate).resolve()
    read = lambda path, name, default=0: _effective_macro(candidate, path, name, default, overrides)
    scanner = read(POLICY_PATH, "FM1_INPUT_SCANNER_RAM", 0)
    vcf_values = [read(path, "FM1_PLAITS_VCF_RENDER_RAM", 0)
                  for path in VCF_SELECTOR_PATHS]
    irq_trace = read(POLICY_PATH, "FM1_RUNTIME_IRQ_PROFILE", 0)
    chunk_trace = read(POLICY_PATH, "FM1_RUNTIME_CHUNK_PROFILE", 0)
    drum_profile = read("firmware/hal/fm1_drum_profile.h",
                          "FM1_DRUM_PROFILE", 0)
    return {
        "scanner": _selector_is_configured(scanner),
        "vcf": any(_selector_is_configured(value) for value in vcf_values),
        "scanner_ram": scanner,
        "vcf_ram": vcf_values,
        "runtime_irq_profile": irq_trace,
        "runtime_chunk_profile": chunk_trace,
        "drum_profile": drum_profile,
        "shadow_resync": read(INPUT_PATH, "FM1_INPUT_SHADOW_RESYNC", 0),
        "skip_expired_pwm": read(INPUT_PATH, "FM1_INPUT_SKIP_EXPIRED_PWM", 0),
        "gpio_shift": {
            name: read(INPUT_PATH, name, 0)
            for name in GPIO_INPUT_SELECTORS
        },
    }


def gpio_trace_contract(candidate: Path, *, experimental: bool = False,
                        shadow: bool = False, overrides: dict[str, int] | None = None
                        ) -> tuple[dict[str, Any], list[str]]:
    """Describe the modeled SER/SRCLK/RCLK write sequence and enforce its selector tuple.

    The trace is a register-write contract, not an electrical timing proof.
    The compact experimental sequence deliberately remains outside release
    qualification until target setup/hold and pulse-width evidence is supplied.
    """
    values = {
        name: _effective_macro(candidate, INPUT_PATH, name, 0, overrides)
        for name in GPIO_INPUT_SELECTORS
    }
    if experimental and shadow:
        raise ValueError("GPIO experimental modes are mutually exclusive")
    expected = ({name: 1 for name in GPIO_INPUT_SELECTORS} if experimental else
                dict(zip(GPIO_INPUT_SELECTORS, (1, 1, 0))) if shadow else
                {name: 0 for name in GPIO_INPUT_SELECTORS})
    errors = [
        f"GPIO trace selector {name} must be {value}, got {values[name]!r}"
        for name, value in expected.items() if values[name] != value
    ]
    if experimental:
        expected_mode = "experimental-compact-shadow"
        writes_per_word = 34
        bit_writes = [
            {"write": "SER=data[i], SRCLK=0", "edge": "may lower the prior bit's SRCLK"},
            {"write": "SER=data[i], SRCLK=1", "edge": "SRCLK rising captures data[i]"},
        ]
        latch_writes = [
            {"write": "RCLK=1, SRCLK=1", "edge": "latch rising after bit 15"},
            {"write": "RCLK=0, SRCLK=1", "edge": "latch falling"},
        ]
        setup_hold = {
            "setup": "SER is written with SRCLK low, then one PA OUT write raises SRCLK.",
            "hold": "After each rising edge, the next bit's SER update coincides with SRCLK falling.",
            "pulse_width": "SRCLK high and low phases are each separated by one PA OUT write; no explicit delay is inserted.",
        }
    else:
        expected_mode = "original-three-write"
        writes_per_word = 50
        bit_writes = [
            {"write": "SER=data[i], SRCLK held low", "edge": "data setup"},
            {"write": "SER=data[i], SRCLK=1", "edge": "SRCLK rising captures data[i]"},
            {"write": "SER=data[i], SRCLK=0", "edge": "SRCLK falling"},
        ]
        latch_writes = [
            {"write": "RCLK=1, SRCLK=0", "edge": "latch rising after bit 15"},
            {"write": "RCLK=0, SRCLK=0", "edge": "latch falling"},
        ]
        setup_hold = {
            "setup": "SER is written with SRCLK low, then one PA OUT write raises SRCLK.",
            "hold": "SRCLK remains high until a separate PA OUT write lowers it; SER stays unchanged through that edge.",
            "pulse_width": "SRCLK high and low phases are each separated by one PA OUT write; no explicit delay is inserted.",
        }
    if shadow:
        expected_mode = "experimental-shadow-three-write"
    selector_tuple = tuple(values[name] for name in GPIO_INPUT_SELECTORS)
    mode = ({(1, 1, 1): "experimental-compact-shadow",
             (0, 0, 0): "original-three-write",
             (1, 1, 0): "experimental-shadow-three-write"}.get(selector_tuple, "selector-mismatch"))
    report = {
        "schema": GPIO_TRACE_SCHEMA,
        "mode": mode,
        "expected_mode": expected_mode,
        "selectors": values,
        "selector_tuple_matches": not errors,
        "pin_mapping": {
            "SER": "PA4",
            "SRCLK": "PA3",
            "RCLK": "PA1",
        },
        "word_order": "MSB first: data[i] = (word >> (15-i)) & 1 for i=0..15",
        "per_bit_write_sequence": bit_writes,
        "latch_write_sequence": latch_writes,
        "rising_edges_per_word": 16,
        "latch_pulses_per_word": 1,
        "gpio_out_writes_per_word": writes_per_word,
        "input_sample_schedule": {
            "polled": "fm1_input_scan waits FM1_SETTLE_US (10 us by default) after the latch before sampling rows",
            "timer5": "the newly latched column is sampled on the next scanner tick before the next shift",
        },
        "setup_hold_and_timing": setup_hold,
        "electrical_timing_verified": False,
        "timing_scope": "Register-write order only. GPIO bus completion time, pin skew, serial-register setup/hold, and SRCLK/RCLK pulse widths require measurement on the target board.",
        "host_trace_oracle": ("external: gpio-compact-qualification/tests/run_gpio_compact.py (normalized 110/111 mock traces)" if experimental else "external: gpio-shadow-qualification/tests/run_gpio_shadow_110.py (000/110 mock traces)"),
        "experimental_requires_hardware_control_check": experimental or shadow,
    }
    return report, errors


# Both products keep these records across resets and firmware updates. Development
# captures and their distribution reservations occupy the same slots. The offsets
# are relative to NOINIT in firmware/app.ld. Only append records after this prefix.
NOINIT_BASE, NOINIT_LIMIT = 0x01C7C000, 0x01C7FD50
RETAINED_RECORDS = (
    (0x000, 0x040, "fm1_crash"),
    (0x040, 0x00C, "bootguard"),
    (0x04C, 0x028, "fm1_cpu1_early_record"),
    (0x074, 0x008, "fm1_cpu1_early_cookie"),
    (0x07C, 0x024, "fm1_cpu1_early_snapshot"),
    (0x0A0, 0x018, "fm1_cpu1_early_trace_reserved", "fm1_cpu1_early_trace"),
    (0x0B8, 0x188, "fm1_fault_diag"),
    (0x240, 0x340, "fm1_fault_bundle"),
    (0x580, 0x014, "br_fx_progress_reserved", "br_fx_progress_retained"),
    (0x594, 0x02C, "fm1_foreground_journal"),
    (0x5C0, 0x050, "fm1_fault_popframe_reserved", "fm1_fault_popframe_diag"),
    (0x610, 0x1A4, "fm1_fault_c1_timeout_reserved", "fm1_fault_c1_timeout_record"),
    (0x7B4, 0x048, "fm1_fault_c0_stack_window_reserved", "fm1_fault_c0_stack_window_record"),
    (0x7FC, 0x060, "fm1_fault_ram_code_reserved", "fm1_fault_ram_code_record"),
    (0x85C, 0x25C, "fm1_fault_c1_context_reserved", "fm1_fault_c1_context_record"),
    (0xAB8, 0x0F0, "fm1_fault_dual_code_reserved", "fm1_fault_dual_code_record"),
    (0xBA8, 0x048, "fm1_power_fault_reserved", "fm1_power_fault_record"),
    (0xBF0, 0x088, "fm1_vpd_fault_reserved", "fm1_vpd_fault"),
    (0xC78, 0x0C0, "fm1_vpd_attempts"),
)


def retained_layout_errors(text: str) -> list[str]:
    """Check linked addresses and sizes, including aliases and any appended NOINIT data."""
    errors, objects = [], []
    for line in text.splitlines():
        if ".noinit" not in line:
            continue
        fields = line.split()
        if "O" not in fields:
            continue  # only object symbols allocate records
        try:
            if not fields[-3].startswith(".noinit"):
                continue
            address, size = int(fields[0], 16), int(fields[-2], 16)
        except (IndexError, ValueError):
            errors.append(f"NOINIT malformed object symbol: {line}")
            continue
        objects.append((address, size, fields[-1]))
    expected = {name: (NOINIT_BASE + offset, size) for offset, size, *names in RETAINED_RECORDS for name in names}
    previous_end = NOINIT_BASE
    seen = set()
    prefix_end = NOINIT_BASE + sum(RETAINED_RECORDS[-1][:2])
    for address, size, name in sorted(objects):
        if address < previous_end or not size or address + size > NOINIT_LIMIT:
            errors.append(f"NOINIT {name} at {address:#x}+{size:#x} overlaps another record or exceeds its region")
        previous_end = max(previous_end, address + size)
        if name in expected:
            if (address, size) != expected[name]:
                start, length = expected[name]
                errors.append(f"NOINIT {name} at {address:#x}+{size:#x}, expected {start:#x}+{length:#x}")
            seen.add(name)
        elif address < prefix_end:
            errors.append(f"NOINIT {name} must be appended after the retained prefix at {prefix_end:#x}")
    for _, _, *names in RETAINED_RECORDS:
        if not seen.intersection(names):
            errors.append("NOINIT missing " + " or ".join(names))
    return errors


def parse_symbols(text: str) -> dict[str, tuple[int, str, bool]]:
    """Parse objdump -t lines into name -> (address, section, is_function)."""
    symbols: dict[str, tuple[int, str, bool]] = {}
    for line in text.splitlines():
        fields = line.split()
        if len(fields) >= 4 and re.fullmatch(r"[0-9a-fA-F]+", fields[0]):
            section = fields[-3] if len(fields) >= 3 else ""
            is_function = "F" in fields[1:-2]
            try:
                symbols[fields[-1]] = (int(fields[0], 16), section, is_function)
            except ValueError:
                continue
    return symbols


def _ram_bounds(symbols: dict[str, tuple[int, str, bool]], errors: list[str]) -> tuple[int, int] | None:
    start = symbols.get("_ra_start")
    end = symbols.get("_ra_end")
    if not start:
        errors.append("missing required RAM-audio start symbol: _ra_start")
    if not end:
        errors.append("missing required RAM-audio end symbol: _ra_end")
    if not start or not end:
        return None
    lo, hi = start[0], end[0]
    if start[1] != ".ram_audio" or end[1] != ".ram_audio" or hi <= lo:
        errors.append("malformed RAM-audio bounds (_ra_start/_ra_end)")
        return None
    return lo, hi


def _read_linked(candidate: Path, errors: list[str]) -> tuple[dict[str, tuple[int, str, bool]], str,
                                                           dict[str, str]]:
    texts: dict[str, str] = {}
    hashes: dict[str, str] = {}
    for relative in ARTIFACT_PATHS:
        path = candidate / relative
        try:
            raw = path.read_bytes()
        except OSError as exc:
            errors.append(f"missing or unreadable {relative}: {exc}")
            texts[relative] = ""
            continue
        hashes[relative] = hashlib.sha256(raw).hexdigest()
        if relative.endswith(".symbols") or relative.endswith(".dis"):
            texts[relative] = raw.decode("utf-8", errors="replace")
        else:
            texts[relative] = ""
    symbols = parse_symbols(texts.get("build/dinghy.symbols", ""))
    return symbols, texts.get("build/dinghy.dis", ""), hashes


def _belongs(name: str, roots: tuple[str, ...]) -> bool:
    return any(name == root or name.startswith(root + ".") for root in roots)


def _disassembly_bodies(disassembly: str) -> dict[str, bool]:
    """Return labels and whether each has at least one decoded instruction."""
    bodies: dict[str, bool] = {}
    current: str | None = None
    instruction = re.compile(
        r"^\s*[0-9a-fA-F]+:\s+(?:(?:[0-9a-fA-F]{2})\s+)+\S")
    for line in disassembly.splitlines():
        label = re.fullmatch(r"([A-Za-z_.$][\w.$]*):", line.strip())
        if label:
            current = label[1]
            bodies.setdefault(current, False)
        elif current is not None and instruction.match(line):
            bodies[current] = True
    return bodies



INCREMENTAL_SHIFT_TICK_BODY = "cc1e5f0d74b68ab518bd645a9ac0a1042fbd38261b2ba70dffeb9ae3117546ea"  # 3403 two dim lengths
# Same instructions and the same three port stores as the 3403 listing; the click track and MPE added
# fields to the instrument state, so five data offsets moved by 8, one byte store now uses a short
# offset (324 -> 128) and the merged-globals label is renumbered (compared line by line with 3453).
INCREMENTAL_SHIFT_TICK_BODY_ALSO = ("e99e4ef3ee69d027be6a5daf952e880800c3fbb18dc84e99a317a06c5520418f",)
# Same nine latch instructions as the inspected helper; only the trailing .Lfunc_end number moved.
INCREMENTAL_SHIFT_LATCH_BODY = "8253da485d9e82dc62d323513ef4b672ed3f9d03120a386826f591307aba1893"


# Set by tools/build.py when the image is compiled by pi32v2-llvm (LLVM 23) instead of JieLi's clang 4.0.1.
# The shadow-GPIO audit pins one compiler's inspected listing, so each compiler has its own pins.
LLVM_TOOLCHAIN = False

# The pinned listing hashes of fm1__sr_bit, fm1__sr_latch and fm1_input_tick. A mismatch of only these hashes is an
# error when PINS_STRICT is set (the default here; tools/build.py clears it for a build that is not a release) or when
# the environment has FM1_PINS_STRICT=1; otherwise it prints one WARN line per symbol and the build goes on. Every
# other check of the audit stays an error. Read the listing against the pinned one before installing such a build.
PINS_STRICT = True
PIN_WARNINGS: list[str] = []


def _pins_strict() -> bool:
    return PINS_STRICT or os.environ.get("FM1_PINS_STRICT") == "1"


def _pin_mismatch(errors: list[str], name: str, digest: str) -> None:
    """a pinned listing hash that does not match: an error when strict, else a loud WARN line"""
    if _pins_strict():
        errors.append("target function body differs from inspected listing: " + name)
        return
    line = (f"  WARN  pinned scanner listing changed: {name} sha256 {digest}; read the listing before installing; "
            "a release build refuses it")
    PIN_WARNINGS.append(line)
    print(line, flush=True)

# pi32v2-llvm 23.1.6 + pair-spill fix, build 3413 source, inspected 2026-11-25 against the JieLi listing:
# fm1__sr_bit: data bit by shift and mask (no branch), then the same three port stores (data, clock high,
# clock low) and the shadow store. fm1__sr_latch: instruction for instruction the JieLi sequence.
# fm1_input_tick: same port reads into the two shadows before the first LED call, same order of
# led_lines / rows / sr_bit / keys / timer wait / sr_bit loop / sr_latch / led_lines / keys / frame
# (frame is a tail call), same LED masks and shift word.
LLVM_SHIFT_BIT_BODY = "2fc888b56751966c4ff0192b7e2946988b321cb3210286a3e42f4841c4c947a7"
LLVM_SHIFT_LATCH_BODY = "73d82823594af513eb936eef9c00a8325a44c1522cab1f5f3c1ac71a07b9601a"
# Build 3567 source (feat/midi-out afcf1b6: midi_out_service added in usb.c, ahead of the two helpers in the
# unit): both listings are the inspected ones instruction for instruction; only the compiler's end label is
# renumbered (.Lfunc_end102 -> .Lfunc_end104 in fm1__sr_bit, .Lfunc_end104 -> .Lfunc_end106 in fm1__sr_latch;
# one line each). fm1_input_tick is unchanged (c61dfbbd...). Compared line by line 2026-12-05.
# Compared with the 3619 listing on 2026-12-13. Only the end labels move
# in the two shift helpers (104 to 109 and 106 to 111).
# The packed RAM startup adds one function before these helpers. Compared
# 9052 with 9049 on 2026-12-19. Only .Lfunc_end109/111 move to 110/112.
# Both helpers have identical linked bytes and the tick listing is unchanged.
LLVM_SHIFT_BIT_BODY_ALSO = ("e5e371b6065d0508d13eae858fd9ea2f1a240e1bd8b684ec66cc72ff30d09b33",
                            "df4bbadfd8ada04f92c99527ed88adb4fda948f97d05dd96e5e94d5c087bc4ce",
                            "44ef2bd60801259b15b86a0fdc2905d8505b78a531f8280d51f6a98b02f7128f",)
LLVM_SHIFT_LATCH_BODY_ALSO = ("795633f78a4d6399bdefc21902c90709e5484249a87d508a94dc3d5ac2441ad5",
                              "aa5c323dbb8c91eaaaa5f9135efa341316da8356845c549471ff1f0bdb53b668",
                              "0c83cd956af2c6952fd3de7d44e40dc242d2f4ba36926887899affb838608ae1",)
LLVM_INCREMENTAL_SHIFT_TICK_BODY = "ce351872a845d6aa46ea2b9e10e9a22b5367fc954609153554235a94e947363f"
# Build 3486 source (click track and MPE fields in the instrument state): the same listing with the LED
# line table 8 bytes further (b[..+176] -> b[..+184], two places); compared line by line 2026-11-25.
# Build 3507 source (jcp-fast e9429c9: the control protocol's send bookkeeping among the merged globals): the same
# listing with the LED line table at b[..+212] instead of b[..+184] (two places); compared line by line 2026-11-28.
# The last entry moves fm1_led to .L_MergedGlobals.11+8. The row and column
# address calculations now precede the two +8 loads. Registers change, but the
# shadow stores, call order, 19-tick wait, key branches and frame exit match 3619.
LLVM_INCREMENTAL_SHIFT_TICK_BODY_ALSO = ("9b15bec747016adf562ddd2c9a726a69b23982d4f733f88fe0545a0670c950d6",
                                         "9f56dcd16de5688a38429b64c5254e2c2c53322f4c01bdbb5564ac3fefa3683a",
                                         # Build 3509 source (jcp-fast 0cbeb2e, the streamed parts sent on the instrument): the
                                         # same listing with the table at b[..+220] (two places); compared line by line 2026-11-28.
                                         "a8cca5ceefd6ee0de121ab8567e4074e3685f4158c360ec7a1ead8c6a81ac4fc",
                                         # Build 3540 source (exp/pixel-icons-25d 525fee3: the pixel pictures' pen state adds one
                                         # group of merged globals before this one): the same listing with the group named
                                         # .L_MergedGlobals.10 instead of .9 (one line); the group itself is unchanged (the same 68
                                         # variables at the same offsets, the LED table at +220); compared line by line 2026-12-03.
                                         "c61dfbbd435baadd72c82c048f085994cc2a37262d89daf6a5c20bb5bd111dc3",
                                         # Build 3574 source (fix/audit-blocked-control 5584d05: the input-stall, halt-message and
                                         # upload-time variables join this group of merged globals): the same listing with the LED
                                         # table at b[..+240] instead of b[..+220] (two places); the listing's .set lines give
                                         # fm1_led at .L_MergedGlobals.10+220 in build 3571 and +240 here; compared line by line
                                         # 2026-12-06.
                                         "f030b362abc2ebc3401f09a0b9bc3f8d5774d166b569bf0176038b47abd016a0",
                                         # Build 3587 source (v1.1.x 9b276ae, fix/midi-cable-pull merged: br_midi_sensing, 8 bytes, takes
                                         # .L_MergedGlobals.10+240, so fm1_led moves to the start of a group of its own,
                                         # .L_MergedGlobals.11): the same calls in the same order (led_lines, rows, sr_bit, keys,
                                         # the 67588 timer wait, the sr_bit loop, sr_latch, led_lines, keys, then the goto to
                                         # fm1__frame), the same 0x50000 port reads into the two shadows, the same LED masks and shift
                                         # word, the same two stores (fm1_in+row+128, and col | 0x80 at the scan state +1); the LED
                                         # table read as b[.L_MergedGlobals.11+row] and +col instead of b[.10+row+240] and +col+240,
                                         # both group bases kept on the stack (frame 4 -> 8 bytes), registers renamed, and the end's
                                         # two keys/return tests ordered differently with the same outcome; fm1__sr_bit and
                                         # fm1__sr_latch unchanged. Compared line by line with build 3585 (v1.1.x 6079a6a) on 2026-12-07.
                                         "a0bece9b4de07f7cf0a82e129e5e8f27bac3589e1d5561c5ee3b1fa007b55e50",
                                         # Build 3586 source (v1.0.x 06fbb3a, fix/midi-cable-pull: br_midi_sensing, 8 bytes, placed at
                                         # .L_MergedGlobals.9+220): the same listing with the table at b[..+228] instead of
                                         # b[..+220] (two places); compared line by line with build 3584 on 2026-12-07.
                                         "7ec5240029daa5bfd616e22e522b674b7ee7f6866a8dbeaa5e7ed3e19806c552",
                                         "777a52f9f2e9a8f87cc19f50bc997350393782c44492a4fe08490aa250d21c0e",
                                         # 4030 vs 4023, inspected 2026-12-16. Only the two fm1_led reads
                                         # move from +8 to +12, matching .set fm1_led, .L_MergedGlobals.11+12.
                                         "ff16265c52c415cfd97ff73f9e12db6fc654918b4b76aa93364140723977e51f",
                                         # Build 9024 source (exp/drum-kit-1218 37d8d5e7, the HALF LED level) against 9012's
                                         # (ff16265c...): the five LED layers are read from one array, fm1_led_rows, at +0 (DIM),
                                         # +11 (MID), +33 (BRIGHT) and +44 (backlight) instead of from four; after the latch the
                                         # next column's BRIGHT row gets its HALF row (+22) or-ed in when the frame count
                                         # (fm1_in+240) & 7 is 0. The same shadow stores, port reads, call order, 19-tick wait, key
                                         # branches and frame exit; frame 8 -> 12 bytes, registers renamed. fm1__sr_bit and
                                         # fm1__sr_latch unchanged. Compared line by line 2026-12-18.
                                         "e195cd79047ae84f7bb98a81a8a543739681e67a5798e5c54bdf3cbf055fc325",
                                         # Build 9218 source (5fab9730, pi32v2-23.1.8-4) against 9150's (e195cd79...): the DIM, MID,
                                         # BRIGHT and backlight reads of the row stand before the last step of the shift word instead
                                         # of after it, in other registers and with the same masks; the fm1_led_bg_ns read whose value
                                         # nothing uses is jumped over instead of predicated; labels renumbered. The same port reads
                                         # and shadow stores, call order, 19-tick wait, key branches and frame exit. fm1__sr_bit and
                                         # fm1__sr_latch unchanged. The same listing in 9209 and 9215. Compared line by line, and the
                                         # masks over every input, 2026-12-23.
                                         "3d1e6d3e177e4d4e51ba50b4c1ad6c19e44a6b0bf1ae5ff8b19bb68d5a39f5bb")


def _shadow_gpio_codegen_llvm(body, errors: list[str], *, compact: bool, expired_pwm: bool,
                              incremental_shift: bool) -> list[str]:
    """The same audit for pi32v2-llvm's listing. Only the configuration that was inspected is accepted."""
    if compact or not expired_pwm or not incremental_shift:
        errors.append("pi32v2-llvm shadow GPIO codegen is inspected only for noncompact expired-PWM incremental shift")
        return errors
    bit, latch, tick = body("fm1__sr_bit"), body("fm1__sr_latch"), body("fm1_input_tick")
    bit_pattern = (r"r0 <<= r1\s+r0 = r0 >> 11\s+r0 = r0 & 0x10\s+"
                   r"r1 = fm1__pa_out_shadow\s+r2 = \[r1\+0\]\s+r2 &= 4294967279\s+r0 \|= r2\s+"
                   r"r2 = 0x50000\s+\[r2\+0\] = r0\s+r3 = r0 \| 0x8\s+\[r2\+0\] = r3\s+"
                   r"r0 &= 4294967287\s+\[r2\+0\] = r0\s+\[r1\+0\] = r0\s+rts")
    latch_pattern = (r"r0 = fm1__pa_out_shadow\s+r1 = \[r0\+0\]\s+r2 = r1 \| 0x2\s+r3 = 0x50000\s+"
                     r"\[r3\+0\] = r2\s+r1 &= 4294967293\s+\[r3\+0\] = r1\s+\[r0\+0\] = r1\s+rts")
    store = r"(?m)^\[[^\n]+\]\s*="
    if len(re.findall(store, bit)) != 4 or re.search(r"\b(?:call|goto|if|ifs)\b", bit):
        errors.append("unexpected additional bit-helper store or control transfer")
    if len(re.findall(store, latch)) != 3 or re.search(r"\b(?:call|goto|if|ifs)\b", latch):
        errors.append("unexpected additional latch-helper store or control transfer")
    if not re.search(bit_pattern, bit):
        errors.append("shadow bit codegen differs from inspected three-store target sequence")
    if not re.search(latch_pattern, latch):
        errors.append("shadow latch codegen differs from inspected two-store target sequence")
    for name, text, expected in (("fm1__sr_bit", bit, LLVM_SHIFT_BIT_BODY),
                                 ("fm1__sr_latch", latch, LLVM_SHIFT_LATCH_BODY),
                                 ("fm1_input_tick", tick, LLVM_INCREMENTAL_SHIFT_TICK_BODY)):
        digest = hashlib.sha256(text.encode()).hexdigest()
        also = {"fm1__sr_bit": LLVM_SHIFT_BIT_BODY_ALSO, "fm1__sr_latch": LLVM_SHIFT_LATCH_BODY_ALSO,
                "fm1_input_tick": LLVM_INCREMENTAL_SHIFT_TICK_BODY_ALSO}[name]
        if digest != expected and digest not in also:
            _pin_mismatch(errors, name, digest)
    resync = re.search(r"r0 = 0x50000\s+r1 = \[r0\+0\]\s+r2 = fm1__pa_out_shadow\s+\[r2\+0\] = r1\s+"
                       r"r0 = \[r0\+448\]\s+r1 = fm1__ph_out_shadow\s+\[r1\+0\] = r0\s+"
                       r"r0 = 0\s+call fm1__led_lines", tick)
    if not resync or tick.find("call fm1__led_lines") != resync.end() - len("call fm1__led_lines"):
        errors.append("shadow resync codegen differs from inspected sequence before first LED call")
    return errors


def _shadow_gpio_codegen(candidate: Path, *, compact: bool = False, expired_pwm: bool = False,
                         incremental_shift: bool = False) -> list[str]:
    """Fail closed unless target listing matches the inspected 110 store sequence."""
    errors: list[str] = []
    listing = _read_text(candidate, "build/dinghy.s", errors)
    def body(name: str) -> str:
        m = re.search(r"(?ms)^" + re.escape(name) + r":.*?^\s*\.size\s+" + re.escape(name) + r"\s*,", listing)
        if not m:
            errors.append("missing target listing for " + name)
            return ""
        return "\n".join(line.split(";", 1)[0].strip() for line in m.group(0).splitlines())
    if LLVM_TOOLCHAIN:
        return _shadow_gpio_codegen_llvm(body, errors, compact=compact, expired_pwm=expired_pwm,
                                         incremental_shift=incremental_shift)
    bit = body("fm1__sr_bit")
    latch = body("fm1__sr_latch")
    # Exact examined register/dataflow pattern; other codegen is unqualified.
    bit_pattern = (r"r2 &= -17\s+"
                   r"r2 <= insert\(r1, p:4, l:1\)\s+"
                   r"r1 = 0x50000\s+"
                   r"r3 = r2 \| 0x8(?:\s+#)?\s+"
                   r"\[r1\+0\] = r2\s+\[r1\+0\] = r3\s+"
                   r"r2 &= -9\s+\[r1\+0\] = r2\s+\[r0\+152\] = r2")
    if compact:
        bit_pattern = (r"r2 = \[r0\+152\]\s+r2 = r2 & 0xFFFFFFE7\s+"
                       r"r2 <= insert\(r1, p:4, l:1\)\s+r1 = 0x50000\s+"
                       r"\[r1\+0\] = r2\s+r2 \|= 8\s+\[r1\+0\] = r2\s+"
                       r"\[r0\+152\] = r2\s+rts")
    latch_pattern = (r"r2 = r1 \| 0x2\s+r3 = 0x50000\s+"
                     r"\[r3\+0\] = r2\s+r1 &= -3\s+"
                     r"\[r3\+0\] = r1\s+\[r0\+152\] = r1")
    if len(re.findall(r"(?m)^\[[^\n]+\]\s*=", bit)) != (3 if compact else 4) or re.search(r"\b(?:call|goto)\b", bit) or len(re.findall(r"\bif\s*\(", bit)) != 1:
        errors.append("unexpected additional bit-helper store or control transfer")
    if len(re.findall(r"(?m)^\[[^\n]+\]\s*=", latch)) != 3 or re.search(r"\b(?:call|goto|if)\b", latch):
        errors.append("unexpected additional latch-helper store or control transfer")
    if not re.search(bit_pattern, bit):
        errors.append("shadow bit codegen differs from inspected " + ("two" if compact else "three") + "-store target sequence")
    if not re.search(latch_pattern, latch):
        errors.append("shadow latch codegen differs from inspected two-store target sequence")
    tick = body("fm1_input_tick")
    expected_bodies = {
        "fm1__sr_bit": "5a6ea0ceae6492c69c0ac3bc7d63530ab3daad2a9cc1fdaa874d78a22fec91ec" if compact else "085e690520f18d21648413d262c0d0abbeef4c53267678ae404885888f9d0c7c",
        "fm1__sr_latch": "2d86e844bfe26d40130d7447f5d74003cc22899c7b5d958ebfabcc5342fb6f7f",
        "fm1_input_tick": "251c9bc6ce3a56a4a82fc99ff7ec14e061967117efc5c8d89b7fbf07283b205c",
    }
    if expired_pwm:
        expected_bodies["fm1_input_tick"] = "48c26f36cb73f5df0a8249d06b5347b0dd7687529cf3147e6457d3002ddde02b"
    if incremental_shift:
        if compact or not expired_pwm:
            errors.append("incremental shift requires the noncompact expired-PWM shadow audit")
        expected_bodies["fm1_input_tick"] = INCREMENTAL_SHIFT_TICK_BODY
        expected_bodies["fm1__sr_latch"] = INCREMENTAL_SHIFT_LATCH_BODY
    for name, text in (("fm1__sr_bit", bit), ("fm1__sr_latch", latch), ("fm1_input_tick", tick)):
        digest = hashlib.sha256(text.encode()).hexdigest()
        also = INCREMENTAL_SHIFT_TICK_BODY_ALSO if (name == "fm1_input_tick" and incremental_shift) else ()
        if digest != expected_bodies[name] and digest not in also:
            _pin_mismatch(errors, name, digest)
    resync_pattern = (r"r0 = 0x50000\s+r3 = \[r0\+0\]\s+\[r7\+152\] = r3\s+"
                      r"r0 = \[r0\+448\]\s+r5 = r1 \^ r2\s+\[r7\+156\] = r0\s+"
                      r"r0 = 0\s+call fm1__led_lines")
    if incremental_shift:
        # Inspected 3400 listing: same two port reads and shadow stores with
        # renamed registers, plus the sign-extended column byte kept in r4.
        resync_pattern = (r"r0 = 0x50000\s+r1 = \[r0\+0\]\s+\[r8\+152\] = r1\s+"
                          r"r0 = \[r0\+448\]\s+\[r8\+156\] = r0\s+r0 = 0\s+call fm1__led_lines")
    resync = re.search(resync_pattern, tick)
    if not resync or tick.find("call fm1__led_lines") != resync.end() - len("call fm1__led_lines"):
        errors.append("shadow resync codegen differs from inspected sequence before first LED call")
    return errors

def audit_scanner(candidate: Path, require_original_gpio: bool = True,
                  experimental_gpio_shift: bool = False, *, smk37: bool = False,
                  shadow_gpio: bool = False, expired_pwm: bool = False, overrides: dict[str, int] | None = None) -> dict[str, Any]:
    """Check scanner roots and their decoded direct-call closure in RAM audio."""
    candidate = Path(candidate).resolve()
    errors: list[str] = []
    symbols, disassembly, hashes = _read_linked(candidate, errors)
    bounds = _ram_bounds(symbols, errors)
    lo, hi = bounds if bounds else (0, 0)
    gpio_trace, gpio_errors = gpio_trace_contract(
        candidate, experimental=experimental_gpio_shift, shadow=shadow_gpio, overrides=overrides)
    if not smk37:
        errors.extend(gpio_errors)
    roots = SMK_SCANNER_ROOTS if smk37 else SCANNER_REQUIRED_ROOTS
    helpers = SMK_SCANNER_HELPERS if smk37 else SCANNER_RAM_SYMBOL_ALLOWLIST

    for name in roots:
        symbol = symbols.get(name)
        if not symbol or not symbol[2]:
            errors.append(f"missing required scanner root: {name}")

    scanner_functions = {name for name, symbol in symbols.items()
                         if symbol[2] and _belongs(name, helpers)}
    for name in sorted(scanner_functions):
        address, section, _ = symbols[name]
        if not bounds or section != ".ram_audio" or not lo <= address < hi:
            errors.append("scanner root is outside copied RAM audio: " + name)
    for name in SCANNER_INLINE_LEAVES:
        symbol = symbols.get(name)
        if symbol and symbol[2]:
            errors.append("small scanner leaf remains out of line: " + name)

    edges: list[dict[str, Any]] = []
    bodies = _disassembly_bodies(disassembly)
    current: str | None = None
    for line in disassembly.splitlines():
        label = re.fullmatch(r"([A-Za-z_.$][\w.$]*):", line.strip())
        if label:
            current = label[1]
        if current not in scanner_functions or _belongs(current, ("fm1_timer5_irq",)):
            # Timer5 intentionally retains fixed USB/journal callouts.
            continue
        if re.search(r"\b(?:call[a-z0-9_]*|goto)\s+r\d+\b", line):
            errors.append("indirect call in scanner helper: " + line.strip())
        target = re.search(
            r"\b(?:call[a-z0-9_]*|goto)\b[^<]*<([^:>]+):\s*([0-9a-fA-F]+)\s*>",
            line)
        if target:
            address = int(target[2], 16)
            edges.append({"from": current, "to": target[1].strip(), "address": address})
            if not bounds or not lo <= address < hi:
                errors.append("scanner helper reaches outside copied RAM: " + line.strip())
    for name in roots:
        if name not in bodies:
            errors.append("required scanner disassembly body is missing: " + name)
        elif not bodies[name]:
            errors.append("required scanner disassembly body has no instructions: " + name)

    if experimental_gpio_shift and not smk37:
        errors.extend(_shadow_gpio_codegen(candidate, compact=True))
    if shadow_gpio and not smk37:
        errors.extend(_shadow_gpio_codegen(
            candidate, expired_pwm=expired_pwm,
            incremental_shift=_effective_macro(candidate, INPUT_PATH, "FM1_INPUT_INCREMENTAL_SHIFT", 0, overrides) == 1))

    for name, expected in (("FM1_INPUT_SCANNER_RAM", 1),):
        if _effective_macro(candidate, POLICY_PATH, name, None, overrides) != expected:
            errors.append(f"unexpected selector: {name} must be {expected}")
    if not smk37 and require_original_gpio and not experimental_gpio_shift and not shadow_gpio:
        for name in GPIO_INPUT_SELECTORS:
            if _effective_macro(candidate, INPUT_PATH, name, 0, overrides) != 0:
                errors.append(f"qualified scanner path requires {name}=0")

    return {
        "schema": "fm1.scanner-linked-closure/v2",
        "candidate": str(candidate),
        "artifact_sha256": hashes,
        "ram_audio_start": lo if bounds else None,
        "ram_audio_end": hi if bounds else None,
        "required_roots": list(roots),
        "scanner_functions": {name: symbols[name][0] for name in sorted(scanner_functions)},
        "direct_edges": edges,
        "inline_leaf_allowlist": list(SCANNER_INLINE_LEAVES),
        "original_gpio_required": not smk37 and require_original_gpio and not experimental_gpio_shift and not shadow_gpio,
        # The SMK-37 report names its target; FM-1 reports keep their original shape.
        **({"target": "SMK-37 Pro"} if smk37 else {}),
        "experimental_gpio_shift": experimental_gpio_shift,
        "gpio_trace_contract": gpio_trace,
        "scope": "decoded scanner-helper edges only; Timer5 USB/journal callouts may remain XIP; not flash-off-safe",
        "errors": errors,
        "passed": not errors,
    }


def audit_vcf(candidate: Path, overrides: dict[str, int] | None = None) -> dict[str, Any]:
    """Check the RAM filter and the direct oscillator calls in flash."""
    candidate = Path(candidate).resolve()
    errors: list[str] = []
    symbols, disassembly, hashes = _read_linked(candidate, errors)
    bounds = _ram_bounds(symbols, errors)
    lo, hi = bounds if bounds else (0, 0)
    functions: dict[str, Any] = {}
    for name in VCF_RAM_SYMBOL_ALLOWLIST:
        symbol = symbols.get(name)
        if not symbol or not symbol[2]:
            errors.append("missing required VCF RAM function: " + name)
            functions[name] = None
            continue
        address, section, _ = symbol
        functions[name] = {"address": address, "section": section}
        if not bounds or section != ".ram_audio" or not lo <= address < hi:
            errors.append("intended function is not in copied RAM: " + name)

    edges: list[dict[str, Any]] = []
    unresolved: list[str] = []
    bodies = _disassembly_bodies(disassembly)
    xip_functions = {}
    for name in (VCF_PREPARE, VCF_OSCILLATOR, VCF_HELD, VCF_MOVING):
        symbol = symbols.get(name)
        if not symbol or not symbol[2] or not bodies.get(name):
            errors.append("missing required VCF XIP function or body: " + name)
            continue
        address, section, _ = symbol
        if section != ".text" or lo <= address < hi:
            errors.append("VCF oscillator code must run in XIP: " + name)
        xip_functions[name] = address
    missing = set(VCF_XIP_EDGES)
    current = ""
    for line in disassembly.splitlines():
        label = re.fullmatch(r"([A-Za-z_.$][\w.$]*):", line.strip())
        if label:
            current = label[1]
        if current not in VCF_RAM_SYMBOL_ALLOWLIST and current not in (VCF_PREPARE, VCF_OSCILLATOR):
            continue
        target = re.search(
            r"\b(?:call[a-z0-9_]*|goto)\b[^<]*<([^:>]+):\s*([0-9a-fA-F]+)\s*>",
            line)
        if current in (VCF_PREPARE, VCF_OSCILLATOR):
            if target and xip_functions.get(target[1].strip()) == int(target[2], 16):
                missing.discard((current, target[1].strip()))
            continue
        if re.search(r"\b(?:call[a-z0-9_]*|goto)\s+r\d+\b", line):
            unresolved.append(line.strip())
        if target:
            address = int(target[2], 16)
            edges.append({"from": current, "to": target[1].strip(), "address": address})
            if not bounds or not lo <= address < hi:
                errors.append("VCF direct edge escapes RAM group: " + line.strip())

    for caller, callee in sorted(missing):
        errors.append(f"missing direct VCF XIP edge: {caller} -> {callee}")

    for name in VCF_RAM_SYMBOL_ALLOWLIST:
        if name not in bodies:
            errors.append("required VCF disassembly body is missing: " + name)
        elif not bodies[name]:
            errors.append("required VCF disassembly body has no instructions: " + name)

    selector_values = []
    for relative in VCF_SELECTOR_PATHS:
        value = _effective_macro(candidate, relative, "FM1_PLAITS_VCF_RENDER_RAM", None, overrides)
        selector_values.append(value)
        if value != 1:
            errors.append("VCF placement selector must be 1 in " + relative)

    return {
        "schema": "fm1.vcf-ram-placement-audit/v2",
        "candidate": str(candidate),
        "artifact_sha256": hashes,
        "ram_audio_start": lo if bounds else None,
        "ram_audio_end": hi if bounds else None,
        "functions": functions,
        "xip_functions": xip_functions,
        "direct_edges": edges,
        "unresolved_decoded_register_edges": unresolved,
        "selector_values": selector_values,
        "scope": "linked placement and decoded direct edges only; unresolved register-indirect edges are reported but not resolved by this checker; not flash-off, sound, or timing proof",
        "errors": errors,
        "passed": not errors,
    }


def audit_candidate(candidate: Path, *, scanner: bool | None = None,
                    vcf: bool | None = None, require_original_gpio: bool = True,
                    runtime_profile: bool = False,
                    experimental_gpio_shift: bool = False, smk37: bool = False,
                    shadow_gpio: bool = False, expired_pwm: bool = False, overrides: dict[str, int] | None = None) -> dict[str, Any]:
    """Run selected linked checks and classify qualification vs profiling.

    By default selector values in the candidate sources choose which checks
    run. Explicit scanner/vcf booleans are useful for negative offline audits.
    """
    candidate = Path(candidate).resolve()
    selection = configured_selectors(candidate, overrides)
    scanner_selected = selection["scanner"] if scanner is None else scanner
    vcf_selected = selection["vcf"] if vcf is None else vcf
    errors: list[str] = []
    if overrides is not None:
        for name, value in overrides.items():
            if name not in AUDITED_SELECTOR_NAMES or type(value) is not int or value not in (0, 1):
                errors.append(f"invalid effective selector: {name}={value!r}")
    gpio_trace, gpio_errors = gpio_trace_contract(
        candidate, experimental=experimental_gpio_shift, shadow=shadow_gpio, overrides=overrides)
    if not experimental_gpio_shift and not shadow_gpio and not require_original_gpio:
        errors.append("the original GPIO guard can only be relaxed with --experimental-gpio-shift")
    if (shadow_gpio or experimental_gpio_shift) and smk37:
        errors.append("experimental FM-1 GPIO modes cannot be used for SMK-37")
    if (shadow_gpio or experimental_gpio_shift) and _effective_macro(candidate, INPUT_PATH, "FM1_INPUT_SHADOW_RESYNC", 0, overrides) != 1:
        errors.append("experimental GPIO shadow requires FM1_INPUT_SHADOW_RESYNC=1")
    if (experimental_gpio_shift or shadow_gpio) and not scanner_selected:
        errors.append("--experimental-gpio-shift requires the scanner RAM audit to be selected")
        errors.extend(gpio_errors)
    if expired_pwm and (not shadow_gpio or smk37 or experimental_gpio_shift):
        errors.append("expired PWM mode requires the noncompact FM-1 shadow audit")
    # The selector lives in the FM-1's scanner header; the SMK-37 has its own scanner and does not compile it.
    if not smk37 and selection["skip_expired_pwm"] != int(expired_pwm):
        errors.append("expired PWM selector must match the explicit experimental audit mode")
    trace_values = {
        "FM1_RUNTIME_IRQ_PROFILE": selection["runtime_irq_profile"],
        "FM1_RUNTIME_CHUNK_PROFILE": selection["runtime_chunk_profile"],
        "FM1_DRUM_PROFILE": selection["drum_profile"],
    }
    for name, value in trace_values.items():
        if value not in (0, 1):
            errors.append(f"invalid runtime trace selector {name}: expected 0 or 1, got {value!r}")
    traces_enabled = any(value == 1 for value in trace_values.values())
    if selection["scanner"] and scanner is False or selection["vcf"] and vcf is False:
        errors.append("cannot suppress an enabled linked closure audit")
    if traces_enabled and not runtime_profile:
        errors.append("runtime trace selectors must be off for qualification; use --runtime-profile only for diagnostic builds")
    if runtime_profile and not traces_enabled:
        errors.append("--runtime-profile requires an enabled runtime trace selector")
    if not scanner_selected and not vcf_selected and not experimental_gpio_shift and not shadow_gpio:
        if not smk37:
            errors.extend(gpio_errors)
        return {
            "schema": "fm1.runtime-ram-build-audit/v1",
            "candidate": str(candidate),
            "selector_source_sha256": _selector_source_hashes(candidate),
            "effective_overrides": overrides,
            "selected": {"scanner": False, "vcf": False},
            "selectors": selection,
            "classification": "not-selected",
            "qualification_eligible": False,
            "trace_selectors_enabled": traces_enabled,
            "gpio_trace_contract": gpio_trace,
            "scanner": None,
            "vcf": None,
            "errors": errors,
            "passed": not errors,
        }

    if expired_pwm:
        classification = "experimental-expired-pwm"
    elif shadow_gpio:
        classification = "experimental-gpio-shadow"
    elif experimental_gpio_shift:
        classification = ("experimental-gpio-shift-diagnostic-profile-only"
                          if runtime_profile and traces_enabled
                          else "experimental-gpio-shift")
    else:
        classification = "diagnostic-profile-only" if runtime_profile and traces_enabled else "qualification"

    # Scanner/VCF placement builds retain the original GPIO path by default,
    # even if the scanner itself is not selected for linked-closure checking.
    if require_original_gpio and not experimental_gpio_shift and not shadow_gpio and not scanner_selected:
        for name in GPIO_INPUT_SELECTORS:
            if _effective_macro(candidate, INPUT_PATH, name, 0, overrides) != 0:
                errors.append(f"qualified RAM placement requires {name}=0")

    scanner_report = audit_scanner(candidate, require_original_gpio,
                                   experimental_gpio_shift, smk37=smk37, shadow_gpio=shadow_gpio, expired_pwm=expired_pwm, overrides=overrides) if scanner_selected else None
    vcf_report = audit_vcf(candidate, overrides) if vcf_selected else None
    if scanner_report:
        errors.extend(scanner_report["errors"])
    if vcf_report:
        errors.extend(vcf_report["errors"])
    return {
        "schema": "fm1.runtime-ram-build-audit/v1",
        "candidate": str(candidate),
        "selector_source_sha256": _selector_source_hashes(candidate),
        "effective_overrides": overrides,
        "selected": {"scanner": bool(scanner_selected), "vcf": bool(vcf_selected)},
        "selectors": selection,
        "classification": classification,
        "qualification_eligible": classification == "qualification" and not errors,
        "trace_selectors_enabled": traces_enabled,
        "gpio_trace_contract": gpio_trace,
        "scanner": scanner_report,
        "vcf": vcf_report,
        "errors": errors,
        "passed": not errors,
    }


def main(argv: list[str] | None = None) -> int:
    global LLVM_TOOLCHAIN, PINS_STRICT
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("candidate", type=Path,
                        help="linked source/build directory containing build/dinghy.{bin,dis,symbols}")
    parser.add_argument("--artifact-dir", type=Path, required=True,
                        help="exact build output directory with verified build-settings and linked audit")
    parser.add_argument("--expired-pwm", action="store_true", help="audit inspected expired-PWM experiment")
    parser.add_argument("--shadow-gpio", action="store_true",
                        help="audit exact experimental noncompact shadow path")
    parser.add_argument("--scanner", action="store_true", default=None,
                        help="audit scanner RAM closure even if its source selector is off")
    parser.add_argument("--vcf", action="store_true", default=None,
                        help="audit VCF RAM placement even if its source selector is off")
    parser.add_argument("--experimental-gpio-shift", action="store_true",
                        help="audit the exact FAST_SHIFT=1, FAST_SR_SHADOW=1, COMPACT_SHIFT=1 experimental sequence; remains ineligible for release qualification")
    parser.add_argument("--require-original-gpio", action="store_true",
                        help="require the original GPIO shift path even if the build used another mode")
    parser.add_argument("--runtime-profile", action="store_true",
                        help="classify explicitly instrumented output as diagnostic-only")
    parser.add_argument("--target", choices=("fm1", "smk37"),
                        help="require this product (default: derive the product and scanner mode from the build)")
    parser.add_argument("--output", type=Path,
                        help="report path (default: offline-runtime-ram-audit.json in the artifact directory)")
    args = parser.parse_args(argv)
    candidate = args.candidate.resolve()
    artifact_dir = args.artifact_dir.resolve()
    try:
        mode = verified_offline_build(candidate, artifact_dir, args.target)
    except ValueError as exc:
        parser.error(str(exc))
    for key in ("shadow_gpio", "expired_pwm", "experimental_gpio_shift", "runtime_profile"):
        if getattr(args, key) and not mode[key]:
            parser.error("--" + key.replace("_", "-") + " conflicts with verified build")
    for key in ("experimental_gpio_shift", "runtime_profile"):
        if mode[key] and not getattr(args, key):
            parser.error("this build requires --" + key.replace("_", "-"))
    if args.require_original_gpio and (mode["shadow_gpio"] or mode["experimental_gpio_shift"]):
        parser.error("--require-original-gpio conflicts with verified build")
    with tempfile.TemporaryDirectory(prefix="offline-ram-audit-") as temp:
        audit_root = Path(temp)
        (audit_root / "firmware").symlink_to(candidate / "firmware", target_is_directory=True)
        (audit_root / "build").symlink_to(artifact_dir, target_is_directory=True)
        prior = LLVM_TOOLCHAIN, PINS_STRICT
        try:
            LLVM_TOOLCHAIN, PINS_STRICT = mode.pop("llvm"), True
            previous = {key: mode.pop(key) for key in ("classification", "qualification_eligible")}
            report = audit_candidate(audit_root, scanner=args.scanner, vcf=args.vcf, **mode)
        finally:
            LLVM_TOOLCHAIN, PINS_STRICT = prior
        if report["passed"] and any(report[k] != v for k, v in previous.items()):
            parser.error("offline classification conflicts with verified build")
        report["candidate"] = str(candidate)
    output = args.output or (artifact_dir / "offline-runtime-ram-audit.json")
    output = output.resolve()
    if output == (artifact_dir / "runtime-ram-audit.json").resolve():
        parser.error("output must not overwrite the attested build report")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    sys.exit(main())
