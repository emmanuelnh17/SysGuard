#define _POSIX_C_SOURCE 200809L
#include "sysguard.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <syslog.h>
#include <sys/wait.h>
#include <errno.h>

void alert_engine_init(AlertEngine *engine) {
    engine->items = NULL;
    engine->count = 0;
    engine->capacity = 0;
}

void alert_engine_free(AlertEngine *engine) {
    free(engine->items);
    engine->items = NULL;
    engine->count = 0;
    engine->capacity = 0;
}

void alert_reap_children(void) {
    int status;
    while (waitpid(-1, &status, WNOHANG) > 0) {
        // Recolecta hijos terminados sin bloquear para evitar procesos zombi
    }
}

static ProcessAlertTracker *find_or_create_tracker(AlertEngine *engine,
                                                    pid_t pid,
                                                    unsigned long long starttime,
                                                    const char *name) {
    for (size_t i = 0; i < engine->count; i++) {
        if (engine->items[i].pid == pid && engine->items[i].starttime == starttime) {
            snprintf(engine->items[i].name, sizeof(engine->items[i].name), "%s", name);
            return &engine->items[i];
        }
    }

    if (engine->count >= engine->capacity) {
        size_t new_cap = (engine->capacity == 0) ? 64 : engine->capacity * 2;
        ProcessAlertTracker *tmp = realloc(engine->items, new_cap * sizeof(ProcessAlertTracker));
        if (!tmp) return NULL;
        engine->items = tmp;
        engine->capacity = new_cap;
    }

    ProcessAlertTracker *tr = &engine->items[engine->count++];
    memset(tr, 0, sizeof(*tr));
    tr->pid = pid;
    tr->starttime = starttime;
    snprintf(tr->name, sizeof(tr->name), "%s", name);
    tr->state = ALERT_STATE_NORMAL;
    return tr;
}

static void format_iso_timestamp(char *buf, size_t len, time_t now) {
    struct tm tm_info;
    localtime_r(&now, &tm_info);
    strftime(buf, len, "%Y-%m-%dT%H:%M:%S%z", &tm_info);
}

static void write_log_line(const char *log_file, const char *line) {
    if (!log_file || log_file[0] == '\0') return;
    FILE *fp = fopen(log_file, "a");
    if (!fp) {
        perror("fopen log_file");
        return;
    }
    fprintf(fp, "%s\n", line);
    fclose(fp);
}

static void launch_external_cmd(const char *cmd, const ProcessInfo *p, const char *reason) {
    if (!cmd || cmd[0] == '\0') return;

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork notify_cmd");
        return;
    }

    if (pid == 0) {
        char pid_str[32], cpu_str[32], mem_str[32];
        snprintf(pid_str, sizeof(pid_str), "%d", p->pid);
        snprintf(cpu_str, sizeof(cpu_str), "%.2f", p->cpu_percent);
        snprintf(mem_str, sizeof(mem_str), "%.2f", p->mem_percent);

        setenv("SG_PID", pid_str, 1);
        setenv("SG_PROCESO", p->name, 1);
        setenv("SG_CPU", cpu_str, 1);
        setenv("SG_MEM", mem_str, 1);
        setenv("SG_MOTIVO", reason, 1);

        char *argv_exec[] = { "/bin/sh", "-c", (char *)cmd, NULL };
        execvp("/bin/sh", argv_exec);
        _exit(127);
    }
}

static void emit_notification(const Config *cfg, const ProcessInfo *p,
                              int streak, const char *reason, int is_recovery, time_t now) {
    char ts[64];
    format_iso_timestamp(ts, sizeof(ts), now);

    char hostname[128] = "unknown";
    if (gethostname(hostname, sizeof(hostname)) != 0) {
        snprintf(hostname, sizeof(hostname), "unknown");
    }

    char msg[1024];
    if (!is_recovery) {
        snprintf(msg, sizeof(msg),
                 "[%s] [ALERTA] host=%s PID=%d proceso=%s CPU=%.2f%% (umbral %.1f%%) | MEM=%.2f%% (umbral %.1f%%) | persistencia=%d muestras | motivo=%s",
                 ts, hostname, p->pid, p->name,
                 p->cpu_percent, cfg->cpu_threshold,
                 p->mem_percent, cfg->mem_threshold,
                 streak, reason);
    } else {
        snprintf(msg, sizeof(msg),
                 "[%s] [RECUPERADO] host=%s PID=%d proceso=%s CPU=%.2f%% | MEM=%.2f%%",
                 ts, hostname, p->pid, p->name,
                 p->cpu_percent, p->mem_percent);
    }

    printf("%s\n", msg);
    write_log_line(cfg->log_file, msg);

    if (cfg->notify_syslog) {
        openlog("sysguard", LOG_PID | LOG_NDELAY, LOG_USER);
        syslog(is_recovery ? LOG_INFO : LOG_WARNING, "%s", msg);
        closelog();
    }

    if (!is_recovery && cfg->notify_cmd[0] != '\0') {
        launch_external_cmd(cfg->notify_cmd, p, reason);
    }
}

void alert_engine_evaluate(AlertEngine *engine, const Config *cfg,
                           const ProcessInfo *procs, size_t count) {
    alert_reap_children();
    time_t now = time(NULL);

    for (size_t i = 0; i < count; i++) {
        const ProcessInfo *p = &procs[i];

        // Ignorar el propio monitor SysGuard para evitar auto-alertas de prueba
        if (p->pid == getpid()) continue;

        int cpu_exceeded = (p->cpu_percent > cfg->cpu_threshold);
        int mem_exceeded = (p->mem_percent > cfg->mem_threshold);
        int condition = (cpu_exceeded || mem_exceeded) ? 1 : 0;

        double cpu_low = cfg->cpu_threshold - cfg->hysteresis;
        double mem_low = cfg->mem_threshold - cfg->hysteresis;
        if (cpu_low < 0.0) cpu_low = 0.0;
        if (mem_low < 0.0) mem_low = 0.0;
        int recovered_cond = (p->cpu_percent <= cpu_low && p->mem_percent <= mem_low);

        ProcessAlertTracker *tr = find_or_create_tracker(engine, p->pid, p->starttime, p->name);
        if (!tr) continue;
        tr->last_seen_time = now;

        if (condition) {
            tr->streak++;
            if (tr->streak >= cfg->consecutive_samples) {
                int can_notify = 0;
                if (tr->state != ALERT_STATE_ALERTED) {
                    can_notify = 1;
                } else if (cfg->cooldown_sec > 0 &&
                           difftime(now, tr->last_alert_time) >= (double)cfg->cooldown_sec) {
                    can_notify = 1;
                }

                if (can_notify) {
                    char reason[64] = "";
                    if (cpu_exceeded && mem_exceeded) {
                        snprintf(reason, sizeof(reason), "CPU+MEM");
                    } else if (cpu_exceeded) {
                        snprintf(reason, sizeof(reason), "CPU");
                    } else {
                        snprintf(reason, sizeof(reason), "MEM");
                    }

                    tr->state = ALERT_STATE_ALERTED;
                    tr->last_alert_time = now;
                    emit_notification(cfg, p, tr->streak, reason, 0, now);
                }
            }
        } else {
            tr->streak = 0;
            if (tr->state == ALERT_STATE_ALERTED && recovered_cond) {
                tr->state = ALERT_STATE_RECOVERED;
                emit_notification(cfg, p, 0, "RECOVERED", 1, now);
                tr->state = ALERT_STATE_NORMAL;
            }
        }
    }
}
