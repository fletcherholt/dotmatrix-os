#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <sys/time.h>
#include <math.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include "backend.h"
#include "font5x7.h"

typedef struct {
    char type[24];
    double gx, gy, gw, gh;
    int scale;
    int color;
    int align;
    char text[64];
} Widget;

typedef struct {
    char remote_host[128];
    int  remote_port;
    int  poll_ms;
    int  clock_24h;
    int  show_off_dots;
    int  grid_cols, grid_rows;
    int  snap;
    Color bg, on, off, accent, dim;
    Widget w[64];
    int nw;
} Config;

typedef struct {
    char host[128], ip[64], kernel[80];
    long etime, uptime;
    double cpu, mem_used, mem_total, disk_used, disk_total, net_rx, net_tx;
    double load1, load5, load15, temp;
    int cores, procs, ok;
} Stats;

static const char *TYPES[] = {
    "clock", "clock_hm", "seconds", "ampm", "date", "day", "daynum", "month", "year",
    "host", "ip", "kernel", "uptime", "cores", "procs", "temp",
    "cpu", "cpu_pct", "cpu_bar", "mem", "mem_pct", "mem_bar",
    "disk", "disk_pct", "disk_bar", "net", "net_down", "net_up",
    "load", "load1", "text"
};
static const int NTYPES = sizeof(TYPES) / sizeof(TYPES[0]);

static Color hexcolor(const char *s) {
    Color c = {255, 255, 255};
    if (*s == '#') s++;
    unsigned v = (unsigned)strtoul(s, NULL, 16);
    if (strlen(s) >= 6) { c.r = (v >> 16) & 0xff; c.g = (v >> 8) & 0xff; c.b = v & 0xff; }
    return c;
}

static void trim(char *s) {
    char *p = s; while (*p == ' ' || *p == '\t') p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    size_t n = strlen(s);
    while (n && (s[n-1] == '\n' || s[n-1] == '\r' || s[n-1] == ' ' || s[n-1] == '\t')) s[--n] = 0;
}

static void config_defaults(Config *c) {
    strcpy(c->remote_host, "127.0.0.1");
    c->remote_port = 9444;
    c->poll_ms = 1000;
    c->clock_24h = 1;
    c->show_off_dots = 1;
    c->grid_cols = 32;
    c->grid_rows = 18;
    c->snap = 1;
    c->bg = (Color){0, 0, 0};
    c->on = (Color){235, 235, 235};
    c->off = (Color){26, 26, 26};
    c->accent = (Color){216, 64, 64};
    c->dim = (Color){120, 120, 120};
    c->nw = 0;
}

static int color_index(const char *v) {
    if (!strcmp(v, "dim")) return 1;
    if (!strcmp(v, "accent")) return 2;
    if (!strcmp(v, "off")) return 3;
    return 0;
}
static int align_index(const char *v) {
    if (!strcmp(v, "center")) return 1;
    if (!strcmp(v, "right")) return 2;
    return 0;
}

static void parse_widget(Config *c, const char *line) {
    if (c->nw >= 64) return;
    Widget *w = &c->w[c->nw];
    memset(w, 0, sizeof *w);
    strcpy(w->type, "text");
    w->gw = 6; w->gh = 2; w->scale = 2;
    char buf[512]; snprintf(buf, sizeof buf, "%s", line);
    char *save = NULL;
    for (char *tok = strtok_r(buf, ";", &save); tok; tok = strtok_r(NULL, ";", &save)) {
        char t[256]; snprintf(t, sizeof t, "%s", tok); trim(t);
        char *eq = strchr(t, '='); if (!eq) continue;
        *eq = 0; char *k = t; char *v = eq + 1; trim(k); trim(v);
        if (!strcmp(k, "type")) snprintf(w->type, sizeof w->type, "%s", v);
        else if (!strcmp(k, "pos")) sscanf(v, "%lf,%lf", &w->gx, &w->gy);
        else if (!strcmp(k, "size")) sscanf(v, "%lf,%lf", &w->gw, &w->gh);
        else if (!strcmp(k, "scale")) w->scale = atoi(v);
        else if (!strcmp(k, "color")) w->color = color_index(v);
        else if (!strcmp(k, "align")) w->align = align_index(v);
        else if (!strcmp(k, "text")) snprintf(w->text, sizeof w->text, "%s", v);
    }
    if (w->scale < 1) w->scale = 1;
    c->nw++;
}

