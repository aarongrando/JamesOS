#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Assemble the compiler folder that tools/build.py expects (JIELI_TOOLCHAIN) from a pi32v2-llvm prefix.
#
# usage: tools/make-llvm-toolchain.sh OUT LLVM_PREFIX NEWLIB_INCLUDE BUILTINS
#   OUT             the folder to make (must not exist); set JIELI_TOOLCHAIN to it
#   LLVM_PREFIX     a pi32v2-llvm install prefix: bin/clang (built with the changes in docs/BUILD.md), bin/ld.lld,
#                   bin/llvm-ar, llvm-nm, llvm-objcopy, llvm-objdump, and clang's own lib/clang/23
#   NEWLIB_INCLUDE  the newlib C library headers of the pi32v2 toolchain (declarations only; the firmware links
#                   no C library from it)
#   BUILTINS        lib/clang/23/lib/pi32v2/libclang_rt.builtins.a of the pi32v2-llvm 23.1.6-2 release
#                   (the link takes no member from it, but the library must exist)
#
# The result: PI32V2_LLVM (the marker tools/build.py looks for), pi32v2/bin/{clang,ld,nm,objcopy,objdump} and
# common/bin/{nm,objcopy,objdump} (shell wrappers over the LLVM tools; objdump decodes the core's FPU with
# --mcpu=r3), pi32v2/include (the headers), pi32v2/lib/r3/libm.a (sqrtf from tools/runtime/sqrtf.c) and
# pi32v2/lib/r3/libcompiler-rt.a (a copy of BUILTINS), and llvm/ (a link to LLVM_PREFIX).
set -e
[ $# -eq 4 ] || { sed -n '3,12p' "$0"; exit 2; }
OUT=$1; P=$(cd "$2" && pwd); INC=$3; RT=$4
SRC=$(cd "$(dirname "$0")/.." && pwd)
[ ! -e "$OUT" ] || { echo "$OUT exists"; exit 2; }
for t in clang ld.lld llvm-ar llvm-nm llvm-objcopy llvm-objdump; do
  [ -x "$P/bin/$t" ] || { echo "missing $P/bin/$t"; exit 2; }
done
[ -f "$INC/stdlib.h" ] || { echo "$INC has no stdlib.h"; exit 2; }
[ -f "$RT" ] || { echo "missing $RT"; exit 2; }
mkdir -p "$OUT/pi32v2/bin" "$OUT/common/bin" "$OUT/pi32v2/lib/r3"
OUT=$(cd "$OUT" && pwd)
ln -s "$P" "$OUT/llvm"
cp -R "$INC" "$OUT/pi32v2/include"
w() {  # w FILE TOOL [ARGS]: a wrapper that runs llvm/bin/TOOL from the folder it sits in
  f=$1; shift
  printf '#!/bin/sh\nd=$(cd "$(dirname "$0")/../.." && pwd)\nexec "$d/llvm/bin/%s" %s"$@"\n' "$1" "${2:+$2 }" > "$f"
  chmod +x "$f"
}
w "$OUT/pi32v2/bin/clang" clang
w "$OUT/pi32v2/bin/ld" ld.lld
for b in pi32v2 common; do
  w "$OUT/$b/bin/nm" llvm-nm
  w "$OUT/$b/bin/objcopy" llvm-objcopy
  w "$OUT/$b/bin/objdump" llvm-objdump --mcpu=r3
done
tmp=$(mktemp -d)
"$P/bin/clang" -target pi32v2 -mcpu=r3 -O2 -fno-builtin -ffunction-sections -c "$SRC/tools/runtime/sqrtf.c" -o "$tmp/sqrtf.o"
"$P/bin/llvm-ar" rcs "$OUT/pi32v2/lib/r3/libm.a" "$tmp/sqrtf.o"
rm -rf "$tmp"
cp "$RT" "$OUT/pi32v2/lib/r3/libcompiler-rt.a"
echo "pi32v2-llvm from $P, assembled by tools/make-llvm-toolchain.sh" > "$OUT/PI32V2_LLVM"
echo "made $OUT; set JIELI_TOOLCHAIN=$OUT"
