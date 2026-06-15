CC ?= cc
CFLAGS = -O2 -static -Wall

all: agent

agent: agent.c
	$(CC) $(CFLAGS) -o agent agent.c

clean:
	rm -f agent
