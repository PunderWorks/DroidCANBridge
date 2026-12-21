#!/usr/bin/env bash
# coverage.sh — run the native unit tests instrumented for gcov and report
# line coverage of the firmware's hardware-agnostic code (src/core/). The
# hardware adapters (src/hw/) and main.cpp build only for the STM32 and are
# not measured; keep them thin.
#
# Usage:
#   scripts/firmware/coverage.sh                  # HTML report + summary in coverage/
#   scripts/firmware/coverage.sh --fail-under 90  # also fail below 90 % of lines
#
# Requires gcovr (pip install gcovr). Uses env:native-coverage (platformio.ini).
set -euo pipefail

cd "$(dirname "$0")/../.."

fail_under=""
if [[ "${1:-}" == "--fail-under" ]]; then
    fail_under="$2"
fi

if ! command -v gcovr >/dev/null 2>&1; then
    echo "gcovr not found — install with: pip install gcovr" >&2
    exit 1
fi

rm -rf .pio/build/native-coverage coverage
pio test -e native-coverage

mkdir -p coverage
gcovr_args=(
    --root .
    --object-directory .pio/build/native-coverage
    --filter 'src/core/'
    --print-summary
    --html-details coverage/index.html
    --xml coverage/coverage.xml
)
if [[ -n "$fail_under" ]]; then
    gcovr_args+=(--fail-under-line "$fail_under")
fi

gcovr "${gcovr_args[@]}"
echo "HTML report: coverage/index.html"
