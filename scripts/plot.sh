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

# shellcheck source=python_env.sh
source "$ROOT/scripts/python_env.sh"
cd "$ROOT/scripts"
for dir in "${dirs[@]}"; do
    "${summarize_python[@]}" summarize.py "$dir"
done
if ((${#plot_python[@]} > 0)); then
    "${plot_python[@]}" plot.py "${dirs[@]}"
fi
