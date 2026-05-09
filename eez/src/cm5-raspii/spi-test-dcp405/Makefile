CC ?= cc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Wpedantic
CPPFLAGS ?= -D_GNU_SOURCE

TARGET := spi-test-dcp405

.PHONY: all clean

all: $(TARGET)

$(TARGET): spi-test-dcp405.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ spi-test-dcp405.c

clean:
	rm -f $(TARGET)