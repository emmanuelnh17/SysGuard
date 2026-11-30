# SysGuard

Monitor de sistema en **lenguaje C** enfocado en procesos, diseñado desde cero para el curso de **Sistemas Operativos y Laboratorio** (Universidad de Antioquia). Lee métricas directamente desde el sistema de archivos virtual `/proc`, calcula porcentajes reales de CPU y memoria por proceso entre intervalos de tiempo, evalúa umbrales configurables mediante un motor de alertas (con persistencia, histéresis y cooldown), registra eventos en un archivo de log, notifica por `syslog` y/o comando externo, y genera un tablero HTML local (`logs/sysguard_dashboard.html`).

## Arquitectura del proyecto

- `include/sysguard.h`: Estructuras de datos (`Config`, `ProcessInfo`, `AlertEngine`, `ProcessAlertTracker`) y firmas de módulos.
- `src/collector.c`: Lectura de `/proc/[pid]/stat`, `/proc/[pid]`, `/proc/meminfo` y cálculo de `CPU %` y `MEM %` usando `clock_gettime` (`CLOCK_MONOTONIC`) y *clock ticks*.
- `src/config.c`: Carga de parámetros desde archivo de configuración y sobrescritura por línea de comandos (`getopt`).
- `src/alerts.c`: Motor de alertas con persistencia de $K$ muestras consecutivas, histéresis, cooldown, escritura en log, `syslog()` y ejecución de comandos externos mediante `fork()`, `execvp()` y `waitpid(..., WNOHANG)`.
- `src/html_report.c`: Generación atómica del tablero HTML local con top de procesos por consumo, barras de uso y alertas recientes.
- `src/main.c`: Bucle principal, manejo de señales (`SIGINT`, `SIGTERM` para cierre limpio y `SIGHUP` para recarga de configuración) y liberación de memoria.
- `config/sysguard.conf`: Archivo de configuración por defecto.
- `scripts/load_generators.c` (`scripts/load_gen`): Generadores de carga controlada de CPU y memoria para pruebas.
- `scripts/run_experiments.sh` y `scripts/collect_benchmark.sh`: Scripts de apoyo para pruebas de alertas, `strace -c`, Valgrind y comparativas de memoria frente a `ps`.

## Requisitos del sistema

- **Entorno de desarrollo:** Linux (WSL2 para desarrollo; Linux nativo o máquina virtual para mediciones formales de latencia y consumo, documentando CPU, núcleos, memoria y versión del kernel).
- **Acceso a `/proc`** con permisos de lectura sobre procesos del usuario (manejando `EACCES` o `ENOENT` si un proceso cambia o termina).
- **Herramientas requeridas:**
  - `gcc` (con soporte C11)
  - `make`
  - `valgrind` (verificación de memoria y fugas)
  - `strace` (análisis de llamadas al sistema)

Instalación de dependencias en Ubuntu / WSL:

```bash
sudo apt update
sudo apt install -y build-essential valgrind strace
```

---

## Guía de Demostración y Uso (Comandos y Explicación)

Para ejecutar y demostrar el funcionamiento completo de **SysGuard**, se recomienda abrir **dos terminales lado a lado** (Terminal 1 para ejecutar el monitor y observar su salida; Terminal 2 para lanzar cargas sintéticas, consultar logs y enviar señales del sistema operativo) junto con una pestaña del navegador web abierta en el archivo `logs/sysguard_dashboard.html`.

### 1. Compilación limpia del proyecto

Antes de iniciar, compila el proyecto desde cero para verificar que no existan advertencias ni errores y generar tanto el binario principal (`sysguard`) como el generador de cargas (`scripts/load_gen`):

```bash
make clean && make
```

- **¿Qué hace este comando?**
  - `make clean`: Elimina archivos objeto (`.o`) y ejecutables de compilaciones anteriores.
  - `make`: Compila todos los módulos fuente en estándar **C11** (`gcc -Wall -Wextra -std=c11 -O2`) utilizando únicamente la biblioteca estándar de C y las llamadas al sistema POSIX/Linux, sin dependencias externas.

### 2. Ejecución del monitor y visualización web atómica

En la **Terminal 1**, verifica que el script de notificación tenga permisos de ejecución y arranca `sysguard` con parámetros ajustados para demostrar las alertas en pocos segundos:

```bash
chmod +x ./scripts/notify_demo.sh
./sysguard -i 1.0 -c 5.0 -m 0.4 -k 2 -H 0.1 -n ./scripts/notify_demo.sh
```

- **Explicación de cada bandera y parámetro:**
  - `-i 1.0`: Define el intervalo de muestreo $\Delta = 1.0\text{ s}$. El tiempo real transcurrido $\Delta T$ se mide con `clock_gettime(CLOCK_MONOTONIC, ...)` para evitar saltos por ajustes de hora del sistema.
  - `-c 5.0`: Establece el umbral de alerta de CPU en `5.0%` (escala por núcleo, estándar `top`).
  - `-m 0.4`: Establece el umbral de alerta de memoria física residente (`RSS`) en `0.4%` de la RAM total del sistema.
  - `-k 2`: Configura la **persistencia** en $K = 2$ muestras consecutivas. Un proceso debe superar el umbral durante 2 ciclos seguidos para disparar una alerta.
  - `-H 0.1`: Configura la banda de **histéresis** ($h = 0.1$). Una vez alertado, el proceso no vuelve al estado *Normal* hasta que su consumo caiga por debajo de `umbral - histéresis`, evitando oscilaciones en el borde.
  - `-n ./scripts/notify_demo.sh`: Especifica el comando externo de notificación. Cuando ocurre una alerta, **SysGuard** crea un proceso hijo con `fork()`, carga el script mediante `execvp()` pasándole los datos de la alerta en variables de entorno (`SG_PID`, `SG_PROCESO`, `SG_CPU`, `SG_MEM`, `SG_MOTIVO`) y recolecta su estado de salida de forma no bloqueante mediante `waitpid(..., WNOHANG)` para evitar procesos zombis.
