# Building JamesOS 1.1 Public Test Realm, build 3940

Both products are built with the open pi32v2 LLVM compiler and the AC79 SDK revision pinned in `tools/build.py`. The released pi32v2-llvm 23.1.6-2 miscompiles JamesOS, so this build's compiler is made from its sources with fixes. Do not install firmware built with an unfixed compiler.

The compiler of build 3940 is [jvitkauskas/pi32v2-llvm](https://github.com/jvitkauskas/pi32v2-llvm) at the tag `pi32v2-23.1.6-2` (LLVM 23.1.6), with these changes applied in this order:

1. `tools/llvm/0001-PI32V2-A-virtual-register-pair-is-spilled-and-reload.patch`: a register pair is spilled and reloaded as one instruction.
2. `tools/llvm/0002-PI32V2-A-pair-shift-by-a-constant-writes-psr.patch`: 64-bit shifts by a constant are marked as writing the flags.
3. The upstream commit `486713085e` of pi32v2-llvm, "Reserve super-register pair when R7 is frame pointer".
4. `tools/llvm/0003-PI32V2-A-half-of-a-pair-spill-keeps-the-pair-read-an.patch`: when a pair spill is split into two word stores, each keeps the read of the whole pair and its undef flag, so later passes do not drop a copy that is still needed.

Use the exact revisions above for this build. `tools/llvm/isa-0001-LLVM-flags-pair-shifts-by-a-constant-write-psr.patch` is the change that matches the second in [jvitkauskas/pi32v2-isa](https://github.com/jvitkauskas/pi32v2-isa), from which pi32v2-llvm's instruction files are generated. Build clang as pi32v2-llvm's own instructions describe. The linker and binary tools (`ld.lld`, `llvm-ar`, `llvm-nm`, `llvm-objcopy`, `llvm-objdump`) are those of the pi32v2-llvm 23.1.6-2 release.

`tools/build.py` expects the compiler in a folder of its own layout: a `PI32V2_LLVM` file at the top, `pi32v2/bin/clang`, `pi32v2/bin/ld`, `common/bin/objcopy` and `common/bin/objdump`, the C library headers in `pi32v2/include`, and two libraries in `pi32v2/lib/r3`. `tools/make-llvm-toolchain.sh` makes that folder from an LLVM install prefix (with the clang above, the release's linker and tools, and clang's own `lib/clang/23`), the newlib C library headers of JieLi's pi32v2 toolchain (its `pi32v2/include`), and the release's `lib/clang/23/lib/pi32v2/libclang_rt.builtins.a`:

```sh
tools/make-llvm-toolchain.sh ../pi32v2-toolchain /path/to/llvm-prefix /path/to/newlib/include \
  /path/to/pi32v2-llvm-23.1.6-2/lib/clang/23/lib/pi32v2/libclang_rt.builtins.a
```

The tools are short shell wrappers over the LLVM ones (`objdump` adds `--mcpu=r3`, so the core's float instructions are decoded). `libm.a` holds one member, `sqrtf`, compiled from `tools/runtime/sqrtf.c` (its host check over every input is `tools/runtime/test_sqrtf.c`); `libcompiler-rt.a` is a copy of the release's builtins, from which the link takes no member. The headers are declarations only: the firmware links no C library.

The [release archive](https://github.com/aarongrando/JamesOS/releases/tag/v1.1-ptr-3940) includes Plaits at `79176bb`. For a Git checkout of this tag, initialize the submodule before building.

```sh
git submodule update --init firmware/plaits
```

Set `JIELI_TOOLCHAIN` to that folder, `AC79_SDK` to the SDK checkout (`--sdk` overrides it) and `JIELI_DOCKER=0`. The compiler runs natively; no container is needed.

`FM1_LLVM_TU_FLAGS` sets the loop-unroll threshold of the two units with the most code in fast memory, so that it fits: 150 on the FM-1, 100 on the SMK-37. Set `FM1_LLVM_VERIFY` to an existing directory. Each unit is compiled a second time with the machine verifier. The Plaits build uses `firmware/plaits/build/r3_schedule.py` and `r3_loops.py` for R3 instruction scheduling and counted loops. Leave Python assertions enabled and include the compiler's `llvm/bin` utilities.

These are the commands of the published build 3940. The Public Test Realm build is published for the FM-1.

## FM-1

```sh
mkdir -p build-verify
FM1_LLVM_TU_FLAGS="firmware/src/instrument_audio_unit.c=-mllvm -unroll-threshold=150;firmware/plaits/upstream/plaits/dsp/engine/additive_engine.cc=-mllvm -unroll-threshold=150" \
FM1_LLVM_VERIFY=build-verify \
python3 -B tools/build.py --pattern-device-candidate --app-opt Oz --target fm1 --build-number 3940 --diagnostics distribution --release 1.1-ptr
```

Output: `build/pattern-device-candidate-distribution/fm1-braids-plaits-1.1-ptr.fwsc`, the application package, identity `FM-1_9673940`. Published as `JamesOS-1.1-ptr-build-3940.fwsc`. Its screen reads "V1.1 PTR BUILD 3940" under TEMPO.

## SMK-37 Pro

The same tree builds JamesOS-K for the SMK-37 Pro; no SMK-37 package is published for this build.

```sh
mkdir -p build-verify
FM1_LLVM_TU_FLAGS="firmware/src/instrument_audio_unit.c=-mllvm -unroll-threshold=100;firmware/plaits/upstream/plaits/dsp/engine/additive_engine.cc=-mllvm -unroll-threshold=100" \
FM1_LLVM_VERIFY=build-verify \
python3 -B tools/build.py --pattern-device-candidate --app-opt Oz --target smk37 --build-number 3940 --diagnostics distribution
```

Output: `build/pattern-device-candidate-distribution-smk37/JamesOS-K-SMK-37-Pro.fwsc`, the application package, identity `SMK-37 Pro_9653940`.

Build output includes `build-settings.json`, which names the configuration. The build also runs its own checks of memory budgets, code placement and register access, and stops on a failure. Include the licences and notices in `docs/legal/` with any distribution, the HD font notice among them.

## Package with the bootloader

An FM-1 on JamesOS 1.0b or on M-VAVE's V15 firmware takes a package that writes m-bootloader 3.0 and the application together, carried by M-VAVE's own update loader. `tools/build_mboot_move_package.py` makes it from the application package above, the published 1.0b build 3124 package that carries M-VAVE's loader, and m-bootloader 3.0's release file for the FM-1:

```sh
python3 tools/build_mboot_move_package.py --app-package fm1-braids-plaits-1.1-ptr.fwsc --identity FM-1_9673940 \
  --stock-package JamesOS-1.0b-build-3124-from-v15.fwsc --boot fm1-uboot.boot --output JamesOS-1.1-ptr-build-3940-with-bootloader.fwsc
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
