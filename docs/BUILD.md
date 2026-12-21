# Building JamesOS 1.1 Public Test Realm, build 9133

Both products are built with the open pi32v2 LLVM compiler and the AC79 SDK revision pinned in `tools/build.py`. The released pi32v2-llvm 23.1.6-2 miscompiles JamesOS, so this build's compiler is made from its sources with fixes. Do not install firmware built with an unfixed compiler.

The compiler of build 9133 is [jvitkauskas/pi32v2-llvm](https://github.com/jvitkauskas/pi32v2-llvm) at the tag `pi32v2-23.1.6-2` (LLVM 23.1.6), with these changes applied in this order:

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

The [release archive](https://github.com/aarongrando/JamesOS/releases/tag/v1.1-ptr-9133) includes Plaits at `05905f4`. For a Git checkout of this tag, initialize the submodule before building.

```sh
git submodule update --init firmware/plaits
```

Set `JIELI_TOOLCHAIN` to that folder, `AC79_SDK` to the SDK checkout (`--sdk` overrides it) and `JIELI_DOCKER=0`. The compiler runs natively; no container is needed.

`FM1_LLVM_TU_FLAGS` sets the loop-unroll threshold of the two units with the most code in fast memory, so that it fits: 150 on the FM-1, 100 on the SMK-37. Set `FM1_LLVM_VERIFY` to an existing directory. Each unit is compiled a second time with the machine verifier. The Plaits build uses `firmware/plaits/build/r3_schedule.py` and `r3_loops.py` for R3 instruction scheduling and counted loops. Leave Python assertions enabled and include the compiler's `llvm/bin` utilities.

## Application packages

Use a clean extraction and separate verification directories for each target. Run the commands for your instrument from the source root.

```sh
mkdir -p build-verify-fm1
FM1_LLVM_TU_FLAGS='firmware/src/instrument_audio_unit.c=-mllvm -unroll-threshold=150;firmware/plaits/upstream/plaits/dsp/engine/additive_engine.cc=-mllvm -unroll-threshold=150' \
FM1_LLVM_VERIFY=build-verify-fm1 \
python3 -B tools/build.py --pattern-device-candidate --app-opt Oz --target fm1 --build-number 9133 --diagnostics distribution --release 1.1-ptr

mkdir -p build-verify-smk37
FM1_LLVM_TU_FLAGS='firmware/src/instrument_audio_unit.c=-mllvm -unroll-threshold=100;firmware/plaits/upstream/plaits/dsp/engine/additive_engine.cc=-mllvm -unroll-threshold=100' \
FM1_LLVM_VERIFY=build-verify-smk37 \
python3 -B tools/build.py --pattern-device-candidate --app-opt Oz --target smk37 --build-number 9133 --diagnostics distribution --release 1.1-ptr
```

The FM-1 package is in build/pattern-device-candidate-distribution. The keyboard package is in build/pattern-device-candidate-distribution-smk37. Each package has its own identity. Check the corresponding machine verifier records and package validation before use.

To reproduce the companion files, set STOCK to the directory of the published 3124 files and BOOT to the directory holding the pinned m-bootloader 3.0 files for the two products. Each command below creates a local file.

```sh
python3 -B tools/build_mboot_move_package.py --app-package build/pattern-device-candidate-distribution/fm1-braids-plaits-1.1-ptr.fwsc --identity 'FM-1_9679133' --stock-package "$STOCK/JamesOS-1.0b-build-3124-from-v15.fwsc" --boot "$BOOT/fm1-uboot.boot" --output JamesOS-1.1-ptr-build-9133-with-bootloader.fwsc
python3 -B tools/build_mboot_move_package.py --app-package build/pattern-device-candidate-distribution-smk37/JamesOS-K-SMK-37-Pro-1.1-ptr.fwsc --identity 'SMK-37 Pro_9659133' --stock-package "$STOCK/JamesOS-K-1.0b-build-3124-from-stock.fwsc" --boot "$BOOT/smk37-uboot.boot" --output JamesOS-K-1.1-ptr-build-9133-with-bootloader.fwsc
```

The Public Test Realm packages preserve the project store. Keep the licences and notices in `docs/legal/` with any distribution.
