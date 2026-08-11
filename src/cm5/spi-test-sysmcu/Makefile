CC ?= cc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Wpedantic
CPPFLAGS ?= -D_GNU_SOURCE

TARGET := spi-test-sysmcu

.PHONY: all clean

all: $(TARGET)

$(TARGET): spi-test-sysmcu.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ spi-test-sysmcu.c

clean:
	rm -f $(TARGET)