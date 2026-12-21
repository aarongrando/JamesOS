# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the offline CLI with actual selector sources and small, self-contained build receipts."""
from contextlib import redirect_stderr, redirect_stdout
from hashlib import sha256
import io
import json
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch


def check_offline(c, root):
    def receipts(keyboard):
        for key in c.ARTIFACT_PATHS:
            (folder / Path(key).name).write_bytes(key.encode())
        hashes = {key: sha256(key.encode()).hexdigest() for key in c.ARTIFACT_PATHS}
        checked = dict(passed=True, errors=[], artifact_sha256=hashes)
        summary = dict(passed=True, qualification_eligible=keyboard,
                       classification="qualification" if keyboard else "experimental-expired-pwm")
        report = dict(summary, schema="fm1.runtime-ram-build-audit/v1", errors=[],
                      selected=dict(scanner=True, vcf=True), effective_overrides={},
                      selector_source_sha256=c._selector_source_hashes(root),
                      selectors=c.configured_selectors(root, {}), scanner=dict(checked), vcf=dict(checked))
        if keyboard:
            report['scanner']['target'] = 'SMK-37 Pro'
        product = "SMK37" if keyboard else "FM1"
        settings = dict(compiler_flags=["-DFM1_TOOLCHAIN_PI32V2_LLVM=1", "-DBR_PRODUCT=BR_PRODUCT_ID_" + product,
                                        "-include", "firmware/product.h"],
                        product_identity="SMK-37 Pro_9650001" if keyboard else "FM-1_9670001",
                        llvm_units="all", toolchain="pi32v2-llvm 23", runtime_profile_explicit=False,
                        runtime_ram_audit=summary)
        return settings, report

    def write(settings, report):
        payload = json.dumps(report).encode()
        (folder / "runtime-ram-audit.json").write_bytes(payload)
        settings["runtime_ram_audit"]["report_sha256"] = sha256(payload).hexdigest()
        (folder / "build-settings.json").write_text(json.dumps(settings))

    def command(*args):
        with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
            return c.main([str(root), "--artifact-dir", str(folder), *args])

    def refused(*args):
        try:
            command(*args)
        except SystemExit as exc:
            assert exc.code == 2
        else:
            raise AssertionError(f"offline audit accepted conflicting evidence {args}")

    with TemporaryDirectory() as tmp:
        folder = Path(tmp)
        for keyboard in (False, True):
            settings, report = receipts(keyboard)
            write(settings, report)
            def audit(_candidate, **mode):
                assert c.LLVM_TOOLCHAIN and c.PINS_STRICT
                assert mode['smk37'] == keyboard and mode['expired_pwm'] == mode['shadow_gpio'] == (not keyboard)
                assert not mode['experimental_gpio_shift'] and not mode['runtime_profile']
                return dict(report)
            with (patch.object(c, 'audit_candidate', side_effect=audit), patch.object(c, "LLVM_TOOLCHAIN", False),
                  patch.object(c, "PINS_STRICT", False)):
                assert command() == 0
                assert not c.LLVM_TOOLCHAIN and not c.PINS_STRICT
                refused("--target", "fm1" if keyboard else "smk37")
                refused("--shadow-gpio" if keyboard else "--require-original-gpio")
                refused("--experimental-gpio-shift")
                refused("--runtime-profile")
                if not keyboard:
                    assert command("--shadow-gpio", "--expired-pwm", "--target", "fm1") == 0
                (folder / "dinghy.s").write_text("stale")
                refused()
            for change in ("compiler", "product", "hash", "source", "override", "summary", "failed"):
                settings, report = receipts(keyboard)
                if change == "compiler":
                    settings["compiler_flags"].append("-UFM1_TOOLCHAIN_PI32V2_LLVM")
                if change == "product":
                    settings["compiler_flags"].append("-DBR_PRODUCT=BR_PRODUCT_ID_FM1")
                if change == "hash":
                    report["vcf"]["artifact_sha256"] = dict(report["vcf"]["artifact_sha256"], **{"build/dinghy.s": ""})
                if change == "source":
                    report["selector_source_sha256"] = {}
                if change == "override":
                    settings["compiler_flags"].append("-DFM1_INPUT_SKIP_EXPIRED_PWM=0")
                if change == "summary":
                    settings["runtime_ram_audit"]["qualification_eligible"] = not keyboard
                if change == "failed":
                    report["scanner"]["passed"] = False
                write(settings, report)
                refused()
    print("offline RAM audit derives product and compiler from consistent receipts and rejects stale evidence")