static void config_load(Config *c, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        trim(line);
        if (!line[0] || line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        char key[64]; size_t kl = eq - line; if (kl > 63) kl = 63;
        memcpy(key, line, kl); key[kl] = 0; trim(key);
        char *val = eq + 1; while (*val == ' ') val++;
        char tval[400]; snprintf(tval, sizeof tval, "%s", val); trim(tval);
        if (!strcmp(key, "widget")) { parse_widget(c, val); continue; }
        if (!strcmp(key, "remote_host")) snprintf(c->remote_host, sizeof c->remote_host, "%s", tval);
        else if (!strcmp(key, "remote_port")) c->remote_port = atoi(tval);
        else if (!strcmp(key, "poll_ms")) c->poll_ms = atoi(tval);
        else if (!strcmp(key, "clock_24h")) c->clock_24h = atoi(tval);
        else if (!strcmp(key, "show_off_dots")) c->show_off_dots = atoi(tval);
        else if (!strcmp(key, "grid_cols")) c->grid_cols = atoi(tval);
        else if (!strcmp(key, "grid_rows")) c->grid_rows = atoi(tval);
        else if (!strcmp(key, "snap")) c->snap = atoi(tval);
        else if (!strcmp(key, "color_bg")) c->bg = hexcolor(tval);
        else if (!strcmp(key, "color_on")) c->on = hexcolor(tval);
        else if (!strcmp(key, "color_off")) c->off = hexcolor(tval);
        else if (!strcmp(key, "color_accent")) c->accent = hexcolor(tval);
        else if (!strcmp(key, "color_dim")) c->dim = hexcolor(tval);
    }
    fclose(f);
    if (c->grid_cols < 4) c->grid_cols = 4;
    if (c->grid_rows < 4) c->grid_rows = 4;
}

static const char *color_name(int i) { return i == 1 ? "dim" : i == 2 ? "accent" : i == 3 ? "off" : "on"; }
static const char *align_name(int i) { return i == 1 ? "center" : i == 2 ? "right" : "left"; }

static void num(char *out, double v) {
    if (v == (long)v) sprintf(out, "%ld", (long)v);
    else sprintf(out, "%g", v);
}

static void save_config(Config *c, const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) { fprintf(stderr, "cannot write config %s\n", path); return; }
    fprintf(f, "remote_host = %s\n", c->remote_host);
    fprintf(f, "remote_port = %d\n", c->remote_port);
    fprintf(f, "poll_ms = %d\n\n", c->poll_ms);
    fprintf(f, "clock_24h = %d\n", c->clock_24h);
    fprintf(f, "show_off_dots = %d\n\n", c->show_off_dots);
    fprintf(f, "grid_cols = %d\n", c->grid_cols);
    fprintf(f, "grid_rows = %d\n", c->grid_rows);
    fprintf(f, "snap = %d\n\n", c->snap);
    fprintf(f, "color_bg = #%02x%02x%02x\n", c->bg.r, c->bg.g, c->bg.b);
    fprintf(f, "color_on = #%02x%02x%02x\n", c->on.r, c->on.g, c->on.b);
    fprintf(f, "color_off = #%02x%02x%02x\n", c->off.r, c->off.g, c->off.b);
    fprintf(f, "color_accent = #%02x%02x%02x\n", c->accent.r, c->accent.g, c->accent.b);
    fprintf(f, "color_dim = #%02x%02x%02x\n\n", c->dim.r, c->dim.g, c->dim.b);
    for (int i = 0; i < c->nw; i++) {
        Widget *w = &c->w[i];
        char a[24], b[24], cc[24], d[24];
        num(a, w->gx); num(b, w->gy); num(cc, w->gw); num(d, w->gh);
        fprintf(f, "widget = type=%s; pos=%s,%s; size=%s,%s; scale=%d; color=%s; align=%s",
                w->type, a, b, cc, d, w->scale, color_name(w->color), align_name(w->align));
        if (w->text[0]) fprintf(f, "; text=%s", w->text);
        fprintf(f, "\n");
    }
    fclose(f);
}

