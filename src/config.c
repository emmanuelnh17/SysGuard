#define _POSIX_C_SOURCE 200809L
#include "sysguard.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char *trim_whitespace(char *str) {
    while (*str == ' ' || *str == '\t' || *str == '\r' || *str == '\n') {
        str++;
    }
    size_t len = strlen(str);
    while (len > 0 && (str[len - 1] == ' ' || str[len - 1] == '\t' ||
                       str[len - 1] == '\r' || str[len - 1] == '\n')) {
        str[--len] = '\0';
    }
    return str;
}

void config_set_defaults(Config *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->cpu_threshold = 80.0;
    cfg->mem_threshold = 70.0;
    cfg->interval_sec = 2.0;
    cfg->consecutive_samples = 3;
    cfg->hysteresis = 5.0;
    cfg->cooldown_sec = 60;
    cfg->notify_syslog = 1;
    cfg->notify_cmd[0] = '\0';
    snprintf(cfg->log_file, sizeof(cfg->log_file), "logs/sysguard_alerts.log");
    snprintf(cfg->html_file, sizeof(cfg->html_file), "logs/sysguard_dashboard.html");
    cfg->normalize_cpu = 0;
    cfg->once_mode = 0;
}

int config_load_file(Config *cfg, const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) {
        perror("fopen config");
        return -1;
    }

    char line[1024];
    while (fgets(line, sizeof(line), fp)) {
        char *clean = trim_whitespace(line);
        if (*clean == '\0' || *clean == '#') continue;

        char *eq = strchr(clean, '=');
        if (!eq) continue;

        *eq = '\0';
        char *key = trim_whitespace(clean);
        char *val = trim_whitespace(eq + 1);

        if (strcmp(key, "CPU_THRESHOLD") == 0) {
            cfg->cpu_threshold = atof(val);
        } else if (strcmp(key, "MEM_THRESHOLD") == 0) {
            cfg->mem_threshold = atof(val);
        } else if (strcmp(key, "INTERVAL") == 0) {
            double v = atof(val);
            if (v > 0.0) cfg->interval_sec = v;
        } else if (strcmp(key, "CONSECUTIVE_SAMPLES") == 0) {
            int k = atoi(val);
            if (k >= 1) cfg->consecutive_samples = k;
        } else if (strcmp(key, "HYSTERESIS") == 0) {
            cfg->hysteresis = atof(val);
        } else if (strcmp(key, "COOLDOWN") == 0) {
            int cd = atoi(val);
            if (cd >= 0) cfg->cooldown_sec = cd;
        } else if (strcmp(key, "NOTIFY_SYSLOG") == 0) {
            cfg->notify_syslog = (strcmp(val, "yes") == 0 || strcmp(val, "1") == 0 || strcmp(val, "true") == 0) ? 1 : 0;
        } else if (strcmp(key, "NOTIFY_CMD") == 0) {
            snprintf(cfg->notify_cmd, sizeof(cfg->notify_cmd), "%s", val);
        } else if (strcmp(key, "LOG_FILE") == 0) {
            snprintf(cfg->log_file, sizeof(cfg->log_file), "%s", val);
        } else if (strcmp(key, "HTML_REPORT") == 0) {
            snprintf(cfg->html_file, sizeof(cfg->html_file), "%s", val);
        }
    }

    fclose(fp);
    return 0;
}

static void print_usage(const char *prog) {
    printf("Uso: %s [opciones]\n", prog);
    printf("  -f <archivo>   Archivo de configuracion (por defecto: config/sysguard.conf)\n");
    printf("  -c <%%>         Umbral de CPU (por defecto: %.1f)\n", 80.0);
    printf("  -m <%%>         Umbral de memoria (por defecto: %.1f)\n", 70.0);
    printf("  -i <seg>       Intervalo de muestreo en segundos\n");
    printf("  -k <muestras>  Muestras consecutivas de persistencia (K)\n");
    printf("  -H <archivo>   Ruta de salida HTML (vacio \"\" para desactivar)\n");
    printf("  -n             Normalizar CPU entre el numero de nucleos\n");
    printf("  -o             Ejecutar un ciclo de prueba y salir\n");
    printf("  -h             Mostrar esta ayuda\n");
}

int config_parse_args(Config *cfg, int argc, char **argv, char *config_path, size_t path_len) {
    optind = 1;
    int opt;
    while ((opt = getopt(argc, argv, "f:c:m:i:k:H:noh")) != -1) {
        switch (opt) {
            case 'f':
                snprintf(config_path, path_len, "%s", optarg);
                break;
            case 'c':
                cfg->cpu_threshold = atof(optarg);
                break;
            case 'm':
                cfg->mem_threshold = atof(optarg);
                break;
            case 'i': {
                double v = atof(optarg);
                if (v > 0.0) cfg->interval_sec = v;
                break;
            }
            case 'k': {
                int k = atoi(optarg);
                if (k >= 1) cfg->consecutive_samples = k;
                break;
            }
            case 'H':
                snprintf(cfg->html_file, sizeof(cfg->html_file), "%s", optarg);
                break;
            case 'n':
                cfg->normalize_cpu = 1;
                break;
            case 'o':
                cfg->once_mode = 1;
                break;
            case 'h':
                print_usage(argv[0]);
                return 1;
            default:
                print_usage(argv[0]);
                return -1;
        }
    }
    return 0;
}

void config_print_summary(const Config *cfg) {
    printf("Configuracion activa -> CPU: %.1f%% | MEM: %.1f%% | Intervalo: %.2f s | K: %d | Histeresis: %.1f%% | Cooldown: %d s | Log: %s\n",
           cfg->cpu_threshold, cfg->mem_threshold, cfg->interval_sec,
           cfg->consecutive_samples, cfg->hysteresis, cfg->cooldown_sec, cfg->log_file);
}
