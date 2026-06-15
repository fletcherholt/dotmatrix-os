#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <signal.h>
#include <errno.h>
#include <ctype.h>
#include <dirent.h>
#include <ifaddrs.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <netinet/in.h>
#include <arpa/inet.h>

static double read_uptime(void) {
    FILE *f = fopen("/proc/uptime", "r");
    if (!f) return 0.0;
    double up = 0.0;
    if (fscanf(f, "%lf", &up) != 1) up = 0.0;
    fclose(f);
    if (up < 0.0) up = 0.0;
    return up;
}

static double read_cpu(void) {
    static unsigned long long prev_idle = 0, prev_total = 0;
    static int have_prev = 0;

    FILE *f = fopen("/proc/stat", "r");
    if (!f) return 0.0;

    char label[16];
    unsigned long long v[10];
    for (int i = 0; i < 10; i++) v[i] = 0;

    int n = fscanf(f, "%15s %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu",
                   label, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9]);
    fclose(f);

    if (n < 5 || strcmp(label, "cpu") != 0) return 0.0;

    unsigned long long idle = v[3] + v[4];
    unsigned long long total = 0;
    for (int i = 0; i < 10; i++) total += v[i];

    double pct = 0.0;
    if (have_prev && total > prev_total) {
        unsigned long long dt = total - prev_total;
        unsigned long long di = (idle > prev_idle) ? (idle - prev_idle) : 0;
        pct = 100.0 * (double)(dt - di) / (double)dt;
    }

    prev_idle = idle;
    prev_total = total;
    have_prev = 1;

    if (pct < 0.0) pct = 0.0;
    if (pct > 100.0) pct = 100.0;
    return pct;
}

static void read_mem(unsigned long long *used, unsigned long long *total) {
    *used = 0;
    *total = 0;
    FILE *f = fopen("/proc/meminfo", "r");
    if (!f) return;

    unsigned long long memtotal = 0, memavail = 0;
    int got_total = 0, got_avail = 0;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        unsigned long long val = 0;
        if (sscanf(line, "MemTotal: %llu kB", &val) == 1) {
            memtotal = val;
            got_total = 1;
        } else if (sscanf(line, "MemAvailable: %llu kB", &val) == 1) {
            memavail = val;
            got_avail = 1;
        }
        if (got_total && got_avail) break;
    }
    fclose(f);

    if (!got_total) return;
    *total = memtotal * 1024ULL;
    unsigned long long usedkb = (memtotal > memavail) ? (memtotal - memavail) : 0;
    if (got_avail) *used = usedkb * 1024ULL;
}

static void read_disk(unsigned long long *used, unsigned long long *total) {
    *used = 0;
    *total = 0;
    struct statvfs s;
    if (statvfs("/", &s) != 0) return;
    unsigned long long frsize = s.f_frsize ? s.f_frsize : s.f_bsize;
    *total = (unsigned long long)s.f_blocks * frsize;
    unsigned long long freeb = (unsigned long long)s.f_bfree * frsize;
    *used = (*total > freeb) ? (*total - freeb) : 0;
}

static void read_net_totals(unsigned long long *rx, unsigned long long *tx) {
    *rx = 0;
    *tx = 0;
    FILE *f = fopen("/proc/net/dev", "r");
    if (!f) return;

    char line[512];
    int lineno = 0;
    while (fgets(line, sizeof(line), f)) {
        lineno++;
        if (lineno <= 2) continue;

        char *colon = strchr(line, ':');
        if (!colon) continue;
        *colon = '\0';

        char *name = line;
        while (*name == ' ' || *name == '\t') name++;
        char *end = name + strlen(name);
        while (end > name && (end[-1] == ' ' || end[-1] == '\t')) *--end = '\0';

        if (strcmp(name, "lo") == 0) continue;

        unsigned long long rxb = 0, txb = 0;
        unsigned long long d[16];
        for (int i = 0; i < 16; i++) d[i] = 0;
        int n = sscanf(colon + 1,
                       "%llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu",
                       &d[0], &d[1], &d[2], &d[3], &d[4], &d[5], &d[6], &d[7],
                       &d[8], &d[9], &d[10], &d[11], &d[12], &d[13], &d[14], &d[15]);
        if (n >= 9) {
            rxb = d[0];
            txb = d[8];
            *rx += rxb;
            *tx += txb;
        }
    }
    fclose(f);
}