static int http_get(const char *host, int port, const char *path, char *out, size_t outlen) {
    struct addrinfo hints, *res = NULL;
    char portstr[16]; snprintf(portstr, sizeof portstr, "%d", port);
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, portstr, &hints, &res) != 0 || !res) return -1;
    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) { freeaddrinfo(res); return -1; }
    struct timeval tv = { .tv_sec = 1, .tv_usec = 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    if (connect(fd, res->ai_addr, res->ai_addrlen) < 0) { close(fd); freeaddrinfo(res); return -1; }
    freeaddrinfo(res);
    char req[256];
    int rn = snprintf(req, sizeof req, "GET %s HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n\r\n", path, host);
    if (write(fd, req, rn) != rn) { close(fd); return -1; }
    size_t total = 0; ssize_t n;
    while (total < outlen - 1 && (n = read(fd, out + total, outlen - 1 - total)) > 0) total += n;
    close(fd); out[total] = 0;
    return (int)total;
}

static const char *json_find(const char *buf, const char *key) {
    char k[80]; snprintf(k, sizeof k, "\"%s\"", key);
    const char *p = strstr(buf, k);
    if (!p) return NULL;
    p += strlen(k);
    while (*p == ' ' || *p == ':') p++;
    return p;
}
static double json_num(const char *buf, const char *key, double dflt) {
    const char *p = json_find(buf, key);
    return p ? atof(p) : dflt;
}
static void json_str(const char *buf, const char *key, char *out, size_t outlen) {
    out[0] = 0;
    const char *p = json_find(buf, key);
    if (!p || *p != '"') return;
    p++;
    size_t i = 0;
    while (*p && *p != '"' && i < outlen - 1) out[i++] = *p++;
    out[i] = 0;
}

static const char *effective_host(const Config *c) {
    if (strcmp(c->remote_host, "auto") != 0) return c->remote_host;
    static char h[128];
    FILE *f = fopen("/run/dotmatrix/remote", "r");
    if (f) {
        if (fgets(h, sizeof h, f)) { trim(h); fclose(f); if (h[0]) return h; }
        else fclose(f);
    }
    return "127.0.0.1";
}

static int fetch_stats(const Config *c, Stats *s) {
    char buf[4096];
    int n = http_get(effective_host(c), c->remote_port, "/stats", buf, sizeof buf);
    if (n <= 0) { s->ok = 0; return 0; }
    char *body = strstr(buf, "\r\n\r\n"); body = body ? body + 4 : buf;
    json_str(body, "host", s->host, sizeof s->host);
    json_str(body, "ip", s->ip, sizeof s->ip);
    json_str(body, "kernel", s->kernel, sizeof s->kernel);
    s->etime = (long)json_num(body, "time", 0);
    s->uptime = (long)json_num(body, "uptime", 0);
    s->cpu = json_num(body, "cpu", 0);
    s->cores = (int)json_num(body, "cores", 0);
    s->procs = (int)json_num(body, "procs", 0);
    s->temp = json_num(body, "temp", 0);
    const char *mem = json_find(body, "mem");
    s->mem_used = mem ? json_num(mem, "used", 0) : 0;
    s->mem_total = mem ? json_num(mem, "total", 0) : 0;
    const char *disk = json_find(body, "disk");
    s->disk_used = disk ? json_num(disk, "used", 0) : 0;
    s->disk_total = disk ? json_num(disk, "total", 0) : 0;
    const char *net = json_find(body, "net");
    s->net_rx = net ? json_num(net, "rx", 0) : 0;
    s->net_tx = net ? json_num(net, "tx", 0) : 0;
    const char *ld = json_find(body, "load");
    if (ld && *ld == '[') {
        ld++; s->load1 = atof(ld);
        const char *c1 = strchr(ld, ','); if (c1) { s->load5 = atof(c1 + 1); const char *c2 = strchr(c1 + 1, ','); if (c2) s->load15 = atof(c2 + 1); }
    }
    s->ok = 1;
    return 1;
}

