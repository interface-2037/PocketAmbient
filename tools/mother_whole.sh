#!/usr/bin/env bash
# Whole-mode MOTHER check: render, compare octave bands with the clip, run the analyzer.
#   tools/mother_whole.sh [minutes] [seed]
cd "$(dirname "$0")/.."
M=${1:-10}; S=${2:-123}
./build/render.exe --mode mother --seed $S --minutes $M --quiet --out renders/mother_whole.wav --events renders/mother_whole.csv
python tools/compare_reference.py reference/MOTHER.wav renders/mother_whole.wav --skip-ref 0 --skip 10
python tools/analyze_audio.py renders/mother_whole.wav 2>&1 | grep -E "integrated|jumps|hf_rel|lf_rel|RESULT|jump times|true_peak|sample_peak"
