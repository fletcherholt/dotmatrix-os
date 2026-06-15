#include "backend.h"
#include <SDL2/SDL.h>
#include <stdlib.h>

static SDL_Window *win;
static SDL_Renderer *R;

int be_init(int *w, int *h) {
    if (!getenv("DM_WINDOWED") && !getenv("SDL_VIDEODRIVER") && !getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY"))
        setenv("SDL_VIDEODRIVER", "kmsdrm", 1);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { SDL_Log("init: %s", SDL_GetError()); return -1; }
    SDL_ShowCursor(SDL_DISABLE);
    Uint32 wf = getenv("DM_WINDOWED") ? SDL_WINDOW_BORDERLESS : (SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_BORDERLESS);
    win = SDL_CreateWindow("dotmatrix", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 800, wf);
    if (!win) { SDL_Log("window: %s", SDL_GetError()); return -1; }
    R = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!R) R = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!R) { SDL_Log("renderer: %s", SDL_GetError()); return -1; }
    SDL_GetRendererOutputSize(R, w, h);
    return 0;
}

int be_active(void) { return 1; }

void be_clear(Color c) {
    SDL_SetRenderDrawColor(R, c.r, c.g, c.b, 255);
    SDL_RenderClear(R);
}

void be_span(int x1, int x2, int y, Color c) {
    SDL_SetRenderDrawColor(R, c.r, c.g, c.b, 255);
    SDL_RenderDrawLine(R, x1, y, x2, y);
}

void be_rect(int x, int y, int w, int h, Color c) {
    SDL_SetRenderDrawColor(R, c.r, c.g, c.b, 255);
    SDL_Rect r = {x, y, w, h};
    SDL_RenderDrawRect(R, &r);
}

void be_present(void) { SDL_RenderPresent(R); }

int be_poll(DMEvent *e) {
    SDL_Event s;
    if (!SDL_PollEvent(&s)) { e->type = EV_NONE; return 0; }
    switch (s.type) {
        case SDL_QUIT: e->type = EV_QUIT; return 1;
        case SDL_KEYDOWN:
            e->type = EV_KEY;
            switch (s.key.keysym.sym) {
                case SDLK_LEFT: e->key = DK_LEFT; break;
                case SDLK_RIGHT: e->key = DK_RIGHT; break;
                case SDLK_UP: e->key = DK_UP; break;
                case SDLK_DOWN: e->key = DK_DOWN; break;
                case SDLK_TAB: e->key = DK_TAB; break;
                case SDLK_ESCAPE: e->key = DK_ESC; break;
                case SDLK_RETURN: e->key = DK_ENTER; break;
                default: e->key = s.key.keysym.sym; break;
            }
            return 1;
        case SDL_MOUSEBUTTONDOWN: e->type = EV_MDOWN; e->x = s.button.x; e->y = s.button.y; return 1;
        case SDL_MOUSEBUTTONUP: e->type = EV_MUP; e->x = s.button.x; e->y = s.button.y; return 1;
        case SDL_MOUSEMOTION: e->type = EV_MMOVE; e->x = s.motion.x; e->y = s.motion.y; return 1;
        case SDL_MOUSEWHEEL: e->type = EV_WHEEL; e->wheel = s.wheel.y; return 1;
    }
    e->type = EV_NONE;
    return 0;
}

void be_quit(void) {
    if (R) SDL_DestroyRenderer(R);
    if (win) SDL_DestroyWindow(win);
    SDL_Quit();
}
