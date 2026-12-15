# From SDK host-tools path
CROSS_COMPILE = /home/lambt9/Desktop/duo-buildroot-sdk/host-tools/gcc/riscv64-linux-musl-x86_64/bin/riscv64-unknown-linux-musl-
CC = $(CROSS_COMPILE)gcc
CFLAGS = -Wall -Os -std=c99 -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200112L -flto -I../IPC
# Note: On Duo 256MB, no need to specify dynamic linker as riscv64v0p7
LDFLAGS = -lm -s -flto -Wl,--dynamic-linker=/lib/ld-musl-riscv64v0p7_xthead.so.1

# IPC bus client
BUS_CLIENT = ../IPC/bus_client.c
IPC_SRCS   = ../IPC/sm.c ../IPC/evt_queue.c $(BUS_CLIENT)

all: display_manager display_manager_v2 gifctl

display_manager: display_manager.c rtc.c text_util.c $(BUS_CLIENT)
	$(CC) $(CFLAGS) -o display_manager display_manager.c rtc.c text_util.c $(BUS_CLIENT) $(LDFLAGS)

display_manager_v2: display_manager_v2.c rtc.c text_util.c $(IPC_SRCS)
	$(CC) $(CFLAGS) -o display_manager_v2 display_manager_v2.c rtc.c text_util.c $(IPC_SRCS) $(LDFLAGS) -lpthread

gifctl: gifctl.c
	$(CC) -Os -s -static -o gifctl gifctl.c

sync_rtc: sync_rtc.c
	$(CC) -Os -s -static -o sync_rtc sync_rtc.c

clean:
	rm -f display_manager display_manager_v2 gifctl sync_rtc
