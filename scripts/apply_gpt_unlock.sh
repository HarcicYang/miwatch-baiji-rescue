#!/usr/bin/env bash
# SPDX-License-Identifier: LicenseRef-MITNC-1.1
# Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
#
# Write a patched (or backup) primary + backup GPT to /dev/block/mmcblk0 via
# the active temporary root worker, with mandatory pre-write baseline check and
# post-write SHA-256 readback verification.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
ADB=(adb)
if [[ -n "${ANDROID_SERIAL:-}" ]]; then
	ADB+=(-s "$ANDROID_SERIAL")
fi

usage() {
	cat >&2 <<'EOF'
Usage:
  apply_gpt_unlock.sh <primary.bin> <tail64.bin> [--expect-primary-sha <sha256>] [--expect-tail-sha <sha256>]

Writes primary GPT (LBA 0..33) and backup GPT tail (last 64 sectors) to
/dev/block/mmcblk0 via the temporary root worker, then verifies readback SHA-256.
EOF
	exit 2
}

if (($# < 2)); then
	usage
fi

PRIMARY=$1
TAIL=$2
shift 2

EXPECT_PRIMARY=""
EXPECT_TAIL=""
while (($# > 0)); do
	case "$1" in
		--expect-primary-sha)
			EXPECT_PRIMARY=${2:?}
			shift 2
			;;
		--expect-tail-sha)
			EXPECT_TAIL=${2:?}
			shift 2
			;;
		*)
			usage
			;;
	esac
done

[[ -f "$PRIMARY" && -f "$TAIL" ]] || { echo "Missing GPT input file(s)." >&2; exit 1; }
PSZ=$(stat -c%s "$PRIMARY")
TSZ=$(stat -c%s "$TAIL")
[[ "$PSZ" -eq 17408 ]] || { echo "Primary GPT must be exactly 17408 bytes (34 sectors), got $PSZ" >&2; exit 1; }
[[ "$TSZ" -eq 32768 ]] || { echo "Backup GPT tail must be exactly 32768 bytes (64 sectors), got $TSZ" >&2; exit 1; }

WANT_P_SHA=$(sha256sum "$PRIMARY" | awk '{print $1}')
WANT_T_SHA=$(sha256sum "$TAIL" | awk '{print $1}')

run_root() {
	"$ROOT/scripts/root_cmd.sh" "$1"
}

SECTORS=$(run_root 'cat /sys/block/mmcblk0/size' | grep -E '^[0-9]+$' | tail -n 1)
if [[ -z "$SECTORS" || "$SECTORS" -lt 1024 ]]; then
	echo "Failed to determine mmcblk0 sector count." >&2
	exit 1
fi
TAIL_SKIP=$((SECTORS - 64))

echo "==> Checking current on-device GPT hashes..."
CUR_P_SHA=$(run_root 'dd if=/dev/block/mmcblk0 bs=512 count=34 2>/dev/null | sha256sum' | awk '{print $1}' | grep -E '^[0-9a-f]{64}$' | tail -n 1)
CUR_T_SHA=$(run_root "dd if=/dev/block/mmcblk0 bs=512 skip=$TAIL_SKIP count=64 2>/dev/null | sha256sum" | awk '{print $1}' | grep -E '^[0-9a-f]{64}$' | tail -n 1)
echo "    current primary: $CUR_P_SHA"
echo "    current tail64 : $CUR_T_SHA"

if [[ -n "$EXPECT_PRIMARY" && "$CUR_P_SHA" != "$EXPECT_PRIMARY" ]]; then
	echo "Refusing to write: current primary GPT does not match --expect-primary-sha!" >&2
	exit 1
fi
if [[ -n "$EXPECT_TAIL" && "$CUR_T_SHA" != "$EXPECT_TAIL" ]]; then
	echo "Refusing to write: current backup GPT tail does not match --expect-tail-sha!" >&2
	exit 1
fi

echo "==> Pushing GPT images..."
"${ADB[@]}" push "$PRIMARY" /data/local/tmp/new_gpt_primary.bin >/dev/null
"${ADB[@]}" push "$TAIL" /data/local/tmp/new_gpt_tail64.bin >/dev/null

echo "==> Writing primary GPT (LBA 0..33) and backup GPT tail (skip=$TAIL_SKIP)..."
run_root "
dd if=/data/local/tmp/new_gpt_primary.bin of=/dev/block/mmcblk0 bs=512 count=34 conv=fsync
dd if=/data/local/tmp/new_gpt_tail64.bin of=/dev/block/mmcblk0 bs=512 seek=$TAIL_SKIP count=64 conv=fsync
sync
rm -f /data/local/tmp/new_gpt_primary.bin /data/local/tmp/new_gpt_tail64.bin
" >/dev/null

echo "==> Readback-verifying written GPT..."
NEW_P_SHA=$(run_root 'dd if=/dev/block/mmcblk0 bs=512 count=34 2>/dev/null | sha256sum' | awk '{print $1}' | grep -E '^[0-9a-f]{64}$' | tail -n 1)
NEW_T_SHA=$(run_root "dd if=/dev/block/mmcblk0 bs=512 skip=$TAIL_SKIP count=64 2>/dev/null | sha256sum" | awk '{print $1}' | grep -E '^[0-9a-f]{64}$' | tail -n 1)
echo "    readback primary: $NEW_P_SHA (expected $WANT_P_SHA)"
echo "    readback tail64 : $NEW_T_SHA (expected $WANT_T_SHA)"

if [[ "$NEW_P_SHA" != "$WANT_P_SHA" || "$NEW_T_SHA" != "$WANT_T_SHA" ]]; then
	echo "ERROR: GPT readback hash mismatch! Do NOT reboot until resolved." >&2
	exit 1
fi

echo "GPT updated and verified successfully."
