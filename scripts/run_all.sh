#!/usr/bin/env bash
#
# Runs every experiment preset (e1 to e5) with run.sh, one after another.
# Each experiment writes its own results/<preset>-<timestamp>/ folder with
# CSVs and a graph. A failed experiment is reported and the rest still run.
#
# Usage: scripts/run_all.sh [repeats]
#   repeats  runs per variant, 1 to 5 (default 3)
#
# PORT, SEED, and DURATION pass through to run.sh.
# With 3 repeats, the full set takes about 35 minutes.

set -uo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
repeats=${1:-3}
failed=()

for preset in e1 e2 e3 e4 e5; do
    echo "run_all: starting $preset"
    if ! "$ROOT/scripts/run.sh" "$preset" "$repeats"; then
        echo "run_all: $preset failed" >&2
        failed+=("$preset")
    fi
done

if ((${#failed[@]} > 0)); then
    echo "run_all: failed: ${failed[*]}" >&2
    exit 1
fi
echo "run_all: all experiments finished"