static void read_net_rate(unsigned long long *rx_rate, unsigned long long *tx_rate) {
    static unsigned long long prev_rx = 0, prev_tx = 0;
    static double prev_t = 0.0;
    static int have_prev = 0;

    *rx_rate = 0;
    *tx_rate = 0;

    unsigned long long rx = 0, tx = 0;
    read_net_totals(&rx, &tx);

    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double now = (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;

    if (have_prev) {
        double dt = now - prev_t;
        if (dt > 0.0) {
            if (rx >= prev_rx) *rx_rate = (unsigned long long)((double)(rx - prev_rx) / dt);
            if (tx >= prev_tx) *tx_rate = (unsigned long long)((double)(tx - prev_tx) / dt);
        }
    }

    prev_rx = rx;
    prev_tx = tx;
    prev_t = now;
    have_prev = 1;
}

static void read_load(double load[3]) {
    load[0] = load[1] = load[2] = 0.0;
    FILE *f = fopen("/proc/loadavg", "r");
    if (!f) return;
    if (fscanf(f, "%lf %lf %lf", &load[0], &load[1], &load[2]) != 3) {
        load[0] = load[1] = load[2] = 0.0;
    }
    fclose(f);
}

static void read_ip(char *out, size_t outsz) {
    if (outsz > 0) out[0] = '\0';
    struct ifaddrs *ifa = NULL;
    if (getifaddrs(&ifa) != 0) return;
    for (struct ifaddrs *p = ifa; p; p = p->ifa_next) {
        if (!p->ifa_addr) continue;
        if (p->ifa_addr->sa_family != AF_INET) continue;
        if (p->ifa_name && strcmp(p->ifa_name, "lo") == 0) continue;
        struct sockaddr_in *sin = (struct sockaddr_in *)p->ifa_addr;
        if (inet_ntop(AF_INET, &sin->sin_addr, out, (socklen_t)outsz)) {
            break;
        }
        out[0] = '\0';
    }
    freeifaddrs(ifa);
}

static void read_kernel(char *out, size_t outsz) {
    if (outsz > 0) out[0] = '\0';
    struct utsname u;
    if (uname(&u) != 0) return;
    strncpy(out, u.release, outsz - 1);
    out[outsz - 1] = '\0';
}

static double read_temp(void) {
    FILE *f = fopen("/sys/class/thermal/thermal_zone0/temp", "r");
    if (!f) return 0.0;
    long milli = 0;
    int n = fscanf(f, "%ld", &milli);
    fclose(f);
    if (n != 1) return 0.0;
    return (double)milli / 1000.0;
}

static int read_procs(void) {
    DIR *d = opendir("/proc");
    if (!d) return 0;
    int count = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        const char *name = e->d_name;
        int alldigit = (name[0] != '\0');
        for (const char *c = name; *c; c++) {
            if (!isdigit((unsigned char)*c)) {
                alldigit = 0;
                break;
            }
        }
        if (alldigit) count++;
    }
    closedir(d);
    return count;
}