static void fill_dot(int cx, int cy, int radius, Color col) {
    if (radius <= 1) { be_span(cx, cx + 1, cy, col); be_span(cx, cx + 1, cy + 1, col); return; }
    for (int dy = -radius; dy <= radius; dy++) {
        int dx = (int)floor(sqrt((double)radius * radius - (double)dy * dy));
        be_span(cx - dx, cx + dx, cy + dy, col);
    }
}

static int pitch_for(int radius) { return radius * 2 + (radius > 2 ? radius / 2 + 1 : 2); }

static void draw_char(int x, int y, char c, int pitch, int radius, Color on, Color off, int show_off) {
    const unsigned char *g = font5x7_glyph(c);
    for (int row = 0; row < 7; row++)
        for (int col = 0; col < 5; col++) {
            int lit = (g[row] >> (4 - col)) & 1;
            int cx = x + col * pitch + radius, cy = y + row * pitch + radius;
            if (lit) fill_dot(cx, cy, radius, on);
            else if (show_off) fill_dot(cx, cy, radius, off);
        }
}
static int text_width(const char *s, int pitch) { return (int)strlen(s) * 6 * pitch; }
static void draw_text(int x, int y, const char *s, int pitch, int radius, Color on, Color off, int show_off) {
    for (const char *p = s; *p; p++) { draw_char(x, y, *p, pitch, radius, on, off, show_off); x += 6 * pitch; }
}
static void upper(char *s) { for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s -= 32; }

static void fmt_bytes(double b, char *out) {
    const char *u[] = {"B", "K", "M", "G", "T"};
    int i = 0; while (b >= 1024 && i < 4) { b /= 1024; i++; }
    if (b >= 100 || i == 0) sprintf(out, "%.0f%s", b, u[i]);
    else sprintf(out, "%.1f%s", b, u[i]);
}

static Color pick(const Config *c, int idx) {
    return idx == 1 ? c->dim : idx == 2 ? c->accent : idx == 3 ? c->off : c->on;
}

