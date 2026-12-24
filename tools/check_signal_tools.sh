#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Test a prepared --signal-tools source tree. No radio or serial device needed.
set -euo pipefail
cd "$(dirname "$0")/.."
tree=build/current-modem-free
host="$tree/tests/host"
test -f "$tree/signal-tools-build-config.txt" || { echo "Build --signal-tools first" >&2; exit 1; }
python3 tools/test_signal_tools_defaults.py
python3 experiments/signal-tools/check_all.py --cross "$PWD/toolchain/bin/csky-elf-gcc"
python3 experiments/signal-tools/check_tx.py
cc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all \
  -include "$tree/core/aprs/imet.h" experimental/sonde/test_imet.c -lm -o "$tree/build/test_imet"
"$tree/build/test_imet"
tests=(
  radioCoreTestMonitor radioCoreTestMonitorCw radioListenBandsTestMonitor uiSignalToolsTest
  hrc7000AirTest satelliteStoreTest satelliteServiceTest satelliteOrbitTest satelliteChannelsTest
  gfxTest crashTest watchdogTest debuglinkRx2Test hwoptTest hwoptTestNone
)
make -C "$host" -j"${JOBS:-4}" "${tests[@]}"
for test_name in "${tests[@]}"; do
  (cd "$host" && "./$test_name")
done
python3 "$host/cwRequestTest.py" --sanitize
