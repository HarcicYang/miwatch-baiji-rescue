#!/usr/bin/env bash
# SPDX-License-Identifier: LicenseRef-MITNC-1.0
# Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
#
# Back up stock GPT headers and critical partitions over the active temporary
# root worker, verifying device-side and host-side SHA-256 digests.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
OUTDIR=${1:-"$ROOT/out/backup"}
ADB=(adb)
if [[ -n "${ANDROID_SERIAL:-}" ]]; then
	ADB+=(-s "$ANDROID_SERIAL")
fi

mkdir -p "$OUTDIR"

run_root() {
	"$ROOT/scripts/root_cmd.sh" "$1"
}

echo "==> Querying eMMC sector count..."
SECTORS=$(run_root 'cat /sys/block/mmcblk0/size' | grep -E '^[0-9]+$' | tail -n 1)
if [[ -z "$SECTORS" || "$SECTORS" -lt 1024 ]]; then
	echo "Failed to determine mmcblk0 sector count: [$SECTORS]" >&2
	exit 1
fi
TAIL_SKIP=$((SECTORS - 64))
echo "    mmcblk0 sectors=$SECTORS (backup GPT tail skip=$TAIL_SKIP)"

pull_and_verify() {
	local name=$1 remote=$2 dd_cmd=$3
	echo "==> Backing up $name..."
	local out dev_sha host_sha
	out=$(run_root "$dd_cmd && sha256sum $remote")
	dev_sha=$(printf '%s\n' "$out" | awk -v r="$remote" '$2 == r {print $1}' | tail -n 1)
	if [[ -z "$dev_sha" ]]; then
		echo "Failed to read device SHA-256 for $name" >&2
		printf '%s\n' "$out" >&2
		exit 1
	fi
	"${ADB[@]}" pull "$remote" "$OUTDIR/$name" >/dev/null
	run_root "rm -f $remote" >/dev/null
	host_sha=$(sha256sum "$OUTDIR/$name" | awk '{print $1}')
	if [[ "$dev_sha" != "$host_sha" ]]; then
		echo "SHA-256 mismatch for $name! dev=$dev_sha host=$host_sha" >&2
		exit 1
	fi
	printf '%s  %s\n' "$host_sha" "$name" >> "$OUTDIR/SHA256SUMS.new"
	echo "    OK sha256=$host_sha"
}

rm -f "$OUTDIR/SHA256SUMS.new"

pull_and_verify "gpt_primary.bin" "/data/local/tmp/bk_gpt_primary.bin" \
	"dd if=/dev/block/mmcblk0 of=/data/local/tmp/bk_gpt_primary.bin bs=512 count=34 2>/dev/null"

pull_and_verify "gpt_tail64.bin" "/data/local/tmp/bk_gpt_tail64.bin" \
	"dd if=/dev/block/mmcblk0 of=/data/local/tmp/bk_gpt_tail64.bin bs=512 skip=$TAIL_SKIP count=64 2>/dev/null"

pull_and_verify "boot.img" "/data/local/tmp/bk_boot.img" \
	"dd if=/dev/block/bootdevice/by-name/boot of=/data/local/tmp/bk_boot.img bs=1048576 2>/dev/null"

pull_and_verify "devinfo.bin" "/data/local/tmp/bk_devinfo.bin" \
	"dd if=/dev/block/bootdevice/by-name/devinfo of=/data/local/tmp/bk_devinfo.bin bs=4096 2>/dev/null"

pull_and_verify "aboot.bin" "/data/local/tmp/bk_aboot.bin" \
	"dd if=/dev/block/bootdevice/by-name/aboot of=/data/local/tmp/bk_aboot.bin bs=65536 2>/dev/null"

mv "$OUTDIR/SHA256SUMS.new" "$OUTDIR/SHA256SUMS"
echo "$SECTORS" > "$OUTDIR/mmcblk0.sectors"

echo
echo "Backup complete in $OUTDIR (keep this directory safe; never commit backups):"
cat "$OUTDIR/SHA256SUMS"
