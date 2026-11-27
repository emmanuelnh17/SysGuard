#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."
mkdir -p logs/exp

echo "=== [1] Prueba de carga de CPU (duty=0.50 por 6s) y alerta ==="
./scripts/load_gen cpu 0.50 6 &
LOAD_PID=$!
./sysguard -o -i 1.0 -c 10.0 -k 2
wait "$LOAD_PID" || true

echo "=== [2] Prueba de carga de memoria (120 MB por 6s) y alerta ==="
./scripts/load_gen mem 120 6 &
MEM_PID=$!
./sysguard -o -i 1.0 -m 0.5 -k 1
wait "$MEM_PID" || true

echo "=== [3] Conteo de llamadas al sistema con strace -c ==="
strace -c ./sysguard -o -i 0.5 2> logs/exp/strace_summary.txt >/dev/null
cat logs/exp/strace_summary.txt

echo "=== [4] Verificacion de memoria con Valgrind ==="
valgrind --leak-check=full --error-exitcode=1 ./sysguard -o -i 0.5 >/dev/null
echo "Valgrind OK (0 fugas y 0 errores)."

echo "=== Logs acumulados en logs/sysguard_alerts.log ==="
tail -n 10 logs/sysguard_alerts.log || true
