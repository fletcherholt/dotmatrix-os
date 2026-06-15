#ifndef DM_BACKEND_H
#define DM_BACKEND_H

typedef struct { unsigned char r, g, b; } Color;

enum {
    EV_NONE = 0,
    EV_QUIT,
    EV_KEY,
    EV_MDOWN,
    EV_MUP,
    EV_MMOVE,
    EV_WHEEL
};

enum {
    DK_LEFT = 0x100,
    DK_RIGHT,
    DK_UP,
    DK_DOWN,
    DK_TAB,
    DK_ESC,
    DK_ENTER,
    DK_DEL
};

typedef struct {
    int type;
    int key;
    int x, y;
    int wheel;
} DMEvent;

int  be_init(int *w, int *h);
int  be_active(void);
void be_clear(Color c);
void be_span(int x1, int x2, int y, Color c);
void be_rect(int x, int y, int w, int h, Color c);
void be_present(void);
int  be_poll(DMEvent *e);
void be_quit(void);

#endif
