#define _POSIX_C_SOURCE 200809L
#include "sysguard.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

static int compare_procs_desc(const void *a, const void *b) {
    const ProcessInfo *pa = (const ProcessInfo *)a;
    const ProcessInfo *pb = (const ProcessInfo *)b;
    double score_a = pa->cpu_percent + pa->mem_percent;
    double score_b = pb->cpu_percent + pb->mem_percent;
    if (score_b > score_a) return 1;
    if (score_b < score_a) return -1;
    return (pa->pid - pb->pid);
}

static void fprint_html_escaped(FILE *fp, const char *str) {
    for (const char *p = str; *p; p++) {
        switch (*p) {
            case '&': fputs("&amp;", fp); break;
            case '<': fputs("&lt;", fp); break;
            case '>': fputs("&gt;", fp); break;
            case '"': fputs("&quot;", fp); break;
            default:  fputc(*p, fp); break;
        }
    }
}

static void render_recent_alerts(FILE *fp, const char *log_file) {
    FILE *lf = fopen(log_file, "r");
    if (!lf) {
        fprintf(fp, "<p class=\"empty\">Sin eventos en %s.</p>\n", log_file);
        return;
    }

    char lines[10][1024];
    size_t total = 0;
    char buf[1024];

    while (fgets(buf, sizeof(buf), lf)) {
        size_t len = strlen(buf);
        while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) {
            buf[--len] = '\0';
        }
        snprintf(lines[total % 10], sizeof(lines[0]), "%s", buf);
        total++;
    }
    fclose(lf);

    if (total == 0) {
        fprintf(fp, "<p class=\"empty\">Sin alertas registradas.</p>\n");
        return;
    }

    size_t start = (total > 10) ? (total - 10) : 0;
    fprintf(fp, "<table class=\"log-table\"><tbody>\n");
    for (size_t i = total; i > start; i--) {
        const char *entry = lines[(i - 1) % 10];
        int is_crit = (strstr(entry, "[ALERTA]") != NULL);
        fprintf(fp, "<tr><td class=\"sev %s\">%s</td><td class=\"mono\">",
                is_crit ? "sev-crit" : "sev-ok",
                is_crit ? "ALERTA" : "OK");
        fprint_html_escaped(fp, entry);
        fprintf(fp, "</td></tr>\n");
    }
    fprintf(fp, "</tbody></table>\n");
}

