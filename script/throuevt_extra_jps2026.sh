#!/bin/bash
set -euo pipefail

project_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
input_dir="${1:-$project_dir/data/hit/correct_threshold/CorrectThresTracker-CorrectThresDut}"
input_dir="$(cd -- "$input_dir" && pwd)"
shopt -s nullglob
files=("$input_dir"/hit_*.root)
if ((${#files[@]} == 0)); then
    echo "No hit ROOT files in $input_dir" >&2
    exit 1
fi
cd -- "$project_dir/bin"
for file in "${files[@]}"; do
    ./through_event_extractor_jps2026 "$file"
done
