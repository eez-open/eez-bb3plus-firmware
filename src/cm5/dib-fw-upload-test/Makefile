CC ?= cc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Wpedantic
CPPFLAGS ?= -D_GNU_SOURCE

TARGET := dib-fw-upload

.PHONY: all clean

all: $(TARGET)

$(TARGET): dib-fw-upload.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ dib-fw-upload.c

clean:
	rm -f $(TARGET)
