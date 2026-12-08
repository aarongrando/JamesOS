# Building JamesOS / JamesOS-K 1.0.1, build 3597

Both products are built with the open pi32v2 LLVM compiler (LLVM 23.1.6) and the AC79 SDK revision pinned in `tools/build.py`. The release builds use that compiler with two fixes that are not yet in a published release: the released pi32v2-llvm 23.1.6-2 miscompiles JamesOS in two places (a register-pair spill, and 64-bit shifts by a constant that are not marked as writing the flags). Do not install firmware built with an unfixed compiler.

The Plaits engines are a git submodule. After cloning:

```sh
git submodule update --init firmware/plaits
```

Set `JIELI_TOOLCHAIN` to the compiler's directory (the one that holds `pi32v2/bin/clang`), `AC79_SDK` to the SDK checkout (`--sdk` overrides it) and `JIELI_DOCKER=0`. The compiler runs natively; no container is needed.

`FM1_LLVM_TU_FLAGS` sets the loop-unroll threshold of the two units with the most code in fast memory, so that it fits: 150 on the FM-1, 100 on the SMK-37. `FM1_LLVM_VERIFY`, when set to an existing directory, compiles every unit a second time with the compiler's machine verifier; the release builds ran it, and a unit that fails it fails the build.

These are the commands of the published build 3597.

## FM-1

```sh
mkdir -p build-verify
FM1_LLVM_TU_FLAGS="firmware/src/instrument_audio_unit.c=-mllvm -unroll-threshold=150;firmware/plaits/upstream/plaits/dsp/engine/additive_engine.cc=-mllvm -unroll-threshold=150" \
FM1_LLVM_VERIFY=build-verify \
python3 -B tools/build.py --pattern-device-candidate --app-opt Oz --target fm1 --build-number 3597 --diagnostics distribution
```

Output: `build/pattern-device-candidate-distribution/fm1-braids-plaits-1.0.1.fwsc`, the application package, identity `FM-1_9673597`.

## SMK-37 Pro

```sh
mkdir -p build-verify
FM1_LLVM_TU_FLAGS="firmware/src/instrument_audio_unit.c=-mllvm -unroll-threshold=100;firmware/plaits/upstream/plaits/dsp/engine/additive_engine.cc=-mllvm -unroll-threshold=100" \
FM1_LLVM_VERIFY=build-verify \
python3 -B tools/build.py --pattern-device-candidate --app-opt Oz --target smk37 --build-number 3597 --diagnostics distribution
```

Output: `build/pattern-device-candidate-distribution-smk37/JamesOS-K-SMK-37-Pro.fwsc`, the application package, identity `SMK-37 Pro_9653597`.

Build output includes `build-settings.json`, which names the configuration. The build also runs its own checks of memory budgets, code placement and register access, and stops on a failure. Include the licences and notices in `docs/legal/` with any distribution, the HD font notice among them.

## Packages with the bootloader

An instrument on JamesOS 1.0b or on M-VAVE's original firmware takes a package that writes m-bootloader 3.0 and the application together, carried by M-VAVE's own update loader. `tools/build_mboot_move_package.py` makes it from the application package above, the published 1.0b build 3124 package that carries M-VAVE's loader, and m-bootloader 3.0's release file for the product:

```sh
python3 tools/build_mboot_move_package.py --app-package fm1-braids-plaits-1.0.1.fwsc --identity FM-1_9673597 \
  --stock-package JamesOS-1.0b-build-3124-from-v15.fwsc --boot fm1-uboot.boot --output JamesOS-1.0.1-build-3597-with-bootloader.fwsc
python3 tools/build_mboot_move_package.py --app-package JamesOS-K-SMK-37-Pro.fwsc --identity "SMK-37 Pro_9653597" \
  --stock-package JamesOS-K-1.0b-build-3124-from-stock.fwsc --boot smk37-uboot.boot --output JamesOS-K-1.0.1-build-3597-with-bootloader.fwsc
```

The FM-1 package for an FM-1 on M-VAVE's V16 firmware is the first command with `--clear-vm`: M-VAVE's loader then clears the space for saved projects, which V16 fills with its own data. Never give that package to an instrument that runs JamesOS. `tools/validate_package.py` checks every package.

## Host tests

Host tests need Python and a native C/C++ compiler. Font regeneration checks also need fontTools; image previews use Pillow.

```sh
python3 tests/run_suite.py --config fm1
python3 tests/run_suite.py --config smk37
```

Run them one after the other: suites in the same checkout share generated files under `build/`. Use `python3 tests/run_suite.py --help` for selection and baseline options.

Building and running host tests do not install firmware. Use the [installer](https://gjelly.com/JamesOS/install) for updates.
