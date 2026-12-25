#!/usr/bin/env bash
# SPDX-License-Identifier: LicenseRef-MITNC-1.1
# Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
OUT=${OUT:-"$ROOT/bin"}

if [[ -n "${ZIG:-}" ]]; then
	COMPILER=("$ZIG" cc -target arm-linux-musleabihf -static -O2)
elif command -v zig >/dev/null 2>&1; then
	COMPILER=(zig cc -target arm-linux-musleabihf -static -O2)
elif [[ -n "${ANDROID_NDK_ROOT:-}" ]]; then
	CC="$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin/armv7a-linux-androideabi28-clang"
	[[ -x "$CC" ]] || {
		echo "Android NDK clang not found: $CC" >&2
		exit 1
	}
	COMPILER=("$CC" -static -O2)
else
	echo "Install zig, set ZIG, or set ANDROID_NDK_ROOT to an NDK r27 tree." >&2
	exit 1
fi

if [[ -n "${EXTRA_CFLAGS:-}" ]]; then
	# shellcheck disable=SC2206
	COMPILER+=(${EXTRA_CFLAGS})
fi

mkdir -p "$OUT/probes" "$OUT/tools"

build_one() {
	local src=$1 dst=$2
	echo "CC $src"
	"${COMPILER[@]}" "$src" -o "$dst"
}

build_one "$ROOT/src/kgsl_baiji.c" "$OUT/kgsl_baiji"
build_one "$ROOT/src/km_bridge_init.c" "$OUT/km_bridge_init"
for src in "$ROOT"/src/probes/*.c; do
	build_one "$src" "$OUT/probes/$(basename "${src%.c}")"
done
for src in "$ROOT"/tools/*.c; do
	build_one "$src" "$OUT/tools/$(basename "${src%.c}")"
done

echo "Built ARMv7 static binaries in $OUT"
if command -v file >/dev/null 2>&1; then
	file "$OUT/kgsl_baiji"
fi
