#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."
mkdir -p logs/bench

SAMPLES="${1:-10}"
INTERVAL="${2:-1.0}"
OUT_CSV="logs/bench/mem_accuracy.csv"

echo "sample,load_gen_pid,sysguard_rss_kb,ps_rss_kb,abs_err_kb" > "$OUT_CSV"

./scripts/load_gen mem 100 "$((SAMPLES * 2 + 4))" &
LOAD_PID=$!
sleep 1

for i in $(seq 1 "$SAMPLES"); do
    SG_RSS=$(./sysguard -o -i "$INTERVAL" -m 99.0 | awk -v pid="$LOAD_PID" '$1 == pid {print $6; exit}')
    PS_RSS=$(ps -p "$LOAD_PID" -o rss= | awk '{print $1; exit}')
    SG_RSS="${SG_RSS:-0}"
    PS_RSS="${PS_RSS:-0}"
    DIFF=$((SG_RSS - PS_RSS))
    ABS_DIFF=${DIFF#-}
    echo "$i,$LOAD_PID,$SG_RSS,$PS_RSS,$ABS_DIFF" >> "$OUT_CSV"
done

wait "$LOAD_PID" || true
echo "Mediciones guardadas en $OUT_CSV"
cat "$OUT_CSV"
