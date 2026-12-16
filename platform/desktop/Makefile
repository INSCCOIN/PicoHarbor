SRC := $(wildcard ../../src/*.c) main.c
CFLAGS ?= -O2 -g -Wall -Wextra -Wno-unused-parameter -std=c11 -D_DEFAULT_SOURCE -DPICOHARBOR_VERSION=\"$(shell cat ../../VERSION)\"
picoharbor_host: $(SRC) $(wildcard ../../src/*.h)
	$(CC) $(CFLAGS) -o $@ $(SRC) -lm
clean:
	rm -f picoharbor_host