static int widget_content(Widget *w, Stats *s, Config *c, struct tm *tm, char *out, double *frac) {
    out[0] = 0; *frac = -1;
    const char *t = w->type;
    int hh = tm->tm_hour;
    if (!c->clock_24h) { hh = tm->tm_hour % 12; if (hh == 0) hh = 12; }
    if (!strcmp(t, "clock")) sprintf(out, "%02d:%02d:%02d", hh, tm->tm_min, tm->tm_sec);
    else if (!strcmp(t, "clock_hm")) sprintf(out, "%02d:%02d", hh, tm->tm_min);
    else if (!strcmp(t, "seconds")) sprintf(out, "%02d", tm->tm_sec);
    else if (!strcmp(t, "ampm")) strcpy(out, tm->tm_hour < 12 ? "AM" : "PM");
    else if (!strcmp(t, "date")) { strftime(out, 48, "%a %d %b %Y", tm); upper(out); }
    else if (!strcmp(t, "day")) { strftime(out, 48, "%A", tm); upper(out); }
    else if (!strcmp(t, "daynum")) strftime(out, 48, "%d", tm);
    else if (!strcmp(t, "month")) { strftime(out, 48, "%B", tm); upper(out); }
    else if (!strcmp(t, "year")) strftime(out, 48, "%Y", tm);
    else if (!strcmp(t, "host")) snprintf(out, 48, "%s", s->host[0] ? s->host : (s->ok ? "LOCAL" : "NO LINK"));
    else if (!strcmp(t, "ip")) snprintf(out, 48, "%s", s->ip[0] ? s->ip : "0.0.0.0");
    else if (!strcmp(t, "kernel")) snprintf(out, 48, "%s", s->kernel);
    else if (!strcmp(t, "uptime")) { long u = s->uptime; sprintf(out, "UP %ldD %02ldH %02ldM", u / 86400, (u % 86400) / 3600, (u % 3600) / 60); }
    else if (!strcmp(t, "cores")) sprintf(out, "%d CORES", s->cores);
    else if (!strcmp(t, "procs")) sprintf(out, "PROC %d", s->procs);
    else if (!strcmp(t, "temp")) { if (s->temp > 0) sprintf(out, "%.0fC", s->temp); else strcpy(out, "--C"); }
    else if (!strcmp(t, "cpu")) sprintf(out, "CPU %.0f%%", s->cpu);
    else if (!strcmp(t, "cpu_pct")) sprintf(out, "%.0f%%", s->cpu);
    else if (!strcmp(t, "cpu_bar")) *frac = s->cpu / 100.0;
    else if (!strcmp(t, "mem")) { char a[16], b[16]; fmt_bytes(s->mem_used, a); fmt_bytes(s->mem_total, b); sprintf(out, "%s/%s", a, b); }
    else if (!strcmp(t, "mem_pct")) sprintf(out, "%.0f%%", s->mem_total > 0 ? s->mem_used / s->mem_total * 100 : 0);
    else if (!strcmp(t, "mem_bar")) *frac = s->mem_total > 0 ? s->mem_used / s->mem_total : 0;
    else if (!strcmp(t, "disk")) { char a[16], b[16]; fmt_bytes(s->disk_used, a); fmt_bytes(s->disk_total, b); sprintf(out, "%s/%s", a, b); }
    else if (!strcmp(t, "disk_pct")) sprintf(out, "%.0f%%", s->disk_total > 0 ? s->disk_used / s->disk_total * 100 : 0);
    else if (!strcmp(t, "disk_bar")) *frac = s->disk_total > 0 ? s->disk_used / s->disk_total : 0;
    else if (!strcmp(t, "net")) { char a[16], b[16]; fmt_bytes(s->net_rx, a); fmt_bytes(s->net_tx, b); sprintf(out, "D%s U%s", a, b); }
    else if (!strcmp(t, "net_down")) { char a[16]; fmt_bytes(s->net_rx, a); sprintf(out, "D %s", a); }
    else if (!strcmp(t, "net_up")) { char a[16]; fmt_bytes(s->net_tx, a); sprintf(out, "U %s", a); }
    else if (!strcmp(t, "load")) sprintf(out, "%.2f %.2f %.2f", s->load1, s->load5, s->load15);
    else if (!strcmp(t, "load1")) sprintf(out, "%.2f", s->load1);
    else if (!strcmp(t, "text")) { snprintf(out, 48, "%s", w->text); upper(out); }
    return *frac >= 0 ? 2 : 1;
}

static void draw_bar(int x, int y, int w, int radius, double frac, Color on, Color off, int show_off) {
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    int pitch = radius * 2 + (radius > 2 ? 2 : 1);
    int cells = w / pitch; if (cells < 1) cells = 1;
    int lit = (int)lround(frac * cells);
    for (int i = 0; i < cells; i++)
        if (i < lit) fill_dot(x + i * pitch + radius, y + radius, radius, on);
        else if (show_off) fill_dot(x + i * pitch + radius, y + radius, radius, off);
}

static long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

