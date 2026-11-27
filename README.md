# SysGuard

Monitor de sistema en **lenguaje C** enfocado en procesos, diseñado desde cero para el curso de **Sistemas Operativos y Laboratorio** (Universidad de Antioquia). Lee métricas directamente desde el sistema de archivos virtual `/proc`, calcula porcentajes reales de CPU y memoria por proceso entre intervalos de tiempo, evalúa umbrales configurables mediante un motor de alertas (con persistencia, histéresis y cooldown), registra eventos en un archivo de log, notifica por `syslog` y/o comando externo, y genera un tablero HTML local (`logs/sysguard_dashboard.html`).

## Arquitectura del proyecto

- `include/sysguard.h`: Estructuras de datos (`Config`, `ProcessInfo`, `AlertEngine`, `ProcessAlertTracker`) y firmas de módulos.
- `src/collector.c`: Lectura de `/proc/[pid]/stat`, `/proc/[pid]`, `/proc/meminfo` y cálculo de `CPU %` y `MEM %` usando `clock_gettime` (`CLOCK_MONOTONIC`) y *clock ticks*[cite: 23].
- `src/config.c`: Carga de parámetros desde archivo de configuración y sobrescritura por línea de comandos (`getopt`)[cite: 23].
- `src/alerts.c`: Motor de alertas con persistencia de K muestras consecutivas, histéresis, cooldown, escritura en log, `syslog()` y ejecución de comandos externos mediante `fork()`, `execvp()` y `waitpid(..., WNOHANG)`[cite: 23].
- `src/html_report.c`: Generación atómica del tablero HTML local con top de procesos por consumo, barras de uso y alertas recientes.
- `src/main.c`: Bucle principal, manejo de señales (`SIGINT`, `SIGTERM` para cierre limpio y `SIGHUP` para recarga de configuración) y liberación de memoria[cite: 23].
- `config/sysguard.conf`: Archivo de configuración por defecto.
- `scripts/load_generators.c` (`scripts/load_gen`): Generadores de carga controlada de CPU y memoria para pruebas[cite: 23].
- `scripts/run_experiments.sh` y `scripts/collect_benchmark.sh`: Scripts de apoyo para pruebas de alertas, `strace -c`, Valgrind y comparativas de memoria frente a `ps`[cite: 23].

## Requisitos del sistema

- **Entorno de desarrollo:** Linux (WSL2 para desarrollo; Linux nativo o máquina virtual para mediciones formales de latencia y consumo, documentando CPU, núcleos, memoria y versión del kernel)[cite: 23].
- **Acceso a `/proc`** con permisos de lectura sobre procesos del usuario (manejando `EACCES` o `ENOENT` si un proceso cambia o termina)[cite: 23].
- **Herramientas requeridas:**
  - `gcc` (con soporte C11)
  - `make`
  - `valgrind` (verificación de memoria y fugas)
  - `strace` (análisis de llamadas al sistema)

Instalación de dependencias en Ubuntu / WSL:

```bash
sudo apt update
sudo apt install -y build-essential valgrind strace