void write_html_dashboard(const Config *cfg, const ProcessInfo *procs,
                          size_t count, double elapsed_sec) {
    if (!cfg || cfg->html_file[0] == '\0' || !procs) return;

    char tmp_path[300];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", cfg->html_file);

    FILE *fp = fopen(tmp_path, "w");
    if (!fp) {
        perror("fopen html_file");
        return;
    }

    ProcessInfo *sorted = malloc(count * sizeof(ProcessInfo));
    if (!sorted) {
        fclose(fp);
        return;
    }
    memcpy(sorted, procs, count * sizeof(ProcessInfo));
    qsort(sorted, count, sizeof(ProcessInfo), compare_procs_desc);

    time_t now = time(NULL);
    struct tm tm_info;
    localtime_r(&now, &tm_info);
    char ts[64];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_info);

    char hostname[128] = "localhost";
    gethostname(hostname, sizeof(hostname));

    long mem_total_kb = get_mem_total_kb();
    int active_exceeded = 0;
    for (size_t i = 0; i < count; i++) {
        if (procs[i].pid != getpid() &&
            (procs[i].cpu_percent > cfg->cpu_threshold || procs[i].mem_percent > cfg->mem_threshold)) {
            active_exceeded++;
        }
    }

    fprintf(fp,
        "<!DOCTYPE html>\n"
        "<html lang=\"es\">\n"
        "<head>\n"
        "  <meta charset=\"UTF-8\">\n"
        "  <meta http-equiv=\"refresh\" content=\"3\">\n"
        "  <meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">\n"
        "  <title>SysGuard - Monitor de Sistema</title>\n"
        "  <style>\n"
        "    * { box-sizing: border-box; }\n"
        "    body { margin: 0; background: #eef1f5; color: #1f2937; font-family: Arial, Helvetica, sans-serif; font-size: 13px; }\n"
        "    .topbar { background: #334155; color: #ffffff; padding: 10px 18px; display: flex; justify-content: space-between; align-items: center; border-bottom: 3px solid #1e293b; }\n"
        "    .topbar .title { font-size: 15px; font-weight: bold; }\n"
        "    .topbar .meta { font-size: 12px; color: #cbd5e1; }\n"
        "    .status-pill { padding: 3px 9px; font-size: 11px; font-weight: bold; border-radius: 2px; }\n"
        "    .status-ok { background: #166534; color: #dcfce7; }\n"
        "    .status-crit { background: #991b1b; color: #fee2e2; }\n"
        "    .container { max-width: 1280px; margin: 14px auto; padding: 0 14px; display: flex; flex-direction: column; gap: 14px; }\n"
        "    .summary-grid { display: grid; grid-template-columns: repeat(4, 1fr); gap: 12px; }\n"
        "    @media (max-width: 820px) { .summary-grid { grid-template-columns: repeat(2, 1fr); } }\n"
        "    .box { background: #ffffff; border: 1px solid #cbd5e1; }\n"
        "    .box-head { background: #64748b; color: #ffffff; padding: 6px 10px; font-size: 11px; font-weight: bold; text-transform: uppercase; letter-spacing: 0.4px; }\n"
        "    .box-body { padding: 10px 12px; }\n"
        "    .metric-big { font-size: 20px; font-weight: bold; color: #0f172a; }\n"
        "    .metric-sub { font-size: 11px; color: #64748b; margin-top: 3px; }\n"
        "    table { width: 100%%; border-collapse: collapse; }\n"
        "    th { background: #f8fafc; color: #475569; font-size: 11px; text-align: left; padding: 7px 10px; border-bottom: 1px solid #cbd5e1; }\n"
        "    td { padding: 6px 10px; border-bottom: 1px solid #e2e8f0; }\n"
        "    tr:nth-child(even) td { background: #fafbfd; }\n"
        "    tr.crit-row td { background: #fef2f2; }\n"
        "    .bar-bg { display: inline-block; width: 85px; height: 9px; background: #e2e8f0; border: 1px solid #cbd5e1; vertical-align: middle; margin-right: 6px; }\n"
        "    .bar-fill { display: block; height: 100%%; }\n"
        "    .fill-ok { background: #2e7d32; }\n"
        "    .fill-warn { background: #d97706; }\n"
        "    .fill-crit { background: #c62828; }\n"
        "    .mono { font-family: Consolas, \"Courier New\", monospace; font-size: 12px; }\n"
        "    .sev { width: 70px; font-size: 11px; font-weight: bold; text-align: center; }\n"
        "    .sev-crit { color: #b91c1c; background: #fee2e2; }\n"
        "    .sev-ok { color: #166534; background: #dcfce7; }\n"
        "    .empty { margin: 0; color: #64748b; font-size: 12px; }\n"
        "  </style>\n"
        "</head>\n"
        "<body>\n"
        "  <div class=\"topbar\">\n"
        "    <div>\n"
        "      <span class=\"title\">SysGuard</span>\n"
        "      <span class=\"meta\"> &mdash; %s | %s | &Delta;T = %.3f s</span>\n"
        "    </div>\n"
        "    <span class=\"status-pill %s\">%s</span>\n"
        "  </div>\n",
        hostname, ts, elapsed_sec,
        (active_exceeded > 0) ? "status-crit" : "status-ok",
        (active_exceeded > 0) ? "UMBRAL SUPERADO" : "NORMAL");

    fprintf(fp,
        "  <div class=\"container\">\n"
        "    <div class=\"summary-grid\">\n"
        "      <div class=\"box\"><div class=\"box-head\">Procesos</div><div class=\"box-body\"><div class=\"metric-big\">%zu</div><div class=\"metric-sub\">Activos en /proc</div></div></div>\n"
        "      <div class=\"box\"><div class=\"box-head\">Umbral CPU</div><div class=\"box-body\"><div class=\"metric-big\">%.1f%%</div><div class=\"metric-sub\">Histéresis: %.1f%%</div></div></div>\n"
        "      <div class=\"box\"><div class=\"box-head\">Umbral Memoria</div><div class=\"box-body\"><div class=\"metric-big\">%.1f%%</div><div class=\"metric-sub\">Total RAM: %.1f MB</div></div></div>\n"
        "      <div class=\"box\"><div class=\"box-head\">Alerta (K / Cooldown)</div><div class=\"box-body\"><div class=\"metric-big\">K=%d / %ds</div><div class=\"metric-sub\">Syslog: %s</div></div></div>\n"
        "    </div>\n",
        count,
        cfg->cpu_threshold, cfg->hysteresis,
        cfg->mem_threshold, (mem_total_kb > 0) ? (mem_total_kb / 1024.0) : 0.0,
        cfg->consecutive_samples, cfg->cooldown_sec, cfg->notify_syslog ? "Activo" : "Inactivo");

    fprintf(fp,
        "    <div class=\"box\">\n"
        "      <div class=\"box-head\">Top 15 Procesos por Consumo (CPU + Memoria)</div>\n"
        "      <table>\n"
        "        <thead><tr><th>PID</th><th>Usuario</th><th>Est</th><th>CPU %%</th><th>Memoria %%</th><th>RSS (KB)</th><th>Comando</th></tr></thead>\n"
        "        <tbody>\n");

    size_t limit = (count < 15) ? count : 15;
    for (size_t i = 0; i < limit; i++) {
        const ProcessInfo *p = &sorted[i];
        int is_crit = (p->pid != getpid() &&
                      (p->cpu_percent > cfg->cpu_threshold || p->mem_percent > cfg->mem_threshold));

        double cpu_w = (p->cpu_percent > 100.0) ? 100.0 : ((p->cpu_percent < 0.0) ? 0.0 : p->cpu_percent);
        double mem_w = (p->mem_percent > 100.0) ? 100.0 : ((p->mem_percent < 0.0) ? 0.0 : p->mem_percent);

        const char *cpu_fill = (p->cpu_percent > cfg->cpu_threshold) ? "fill-crit" :
                               ((p->cpu_percent > cfg->cpu_threshold * 0.8) ? "fill-warn" : "fill-ok");
        const char *mem_fill = (p->mem_percent > cfg->mem_threshold) ? "fill-crit" :
                               ((p->mem_percent > cfg->mem_threshold * 0.8) ? "fill-warn" : "fill-ok");

        fprintf(fp, "          <tr class=\"%s\"><td class=\"mono\">%d</td><td>", is_crit ? "crit-row" : "", p->pid);
        fprint_html_escaped(fp, p->user);
        fprintf(fp, "</td><td class=\"mono\">%c</td>"
                    "<td class=\"mono\"><span class=\"bar-bg\"><span class=\"bar-fill %s\" style=\"width:%.1f%%\"></span></span>%.2f%%</td>"
                    "<td class=\"mono\"><span class=\"bar-bg\"><span class=\"bar-fill %s\" style=\"width:%.1f%%\"></span></span>%.2f%%</td>"
                    "<td class=\"mono\">%ld</td><td class=\"mono\">",
                    p->state,
                    cpu_fill, cpu_w, p->cpu_percent,
                    mem_fill, mem_w, p->mem_percent,
                    p->rss_kb);
        fprint_html_escaped(fp, p->name);
        fprintf(fp, "</td></tr>\n");
    }

    fprintf(fp,
        "        </tbody>\n"
        "      </table>\n"
        "    </div>\n"
        "    <div class=\"box\">\n"
        "      <div class=\"box-head\">Últimas Alertas Registradas</div>\n"
        "      <div class=\"box-body\">\n");
    render_recent_alerts(fp, cfg->log_file);
    fprintf(fp,
        "      </div>\n"
        "    </div>\n"
        "  </div>\n"
        "</body>\n"
        "</html>\n");

    free(sorted);
    fclose(fp);
    rename(tmp_path, cfg->html_file);
}
