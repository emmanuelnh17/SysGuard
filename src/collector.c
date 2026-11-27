#define _POSIX_C_SOURCE 200809L
#include "sysguard.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <ctype.h>
#include <unistd.h>
#include <sys/stat.h>
#include <pwd.h>

static int is_numeric(const char *str) {
    if (!str || *str == '\0') return 0;
    for (const char *p = str; *p; p++) {
        if (!isdigit((unsigned char)*p)) return 0;
    }
    return 1;
}

long get_mem_total_kb(void) {
    FILE *fp = fopen("/proc/meminfo", "r");
    if (!fp) return -1;

    char line[256];
    long mem_total = -1;
    while (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, "MemTotal:", 9) == 0) {
            if (sscanf(line + 9, "%ld", &mem_total) == 1) {
                break;
            }
        }
    }
    fclose(fp);
    return mem_total;
}

static const ProcessInfo *find_prev_process(const ProcessInfo *prev_list, size_t prev_count,
                                           pid_t pid, unsigned long long starttime) {
    if (!prev_list || prev_count == 0) return NULL;
    for (size_t i = 0; i < prev_count; i++) {
        if (prev_list[i].pid == pid && prev_list[i].starttime == starttime) {
            return &prev_list[i];
        }
    }
    return NULL;
}

static int read_process_stat(pid_t pid, ProcessInfo *info, long mem_total_kb) {
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/stat", pid);

    FILE *fp = fopen(path, "r");
    if (!fp) return -1; // ENOENT o EACCES

    char buf[2048];
    if (!fgets(buf, sizeof(buf), fp)) {
        fclose(fp);
        return -1;
    }
    fclose(fp);

    char *open_paren = strchr(buf, '(');
    char *close_paren = strrchr(buf, ')');
    if (!open_paren || !close_paren || close_paren <= open_paren) {
        return -1;
    }

    size_t name_len = (size_t)(close_paren - open_paren - 1);
    if (name_len >= sizeof(info->name)) name_len = sizeof(info->name) - 1;
    memcpy(info->name, open_paren + 1, name_len);
    info->name[name_len] = '\0';

    // Tras ') ':
    // campo 3: state (%c)
    // campos 4..13 (10 campos): ignorar
    // campo 14: utime (%lu)
    // campo 15: stime (%lu)
    // campos 16..21 (6 campos): ignorar
    // campo 22: starttime (%llu)
    // campo 23: vsize (%*u)
    // campo 24: rss (%ld)
    char state;
    unsigned long utime = 0, stime = 0;
    unsigned long long starttime = 0;
    long rss_pages = 0;

    int parsed = sscanf(close_paren + 2,
        "%c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu %*d %*d %*d %*d %*d %*d %llu %*u %ld",
        &state, &utime, &stime, &starttime, &rss_pages);

    if (parsed != 5) return -1;

    long page_size_kb = sysconf(_SC_PAGESIZE) / 1024;
    info->pid = pid;
    info->state = state;
    info->utime = utime;
    info->stime = stime;
    info->total_ticks = utime + stime;
    info->starttime = starttime;
    info->rss_kb = (rss_pages > 0) ? (rss_pages * page_size_kb) : 0;
    info->mem_percent = (mem_total_kb > 0)
        ? ((double)info->rss_kb / (double)mem_total_kb) * 100.0
        : 0.0;

    snprintf(path, sizeof(path), "/proc/%d", pid);
    struct stat st;
    if (stat(path, &st) == 0) {
        info->uid = st.st_uid;
        struct passwd *pw = getpwuid(st.st_uid);
        if (pw) {
            snprintf(info->user, sizeof(info->user), "%s", pw->pw_name);
        } else {
            snprintf(info->user, sizeof(info->user), "%u", st.st_uid);
        }
    } else {
        strcpy(info->user, "unknown");
    }

    return 0;
}

int collect_processes(ProcessInfo **list, size_t *count,
                      const ProcessInfo *prev_list, size_t prev_count,
                      double elapsed_sec, int normalize_cpu) {
    DIR *dir = opendir("/proc");
    if (!dir) {
        perror("opendir /proc");
        return -1;
    }

    long mem_total_kb = get_mem_total_kb();
    long clk_tck = sysconf(_SC_CLK_TCK);
    long nprocs = sysconf(_SC_NPROCESSORS_ONLN);
    if (clk_tck <= 0) clk_tck = 100;
    if (nprocs <= 0) nprocs = 1;

    size_t capacity = 128;
    size_t n = 0;
    ProcessInfo *arr = malloc(capacity * sizeof(ProcessInfo));
    if (!arr) {
        closedir(dir);
        return -1;
    }

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (!is_numeric(entry->d_name)) continue;

        pid_t pid = (pid_t)atoi(entry->d_name);
        ProcessInfo info = {0};

        if (read_process_stat(pid, &info, mem_total_kb) == 0) {
            const ProcessInfo *prev = find_prev_process(prev_list, prev_count, pid, info.starttime);
            if (prev && elapsed_sec > 0.0 && info.total_ticks >= prev->total_ticks) {
                unsigned long delta_ticks = info.total_ticks - prev->total_ticks;
                double cpu = ((double)delta_ticks / ((double)clk_tck * elapsed_sec)) * 100.0;
                if (normalize_cpu) {
                    cpu /= (double)nprocs;
                }
                info.cpu_percent = cpu;
                info.has_prev = 1;
            } else {
                info.cpu_percent = 0.0;
                info.has_prev = 0;
            }

            if (n >= capacity) {
                capacity *= 2;
                ProcessInfo *tmp = realloc(arr, capacity * sizeof(ProcessInfo));
                if (!tmp) {
                    free(arr);
                    closedir(dir);
                    return -1;
                }
                arr = tmp;
            }
            arr[n++] = info;
        }
    }

    closedir(dir);
    *list = arr;
    *count = n;
    return 0;
}
