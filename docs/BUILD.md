# Building JamesOS 1.1 Public Test Realm, build 3606

Both products are built with the open pi32v2 LLVM compiler (LLVM 23.1.6) and the AC79 SDK revision pinned in `tools/build.py`. The builds use that compiler with two fixes: the released pi32v2-llvm 23.1.6-2 miscompiles JamesOS in two places (a register-pair spill, and 64-bit shifts by a constant that are not marked as writing the flags). The fixes are merged into pi32v2-llvm's sources but are not yet in a published release. Do not install firmware built with an unfixed compiler.

The Plaits engines are a git submodule. After cloning:

```sh
git submodule update --init firmware/plaits
```

Set `JIELI_TOOLCHAIN` to the compiler's directory (the one that holds `pi32v2/bin/clang`), `AC79_SDK` to the SDK checkout (`--sdk` overrides it) and `JIELI_DOCKER=0`. The compiler runs natively; no container is needed.

The link takes two libraries from `$JIELI_TOOLCHAIN/pi32v2/lib/r3`. `libm.a` holds one member, `sqrtf`, built from `tools/runtime/sqrtf.c` (its host check over every input is `tools/runtime/test_sqrtf.c`). `libcompiler-rt.a` is a copy of the compiler's own builtins:

```sh
L="$JIELI_TOOLCHAIN/pi32v2/lib/r3"; mkdir -p "$L"
"$JIELI_TOOLCHAIN/pi32v2/bin/clang" -target pi32v2 -mcpu=r3 -O2 -fno-builtin -ffunction-sections -c tools/runtime/sqrtf.c -o sqrtf.o
"$JIELI_TOOLCHAIN/llvm/bin/llvm-ar" rcs "$L/libm.a" sqrtf.o
cp "$JIELI_TOOLCHAIN/llvm/lib/clang/23/lib/pi32v2/libclang_rt.builtins.a" "$L/libcompiler-rt.a"
```

`FM1_LLVM_TU_FLAGS` sets the loop-unroll threshold of the two units with the most code in fast memory, so that it fits: 150 on the FM-1, 100 on the SMK-37. `FM1_LLVM_VERIFY`, when set to an existing directory, compiles every unit a second time with the compiler's machine verifier; the release builds ran it, and a unit that fails it fails the build.

These are the commands of the published build 3606. The Public Test Realm build is published for the FM-1.

## FM-1

```sh
mkdir -p build-verify
FM1_LLVM_TU_FLAGS="firmware/src/instrument_audio_unit.c=-mllvm -unroll-threshold=150;firmware/plaits/upstream/plaits/dsp/engine/additive_engine.cc=-mllvm -unroll-threshold=150" \
FM1_LLVM_VERIFY=build-verify \
python3 -B tools/build.py --pattern-device-candidate --app-opt Oz --target fm1 --build-number 3606 --diagnostics distribution --release 1.1-ptr
```

Output: `build/pattern-device-candidate-distribution/fm1-braids-plaits-1.1-ptr.fwsc`, the application package, identity `FM-1_9673606`. Published as `JamesOS-1.1-ptr-build-3606.fwsc`. Its screen reads "V1.1 PTR BUILD 3606" under TEMPO.

## SMK-37 Pro

The same tree builds JamesOS-K for the SMK-37 Pro; no SMK-37 package is published for this build.

```sh
mkdir -p build-verify
FM1_LLVM_TU_FLAGS="firmware/src/instrument_audio_unit.c=-mllvm -unroll-threshold=100;firmware/plaits/upstream/plaits/dsp/engine/additive_engine.cc=-mllvm -unroll-threshold=100" \
FM1_LLVM_VERIFY=build-verify \
python3 -B tools/build.py --pattern-device-candidate --app-opt Oz --target smk37 --build-number 3606 --diagnostics distribution
```

Output: `build/pattern-device-candidate-distribution-smk37/JamesOS-K-SMK-37-Pro.fwsc`, the application package, identity `SMK-37 Pro_9653606`.

Build output includes `build-settings.json`, which names the configuration. The build also runs its own checks of memory budgets, code placement and register access, and stops on a failure. Include the licences and notices in `docs/legal/` with any distribution, the HD font notice among them.

## Package with the bootloader

An FM-1 on JamesOS 1.0b or on M-VAVE's V15 firmware takes a package that writes m-bootloader 3.0 and the application together, carried by M-VAVE's own update loader. `tools/build_mboot_move_package.py` makes it from the application package above, the published 1.0b build 3124 package that carries M-VAVE's loader, and m-bootloader 3.0's release file for the FM-1:

```sh
python3 tools/build_mboot_move_package.py --app-package fm1-braids-plaits-1.1-ptr.fwsc --identity FM-1_9673606 \
  --stock-package JamesOS-1.0b-build-3124-from-v15.fwsc --boot fm1-uboot.boot --output JamesOS-1.1-ptr-build-3606-with-bootloader.fwsc
```

No package that clears the space for saved projects is made for the Public Test Realm: an FM-1 on M-VAVE's V16 firmware installs JamesOS 1.0.1 first. `tools/validate_package.py` checks every package.

## Host tests

Host tests need Python and a native C/C++ compiler. Font regeneration checks also need fontTools; image previews use Pillow.

```sh
python3 tests/run_suite.py --config fm1
python3 tests/run_suite.py --config smk37
```

Run them one after the other: suites in the same checkout share generated files under `build/`. Use `python3 tests/run_suite.py --help` for selection and baseline options.

Building and running host tests do not install firmware. Use the [Public Test Realm installer](https://gjelly.com/JamesOS/install/ptr) for updates.
