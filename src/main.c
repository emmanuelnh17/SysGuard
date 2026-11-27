#define _POSIX_C_SOURCE 200809L
#include "sysguard.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>

static volatile sig_atomic_t keep_running = 1;
static volatile sig_atomic_t reload_config = 0;

static void handle_signal(int sig) {
    if (sig == SIGINT || sig == SIGTERM) {
        keep_running = 0;
    } else if (sig == SIGHUP) {
        reload_config = 1;
    }
}

static void setup_signals(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
}

static double timespec_diff_sec(struct timespec start, struct timespec end) {
    return (double)(end.tv_sec - start.tv_sec) +
           (double)(end.tv_nsec - start.tv_nsec) / 1e9;
}

static void sleep_interval(double sec) {
    if (sec <= 0.0) return;
    struct timespec req;
    req.tv_sec = (time_t)sec;
    req.tv_nsec = (long)((sec - (double)req.tv_sec) * 1e9);
    if (req.tv_nsec < 0) req.tv_nsec = 0;
    if (req.tv_nsec >= 1000000000L) {
        req.tv_sec += 1;
        req.tv_nsec -= 1000000000L;
    }

    while (keep_running && !reload_config) {
        struct timespec rem = {0, 0};
        if (clock_nanosleep(CLOCK_MONOTONIC, 0, &req, &rem) != 0) {
            req = rem;
            if (req.tv_sec <= 0 && req.tv_nsec <= 0) break;
        } else {
            break;
        }
    }
}

int main(int argc, char **argv) {
    setup_signals();

    Config cfg;
    config_set_defaults(&cfg);

    char config_path[256] = "config/sysguard.conf";
    config_load_file(&cfg, config_path);

    int arg_status = config_parse_args(&cfg, argc, argv, config_path, sizeof(config_path));
    if (arg_status > 0) return 0;
    if (arg_status < 0) return 1;

    config_print_summary(&cfg);

    AlertEngine alerts;
    alert_engine_init(&alerts);

    ProcessInfo *prev_procs = NULL;
    size_t prev_count = 0;

    if (collect_processes(&prev_procs, &prev_count, NULL, 0, 0.0, cfg.normalize_cpu) != 0) {
        fprintf(stderr, "Error en la lectura inicial de /proc.\n");
        alert_engine_free(&alerts);
        return 1;
    }

    while (keep_running) {
        if (reload_config) {
            reload_config = 0;
            Config updated;
            config_set_defaults(&updated);
            if (config_load_file(&updated, config_path) == 0) {
                updated.normalize_cpu = cfg.normalize_cpu;
                updated.once_mode = cfg.once_mode;
                cfg = updated;
                printf("\n[SIGHUP] Configuracion recargada desde %s\n", config_path);
                config_print_summary(&cfg);
            }
        }

        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        sleep_interval(cfg.interval_sec);
        clock_gettime(CLOCK_MONOTONIC, &t1);

        if (!keep_running) break;
        if (reload_config) continue;

        double elapsed = timespec_diff_sec(t0, t1);
        ProcessInfo *curr_procs = NULL;
        size_t curr_count = 0;

        if (collect_processes(&curr_procs, &curr_count, prev_procs, prev_count,
                              elapsed, cfg.normalize_cpu) != 0) {
            fprintf(stderr, "Error recolectando /proc en el ciclo.\n");
            break;
        }

        alert_engine_evaluate(&alerts, &cfg, curr_procs, curr_count);
        write_html_dashboard(&cfg, curr_procs, curr_count, elapsed);

        printf("\nIntervalo: %.3f s | Procesos: %zu\n", elapsed, curr_count);
        printf("%-8s %-18s %-4s %-8s %-8s %-10s %-24s\n",
               "PID", "USUARIO", "EST", "CPU %", "MEM %", "RSS (KB)", "COMANDO");
        printf("------------------------------------------------------------------------------------\n");

        for (size_t i = 0; i < curr_count; i++) {
            printf("%-8d %-18s %-4c %-8.2f %-8.2f %-10ld %-24s\n",
                   curr_procs[i].pid,
                   curr_procs[i].user,
                   curr_procs[i].state,
                   curr_procs[i].cpu_percent,
                   curr_procs[i].mem_percent,
                   curr_procs[i].rss_kb,
                   curr_procs[i].name);
        }

        free(prev_procs);
        prev_procs = curr_procs;
        prev_count = curr_count;

        if (cfg.once_mode) break;
    }

    alert_reap_children();
    free(prev_procs);
    alert_engine_free(&alerts);
    printf("\nCierre limpio de SysGuard.\n");
    return 0;
}
