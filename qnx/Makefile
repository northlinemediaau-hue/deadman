# Builds deadman for QNX 8.0 with qcc from the QNX SDP.
#   source ~/qnx800/qnxsdp-env.sh      (Linux/macOS)   or qnxsdp-env.bat (Windows)
#   make                               x86_64 (default)
#   make VARIANT=gcc_ntoaarch64le      aarch64 little endian
# Run with qcc 8.0.6 for gcc_ntox86_64 (see docs/BUILD-QNX.md); the aarch64 variant was not tried.
QCC     ?= qcc
VARIANT ?= gcc_ntox86_64
CC       = $(QCC) -V$(VARIANT)
# _QNX_SOURCE exposes the POSIX and QNX names under -std=c11.
CFLAGS  ?= -std=c11 -Wall -Wextra -D_QNX_SOURCE
CFLAGS  += -I../include
OUT     ?= out/$(VARIANT)

CORE = ../core/dm_supervisor.c ../core/dm_proto.c ../core/dm_status.c

all: $(OUT)/deadmand $(OUT)/demo_worker $(OUT)/test_target

$(OUT):
	mkdir -p $(OUT)

$(OUT)/deadmand: deadmand.c hw_i6300esb_qnx.c ../core/dm_i6300esb.c $(CORE) | $(OUT)
	$(CC) $(CFLAGS) $^ -o $@ -lpci -lslog2

$(OUT)/demo_worker: demo_worker.c libdeadman.c ../core/dm_proto.c | $(OUT)
	$(CC) $(CFLAGS) $^ -o $@

$(OUT)/test_target: test_target.c libdeadman.c | $(OUT)
	$(CC) $(CFLAGS) $^ -o $@

clean:
	rm -rf out

.PHONY: all clean
