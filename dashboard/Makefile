CC ?= cc
CFLAGS ?= -O2 -Wall
PKG ?= pkg-config

all: dashboard

dashboard: dashboard.c backend_sdl.c backend.h font5x7.h
	$(CC) $(CFLAGS) dashboard.c backend_sdl.c -o dashboard $(shell $(PKG) --cflags --libs sdl2) -lm

fb: dashboard.c backend_fb.c backend.h font5x7.h
	$(CC) $(CFLAGS) dashboard.c backend_fb.c -o dashboard-fb -lm

clean:
	rm -f dashboard dashboard-fb
