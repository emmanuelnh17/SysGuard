#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Uso: %s <cpu|mem> <valor> [segundos]\n", argv[0]);
        fprintf(stderr, "  cpu <0.0-1.0> [seg] : ciclo de trabajo aproximado\n");
        fprintf(stderr, "  mem <MB> [seg]      : reserva y escribe <MB> de RAM\n");
        return 1;
    }

    int duration = (argc >= 4) ? atoi(argv[3]) : 10;
    double start = now_sec();

    if (strcmp(argv[1], "cpu") == 0) {
        double duty = atof(argv[2]);
        if (duty < 0.0) duty = 0.0;
        if (duty > 1.0) duty = 1.0;

        printf("[PID %d] Carga CPU duty=%.2f durante %d s\n", getpid(), duty, duration);
        fflush(stdout);

        double period = 0.1;
        while (now_sec() - start < (double)duration) {
            double slice_start = now_sec();
            volatile unsigned long long x = 1;
            while (now_sec() - slice_start < period * duty) {
                x = x * 1664525ULL + 1013904223ULL;
            }
            double rem = period * (1.0 - duty);
            if (rem > 0.001) {
                struct timespec req = { .tv_sec = 0, .tv_nsec = (long)(rem * 1e9) };
                nanosleep(&req, NULL);
            }
        }
    } else if (strcmp(argv[1], "mem") == 0) {
        size_t mb = (size_t)atoi(argv[2]);
        size_t bytes = mb * 1024ULL * 1024ULL;
        unsigned char *buf = malloc(bytes);
        if (!buf) {
            perror("malloc");
            return 1;
        }

        // Escribir páginas de memoria para que el kernel asigne RSS real
        for (size_t i = 0; i < bytes; i += 4096) {
            buf[i] = (unsigned char)(i & 0xFF);
        }

        printf("[PID %d] Reservados y escritos %zu MB durante %d s\n", getpid(), mb, duration);
        fflush(stdout);

        while (now_sec() - start < (double)duration) {
            sleep(1);
        }
        free(buf);
    } else {
        fprintf(stderr, "Modo desconocido: %s\n", argv[1]);
        return 1;
    }

    return 0;
}