static int build_stats(char *out, size_t outsz) {
    char host[256];
    if (gethostname(host, sizeof(host)) != 0) {
        strcpy(host, "unknown");
    }
    host[sizeof(host) - 1] = '\0';

    char esc[512];
    size_t j = 0;
    for (size_t i = 0; host[i] && j < sizeof(esc) - 2; i++) {
        unsigned char c = (unsigned char)host[i];
        if (c == '"' || c == '\\') {
            esc[j++] = '\\';
            esc[j++] = c;
        } else if (c >= 0x20) {
            esc[j++] = c;
        }
    }
    esc[j] = '\0';

    long now = (long)time(NULL);
    long uptime = (long)read_uptime();
    double cpu = read_cpu();

    unsigned long long mem_used, mem_total, disk_used, disk_total, net_rx, net_tx;
    read_mem(&mem_used, &mem_total);
    read_disk(&disk_used, &disk_total);
    read_net_rate(&net_rx, &net_tx);

    double load[3];
    read_load(load);

    char ip[64];
    char kernel[128];
    read_ip(ip, sizeof(ip));
    read_kernel(kernel, sizeof(kernel));
    double temp = read_temp();
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    if (cores < 0) cores = 0;
    int procs = read_procs();

    int len = snprintf(out, outsz,
        "{\"host\":\"%s\",\"time\":%ld,\"uptime\":%ld,\"cpu\":%.1f,"
        "\"mem\":{\"used\":%llu,\"total\":%llu},"
        "\"disk\":{\"used\":%llu,\"total\":%llu},"
        "\"net\":{\"rx\":%llu,\"tx\":%llu},"
        "\"load\":[%.2f,%.2f,%.2f],"
        "\"ip\":\"%s\",\"kernel\":\"%s\",\"cores\":%ld,\"temp\":%.1f,\"procs\":%d}",
        esc, now, uptime, cpu,
        mem_used, mem_total,
        disk_used, disk_total,
        net_rx, net_tx,
        load[0], load[1], load[2],
        ip, kernel, cores, temp, procs);

    if (len < 0) return 0;
    if ((size_t)len >= outsz) len = (int)outsz - 1;
    return len;
}

static void send_all(int fd, const char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = write(fd, buf + sent, len - sent);
        if (n < 0) {
            if (errno == EINTR) continue;
            return;
        }
        if (n == 0) return;
        sent += (size_t)n;
    }
}

static void respond_json(int fd, const char *body, int blen) {
    char header[512];
    int hlen = snprintf(header, sizeof(header),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: %d\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Connection: close\r\n"
        "\r\n", blen);
    send_all(fd, header, hlen);
    send_all(fd, body, blen);
}

static void respond_404(int fd) {
    const char *body = "not found";
    char buf[256];
    int len = snprintf(buf, sizeof(buf),
        "HTTP/1.1 404 Not Found\r\n"
        "Content-Type: text/plain\r\n"
        "Content-Length: %d\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Connection: close\r\n"
        "\r\n%s", (int)strlen(body), body);
    send_all(fd, buf, len);
}

static void handle(int fd) {
    char req[2048];
    ssize_t total = 0;
    for (;;) {
        ssize_t n = read(fd, req + total, sizeof(req) - 1 - (size_t)total);
        if (n < 0) {
            if (errno == EINTR) continue;
            return;
        }
        if (n == 0) break;
        total += n;
        req[total] = '\0';
        if (strstr(req, "\r\n\r\n")) break;
        if ((size_t)total >= sizeof(req) - 1) break;
    }
    if (total <= 0) return;
    req[total] = '\0';

    char method[8] = {0};
    char path[1024] = {0};
    if (sscanf(req, "%7s %1023s", method, path) != 2) {
        respond_404(fd);
        return;
    }

    char *q = strchr(path, '?');
    if (q) *q = '\0';

    if (strcmp(method, "GET") == 0 && strcmp(path, "/stats") == 0) {
        char body[1536];
        int blen = build_stats(body, sizeof(body));
        respond_json(fd, body, blen);
    } else {
        respond_404(fd);
    }
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);

    int port = 9444;
    const char *envp = getenv("DM_AGENT_PORT");
    if (envp && *envp) {
        int p = atoi(envp);
        if (p > 0 && p < 65536) port = p;
    }

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) {
        perror("socket");
        return 1;
    }

    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((unsigned short)port);

    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        return 1;
    }

    if (listen(srv, 16) < 0) {
        perror("listen");
        return 1;
    }

    for (;;) {
        int cfd = accept(srv, NULL, NULL);
        if (cfd < 0) {
            if (errno == EINTR) continue;
            continue;
        }
        handle(cfd);
        close(cfd);
    }

    return 0;
}
