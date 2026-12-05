#!/usr/bin/env bash
#
# Rebuilds the CSV summaries and graphs for existing results, without
# running any experiments again.
#
# Usage: scripts/plot.sh [results dir ...]
#   With no arguments, it does every folder in results/.

set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)

if (($# > 0)); then
    dirs=()
    for dir in "$@"; do
        dirs+=("$(cd "$dir" && pwd)")
    done
else
    shopt -s nullglob
    dirs=("$ROOT"/results/*/)
    dirs=("${dirs[@]%/}")
fi

if ((${#dirs[@]} == 0)); then
    echo "plot: no results folders found" >&2
    exit 1
fi

cd "$ROOT/scripts"
for dir in "${dirs[@]}"; do
    uv run python summarize.py "$dir"
done
uv run --with matplotlib python plot.py "${dirs[@]}"
