# libxunaudio + xun-audioctl (Redmi Pad SE "xun" quad speakers)
#
#   make            -> native build (for testing)
#   make CROSS=1    -> static aarch64 build for the tablet

CROSS ?= 0
ifeq ($(CROSS),1)
CC      := aarch64-linux-gnu-gcc
LDFLAGS := -static
else
CC      ?= gcc
endif

CFLAGS  := -O2 -Wall -Wextra -std=gnu11
OBJS    := xun_audio.o

all: xun-audioctl

libxunaudio.a: $(OBJS)
	$(AR) rcs $@ $^

xun-audioctl: xun-audioctl.o libxunaudio.a
	$(CC) $(CFLAGS) -o $@ xun-audioctl.o libxunaudio.a $(LDFLAGS)

%.o: %.c xun_audio.h
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f *.o *.a xun-audioctl

.PHONY: all clean
