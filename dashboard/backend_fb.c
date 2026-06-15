#include "backend.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/fb.h>

static int fbfd = -1;
static unsigned char *fbmem = NULL;
static long fbsize = 0;
static int fb_w, fb_h, fb_bpp, fb_line;
static struct fb_var_screeninfo vinfo;
static struct termios old_term;
static int term_saved = 0;
static char my_tty[32] = "tty1";

static unsigned long pack(Color c) {
    unsigned long r = (unsigned long)c.r >> (8 - vinfo.red.length);
    unsigned long g = (unsigned long)c.g >> (8 - vinfo.green.length);
    unsigned long b = (unsigned long)c.b >> (8 - vinfo.blue.length);
    return (r << vinfo.red.offset) | (g << vinfo.green.offset) | (b << vinfo.blue.offset);
}

int be_init(int *w, int *h) {
    fbfd = open("/dev/fb0", O_RDWR);
    if (fbfd < 0) { perror("open /dev/fb0"); return -1; }
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) < 0) { perror("vinfo"); return -1; }
    struct fb_fix_screeninfo finfo;
    if (ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo) < 0) { perror("finfo"); return -1; }
    fb_w = vinfo.xres; fb_h = vinfo.yres; fb_bpp = vinfo.bits_per_pixel;
    fb_line = finfo.line_length;
    fbsize = (long)fb_line * fb_h;
    fbmem = mmap(NULL, fbsize, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (fbmem == MAP_FAILED) { perror("mmap"); return -1; }
    *w = fb_w; *h = fb_h;

    if (isatty(0)) {
        const char *tn = ttyname(0);
        if (tn) {
            const char *base = strrchr(tn, '/');
            base = base ? base + 1 : tn;
            snprintf(my_tty, sizeof my_tty, "%s", base);
        }
        struct termios t;
        tcgetattr(0, &old_term); term_saved = 1;
        t = old_term;
        t.c_lflag &= ~(ICANON | ECHO | ISIG);
        t.c_iflag &= ~(IXON | ICRNL);
        t.c_cc[VMIN] = 0; t.c_cc[VTIME] = 0;
        tcsetattr(0, TCSANOW, &t);
        int fl = fcntl(0, F_GETFL, 0);
        fcntl(0, F_SETFL, fl | O_NONBLOCK);
    }
    const char *hide = "\033[?25l";
    if (write(1, hide, 6) < 0) { /* ignore */ }
    return 0;
}

int be_active(void) {
    int fd = open("/sys/class/tty/tty0/active", O_RDONLY);
    if (fd < 0) return 1;
    char buf[32] = {0};
    int n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0) return 1;
    for (char *p = buf; *p; p++) if (*p == '\n') { *p = 0; break; }
    return strcmp(buf, my_tty) == 0;
}

void be_clear(Color c) {
    unsigned long px = pack(c);
    int bytes = fb_bpp / 8;
    if (c.r == 0 && c.g == 0 && c.b == 0 && px == 0) { memset(fbmem, 0, fbsize); return; }
    for (int y = 0; y < fb_h; y++) {
        unsigned char *row = fbmem + (long)y * fb_line;
        for (int x = 0; x < fb_w; x++) {
            unsigned char *p = row + x * bytes;
            for (int b = 0; b < bytes; b++) p[b] = (px >> (b * 8)) & 0xff;
        }
    }
}

void be_span(int x1, int x2, int y, Color c) {
    if (y < 0 || y >= fb_h) return;
    if (x1 < 0) x1 = 0;
    if (x2 >= fb_w) x2 = fb_w - 1;
    if (x1 > x2) return;
    unsigned long px = pack(c);
    int bytes = fb_bpp / 8;
    unsigned char *row = fbmem + (long)y * fb_line + (long)x1 * bytes;
    for (int x = x1; x <= x2; x++) {
        for (int b = 0; b < bytes; b++) row[b] = (px >> (b * 8)) & 0xff;
        row += bytes;
    }
}

void be_rect(int x, int y, int w, int h, Color c) {
    be_span(x, x + w - 1, y, c);
    be_span(x, x + w - 1, y + h - 1, c);
    for (int yy = y; yy < y + h; yy++) { be_span(x, x, yy, c); be_span(x + w - 1, x + w - 1, yy, c); }
}

void be_present(void) { }

static int decode_seq(void) {
    unsigned char b;
    if (read(0, &b, 1) <= 0) return DK_ESC;
    if (b != '[' && b != 'O') return DK_ESC;
    unsigned char d;
    if (read(0, &d, 1) <= 0) return DK_ESC;
    switch (d) {
        case 'A': return DK_UP;
        case 'B': return DK_DOWN;
        case 'C': return DK_RIGHT;
        case 'D': return DK_LEFT;
        case '3': { unsigned char t; read(0, &t, 1); return DK_DEL; }
    }
    return DK_ESC;
}

int be_poll(DMEvent *e) {
    unsigned char b;
    int n = read(0, &b, 1);
    if (n <= 0) { e->type = EV_NONE; return 0; }
    e->type = EV_KEY;
    if (b == 0x1b) e->key = decode_seq();
    else if (b == '\t') e->key = DK_TAB;
    else if (b == '\r' || b == '\n') e->key = DK_ENTER;
    else if (b == 127 || b == 8) e->key = DK_DEL;
    else e->key = b;
    return 1;
}

void be_quit(void) {
    const char *show = "\033[?25h";
    if (write(1, show, 6) < 0) { /* ignore */ }
    if (term_saved) tcsetattr(0, TCSANOW, &old_term);
    if (fbmem && fbmem != MAP_FAILED) munmap(fbmem, fbsize);
    if (fbfd >= 0) close(fbfd);
}
