# Building JamesOS and JamesOS-K 1.1

This archive includes Plaits at `aca766cf615820a64138747f82078384f89a7fd5`. For a Git checkout, run `git submodule update --init firmware/plaits` first.

Use [pi32v2 LLVM 23.1.8-4](https://github.com/jvitkauskas/pi32v2-llvm/releases/tag/pi32v2-23.1.8-4) without patches. The macOS x64 archive has SHA-256 `f42e9b5638eed03d5dc7aa3b75d4f8f07a0168eb263e9709e9334453ee5c2e7a`. Set `LLVM` to the unpacked folder containing `bin/clang`, `HEADERS` to the JieLi pi32v2 newlib include folder and `AC79_SDK` to the AC79 checkout at the revision pinned in `tools/build.py`. The recipe compiles the single math routine in `tools/runtime/sqrtf.c`.

```sh
export AC79_SDK
export JIELI_TOOLCHAIN="$PWD/../pi32v2-toolchain"
export JIELI_DOCKER=0
tools/make-llvm-toolchain.sh "$JIELI_TOOLCHAIN" "$LLVM" "$HEADERS" \
  "$LLVM/lib/clang/23/lib/pi32v2/libclang_rt.builtins.a"
```

Run these commands from a clean extraction with Python assertions enabled. Each build writes the compiler verification records to its own directory. A failure stops the build. Compare the resulting SHA-256 digests with `BUILD-REPRODUCIBILITY.txt`.

```sh
mkdir build-verify-fm1
FM1_LLVM_TU_FLAGS='firmware/src/instrument_audio_unit.c=-mllvm -unroll-threshold=150;firmware/plaits/upstream/plaits/dsp/engine/additive_engine.cc=-mllvm -unroll-threshold=150' \
FM1_LLVM_VERIFY=build-verify-fm1 \
python3 -B tools/build.py --pattern-device-candidate --app-opt Oz --target fm1 --build-number 9256 --diagnostics distribution --release 1.1
FM1_APP="build/pattern-device-candidate-distribution/fm1-braids-plaits-1.1.fwsc"
mkdir build-verify-smk37
FM1_LLVM_TU_FLAGS='firmware/src/instrument_audio_unit.c=-mllvm -unroll-threshold=100;firmware/plaits/upstream/plaits/dsp/engine/additive_engine.cc=-mllvm -unroll-threshold=100' \
FM1_LLVM_VERIFY=build-verify-smk37 \
python3 -B tools/build.py --pattern-device-candidate --app-opt Oz --target smk37 --build-number 9256 --diagnostics distribution --release 1.1
SMK_APP="build/pattern-device-candidate-distribution-smk37/JamesOS-K-SMK-37-Pro-1.1.fwsc"
N=9256
```

## Packages with the bootloader

The application-only packages leave the installed bootloader in place.
For a first install that includes the bootloader, use the product's file from
[m-bootloader 3.1](https://github.com/jvitkauskas/m-bootloader/releases/tag/v3.1).
Check the SHA-256 digest before building. The 3.0 files have the same names.

| File | SHA-256 |
| --- | --- |
| `fm1-uboot.boot` | `9e6dd8b83c0f258e1533bea9a39bf1226a6ff4315bb4b4c730df89f6e3a33393` |
| `smk37-uboot.boot` | `01ff8ec6694b6bff565d228bc69b6e4c215e4838e49c757d8f9ed04f17637bb7` |

Use the application and build number from the same build. Set `STOCK` to the
folder holding the published 1.0b build 3124 packages, and `BOOT` to the
folder holding those two 3.1 files. Set `FM1_APP` and `SMK_APP` to the application
package paths, and `N` to their shared four-digit build number.

```sh
python3 tools/build_mboot_move_package.py --app-package "$FM1_APP" --identity "FM-1_967$N" \
  --stock-package "$STOCK/JamesOS-1.0b-build-3124-from-v15.fwsc" --boot "$BOOT/fm1-uboot.boot" \
  --output "JamesOS-1.1-build-$N-with-bootloader.fwsc"
python3 tools/build_mboot_move_package.py --app-package "$SMK_APP" --identity "SMK-37 Pro_965$N" \
  --stock-package "$STOCK/JamesOS-K-1.0b-build-3124-from-stock.fwsc" --boot "$BOOT/smk37-uboot.boot" \
  --output "JamesOS-K-1.1-build-$N-with-bootloader.fwsc"
```

Both reports must identify `3.1-f71b87f` and show `project_store` as `kept`.

Keep the licences and notices in `docs/legal/` with any distribution.