- **Tablero HTML local:** Abre `logs/sysguard_dashboard.html` en tu navegador. En cada ciclo de muestreo, `html_report.c` escribe primero en un archivo temporal (`.tmp`) y luego ejecuta `rename()`, garantizando una **escritura atómica** para que el navegador nunca lea un archivo incompleto o corrupto.

### 3. Prueba de carga sostenida, disparo de alerta y cooldown

En la **Terminal 2**, ejecuta el generador de carga sintética en modo memoria para reservar y escribir `100 MB` de RAM física durante `6 segundos`:

```bash
./scripts/load_gen mem 100 6
```

- **¿Qué hace este comando internamente?**
  - Reserva `100 MB` y escribe un byte en cada página de `4096 bytes` para forzar al kernel a asignar marcos físicos reales mediante paginación bajo demanda (incrementando el `RSS`).
- **Comportamiento esperado en SysGuard:**
  1. En la primera muestra por encima de `0.4%`, el contador de persistencia del proceso sube a `1/2`.
  2. En la segunda muestra consecutiva (`2/2`), se cumple la persistencia $K=2$: el proceso pasa al estado **Alertado**, se imprime la alerta en la Terminal 1, se registra en `logs/sysguard_alerts.log`, se envía a `syslog` y se ejecuta `./scripts/notify_demo.sh`.
  3. Durante el tiempo de **cooldown**, **SysGuard** suprime notificaciones repetidas para ese mismo evento hasta que expire el temporizador o el proceso se recupere bajando de `umbral - histéresis`.
- Para inspeccionar las últimas alertas registradas en disco:

```bash
tail -n 10 logs/sysguard_alerts.log
```

### 4. Prueba de pico transitorio (prevención de falsos positivos)

En la **Terminal 2**, lanza una ráfaga corta de memoria de `100 MB` durante solo `1 segundo`:

```bash
./scripts/load_gen mem 100 1
```

- **¿Qué demuestra este comando?**
  - Como el exceso dura solo un ciclo y se exige persistencia $K = 2$, el proceso alcanza `1/2` y al finalizar la ráfaga su contador se reinicia a `0` sin disparar alertas espurias. Esto valida el filtrado de picos efímeros.

### 5. Manejo de señales POSIX: recarga en caliente (`SIGHUP`) y cierre limpio (`SIGTERM` / `SIGINT`)

En la **Terminal 2**, obtén el identificador de proceso (`PID`) de `sysguard` y envíale señales del sistema operativo:

```bash
pgrep -f "./sysguard"
kill -HUP <PID_SYSGUARD>
```

- **Recarga en caliente (`SIGHUP`):** El manejador instalado con `sigaction` activa una bandera atómica (`volatile sig_atomic_t`), haciendo que en el siguiente ciclo el bucle principal vuelva a leer `config/sysguard.conf` sin detener la supervisión ni perder el historial de seguimiento.

Para finalizar el programa de forma controlada, envía `SIGTERM` desde la Terminal 2 (o presiona `Ctrl+C` en la Terminal 1 para enviar `SIGINT`):

```bash
kill -TERM <PID_SYSGUARD>
```

- **Cierre ordenado (`SIGTERM` / `SIGINT`):** Detiene el bucle de muestreo de manera segura, espera a los procesos hijos pendientes, libera toda la memoria dinámica reservada en el *heap* y cierra los descriptores de archivo abiertos.
- *(Nota: Si algún proceso de prueba quedara activo tras cancelar una prueba, puedes detenerlo con `pkill -f load_gen`).*

### 6. Comandos de auditoría del sistema y memoria (Experimentación)

Para verificar la interacción de **SysGuard** con el núcleo de Linux y su gestión de memoria dinámica:

```bash
# 1. Perfilado de llamadas al sistema (syscalls) y tiempo en modo kernel
strace -c ./sysguard -i 1.0 -c 80.0 -m 80.0 -k 1

# 2. Auditoría de memoria dinámica en el heap (detección de fugas con Valgrind)
valgrind --leak-check=full --show-leak-kinds=all ./sysguard -i 1.0 -c 80.0 -m 80.0 -k 1
```

- **¿Qué validan estas herramientas?**
  - `strace -c`: Muestra el conteo exacto de llamadas al sistema (`openat`, `read`, `fstat`, `close`, etc.) usadas para leer `/proc` bajo el modelo de Ejecución Directa Limitada (LDE) y el tiempo total invertido en modo kernel.
  - `valgrind`: Comprueba que cada bloque asignado dinámicamente (`malloc`/`calloc`/`realloc`) tenga su correspondiente `free()` al recibir `SIGINT`/`SIGTERM`, garantizando `0 bytes` fugados.
