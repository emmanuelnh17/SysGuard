#ifndef SYSGUARD_H
#define SYSGUARD_H

#include <sys/types.h>
#include <time.h>

typedef struct {
    double cpu_threshold;
    double mem_threshold;
    double interval_sec;
    int consecutive_samples;
    double hysteresis;
    int cooldown_sec;
    int notify_syslog;
    char notify_cmd[512];
    char log_file[256];
    char html_file[256];
    int normalize_cpu;
    int once_mode;
} Config;

typedef struct {
    pid_t pid;
    char name[256];
    char state;
    uid_t uid;
    char user[64];
    unsigned long utime;
    unsigned long stime;
    unsigned long total_ticks;
    unsigned long long starttime;
    long rss_kb;
    double cpu_percent;
    double mem_percent;
    int has_prev;
} ProcessInfo;

typedef enum {
    ALERT_STATE_NORMAL = 0,
    ALERT_STATE_ALERTED = 1,
    ALERT_STATE_RECOVERED = 2
} AlertState;

typedef struct {
    pid_t pid;
    unsigned long long starttime;
    char name[256];
    AlertState state;
    int streak;
    time_t last_alert_time;
    time_t last_seen_time;
} ProcessAlertTracker;

typedef struct {
    ProcessAlertTracker *items;
    size_t count;
    size_t capacity;
} AlertEngine;

void config_set_defaults(Config *cfg);
int config_load_file(Config *cfg, const char *path);
int config_parse_args(Config *cfg, int argc, char **argv, char *config_path, size_t path_len);
void config_print_summary(const Config *cfg);

long get_mem_total_kb(void);
int collect_processes(ProcessInfo **list, size_t *count,
                      const ProcessInfo *prev_list, size_t prev_count,
                      double elapsed_sec, int normalize_cpu);

void alert_engine_init(AlertEngine *engine);
void alert_engine_free(AlertEngine *engine);
void alert_engine_evaluate(AlertEngine *engine, const Config *cfg,
                           const ProcessInfo *procs, size_t count);
void alert_reap_children(void);

void write_html_dashboard(const Config *cfg, const ProcessInfo *procs,
                          size_t count, double elapsed_sec);

#endif
