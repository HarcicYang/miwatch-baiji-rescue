#!/usr/bin/env bash
# SPDX-License-Identifier: LicenseRef-MITNC-1.0
# Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
set -euo pipefail

ADB=(adb)
if [[ -n "${ANDROID_SERIAL:-}" ]]; then
	ADB+=(-s "$ANDROID_SERIAL")
fi

if ! "${ADB[@]}" get-state >/dev/null 2>&1; then
	echo "No adb device online. Set ANDROID_SERIAL when multiple devices exist." >&2
	exit 1
fi

read_prop() {
	"${ADB[@]}" shell "getprop $1" | tr -d '\r'
}

hardware=$(read_prop ro.boot.hardware)
release=$(read_prop ro.build.version.release)
model=$(read_prop ro.product.model)
fingerprint=$(read_prop ro.build.fingerprint)
uname_s=$("${ADB[@]}" shell uname -s | tr -d '\r')
uname_m=$("${ADB[@]}" shell uname -m | tr -d '\r')
uname_r=$("${ADB[@]}" shell uname -r | tr -d '\r')
identity=$("${ADB[@]}" shell id | tr -d '\r')
selinux=$("${ADB[@]}" shell getenforce | tr -d '\r')
kgsl=$("${ADB[@]}" shell 'ls -ld /dev/kgsl-3d0 2>/dev/null' | tr -d '\r')

printf 'model: %s\nhardware: %s\nandroid: %s\nfingerprint: %s\n' \
	"$model" "$hardware" "$release" "$fingerprint"
printf 'kernel: %s %s %s\n' "$uname_s" "$uname_r" "$uname_m"
printf 'identity: %s\nselinux: %s\nkgsl: %s\n' "$identity" "$selinux" "$kgsl"

failed=0
expect() {
	local label=$1 actual=$2 expected=$3
	if [[ "$actual" != "$expected" ]]; then
		echo "mismatch: $label is '$actual', expected '$expected'" >&2
		failed=1
	fi
}

expect hardware "$hardware" baiji
expect android "$release" 9
expect architecture "$uname_m" armv7l
if [[ "$identity" != uid=2000\(shell\)* ]]; then
	echo "mismatch: exploit is tested for adb shell uid 2000, got: $identity" >&2
	failed=1
fi
if [[ -z "$kgsl" ]]; then
	echo "missing /dev/kgsl-3d0" >&2
	failed=1
fi
if [[ "$fingerprint" != Xiaomi/baiji_sw/baiji:9/PXDP.210508.001.XM129/* ]]; then
	echo "warning: untested fingerprint; physical constants may differ" >&2
fi
if [[ "$uname_r" != 4.9.112-g27615abb1e7c-ab6989574 ]]; then
	echo "warning: untested kernel release; physical constants may differ" >&2
fi

if ((failed)); then
	exit 2
fi
echo "Target checks passed."
