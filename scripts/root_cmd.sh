#!/usr/bin/env bash
# SPDX-License-Identifier: LicenseRef-MITNC-1.0
# Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
set -euo pipefail

if (($# == 0)); then
	echo "Usage: $0 <shell command>" >&2
	exit 2
fi
cmd=$*

ADB=(adb)
if [[ -n "${ANDROID_SERIAL:-}" ]]; then
	ADB+=(-s "$ANDROID_SERIAL")
fi

if ! "${ADB[@]}" shell 'test -s /data/local/tmp/rootready' >/dev/null 2>&1; then
	echo "Root worker is not ready. Run scripts/run_exploit.sh first." >&2
	exit 1
fi

"${ADB[@]}" shell 'rm -f /data/local/tmp/rootout'
printf 'set -x\n%s\n' "$cmd" |
	"${ADB[@]}" shell 'cat > /data/local/tmp/rootcmd.tmp'
"${ADB[@]}" shell 'mv /data/local/tmp/rootcmd.tmp /data/local/tmp/rootcmd'

for _ in $(seq 1 120); do
	out=$("${ADB[@]}" shell 'cat /data/local/tmp/rootout 2>/dev/null' | tr -d '\r' || true)
	if [[ "$out" == *"__RC="* ]]; then
		printf '%s\n' "$out"
		exit 0
	fi
	sleep 0.25
done

echo "Timed out waiting for root worker output." >&2
exit 1
