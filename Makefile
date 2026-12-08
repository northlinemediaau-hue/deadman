# Host tests for the portable core (any C11 compiler).
# The QNX build is in qnx/Makefile (needs the QNX SDP).
CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Werror -Iinclude

test:
	$(CC) $(CFLAGS) tests/test_vectors.c core/dm_supervisor.c -o test_vectors
	./test_vectors tests/vectors/*.dmv
	$(CC) $(CFLAGS) tests/test_i6300esb.c core/dm_i6300esb.c -o test_i6300esb
	./test_i6300esb
	$(CC) $(CFLAGS) tests/test_proto.c core/dm_proto.c core/dm_status.c core/dm_supervisor.c -o test_proto
	./test_proto

.PHONY: test