int main(int argc, char **argv) {
    Config cfg; config_defaults(&cfg);
    const char *cfgpath = getenv("DM_CONFIG"); if (!cfgpath) cfgpath = "/etc/dotmatrix/dashboard.conf";
    config_load(&cfg, cfgpath);
    const char *envhost = getenv("DM_REMOTE_HOST");
    if (envhost && *envhost) snprintf(cfg.remote_host, sizeof cfg.remote_host, "%s", envhost);

    int W, H;
    if (be_init(&W, &H) != 0) { fprintf(stderr, "backend init failed\n"); return 1; }
    int base = H / 360; if (base < 2) base = 2;

    Stats st; memset(&st, 0, sizeof st);
    long last_poll = 0;
    int running = 1, edit = getenv("DM_START_EDIT") ? 1 : 0, sel = 0, dragging = 0;
    double grab_dx = 0, grab_dy = 0;
    fetch_stats(&cfg, &st);

    while (running) {
        if (!be_active()) {
            struct timespec ts = { .tv_sec = 0, .tv_nsec = 150000000 };
            nanosleep(&ts, NULL);
            continue;
        }
        double cw = (double)W / cfg.grid_cols, ch = (double)H / cfg.grid_rows;
        DMEvent e;
        while (be_poll(&e)) {
            if (e.type == EV_QUIT) { running = 0; break; }
            if (e.type == EV_KEY) {
                int k = e.key;
                if (!edit) {
                    if (k == 'q' || k == DK_ESC) running = 0;
                    else if (k == 'e') { edit = 1; if (sel >= cfg.nw) sel = 0; }
                } else {
                    Widget *w = cfg.nw ? &cfg.w[sel] : NULL;
                    if (k == DK_ESC || k == 'e') edit = 0;
                    else if (k == DK_TAB && cfg.nw) sel = (sel + 1) % cfg.nw;
                    else if (k == 's') save_config(&cfg, cfgpath);
                    else if (k == 'g') cfg.snap = !cfg.snap;
                    else if (w) {
                        double step = cfg.snap ? 1 : 0.5;
                        if (k == DK_LEFT) w->gx -= step;
                        else if (k == DK_RIGHT) w->gx += step;
                        else if (k == DK_UP) w->gy -= step;
                        else if (k == DK_DOWN) w->gy += step;
                        else if (k == '[') w->gw = w->gw > 1 ? w->gw - 1 : 1;
                        else if (k == ']') w->gw += 1;
                        else if (k == '-' || k == '_') w->scale = w->scale > 1 ? w->scale - 1 : 1;
                        else if (k == '=' || k == '+') w->scale += 1;
                        else if (k == 'c') w->color = (w->color + 1) % 4;
                        else if (k == 'a') w->align = (w->align + 1) % 3;
                        else if (k == 't') {
                            int ti = 0; for (int i = 0; i < NTYPES; i++) if (!strcmp(TYPES[i], w->type)) ti = i;
                            snprintf(w->type, sizeof w->type, "%s", TYPES[(ti + 1) % NTYPES]);
                        }
                        else if (k == 'i' && cfg.nw < 64) {
                            Widget nwid; memset(&nwid, 0, sizeof nwid);
                            strcpy(nwid.type, "text"); strcpy(nwid.text, "NEW");
                            nwid.gx = cfg.grid_cols / 2 - 3; nwid.gy = cfg.grid_rows / 2;
                            nwid.gw = 6; nwid.gh = 2; nwid.scale = 2;
                            cfg.w[cfg.nw] = nwid; sel = cfg.nw; cfg.nw++;
                        }
                        else if ((k == 'x' || k == DK_DEL) && cfg.nw) {
                            for (int i = sel; i < cfg.nw - 1; i++) cfg.w[i] = cfg.w[i + 1];
                            cfg.nw--; if (sel >= cfg.nw) sel = cfg.nw ? cfg.nw - 1 : 0;
                        }
                    }
                }
            } else if (edit && e.type == EV_MDOWN) {
                double mx = e.x / cw, my = e.y / ch;
                for (int i = cfg.nw - 1; i >= 0; i--) {
                    Widget *w = &cfg.w[i];
                    if (mx >= w->gx && mx <= w->gx + w->gw && my >= w->gy && my <= w->gy + w->gh) {
                        sel = i; dragging = 1; grab_dx = mx - w->gx; grab_dy = my - w->gy; break;
                    }
                }
            } else if (e.type == EV_MUP) {
                if (dragging && cfg.snap && cfg.nw) {
                    cfg.w[sel].gx = floor(cfg.w[sel].gx + 0.5);
                    cfg.w[sel].gy = floor(cfg.w[sel].gy + 0.5);
                }
                dragging = 0;
            } else if (e.type == EV_MMOVE && dragging && cfg.nw) {
                double mx = e.x / cw, my = e.y / ch;
                cfg.w[sel].gx = mx - grab_dx; cfg.w[sel].gy = my - grab_dy;
            } else if (edit && e.type == EV_WHEEL && cfg.nw) {
                cfg.w[sel].scale += e.wheel > 0 ? 1 : -1;
                if (cfg.w[sel].scale < 1) cfg.w[sel].scale = 1;
            }
        }

        long now = now_ms();
        if (now - last_poll >= cfg.poll_ms) { fetch_stats(&cfg, &st); last_poll = now; }

        be_clear(cfg.bg);

        time_t t = (st.ok && st.etime > 0) ? (time_t)st.etime : time(NULL);
        struct tm tmv; localtime_r(&t, &tmv);

        if (edit) {
            for (int gx = 0; gx <= cfg.grid_cols; gx++)
                for (int gy = 0; gy <= cfg.grid_rows; gy++)
                    fill_dot((int)(gx * cw), (int)(gy * ch), 1, cfg.off);
        }

        for (int i = 0; i < cfg.nw; i++) {
            Widget *w = &cfg.w[i];
            int bx = (int)(w->gx * cw), by = (int)(w->gy * ch);
            int bw = (int)(w->gw * cw), bh = (int)(w->gh * ch);
            char txt[64]; double frac;
            int kind = widget_content(w, &st, &cfg, &tmv, txt, &frac);
            Color col = pick(&cfg, w->color);
            if (!st.ok && !strcmp(w->type, "host")) col = cfg.accent;
            int radius = base * w->scale;
            if (kind == 2) {
                int barh = radius * 2;
                int y = by + (bh - barh) / 2;
                draw_bar(bx, y, bw, radius, frac, col, cfg.off, cfg.show_off_dots);
            } else {
                int pitch = pitch_for(radius);
                int tw = text_width(txt, pitch), tgt_h = 7 * pitch;
                int x = bx;
                if (w->align == 1) x = bx + (bw - tw) / 2;
                else if (w->align == 2) x = bx + bw - tw;
                int y = by + (bh - tgt_h) / 2; if (y < by) y = by;
                int show_off = (!strcmp(w->type, "clock") || !strcmp(w->type, "clock_hm")) ? cfg.show_off_dots : 0;
                draw_text(x, y, txt, pitch, radius, col, cfg.off, show_off);
            }
            if (edit && i == sel) be_rect(bx, by, bw, bh, cfg.accent);
        }

        if (edit) {
            Widget *w = cfg.nw ? &cfg.w[sel] : NULL;
            char hud[256];
            if (w) {
                char gx[24], gy[24]; num(gx, w->gx); num(gy, w->gy);
                snprintf(hud, sizeof hud, "EDIT  %s  %s,%s  S%d  %s  %s  SNAP:%s",
                         w->type, gx, gy, w->scale, color_name(w->color), align_name(w->align), cfg.snap ? "ON" : "OFF");
            } else snprintf(hud, sizeof hud, "EDIT  NO WIDGETS  PRESS I TO ADD");
            draw_text(base * 2, H - base * 16, hud, pitch_for(base), base, cfg.dim, cfg.off, 0);
            char help[] = "TAB SEL  ARROWS MOVE  [ ] WIDTH  +- SCALE  T TYPE  C COLOR  A ALIGN  I ADD  X DEL  G SNAP  S SAVE  E EXIT";
            draw_text(base * 2, H - base * 8, help, pitch_for(base), base, cfg.off, cfg.off, 0);
        }

        be_present();

        struct timespec ts = { .tv_sec = 0, .tv_nsec = 33000000 };
        nanosleep(&ts, NULL);
    }

    be_quit();
    return 0;
}
